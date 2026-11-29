#include "project_feedback.h"

#include "project_revision.h"
#include "semantic_task.h"
#include "unllm/symbolic/target.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <algorithm>

namespace unllm::native::experiment {
namespace {
namespace fs = std::filesystem;
using v5::JobLock;
using v5::ProjectRevisionStore;
using v5::check;

constexpr std::size_t maximum_file_bytes = 1024 * 1024;

QString from_text(const std::string &value) { return QString::fromStdString(value); }
fs::path from_path(const QString &value) { return QFile::encodeName(value).toStdString(); }

QLabel *label(const QString &value, const char *name) {
  auto *result = new QLabel(value);
  result->setObjectName(name);
  result->setTextFormat(Qt::PlainText);
  result->setWordWrap(true);
  return result;
}

QPushButton *button(const QString &value, const char *name) {
  auto *result = new QPushButton(value);
  result->setObjectName(name);
  return result;
}

void atomic_json(const fs::path &path, const Json &value) {
  const auto bytes = canonical(value);
  QSaveFile file(QFile::decodeName(path.c_str()));
  file.setDirectWriteFallback(false);
  check(file.open(QIODevice::WriteOnly) &&
            file.write(bytes.data(), static_cast<qint64>(bytes.size())) ==
                static_cast<qint64>(bytes.size()) &&
            file.commit(),
        "Could not save project review: " + file.errorString().toStdString());
  v5::flush_job_path(path);
  v5::flush_job_path(path.parent_path(), true);
}

fs::path review_dir(const fs::path &root, const std::string &revision) {
  return root / "reviews" / revision;
}

Json load_attempt(const fs::path &dir, const Json &selected, const std::string &revision,
                  const std::string &program) {
  fields_only(selected, {"directory", "trial_sha256"});
  const auto name = required_text(selected, "directory");
  check(name.starts_with("trial-") && name.size() == 12 &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") ==
                name.npos,
        "Invalid retained trial location");
  const auto path = dir / name;
  check(fs::canonical(path) == path, "Retained trial crosses a symlink");
  const auto pin = required_text(selected, "trial_sha256");
  const auto receipt = v5::pinned_json(path / "trial.json", pin);
  check(receipt["schema"].text() == "unllm.project-trial/1" &&
            receipt["revision_sha256"].text() == revision &&
            receipt["program_sha256"].text() == program &&
            sha256(read_file(path / "input", maximum_file_bytes)) == receipt["input_sha256"].text(),
        "Retained trial belongs to a different version or input");
  if (receipt.contains("initial_output_sha256"))
    check(sha256(read_file(path / "initial-result", maximum_file_bytes)) ==
              receipt["initial_output_sha256"].text(),
          "Retained initial result changed");
  const auto output = path / "out/result";
  if (receipt.contains("output_sha256"))
    check(fs::is_regular_file(output) && !fs::is_symlink(output) &&
              sha256(read_file(output, maximum_file_bytes)) == receipt["output_sha256"].text(),
          "Retained trial output changed");
  if (receipt.contains("stderr_sha256"))
    check(sha256(read_file(path / "stderr", maximum_file_bytes)) == receipt["stderr_sha256"].text(),
          "Retained trial diagnostic changed");
  auto result = selected.clone();
  result.set("receipt", receipt);
  return result;
}

Json load_last_attempt(const fs::path &dir, const std::string &revision,
                       const std::string &program) {
  const auto pointer = dir / "latest-trial.json";
  if (!fs::exists(pointer)) return {};
  return load_attempt(dir, Json::parse(read_file(pointer, 4096)), revision, program);
}

QString attempt_result(const fs::path &dir, const Json &attempt) {
  const auto receipt = attempt["receipt"];
  auto text = QString("Exit status %1").arg(receipt["exit"].integer());
  if (receipt["output_sha256"].is_string()) {
    const auto output = read_file(dir / attempt["directory"].text() / "out/result", maximum_file_bytes);
    check(sha256(output) == receipt["output_sha256"].text(), "Retained trial output changed");
    text += "\n" + from_text(output);
  }
  if (receipt.contains("stderr_sha256"))
    text += "\nStandard error\n" +
        from_text(read_file(dir / attempt["directory"].text() / "stderr", maximum_file_bytes));
  return text;
}

ProcessResult run_file_trial(const fs::path &path, std::int64_t limit) {
  const auto limit_text = std::to_string(limit);
  const v5::Args args{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session",
                     "--clearenv", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
                     "--symlink", "usr/lib", "/lib64", "--dev", "/dev", "--tmpfs", "/tmp",
                     "--ro-bind", (path / "program").string(), "/program", "--ro-bind",
                     (path / "input").string(), "/input", "--bind", (path / "out").string(), "/out",
                     "--chdir", "/out", "--", "/usr/bin/env", "--ignore-signal=XFSZ",
                     "/usr/bin/prlimit", "--core=0", "--fsize=" + limit_text + ":" + limit_text,
                     "--", "/program", "/input", "/out/result"};
  return Process(args, path.string(), 65536).finish(after_ms(5000));
}

Json feedback_form(QWidget *parent) {
  QDialog dialog(parent);
  dialog.setWindowTitle("What happened, or what would you like changed?");
  auto *layout = new QVBoxLayout(&dialog);
  auto *form = new QFormLayout;
  auto *kind = new QComboBox;
  kind->setObjectName("feedbackKind");
  kind->addItem("Report a bug", "bug");
  kind->addItem("Request a change", "change");
  form->addRow("Feedback type", kind);
  auto *steps = new QLineEdit;
  auto *expected = new QLineEdit;
  auto *observed = new QLineEdit;
  auto *change = new QLineEdit;
  steps->setObjectName("feedbackSteps");
  expected->setObjectName("feedbackExpected");
  observed->setObjectName("feedbackObserved");
  change->setObjectName("feedbackRequirement");
  for (auto *edit : {steps, expected, observed, change}) edit->setMaxLength(2000);
  form->addRow("Steps or example input", steps);
  form->addRow("Expected result", expected);
  form->addRow("Actual result", observed);
  form->addRow("Proposed requirement", change);
  layout->addLayout(form);
  auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  auto *submit = actions->button(QDialogButtonBox::Ok);
  submit->setObjectName("saveRevisionRequest");
  layout->addWidget(actions);
  auto update = [&] {
    const auto bug = kind->currentData() == "bug";
    for (auto *edit : {steps, expected, observed}) form->setRowVisible(edit, bug);
    form->setRowVisible(change, !bug);
    submit->setText(bug ? "Save bug report" : "Confirm and save change");
    submit->setEnabled(bug ? !steps->text().trimmed().isEmpty() &&
                                 !expected->text().trimmed().isEmpty() &&
                                 !observed->text().trimmed().isEmpty()
                           : !change->text().trimmed().isEmpty());
  };
  QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  QObject::connect(kind, &QComboBox::currentIndexChanged, &dialog, update);
  for (auto *edit : {steps, expected, observed, change})
    QObject::connect(edit, &QLineEdit::textChanged, &dialog, update);
  update();
  if (dialog.exec() != QDialog::Accepted) return {};
  auto report = Json::object();
  report.set("kind", Json::string(kind->currentData().toString().toStdString()));
  if (kind->currentData() == "bug") {
    report.set("steps", Json::string(steps->text().toStdString()));
    report.set("expected", Json::string(expected->text().toStdString()));
    report.set("observed", Json::string(observed->text().toStdString()));
  } else {
    report.set("proposed_requirement", Json::string(change->text().toStdString()));
  }
  return report;
}

enum class RevisionChoice { cancel, build, unresolved };

struct RevisionSelection {
  RevisionChoice choice;
  int decimal_places = 0;
};

RevisionSelection confirm_revision(QWidget *parent, const Json &request, bool stream, int current_places) {
  QDialog dialog(parent);
  dialog.setWindowTitle("Confirm a change for this version");
  auto *layout = new QVBoxLayout(&dialog);
  const auto feedback = request["feedback"];
  const auto report = feedback["kind"].text() == "bug"
      ? QString("Report: %1\nExpected: %2\nObserved: %3")
            .arg(from_text(feedback["steps"].text()), from_text(feedback["expected"].text()),
                 from_text(feedback["observed"].text()))
      : QString("Requested change: %1").arg(from_text(feedback["proposed_requirement"].text()));
  layout->addWidget(label(report, "confirmedRevisionReport"));
  auto *choice = new QCheckBox(stream ? "Use sum then count separated by one space"
                                      : "Keep the previous result if writing fails");
  choice->setObjectName(stream ? "selectSumCountOutput" : "selectPreserveResult");
  layout->addWidget(choice);
  if (current_places != 0) choice->hide();
  QComboBox *precision = nullptr;
  QLabel *preview = nullptr;
  if (stream) {
    precision = new QComboBox;
    precision->setObjectName("sumDecimalPlaces");
    precision->setAccessibleName("Decimal places for the sum");
    precision->addItem("Keep this option unselected", 0);
    for (int n = 1; n <= Program::max_sum_decimal_places; ++n)
      if (n != current_places) precision->addItem(QString::number(n), n);
    auto *format = new QFormLayout;
    format->addRow("Decimal places for the sum only", precision);
    if (current_places != 0)
      format->addRow(label(QString("Current decimal places: %1").arg(current_places),
                           "currentSumDecimalPlaces"));
    layout->addLayout(format);
    preview = label("Select an output change to preview it.", "revisionOutputPreview");
    layout->addWidget(preview);
  } else {
    layout->addWidget(label("For local regular files. If there was no result, a failed write leaves it absent.",
                            "revisionPolicyScope"));
  }
  layout->addWidget(label("Build only if this proposal covers your request. You can keep the request unresolved for follow-up.",
                          "revisionProposalFit"));
  auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  auto *confirm = actions->button(QDialogButtonBox::Ok);
  confirm->setObjectName("confirmRevisionBuild");
  confirm->setText("Confirm and build");
  confirm->setEnabled(false);
  actions->button(QDialogButtonBox::Cancel)->setObjectName("cancelRevisionBuild");
  actions->button(QDialogButtonBox::Cancel)->setDefault(true);
  auto *follow_up = actions->addButton("Keep unresolved", QDialogButtonBox::ActionRole);
  follow_up->setObjectName("leaveRevisionUnresolved");
  layout->addWidget(actions);
  bool unresolved = false;
  QObject::connect(follow_up, &QPushButton::clicked, &dialog, [&] {
    unresolved = true;
    dialog.reject();
  });
  if (stream) {
    const auto update = [=] {
      const auto places = precision->currentData().toInt();
      confirm->setEnabled(choice->isChecked() || places != 0);
      if (places != 0)
        preview->setText("Example output for a sum of 15\n15." + QString(places, '0') +
                         "\nOne value on standard output.");
      else if (choice->isChecked())
        preview->setText("Proposed output\nsum count\nOne line on standard output.");
      else
        preview->setText("Select an output change to preview it.");
    };
    QObject::connect(choice, &QCheckBox::toggled, &dialog, [=](bool checked) {
      if (checked) precision->setCurrentIndex(0);
      update();
    });
    QObject::connect(precision, &QComboBox::currentIndexChanged, &dialog, [=](int index) {
      if (index != 0) choice->setChecked(false);
      update();
    });
  } else {
    QObject::connect(choice, &QCheckBox::toggled, confirm, &QPushButton::setEnabled);
  }
  QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  const auto result = dialog.exec();
  if (unresolved) return {RevisionChoice::unresolved};
  if (result == QDialog::Accepted && confirm->isEnabled())
    return {RevisionChoice::build, precision ? precision->currentData().toInt() : 0};
  return {RevisionChoice::cancel};
}

void verify_request_trial(const fs::path &dir, const Json &request, const std::string &revision,
                          const std::string &program) {
  const auto feedback = request["feedback"];
  auto selected = Json::object();
  selected.set("directory", feedback["trial_directory"]);
  selected.set("trial_sha256", request["trial_sha256"]);
  const auto attempt = load_attempt(dir, selected, revision, program);
  check(attempt["receipt"]["input_sha256"].text() == required_text(feedback, "input_sha256"),
        "Retained input differs from the feedback trial");
}

} // namespace

ProjectFeedback::ProjectFeedback(const QString &directory, QWidget *parent,
                                 const std::string &expected_revision,
                                 const RevisionBuildSource &build)
    : QDialog(parent), root_(fs::canonical(from_path(directory))), build_(build) {
  check(fs::is_regular_file(root_ / "current.json"), "Expected an existing H3a project");
  setWindowTitle("Review delivered program");
  resize(640, 360);
  auto *layout = new QVBoxLayout(this);
  version_ = label({}, "deliveredVersion");
  status_ = label({}, "feedbackStatus");
  layout->addWidget(version_);
  auto *files = new QHBoxLayout;
  auto *choose = button("Choose input…", "chooseReviewInput");
  input_ = new QLineEdit;
  input_->setObjectName("reviewInput");
  input_->setAccessibleName("Example input file");
  input_->setPlaceholderText("Example input file");
  try_ = button("Try this version", "tryDeliveredVersion");
  files->addWidget(input_, 1);
  files->addWidget(choose);
  files->addWidget(try_);
  layout->addLayout(files);
  reproduction_ = new QFormLayout;
  initial_result_ = new QLineEdit;
  initial_result_->setObjectName("reviewInitialResult");
  initial_result_->setAccessibleName("Initial result file");
  initial_result_->setPlaceholderText("Optional file to copy into the trial result");
  output_limit_ = new QSpinBox;
  output_limit_->setObjectName("reviewOutputLimit");
  output_limit_->setAccessibleName("File size limit in bytes");
  output_limit_->setRange(1, static_cast<int>(maximum_file_bytes));
  output_limit_->setValue(static_cast<int>(maximum_file_bytes));
  reproduction_->addRow("Initial result file", initial_result_);
  reproduction_->addRow("File size limit in bytes", output_limit_);
  layout->addLayout(reproduction_);
  output_ = new QPlainTextEdit;
  output_->setObjectName("trialOutput");
  output_->setAccessibleName("Trial result");
  output_->setReadOnly(true);
  layout->addWidget(output_);
  satisfaction_ = label("Are you satisfied with this version?", "satisfactionPrompt");
  layout->addWidget(satisfaction_);
  auto *responses = new QHBoxLayout;
  yes_ = button("Yes", "acceptDeliveredVersion");
  no_ = button("No", "declineDeliveredVersion");
  reload_ = button("Reload project", "reloadDeliveredVersion");
  responses->addWidget(yes_);
  responses->addWidget(no_);
  responses->addStretch();
  responses->addWidget(reload_);
  layout->addLayout(responses);
  revision_controls_ = new QWidget;
  auto *revision_row = new QHBoxLayout(revision_controls_);
  revision_row->setContentsMargins(0, 0, 0, 0);
  revision_requests_ = new QComboBox;
  revision_requests_->setObjectName("savedRevisionRequest");
  revision_requests_->setAccessibleName("Saved feedback");
  revise_ = button("Review change…", "reviewSavedRevision");
  revision_row->addWidget(revision_requests_, 1);
  revision_row->addWidget(revise_);
  layout->addWidget(revision_controls_);
  layout->addWidget(status_);
  revision_process_ = new QProcess(this);
  connect(choose, &QPushButton::clicked, this, [this] {
    const auto file = QFileDialog::getOpenFileName(this, "Select example input");
    if (!file.isEmpty()) input_->setText(file);
  });
  connect(try_, &QPushButton::clicked, this, &ProjectFeedback::try_version);
  connect(yes_, &QPushButton::clicked, this, &ProjectFeedback::accept_version);
  connect(no_, &QPushButton::clicked, this, &ProjectFeedback::decline_version);
  connect(reload_, &QPushButton::clicked, this, &ProjectFeedback::refresh);
  connect(revise_, &QPushButton::clicked, this, &ProjectFeedback::start_revision);
  connect(revision_requests_, &QComboBox::currentIndexChanged, this,
          [this](int index) { revise_->setEnabled(index > 0 && revision_job_.isEmpty()); });
  connect(revision_process_, &QProcess::finished, this, [this](int exit, QProcess::ExitStatus status) {
    complete_revision(exit == 0 && status == QProcess::NormalExit);
  });
  connect(revision_process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) complete_revision(false);
  });
  refresh();
  if (!expected_revision.empty())
    check(revision_ == expected_revision && try_->isEnabled(),
          "The delivered project changed before review");
}

void ProjectFeedback::reject() {
  if (revision_job_.isEmpty()) QDialog::reject();
}

void ProjectFeedback::report_error(const std::exception &error) {
  status_->setText(from_text(error.what()));
}

void ProjectFeedback::refresh() try {
  revision_controls_->hide();
  revision_requests_->clear();
  revision_requests_->addItem("Choose saved feedback…");
  revise_->setEnabled(false);
  ProjectRevisionStore store(root_);
  revision_ = store.current();
  const auto revision = store.open(revision_);
  const auto profile = revision["artifact_profile"].text();
  const bool stream = profile == v5::quick_stream_profile;
  check(stream || profile == v5::file_delivery_profile, "This version has no supported trial interface");
  reproduction_->setRowVisible(initial_result_, !stream);
  input_->setAccessibleName(stream ? "Example stdin file" : "Example input file");
  input_->setPlaceholderText(input_->accessibleName());
  const auto specification = Json::parse(read_file(store.directory(revision_) / "requirements.json"));
  const bool offer_revision = !build_.profile.isEmpty() && (stream ? v5::can_revise_stream_sum(specification) :
      !specification["output"].contains(v5::output_write_failure.key));
  const auto program = required_text(revision["artifacts"], "project/program");
  version_->setText("Verified version " + from_text(revision_.substr(0, 12)));
  version_->setToolTip(from_text(revision_));
  const auto dir = review_dir(root_, revision_);
  const auto attempt = load_last_attempt(dir, revision_, program);
  output_->setPlainText(attempt.null() ? QString{} : attempt_result(dir, attempt));
  satisfaction_->setVisible(!attempt.null());
  yes_->setEnabled(!attempt.null());
  no_->setEnabled(!attempt.null());
  try_->setEnabled(true);
  QString state = attempt.null() ? "Try this version before answering." : "Trial saved.";
  const auto acceptance = dir / "acceptance.json";
  if (fs::exists(acceptance)) {
    const auto accepted = Json::parse(read_file(acceptance, 4096));
    const auto trial_pin = required_text(accepted, "trial_sha256");
    const auto trial_dir = required_text(accepted, "trial_directory");
    auto pointer = Json::object();
    pointer.set("directory", Json::string(trial_dir));
    pointer.set("trial_sha256", Json::string(trial_pin));
    check(accepted["schema"].text() == "unllm.project-acceptance/1" &&
              accepted["revision_sha256"].text() == revision_ &&
              accepted["program_sha256"].text() == program,
          "Acceptance belongs to a different version");
    (void)load_attempt(dir, pointer, revision_, program);
    state = "You accepted this version.";
  }
  const auto requests = root_ / "revision-requests";
  if (fs::exists(requests))
    for (const auto &entry : fs::directory_iterator(requests)) {
      if (entry.path().extension() != ".json") continue;
      const auto pin = entry.path().stem().string();
      const auto request = store.open_request(pin);
      if (request["parent_revision_sha256"].text() != revision_) continue;
      const auto feedback = request["feedback"];
      const auto bug = feedback["kind"].text() == "bug";
      const auto summary = bug ? feedback["steps"].text() : feedback["proposed_requirement"].text();
      const bool unresolved = store.request_unresolved(pin);
      if (unresolved) {
        verify_request_trial(dir, request, revision_, program);
        state += QString("\nUnresolved follow-up for this version: %1 (%2)")
                     .arg(from_text(summary), from_text(pin.substr(0, 12)));
      }
      if (offer_revision && (!stream ? !unresolved : feedback["kind"].text() == "change") &&
          request["project_sha256"].text() == revision["project_sha256"].text() &&
          request["base_requirements_sha256"].text() == revision["artifacts"]["requirements.json"].text())
        revision_requests_->addItem(QString("%1 (%2)")
                                        .arg(unresolved ? "Unresolved follow-up" :
                                                 bug ? "Bug report" : "Change request",
                                             from_text(pin.substr(0, 12))), from_text(pin));
      if (!unresolved)
        state += QString("\n%1 staged for this version: %2 (%3)")
                     .arg(bug ? "Bug report" : "Change request", from_text(summary),
                          from_text(pin.substr(0, 12)));
    }
  revision_controls_->setVisible(revision_requests_->count() > 1);
  status_->setText(state);
} catch (const std::exception &error) {
  revision_controls_->hide();
  yes_->setEnabled(false);
  no_->setEnabled(false);
  try_->setEnabled(false);
  satisfaction_->hide();
  report_error(error);
}

void ProjectFeedback::try_version() try {
  ProjectRevisionStore store(root_);
  check(store.current() == revision_, "Project version changed. Reload before trying it.");
  const auto revision = store.open(revision_);
  const bool stream = revision["artifact_profile"].text() == v5::quick_stream_profile;
  const auto pin = required_text(revision["artifacts"], "project/program");
  const auto program = read_file(store.directory(revision_) / "project/program");
  check(sha256(program) == pin, "Trial program digest differs");
  const auto user_input = from_path(input_->text());
  check(fs::is_regular_file(user_input), "Choose a regular example input file.");
  const auto bytes = read_file(user_input, maximum_file_bytes);
  const auto dir = review_dir(root_, revision_);
  fs::create_directories(dir);
  QTemporaryDir attempt(QFile::decodeName((dir / "trial-XXXXXX").c_str()));
  check(attempt.isValid(), "Could not create a private trial directory");
  const auto path = from_path(attempt.path());
  const auto executable = path / "program";
  v5::save(executable, program);
  fs::permissions(executable, fs::perms::owner_read | fs::perms::owner_exec);
  v5::save(path / "input", bytes);
  fs::create_directory(path / "out");
  const auto output = path / "out/result";
  const bool seeded = !stream && !initial_result_->text().isEmpty();
  if (seeded) {
    const auto initial = from_path(initial_result_->text());
    check(fs::is_regular_file(initial), "Choose a regular initial result file.");
    const auto baseline = read_file(initial, maximum_file_bytes);
    v5::save(path / "initial-result", baseline);
    v5::save(output, baseline);
  }
  std::int64_t limit = output_limit_->value();
  if (stream) limit = std::min(limit, stream_target_file_bytes());
  auto status = 124;
  QApplication::setOverrideCursor(Qt::WaitCursor);
  try {
    const auto result = stream ? run_stream_target(path, {"/job/program"}, bytes, after_ms(5000), false, limit)
                               : run_file_trial(path, limit);
    check(!result.err.starts_with("bwrap:") && !result.err.starts_with("prlimit:") &&
              !result.err.starts_with("/usr/bin/env:"),
          "Could not start the isolated trial: " + result.err);
    status = result.exit_code;
    if (stream) {
      check(result.out.size() <= maximum_file_bytes && result.err.size() <= maximum_file_bytes,
            "Trial output exceeded the review size limit");
      v5::save(output, result.out);
      if (!result.err.empty()) v5::save(path / "stderr", result.err);
    }
    QApplication::restoreOverrideCursor();
  } catch (const ProcessDeadlineExceeded &) {
    QApplication::restoreOverrideCursor();
  } catch (...) {
    QApplication::restoreOverrideCursor();
    throw;
  }
  fs::remove(executable);
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.project-trial/1"));
  receipt.set("revision_sha256", Json::string(revision_));
  receipt.set("program_sha256", Json::string(pin));
  receipt.set("input_sha256", Json::string(sha256(bytes)));
  receipt.set("file_limit_bytes", Json::number(limit));
  if (stream) receipt.set("io", Json::string("stdin_stdout"));
  if (stream && fs::is_regular_file(path / "stderr"))
    receipt.set("stderr_sha256", Json::string(sha256(read_file(path / "stderr", maximum_file_bytes))));
  if (seeded)
    receipt.set("initial_output_sha256",
                Json::string(sha256(read_file(path / "initial-result", maximum_file_bytes))));
  receipt.set("exit", Json::number(status));
  if (fs::is_regular_file(output) && !fs::is_symlink(output))
    receipt.set("output_sha256", Json::string(sha256(read_file(output, maximum_file_bytes))));
  auto pointer = Json::object();
  pointer.set("directory", Json::string(path.filename().string()));
  pointer.set("trial_sha256", Json::string(digest(receipt)));
  {
    JobLock lock(root_);
    check(store.current() == revision_, "Project version changed during the trial. Reload to try the new version.");
    v5::flush_job_path(path / "input");
    if (seeded) v5::flush_job_path(path / "initial-result");
    if (receipt.contains("output_sha256")) v5::flush_job_path(output);
    if (receipt.contains("stderr_sha256")) v5::flush_job_path(path / "stderr");
    v5::flush_job_path(path / "out", true);
    atomic_json(path / "trial.json", receipt);
    attempt.setAutoRemove(false);
    atomic_json(dir / "latest-trial.json", pointer);
  }
  refresh();
} catch (const std::exception &error) {
  report_error(error);
}

void ProjectFeedback::accept_version() try {
  JobLock lock(root_);
  ProjectRevisionStore store(root_);
  check(store.current() == revision_, "Project version changed. Reload and try the new version.");
  const auto revision = store.open(revision_);
  const auto pin = required_text(revision["artifacts"], "project/program");
  const auto dir = review_dir(root_, revision_);
  const auto attempt = load_last_attempt(dir, revision_, pin);
  check(!attempt.null(), "Try this version before accepting it.");
  const auto path = dir / "acceptance.json";
  if (!fs::exists(path)) {
    auto accepted = Json::object();
    accepted.set("schema", Json::string("unllm.project-acceptance/1"));
    accepted.set("revision_sha256", Json::string(revision_));
    accepted.set("program_sha256", Json::string(pin));
    accepted.set("trial_sha256", attempt["trial_sha256"]);
    accepted.set("trial_directory", attempt["directory"]);
    atomic_json(path, accepted);
  }
  refresh();
} catch (const std::exception &error) {
  report_error(error);
}

void ProjectFeedback::decline_version() try {
  ProjectRevisionStore store(root_);
  check(store.current() == revision_, "Project version changed. Reload and try the new version.");
  const auto revision = store.open(revision_);
  const auto attempt = load_last_attempt(review_dir(root_, revision_), revision_,
      required_text(revision["artifacts"], "project/program"));
  check(!attempt.null(), "Try this version before requesting a revision.");
  auto feedback = feedback_form(this);
  if (feedback.null()) return;
  feedback.set("trial_directory", attempt["directory"]);
  feedback.set("input_sha256", attempt["receipt"]["input_sha256"]);
  if (attempt["receipt"].contains("file_limit_bytes"))
    feedback.set("file_limit_bytes", attempt["receipt"]["file_limit_bytes"]);
  if (attempt["receipt"].contains("initial_output_sha256"))
    feedback.set("initial_output_sha256", attempt["receipt"]["initial_output_sha256"]);
  (void)store.stage_request(revision_, required_text(attempt, "trial_sha256"), feedback);
  refresh();
} catch (const std::exception &error) {
  report_error(error);
}

void ProjectFeedback::start_revision() try {
  if (!revision_job_.isEmpty()) return;
  const auto request_pin = revision_requests_->currentData().toString().toStdString();
  check(!request_pin.empty() && !build_.profile.isEmpty(), "Choose saved feedback first");
  ProjectRevisionStore store(root_);
  check(store.current() == revision_, "Project version changed. Reload before revising it.");
  const auto request = store.open_request(request_pin);
  check(request["parent_revision_sha256"].text() == revision_,
        "Saved feedback belongs to a different version");
  const auto parent = store.open(revision_);
  const bool stream = parent["artifact_profile"].text() == v5::quick_stream_profile;
  int current_places = 0;
  if (stream) {
    const auto specification = Json::parse(read_file(store.directory(revision_) / "requirements.json"));
    check(v5::can_revise_stream_sum(specification), "This stream has no supported output change");
    current_places = Program::from(specification).output_decimal_places.value_or(0);
  }
  const auto follow_up = store.follow_up_digest(request_pin);
  check(stream || follow_up.empty(), "Revision request is unresolved for follow-up");
  const auto [choice, decimal_places] = confirm_revision(this, request, stream, current_places);
  if (choice == RevisionChoice::cancel) {
    status_->setText(status_->text() + "\nRevision cancelled. Your feedback is saved.");
    return;
  }
  if (choice == RevisionChoice::unresolved) {
    verify_request_trial(review_dir(root_, revision_), request, revision_,
                         required_text(parent["artifacts"], "project/program"));
    store.keep_request_unresolved(revision_, request_pin);
    refresh();
    return;
  }
  check(store.current() == revision_, "Project version changed during confirmation. Reload before revising it.");
  check(store.follow_up_digest(request_pin) == follow_up, "Saved feedback changed during confirmation");
  if (stream)
    verify_request_trial(review_dir(root_, revision_), request, revision_,
                         required_text(parent["artifacts"], "project/program"));
  const auto workspace = QFileInfo(build_.workspace).canonicalFilePath();
  check(!workspace.isEmpty() && QFileInfo(workspace).isDir(), "Choose an existing local revision workspace");
  QTemporaryDir job(workspace + (stream ? "/stream-revision-XXXXXX" : "/file-revision-XXXXXX"));
  check(job.isValid(), "Could not create a private revision job");
  const auto path = job.filePath("confirmed-edit.json");
  auto edit = Json::object();
  edit.set("schema", Json::string(stream ? v5::stream_revision_edit_schema : v5::file_revision_edit_schema));
  edit.set("confirmation", Json::string("confirmed"));
  edit.set("revision_request_sha256", Json::string(request_pin));
  if (stream) {
    edit.set("output", Json::string(decimal_places ? "sum" : "sum_count"));
    if (decimal_places) edit.set("output_decimal_places", Json::number(decimal_places));
    if (!follow_up.empty()) edit.set("follow_up_sha256", Json::string(follow_up));
  }
  else {
    auto policy = Json::object();
    policy.set(v5::output_write_failure.key, Json::string(v5::preserve_on_write_failure));
    edit.set("output", policy);
  }
  atomic_json(from_path(path), edit);
  build_edit_ = digest(edit);
  build_request_ = request_pin;
  revision_job_ = job.path();
  job.setAutoRemove(false);
  for (auto *control : {try_, yes_, no_, reload_, revise_}) control->setEnabled(false);
  revision_requests_->setEnabled(false);
  status_->setText("Building and verifying your change…");
  const auto program = QCoreApplication::applicationDirPath() + "/v5-guided-file-delivery";
  revision_process_->start(program, {stream ? "--revise-stream" : "--revise",
                                     build_.profile, build_.pin, revision_job_,
                                     QFile::decodeName(root_.c_str()), from_text(revision_),
                                     from_text(build_request_), path, from_text(build_edit_)});
} catch (const std::exception &error) {
  report_error(error);
}

void ProjectFeedback::complete_revision(bool completed) {
  if (revision_job_.isEmpty()) return;
  const auto handoff_path = from_path(revision_job_) / "handoff.json";
  revision_job_.clear();
  reload_->setEnabled(true);
  revision_requests_->setEnabled(true);
  const auto diagnostic = revision_process_->readAllStandardError();
  try {
    check(completed, diagnostic.isEmpty() ? revision_process_->errorString().toStdString() :
                                            diagnostic.toStdString());
    const auto handoff = Json::parse(read_file(handoff_path, 65536));
    const auto child = required_text(handoff, "revision_sha256");
    ProjectRevisionStore store(root_);
    const auto verified = store.open(child);
    const auto profile = verified["artifact_profile"].text();
    const auto schema = profile == v5::quick_stream_profile ? v5::quick_stream_profile :
                                                            "unllm.guided-file-delivery/1";
    check(handoff["schema"].text() == schema &&
              handoff["project"].text() == root_.string() && store.current() == child &&
              verified["parent_revision_sha256"].text() == revision_ &&
              verified["revision_request_sha256"].text() == build_request_ &&
              verified["goal_delta"]["edit_sha256"].text() == build_edit_ &&
              verified["artifacts"]["requirements.json"].text() == handoff["task_sha256"].text() &&
              verified["artifacts"]["project/program"].text() == handoff["program_sha256"].text(),
          "Verified revision differs from your confirmed change");
    refresh();
    check(revision_ == child && try_->isEnabled(), "The verified revision could not be opened for retest");
    status_->setText("Verified revision ready. Try this version before answering.");
  } catch (const std::exception &error) {
    refresh();
    status_->setText(QString("Could not verify the requested revision.\n%1").arg(from_text(error.what())));
  }
}

} // namespace unllm::native::experiment

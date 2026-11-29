#include "project_feedback.h"

#include "project_revision.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QVBoxLayout>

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
  return text;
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

} // namespace

ProjectFeedback::ProjectFeedback(const QString &directory, QWidget *parent,
                                 const std::string &expected_revision)
    : QDialog(parent), root_(fs::canonical(from_path(directory))) {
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
  auto *reproduction = new QFormLayout;
  initial_result_ = new QLineEdit;
  initial_result_->setObjectName("reviewInitialResult");
  initial_result_->setAccessibleName("Initial result file");
  initial_result_->setPlaceholderText("Optional file to copy into the trial result");
  output_limit_ = new QSpinBox;
  output_limit_->setObjectName("reviewOutputLimit");
  output_limit_->setAccessibleName("Output limit in bytes");
  output_limit_->setRange(1, static_cast<int>(maximum_file_bytes));
  output_limit_->setValue(static_cast<int>(maximum_file_bytes));
  reproduction->addRow("Initial result file", initial_result_);
  reproduction->addRow("Output limit in bytes", output_limit_);
  layout->addLayout(reproduction);
  output_ = new QPlainTextEdit;
  output_->setObjectName("trialOutput");
  output_->setAccessibleName("Trial result");
  output_->setReadOnly(true);
  layout->addWidget(output_);
  layout->addWidget(label("Are you satisfied with this version?", "satisfactionPrompt"));
  auto *responses = new QHBoxLayout;
  yes_ = button("Yes", "acceptDeliveredVersion");
  no_ = button("No", "declineDeliveredVersion");
  auto *reload = button("Reload project", "reloadDeliveredVersion");
  responses->addWidget(yes_);
  responses->addWidget(no_);
  responses->addStretch();
  responses->addWidget(reload);
  layout->addLayout(responses);
  layout->addWidget(status_);
  connect(choose, &QPushButton::clicked, this, [this] {
    const auto file = QFileDialog::getOpenFileName(this, "Select example input");
    if (!file.isEmpty()) input_->setText(file);
  });
  connect(try_, &QPushButton::clicked, this, &ProjectFeedback::try_version);
  connect(yes_, &QPushButton::clicked, this, &ProjectFeedback::accept_version);
  connect(no_, &QPushButton::clicked, this, &ProjectFeedback::decline_version);
  connect(reload, &QPushButton::clicked, this, &ProjectFeedback::refresh);
  refresh();
  if (!expected_revision.empty())
    check(revision_ == expected_revision && try_->isEnabled(),
          "The delivered project changed before review");
}

void ProjectFeedback::report_error(const std::exception &error) {
  status_->setText(from_text(error.what()));
}

void ProjectFeedback::refresh() try {
  ProjectRevisionStore store(root_);
  revision_ = store.current();
  const auto revision = store.open(revision_);
  check(revision["artifact_profile"].text() == v5::file_delivery_profile,
        "This review runner needs a verified file-to-file delivery");
  const auto program = required_text(revision["artifacts"], "project/program");
  version_->setText("Verified version " + from_text(revision_.substr(0, 12)));
  version_->setToolTip(from_text(revision_));
  const auto dir = review_dir(root_, revision_);
  const auto attempt = load_last_attempt(dir, revision_, program);
  output_->setPlainText(attempt.null() ? QString{} : attempt_result(dir, attempt));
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
      state += QString("\n%1 staged for this version: %2 (%3)")
                   .arg(bug ? "Bug report" : "Change request", from_text(summary),
                        from_text(pin.substr(0, 12)));
    }
  status_->setText(state);
} catch (const std::exception &error) {
  yes_->setEnabled(false);
  no_->setEnabled(false);
  try_->setEnabled(false);
  report_error(error);
}

void ProjectFeedback::try_version() try {
  ProjectRevisionStore store(root_);
  check(store.current() == revision_, "Project version changed. Reload before trying it.");
  const auto revision = store.open(revision_);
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
  const bool seeded = !initial_result_->text().isEmpty();
  if (seeded) {
    const auto initial = from_path(initial_result_->text());
    check(fs::is_regular_file(initial), "Choose a regular initial result file.");
    const auto baseline = read_file(initial, maximum_file_bytes);
    v5::save(path / "initial-result", baseline);
    v5::save(output, baseline);
  }
  const auto limit = output_limit_->value();
  const auto limit_text = std::to_string(limit);
  const v5::Args args{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session",
                     "--clearenv", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
                     "--symlink", "usr/lib", "/lib64", "--dev", "/dev", "--tmpfs", "/tmp",
                     "--ro-bind", executable.string(), "/program", "--ro-bind",
                     (path / "input").string(), "/input", "--bind", (path / "out").string(), "/out",
                     "--chdir", "/out", "--", "/usr/bin/env", "--ignore-signal=XFSZ",
                     "/usr/bin/prlimit", "--core=0", "--fsize=" + limit_text + ":" + limit_text,
                     "--", "/program", "/input", "/out/result"};
  auto status = 124;
  QApplication::setOverrideCursor(Qt::WaitCursor);
  try {
    const auto result = Process(args, path.string(), 65536).finish(after_ms(5000));
    check(!result.err.starts_with("bwrap:") && !result.err.starts_with("prlimit:") &&
              !result.err.starts_with("/usr/bin/env:"),
          "Could not start the isolated trial: " + result.err);
    status = result.exit_code;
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

} // namespace unllm::native::experiment

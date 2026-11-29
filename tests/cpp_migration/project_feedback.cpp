#include "project_revision.h"
#include "spec_builder.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

#include <exception>
#include <iostream>

using namespace v5;
using unllm::native::experiment::SpecBuilder;
using unllm::native::experiment::RevisionBuildSource;

namespace {
template <typename Widget>
Widget &control(QWidget &within, const char *name) {
  auto *object = within.findChild<Widget *>(name);
  check(object != nullptr, "Missing UI control: " + std::string(name));
  return *object;
}

void click(QWidget &within, const char *name) {
  auto &button = control<QPushButton>(within, name);
  check(button.isVisible() && button.isEnabled(), "Unavailable UI action: " + std::string(name));
  button.click();
}

template <typename Action>
void modal(QWidget &within, const char *name, Action action) {
  QTimer launch;
  launch.setSingleShot(true);
  std::exception_ptr failure;
  bool called = false;
  QObject::connect(&launch, &QTimer::timeout, &within, [&] {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    try {
      check(dialog, "Expected a project review or feedback dialog");
      called = true;
      action(*dialog);
    } catch (...) {
      failure = std::current_exception();
    }
    if (dialog && dialog->isVisible()) dialog->reject();
  });
  launch.start(0);
  click(within, name);
  if (failure) std::rethrow_exception(failure);
  check(called, "UI action did not open its dialog");
}

template <typename Action>
void reopen(const std::string &registry, const fs::path &root, Action action,
            const RevisionBuildSource &revision = {}) {
  SpecBuilder window(registry);
  window.set_review_project(QString::fromStdString(root.string()));
  window.set_revision_source(revision);
  window.show();
  QApplication::processEvents();
  modal(window, "reviewProject", action);
}

QString status(QWidget &view) {
  return control<QLabel>(view, "feedbackStatus").text();
}

void expect_requires_trial(QWidget &view) {
  check(!control<QPushButton>(view, "acceptDeliveredVersion").isEnabled() &&
            !control<QPushButton>(view, "declineDeliveredVersion").isEnabled(),
        "The UI permitted a response before a version trial");
}

void try_example(QWidget &view, const QString &input, const QString &expected) {
  control<QLineEdit>(view, "reviewInput").setText(input);
  click(view, "tryDeliveredVersion");
  check(control<QPlainTextEdit>(view, "trialOutput").toPlainText() ==
            "Exit status 0\n" + expected,
        "Trial did not show the expected output: " + status(view).toStdString());
}

void scripted_bug(QWidget &view) {
  modal(view, "declineDeliveredVersion", [](QDialog &form) {
    check(!control<QPushButton>(form, "saveRevisionRequest").isEnabled(),
          "Incomplete bug report was accepted");
    control<QLineEdit>(form, "feedbackSteps").setText("Scripted bug form control");
    control<QLineEdit>(form, "feedbackExpected").setText("Placeholder expected result");
    control<QLineEdit>(form, "feedbackObserved").setText("Placeholder actual result");
    click(form, "saveRevisionRequest");
  });
}

std::string known_request(const fs::path &root) {
  std::string pin;
  for (const auto &file : fs::directory_iterator(root / "revision-requests")) {
    if (file.path().extension() != ".json") continue;
    check(pin.empty(), "Expected one initial H3a request");
    pin = file.path().stem().string();
  }
  check(!pin.empty(), "No request reached the H3a store");
  return pin;
}

std::string publish_scripted_child(ProjectRevisionStore &store, const fs::path &root,
                                   const std::string &parent, const std::string &request) {
  auto record = store.open(parent).clone();
  const auto stage = root / "staged/scripted-child";
  for (const auto &[name, hash] : record["artifacts"].members()) {
    const auto file = stage / name;
    fs::create_directories(file.parent_path());
    check(fs::copy_file(store.directory(parent) / name, file),
          "Could not stage fixture artifact: " + name);
  }
  record.set("parent_revision_sha256", Json::string(parent));
  record.set("revision_request_sha256", Json::string(request));
  record.set("goal_delta", Json::parse(R"({"kind":"scripted_version_state_control"})"));
  return store.publish(stage, record, parent);
}

Json acceptance(const fs::path &root, const std::string &id) {
  return Json::parse(read_file(root / "reviews" / id / "acceptance.json"));
}

void try_limited_write(QWidget &view, const fs::path &oracle, const std::string &expected) {
  control<QLineEdit>(view, "reviewInput").setText(QString::fromStdString((oracle / "records").string()));
  control<QLineEdit>(view, "reviewInitialResult").setText(QString::fromStdString((oracle / "report-seed").string()));
  control<QSpinBox>(view, "reviewOutputLimit").setValue(8);
  click(view, "tryDeliveredVersion");
  check(control<QPlainTextEdit>(view, "trialOutput").toPlainText() ==
            "Exit status 1\n" + QString::fromStdString(expected),
        "Unexpected result for the limited write: " + status(view).toStdString());
}

void wait_for_revision(QWidget &view) {
  QEventLoop loop;
  QTimer poll;
  QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
    if (!status(view).startsWith("Building and verifying")) loop.quit();
  });
  poll.start(20);
  QTimer::singleShot(35000, &loop, &QEventLoop::quit);
  loop.exec();
  check(status(view).startsWith("Verified revision ready"), status(view).toStdString());
}

void revision_choice(QWidget &view, const Json &report, bool confirm) {
  modal(view, "reviewSavedRevision", [&](QDialog &form) {
    auto &policy = control<QCheckBox>(form, "selectPreserveResult");
    auto &build = control<QPushButton>(form, "confirmRevisionBuild");
    check(!policy.isChecked() && !build.isEnabled(), "Saved prose preselected the change");
    check(control<QLabel>(form, "confirmedRevisionReport").text().contains(
              QString::fromStdString(report["steps"].text())),
          "The confirmation omitted the selected report");
    policy.click();
    check(build.isEnabled(), "Explicit policy selection did not enable confirmation");
    click(form, confirm ? "confirmRevisionBuild" : "cancelRevisionBuild");
  });
}

int confirmed_revision(int argc, char **argv) {
  check(argc == 10, "Usage: --confirmed-revision REGISTRY PROJECT PROFILE PIN WORKSPACE ORACLE REPORT BASELINE_OUTPUT");
  const auto registry = read_file(argv[2]);
  const auto root = fs::canonical(argv[3]), workspace = fs::canonical(argv[6]);
  const RevisionBuildSource source{QString::fromUtf8(argv[4]), QString::fromUtf8(argv[5]),
                                   QString::fromUtf8(argv[6])};
  const fs::path oracle = argv[7];
  const auto report = Json::parse(read_file(argv[8]));
  ProjectRevisionStore store(root);
  const auto parent = store.current();
  const auto prior = store.open(parent);
  const auto pointer = read_file(root / "current.json");
  const auto seed = read_file(oracle / "report-seed");
  check(fs::is_empty(workspace), "Use a fresh revision workspace");
  reopen(registry, root, [&](QDialog &view) {
    expect_requires_trial(view);
    check(!control<QPushButton>(view, "reviewSavedRevision").isVisible(),
          "A revision was offered before feedback");
    try_limited_write(view, oracle, read_file(argv[9]));
    modal(view, "declineDeliveredVersion", [&](QDialog &form) {
      check(control<QComboBox>(form, "feedbackKind").currentData() == "bug", "Expected a bug form");
      for (const auto &[widget, key] : {std::pair{"feedbackSteps", "steps"},
                                      {"feedbackExpected", "expected"}, {"feedbackObserved", "observed"}})
        control<QLineEdit>(form, widget).setText(QString::fromStdString(required_text(report, key)));
      click(form, "saveRevisionRequest");
    });
  }, source);
  check(fs::is_empty(workspace) && read_file(root / "current.json") == pointer,
        "Saving feedback started a build or changed the active version");
  const auto request_pin = known_request(root);
  const auto request = store.open_request(request_pin);
  check(request["parent_revision_sha256"].text() == parent &&
            request["base_requirements_sha256"].text() == prior["artifacts"]["requirements.json"].text() &&
            request["feedback"]["kind"].text() == "bug" &&
            request["feedback"]["file_limit_bytes"].integer() == 8 &&
            request["feedback"]["initial_output_sha256"].text() == sha256(seed),
        "Saved feedback has the wrong parent or trial");

  std::string child;
  reopen(registry, root, [&](QDialog &view) {
    auto &requests = control<QComboBox>(view, "savedRevisionRequest");
    check(requests.isVisible() && requests.currentIndex() == 0 &&
              !control<QPushButton>(view, "reviewSavedRevision").isEnabled(),
          "The dialog selected a report without a user action");
    const auto index = requests.findData(QString::fromStdString(request_pin));
    check(index > 0, "The saved report was unavailable after reopening");
    requests.setCurrentIndex(index);
    revision_choice(view, report, false);
    check(status(view).contains("Revision cancelled") && fs::is_empty(workspace) &&
              read_file(root / "current.json") == pointer && !store.open_request(request_pin).null(),
          "Cancelling changed the parent, lost the report or started a build");
    revision_choice(view, report, true);
    wait_for_revision(view);
    child = store.current();
    check(child != parent &&
              control<QLabel>(view, "deliveredVersion").toolTip().toStdString() == child,
          "Success did not offer the exact verified child");
    expect_requires_trial(view);
    try_limited_write(view, oracle, seed);
  }, source);
  reopen(registry, root, [&](QDialog &view) {
    check(control<QLabel>(view, "deliveredVersion").toolTip().toStdString() == child &&
              control<QPlainTextEdit>(view, "trialOutput").toPlainText() ==
                  "Exit status 1\n" + QString::fromStdString(seed),
          "The child retest did not reopen");
  }, source);

  const auto version = store.open(child);
  const auto trial_dir = root / "reviews" / child;
  const auto trial_pointer = Json::parse(read_file(trial_dir / "latest-trial.json"));
  const auto trial = trial_dir / required_text(trial_pointer, "directory");
  const auto trial_receipt = pinned_json(trial / "trial.json", required_text(trial_pointer, "trial_sha256"));
  check(trial_receipt["revision_sha256"].text() == child &&
            trial_receipt["program_sha256"].text() == version["artifacts"]["project/program"].text() &&
            trial_receipt["exit"].integer() == 1 && trial_receipt["file_limit_bytes"].integer() == 8 &&
            read_file(trial / "out/result") == seed &&
            !fs::exists(trial_dir / "acceptance.json") &&
            !fs::exists(root / "reviews" / parent / "acceptance.json"),
        "The retest changed the preserved bytes or recorded acceptance");
  auto jobs = fs::directory_iterator(workspace);
  check(jobs != fs::directory_iterator{}, "Confirmation started no revision job");
  const auto work = jobs->path();
  check(++jobs == fs::directory_iterator{}, "Confirmation started multiple revision jobs");
  const auto edit = Json::parse(read_file(work / "confirmed-edit.json"));
  check(version["parent_revision_sha256"].text() == parent &&
            version["revision_request_sha256"].text() == request_pin &&
            version["goal_delta"]["edit_sha256"].text() == digest(edit) &&
            edit["confirmation"].text() == "confirmed" &&
            edit["revision_request_sha256"].text() == request_pin,
        "Published revision does not reference the edit created by Qt");
  auto receipt = Json::object();
  receipt.set("parent", Json::string(parent));
  receipt.set("child", Json::string(child));
  receipt.set("request_sha256", Json::string(request_pin));
  receipt.set("edit_sha256", Json::string(digest(edit)));
  receipt.set("retest_sha256", trial_pointer["trial_sha256"]);
  receipt.set("retest_directory", Json::string(trial.string()));
  receipt.set("revision_job", Json::string(work.string()));
  receipt.set("cancel_without_build", Json::boolean(true));
  receipt.set("scripted_confirmation_and_retest", Json::boolean(true));
  receipt.set("accepted", Json::boolean(false));
  std::cout << canonical(receipt) << '\n';
  return 0;
}
} // namespace

int main(int argc, char **argv) try {
  QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication application(argc, argv);
  if (argc > 1 && std::string_view(argv[1]) == "--confirmed-revision")
    return confirmed_revision(argc, argv);
  check(argc == 5, "Usage: v5-project-feedback-control REGISTRY PROJECT EXAMPLE EXPECTED_OUTPUT");
  const auto registry = read_file(argv[1]);
  const auto root = fs::canonical(argv[2]);
  const auto input = QString::fromUtf8(argv[3]);
  const auto expected = QString::fromStdString(read_file(argv[4])).trimmed();
  ProjectRevisionStore store(root);
  const auto parent = store.current();
  const auto original = store.open(parent);
  const auto binary = original["artifacts"]["project/program"].text();

  reopen(registry, root, [&](QDialog &view) {
    expect_requires_trial(view);
    try_example(view, input, expected);
    scripted_bug(view);
    check(status(view).contains("Bug report staged for this version"), "Staged bug was not visible");
  });
  const auto request_pin = known_request(root);
  const auto request = store.open_request(request_pin);
  const auto trial_pointer = Json::parse(read_file(root / "reviews" / parent / "latest-trial.json"));
  check(request["parent_revision_sha256"].text() == parent &&
            request["base_requirements_sha256"].text() == original["artifacts"]["requirements.json"].text() &&
            request["trial_sha256"].text() == trial_pointer["trial_sha256"].text() &&
            request["feedback"]["steps"].text() == "Scripted bug form control" &&
            store.current() == parent && !fs::exists(root / "reviews" / parent / "acceptance.json"),
        "Staged request lost its base, trial or reviewed text");

  std::string child;
  reopen(registry, root, [&](QDialog &view) {
    check(control<QPlainTextEdit>(view, "trialOutput").toPlainText() == "Exit status 0\n" + expected &&
              status(view).contains("Scripted bug form control"),
          "Saved trial and bug report did not reopen");
    click(view, "acceptDeliveredVersion");
    check(acceptance(root, parent)["trial_sha256"].text() == trial_pointer["trial_sha256"].text(),
          "Acceptance lost the tried-version pin");
    child = publish_scripted_child(store, root, parent, request_pin);
    check(child != parent && store.current() == child &&
              sha256(read_file(store.directory(parent) / "project/program")) == binary,
          "Revision publication changed the prior build");
    click(view, "acceptDeliveredVersion");
    check(status(view).contains("Project version changed") &&
              !fs::exists(root / "reviews" / child / "acceptance.json"),
          "Stale approval crossed to the child");
    click(view, "reloadDeliveredVersion");
    expect_requires_trial(view);
    check(!status(view).contains("accepted"), "Child inherited parent acceptance");
    try_example(view, input, expected);
    click(view, "acceptDeliveredVersion");
    check(acceptance(root, child)["revision_sha256"].text() == child &&
              acceptance(root, child)["program_sha256"].text() == binary,
          "Child acceptance has the wrong version");
  });

  reopen(registry, root, [&](QDialog &view) {
    check(status(view).contains("You accepted this version"), "Child acceptance did not reopen");
    modal(view, "declineDeliveredVersion", [](QDialog &form) {
      auto &kind = control<QComboBox>(form, "feedbackKind");
      kind.setCurrentIndex(kind.findData("change"));
      auto &requirement = control<QLineEdit>(form, "feedbackRequirement");
      check(requirement.isVisible(), "Change request has no requirement field");
      requirement.setText("Scripted revised requirement");
      click(form, "saveRevisionRequest");
    });
    check(status(view).contains("Scripted revised requirement"), "Change did not reach revision workflow");
  });
  check(store.open(child)["revision_request_sha256"].text() == request_pin &&
            acceptance(root, parent)["revision_sha256"].text() == parent &&
            acceptance(root, child)["revision_sha256"].text() == child,
        "Publication or subsequent feedback changed an earlier version link");

  auto receipt = Json::object();
  receipt.set("scope", Json::string("Scripted UI and revision controls. All tester actions were automated."));
  receipt.set("parent", Json::string(parent));
  receipt.set("scripted_child", Json::string(child));
  receipt.set("request_sha256", Json::string(request_pin));
  receipt.set("program_sha256", Json::string(binary));
  receipt.set("prior_retained", Json::boolean(true));
  receipt.set("reopen_and_retest", Json::boolean(true));
  receipt.set("change_after_acceptance_staged", Json::boolean(true));
  std::cout << canonical(receipt) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

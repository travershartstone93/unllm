#include "project_revision.h"
#include "spec_builder.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>

#include <exception>
#include <iostream>

using namespace v5;
using unllm::native::experiment::SpecBuilder;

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
void reopen(const std::string &registry, const fs::path &root, Action action) {
  SpecBuilder window(registry);
  window.set_review_project(QString::fromStdString(root.string()));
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
} // namespace

int main(int argc, char **argv) try {
  QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication application(argc, argv);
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

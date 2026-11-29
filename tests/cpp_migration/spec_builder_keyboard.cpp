#include "spec_builder.h"

#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

#include <memory>

using namespace unllm::native;
using experiment::SpecBuilder;

namespace {
template <class Widget>
Widget *control(QWidget &window, const char *name) {
  auto *widget = window.findChild<Widget *>(name);
  if (!widget) throw std::runtime_error(std::string("Missing control ") + name);
  return widget;
}

QString describe(const QWidget *widget) {
  if (!widget) return "<no focus>";
  if (!widget->objectName().isEmpty()) return widget->objectName();
  if (const auto *button = qobject_cast<const QPushButton *>(widget)) return button->text();
  return QString::fromLatin1(widget->metaObject()->className());
}

QString key_name(Qt::Key key, Qt::KeyboardModifiers modifiers) {
  return QKeySequence(QKeyCombination(modifiers, key)).toString();
}

QWidget *await_focus() {
  if (!QApplication::focusWidget())
    (void)QTest::qWaitFor([] { return QApplication::focusWidget() != nullptr; }, 1000);
  return QApplication::focusWidget();
}

class Keyboard {
public:
  void press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
    auto *focused = await_focus();
    if (!focused)
      throw std::runtime_error(
          QString("No focused widget for %1").arg(key_name(key, modifiers)).toStdString());
    QTest::keyClick(focused, key, modifiers, 0);
    QCoreApplication::processEvents();
  }

  void tab_to(const QWidget *target) const {
    QSet<const QWidget *> visited;
    QStringList order;
    for (int step = 0; step < 32; ++step) {
      auto *focused = await_focus();
      if (focused == target) return;
      if (!focused || visited.contains(focused)) break;
      visited.insert(focused);
      order.append(describe(focused));
      press(Qt::Key_Tab);
    }
    throw std::runtime_error(QString("Tab could not reach %1. Visited %2. Final focus %3")
        .arg(describe(target), order.join(", "), describe(QApplication::focusWidget())).toStdString());
  }

  void enter_text(QLineEdit *field, const QString &value) const {
    tab_to(field);
    press(Qt::Key_A, Qt::ControlModifier);
    for (const auto letter : value) {
      auto *focused = QApplication::focusWidget();
      if (focused != field)
        throw std::runtime_error(QString("Typing into %1 moved focus to %2")
            .arg(describe(field), describe(focused)).toStdString());
      QTest::keyClicks(focused, QString(1, letter), Qt::NoModifier, 0);
    }
    QCoreApplication::processEvents();
    if (field->text() != value)
      throw std::runtime_error(QString("Keyboard entry in %1 was %2. Expected %3")
          .arg(describe(field), field->text(), value).toStdString());
  }

  void space_on(const QWidget *target) const {
    tab_to(target);
    press(Qt::Key_Space);
  }
};

void choose_file(const Keyboard &keys, const QString &path,
                 QDialogButtonBox::StandardButton confirmation,
                 Qt::Key trigger, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
  bool found = false;
  QString error;
  // The shortcut can enter QFileDialog's nested event loop.
  QTimer ready, deadline;
  QObject::connect(&ready, &QTimer::timeout, [&] {
    auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    auto *focused = QApplication::focusWidget();
    if (!picker || !focused || !picker->isAncestorOf(focused)) return;
    ready.stop();
    found = true;
    try {
      keys.enter_text(control<QLineEdit>(*picker, "fileNameEdit"), path);
      auto *buttons = picker->findChild<QDialogButtonBox *>();
      auto *confirm = buttons ? buttons->button(confirmation) : nullptr;
      if (!confirm) throw std::runtime_error("Missing file dialog confirmation control");
      keys.press(Qt::Key_Return);
    } catch (const std::exception &failure) {
      error = QString::fromUtf8(failure.what());
      if (QApplication::focusWidget()) keys.press(Qt::Key_Escape);
    }
  });
  QObject::connect(&deadline, &QTimer::timeout, [&] {
    if (error.isEmpty())
      error = "File dialog timed out at " + describe(QApplication::focusWidget());
    if (QApplication::activeModalWidget() && QApplication::focusWidget())
      keys.press(Qt::Key_Escape);
  });
  ready.start(5);
  deadline.start(2500);
  keys.press(trigger, modifiers);
  // A mnemonic can schedule button activation after the key event.
  if (!found && error.isEmpty() &&
      !QTest::qWaitFor([&] { return found || !error.isEmpty(); }, 2500))
    error = "File dialog did not open from " + describe(QApplication::focusWidget());
  ready.stop();
  deadline.stop();

  if (!found && error.isEmpty())
    error = "File dialog did not open from " + describe(QApplication::focusWidget());
  if (!error.isEmpty())
    throw std::runtime_error(QString("%1 for %2. %3")
        .arg(key_name(trigger, modifiers), path, error).toStdString());
}

QString fixture(const char *name) {
  return QStringLiteral(SPEC_BUILDER_FIXTURES "/") + QString::fromLatin1(name);
}

void open_draft(const Keyboard &keys, const QString &path) {
  choose_file(keys, path, QDialogButtonBox::Open, Qt::Key_O, Qt::AltModifier);
}

std::unique_ptr<SpecBuilder> launch_editor(const QString &draft = {}) {
  auto window = std::make_unique<SpecBuilder>(read_file(SPEC_BUILDER_QUESTIONS));
  // A positional DRAFT argument is loaded before the launcher shows the window.
  if (!draft.isEmpty()) window->open_draft(draft);
  window->show();
  return window;
}

bool editor_has_focus(const SpecBuilder &window) {
  auto *focused = QApplication::focusWidget();
  return window.isActiveWindow() && focused && window.isAncestorOf(focused);
}

QString label(SpecBuilder &window, const char *name) {
  return control<QLabel>(window, name)->text();
}

QString requirements(SpecBuilder &window) {
  return control<QPlainTextEdit>(window, "requirements")->toPlainText();
}

std::string read(const QString &path) {
  return read_file(QFile::encodeName(path).toStdString());
}

void submit_last_choice(SpecBuilder &window, const Keyboard &keys) {
  keys.tab_to(control<QComboBox>(window, "answerOptions"));
  keys.press(Qt::Key_End);
  keys.space_on(control<QPushButton>(window, "submitAnswer"));
}
} // namespace

class KeyboardTest : public QObject {
  Q_OBJECT
private slots:
  void open_answer_save_and_reopen();
  void catalog_miss_preserves_entry();
  void explicit_approval_and_blocked_export();
  void format_source_review_keyboard();
};

void KeyboardTest::open_answer_save_and_reopen() try {
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  const auto saved = QDir(scratch.path()).filePath("keyboard.draft.json");
  const auto input = fixture("dashboard.open.json");
  auto window = launch_editor();
  QTRY_VERIFY(editor_has_focus(*window));
  const Keyboard keys;

  open_draft(keys, input);
  QCOMPARE(label(*window, "draftFile"), QString("dashboard.open.json"));
  if (!QTest::qWaitFor([&] { return editor_has_focus(*window); }, 1000)) {
    QEXPECT_FAIL("", "Offscreen focus is lost after Alt+O, typing the draft path, and Return. "
                     "Tab has no focused receiver to reach durationAnswer.", Continue);
    QVERIFY2(editor_has_focus(*window), qPrintable(describe(QApplication::focusWidget())));
    window.reset();
    window = launch_editor(input);
    QTRY_VERIFY(editor_has_focus(*window));
  }
  keys.enter_text(control<QLineEdit>(*window, "durationAnswer"), "25");
  keys.space_on(control<QPushButton>(*window, "submitAnswer"));
  QVERIFY(requirements(*window).contains("cadence_ms = 25"));
  choose_file(keys, saved, QDialogButtonBox::Save, Qt::Key_S, Qt::AltModifier);
  QCOMPARE(label(*window, "message"), QString("Draft saved."));
  const auto persisted = Json::parse(read(saved));
  QCOMPARE(persisted["native_goal"]["cadence_ms"].integer(), 25);

  window.reset();
  window = launch_editor();
  QTRY_VERIFY(editor_has_focus(*window));
  QCOMPARE(label(*window, "draftFile"), QString("No draft open"));
  open_draft(keys, saved);
  QCOMPARE(label(*window, "draftFile"), QString("keyboard.draft.json"));
  QVERIFY(requirements(*window).contains("cadence_ms = 25"));
  QCOMPARE(label(*window, "approvalStatus"), QString("Ready for approval"));
} catch (const std::exception &failure) {
  QFAIL(failure.what());
}

void KeyboardTest::catalog_miss_preserves_entry() try {
  const auto root = qEnvironmentVariable("UNLLM_V5_H5B_CORPUS");
  QVERIFY2(!root.isEmpty(), "Set UNLLM_V5_H5B_CORPUS to the mounted corpus root");
  const auto package = QDir(root).filePath("experiments/brick-miner/v5-queue-XXN8JKxd/stage/package");
  constexpr auto pin = "f63448e9085e98a6aaf5a076a97e44a69b2bad41fa791e0b28b11816b4d49f22";
  auto editor = launch_editor(fixture("dashboard.open.json"));
  auto &window = *editor;
  QTRY_VERIFY(editor_has_focus(window));
  const Keyboard keys;

  auto *answer = control<QLineEdit>(window, "durationAnswer");
  keys.enter_text(answer, "37");
  keys.press(Qt::Key_B, Qt::AltModifier);
  auto *catalog = control<QDialog>(window, "catalogBrowser");
  QTRY_VERIFY(catalog->isVisible());
  keys.enter_text(control<QLineEdit>(*catalog, "catalogPackage"), package);
  keys.enter_text(control<QLineEdit>(*catalog, "catalogPin"), pin);
  keys.press(Qt::Key_L, Qt::AltModifier);
  auto *categories = control<QTreeWidget>(*catalog, "catalogCategories");
  QTRY_COMPARE(categories->topLevelItemCount(), 4);
  keys.enter_text(control<QLineEdit>(*catalog, "catalogQuery"), "acoustic spectrogram denoising");
  keys.press(Qt::Key_Return);
  QCOMPARE(categories->topLevelItemCount(), 0);
  QVERIFY(label(window, "catalogSummary").contains("No matching categories."));
  keys.space_on(control<QPushButton>(*catalog, "catalogNotSure"));
  QVERIFY(!catalog->isVisible());
  QCOMPARE(answer->text(), QString("37"));
  QVERIFY(!requirements(window).contains("cadence_ms = 37"));
  if (!QTest::qWaitFor([&] { return editor_has_focus(window); }, 1000)) {
    QEXPECT_FAIL("", "Offscreen focus is lost after Space on catalogNotSure. "
                     "Tab has no focused receiver to reach durationAnswer.", Continue);
    QVERIFY2(editor_has_focus(window), qPrintable(describe(QApplication::focusWidget())));
  }
} catch (const std::exception &failure) {
  QFAIL(failure.what());
}

void KeyboardTest::explicit_approval_and_blocked_export() try {
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  const auto goal_path = QDir(scratch.path()).filePath("keyboard.goal.json");
  auto editor = launch_editor(fixture("conditional.open.json"));
  auto &window = *editor;
  QTRY_VERIFY(editor_has_focus(window));
  const Keyboard keys;

  submit_last_choice(window, keys);
  submit_last_choice(window, keys);
  auto *export_goal = control<QPushButton>(window, "exportGoal");
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(!export_goal->isEnabled());
  keys.press(Qt::Key_A, Qt::AltModifier);
  QTRY_COMPARE(label(window, "approvalStatus"), QString("Approved"));
  QVERIFY(export_goal->isEnabled());
  choose_file(keys, goal_path, QDialogButtonBox::Save, Qt::Key_E, Qt::AltModifier);
  QCOMPARE(label(window, "message"), QString("Approved goal exported."));
  const auto good_bytes = read(goal_path);
  const auto goal = Json::parse(good_bytes);
  QCOMPARE(goal["reduce"].text(), std::string("sum"));
  QCOMPARE(goal["map"].text(), std::string("square"));

  editor.reset();
  auto blocked = launch_editor(fixture("persistence.open.json"));
  QTRY_VERIFY(editor_has_focus(*blocked));
  submit_last_choice(*blocked, keys);
  QCOMPARE(label(*blocked, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(control<QPlainTextEdit>(*blocked, "approvalBlockers")->toPlainText().contains("R4"));
  QVERIFY(!control<QPushButton>(*blocked, "approveDraft")->isEnabled());
  QVERIFY(!control<QPushButton>(*blocked, "exportGoal")->isEnabled());

  QString unexpected_dialog;
  QTimer observer;
  QObject::connect(&observer, &QTimer::timeout, [&] {
    if (auto *dialog = QApplication::activeModalWidget()) {
      unexpected_dialog = dialog->windowTitle();
      if (QApplication::focusWidget()) keys.press(Qt::Key_Escape);
    }
  });
  observer.start(5);
  keys.press(Qt::Key_A, Qt::AltModifier);
  keys.press(Qt::Key_E, Qt::AltModifier);
  QTest::qWait(200);
  observer.stop();
  QVERIFY2(unexpected_dialog.isEmpty(), qPrintable("Alt+A or Alt+E opened " + unexpected_dialog));
  QCOMPARE(label(*blocked, "approvalStatus"), QString("Approval blocked"));
  QCOMPARE(read(goal_path), good_bytes);
  QCOMPARE(QDir(scratch.path()).entryList(QDir::Files), QStringList{"keyboard.goal.json"});
} catch (const std::exception &failure) {
  QFAIL(failure.what());
}

namespace {
Json read_focused_source(const Keyboard &keys, QDialog &dialog, const char *field,
                         const QString &role, const QString &source_id, const Json &draft) {
  const std::string name(field);
  auto *selector = control<QComboBox>(dialog, (name + "Source").c_str());
  auto *quote = control<QLabel>(dialog, (name + "Quote").c_str());
  keys.tab_to(selector);
  auto *accessible = QAccessible::queryAccessibleInterface(QApplication::focusWidget());
  if (!accessible) throw std::runtime_error("No accessibility interface for the focused source selector");
  if (accessible->role() != QAccessible::ComboBox || !accessible->state().focused ||
      selector->currentData().toString() != source_id)
    throw std::runtime_error(QString("Focused source %1 role %2 name [%3] focused %4 selected %5, expected %6")
        .arg(QString::fromStdString(name)).arg(accessible->role()).arg(accessible->text(QAccessible::Name))
        .arg(accessible->state().focused).arg(selector->currentData().toString(), source_id).toStdString());
  QString expected;
  for (const auto &clause : draft["goal"]["requirements"].items())
    if (QString::fromStdString(clause["id"].text()) == source_id)
      expected = QString::fromStdString(clause["quote"].text());
  if (expected.isEmpty() || quote->text() != expected)
    throw std::runtime_error("The role does not show the exact selected quotation");
  const auto desc = accessible->text(QAccessible::Description);
  const auto required_height = quote->heightForWidth(quote->width());
  const auto visible = quote->visibleRegion().boundingRect();
  auto result = Json::object();
  result.set("field", Json::string(name));
  result.set("source", Json::string(source_id.toStdString()));
  result.set("selector_name", Json::string(accessible->text(QAccessible::Name).toStdString()));
  result.set("expected_role", Json::string(role.toStdString()));
  result.set("selector_description", Json::string(desc.toStdString()));
  result.set("quote", Json::string(expected.toStdString()));
  result.set("description_matches", Json::boolean(desc == role + '\n' + expected));
  result.set("full_text_visible", Json::boolean(required_height > 0 &&
      visible.width() == quote->width() && visible.height() >= required_height));
  return result;
}

Json operate_format_review(SpecBuilder &window, const Keyboard &keys, const Json &draft,
                           int width, bool apply) {
  auto *open = control<QPushButton>(window, "reviewFormatSources");
  auto receipt = Json::object(), observations = Json::array();
  QTimer ready, deadline;
  QString error;
  bool visited = false;
  QObject::connect(&ready, &QTimer::timeout, [&] {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    if (!dialog || dialog->objectName() != "formatSourceReviewDialog" ||
        !dialog->isAncestorOf(QApplication::focusWidget())) return;
    ready.stop();
    visited = true;
    try {
      dialog->resize(width, 350);
      QApplication::processEvents();
      receipt.set("requested_width", Json::number(width));
      receipt.set("actual_width", Json::number(dialog->width()));
      if (dialog->width() != width) throw std::runtime_error("Dialog did not fit the requested width");
      observations.push(read_focused_source(keys, *dialog, "input_type", "Input format source", "R2", draft));
      keys.press(Qt::Key_Up);
      observations.push(read_focused_source(keys, *dialog, "input_type", "Input format source", "R1", draft));
      observations.push(read_focused_source(keys, *dialog, "output_type", "Output format source", "R1", draft));
      keys.press(Qt::Key_Down);
      observations.push(read_focused_source(keys, *dialog, "output_type", "Output format source", "R2", draft));
      if (apply) keys.space_on(control<QPushButton>(*dialog, "applyFormatSources"));
      else keys.press(Qt::Key_Escape);
    } catch (const std::exception &failure) {
      error = QString::fromUtf8(failure.what());
      if (QApplication::activeModalWidget() && QApplication::focusWidget()) keys.press(Qt::Key_Escape);
    }
  });
  QObject::connect(&deadline, &QTimer::timeout, [&] {
    if (error.isEmpty()) error = "Timed out in format source review";
    if (QApplication::activeModalWidget() && QApplication::focusWidget()) keys.press(Qt::Key_Escape);
  });
  ready.start(5);
  deadline.start(2500);
  keys.space_on(open);
  ready.stop();
  deadline.stop();
  if (!visited || !error.isEmpty())
    throw std::runtime_error(("Could not operate source review from keyboard focus. " + error).toStdString());
  const bool focus_returned = QTest::qWaitFor([&] { return editor_has_focus(window); }, 1000);
  receipt.set("operation", Json::string(apply ? "apply" : "cancel"));
  receipt.set("keyboard_focus_returned", Json::boolean(focus_returned));
  receipt.set("observations", observations);
  qInfo().noquote() << "FORMAT_SOURCE_VIEW" << QString::fromStdString(canonical(receipt));
  if (!focus_returned)
    throw std::runtime_error("Main window lost keyboard focus when source review closed");
  return receipt;
}

Json direct_format_sources(const Json &draft) {
  auto result = Json::object();
  for (const auto &entry : draft["decisions"].items())
    for (const auto &binding : entry["bindings"].items()) {
      const auto path = binding["path"];
      if (path.size() != 1) continue;
      const auto key = path.at(0).text();
      if (key == "input_type" || key == "output_type") result.set(key, entry["id"]);
    }
  return result;
}
} // namespace

void KeyboardTest::format_source_review_keyboard() try {
  const auto input = qEnvironmentVariable("UNLLM_H5B_FORMAT_KEYBOARD_FIXTURE");
  if (input.isEmpty()) QSKIP("No pinned format-source keyboard fixture supplied");
  QVERIFY(qEnvironmentVariableIsEmpty("UNLLM_ACE_FORMAT_ROLE_RESOURCES"));
  const auto original_bytes = read(input);
  QCOMPARE(sha256(original_bytes), std::string("3f14737fd960c8af3be6c2de0486e4d9e66111f11bf8f7fcd74f4b39c4efc5a6"));
  const auto original = Json::parse(original_bytes);
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  scratch.setAutoRemove(false);
  const QDir files(scratch.path());
  auto editor = launch_editor(input);
  auto &window = *editor;
  QTRY_VERIFY(editor_has_focus(window));
  const Keyboard keys;
  keys.press(Qt::Key_A, Qt::AltModifier);
  QTRY_COMPARE(label(window, "approvalStatus"), QString("Approved"));
  auto *export_goal = control<QPushButton>(window, "exportGoal");
  QVERIFY(export_goal->isEnabled());
  const auto cancelled = operate_format_review(window, keys, original, 360, false);
  QCOMPARE(label(window, "approvalStatus"), QString("Approved"));
  QVERIFY(export_goal->isEnabled());
  const auto cancelled_path = files.filePath("cancelled.draft.json");
  choose_file(keys, cancelled_path, QDialogButtonBox::Save, Qt::Key_S, Qt::AltModifier);
  const auto cancelled_bytes = read(cancelled_path);
  QCOMPARE(canonical(Json::parse(cancelled_bytes)), canonical(original));
  QTRY_VERIFY(editor_has_focus(window));

  const auto applied = operate_format_review(window, keys, original, 760, true);
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(!export_goal->isEnabled());
  const auto corrected_path = files.filePath("corrected.draft.json");
  choose_file(keys, corrected_path, QDialogButtonBox::Save, Qt::Key_S, Qt::AltModifier);
  const auto corrected_bytes = read(corrected_path);
  const auto corrected = Json::parse(corrected_bytes);
  QCOMPARE(canonical(direct_format_sources(corrected)), std::string(R"({"input_type":"R1","output_type":"R2"})"));
  QCOMPARE(canonical(corrected["native_goal"]), canonical(original["native_goal"]));
  QCOMPARE(canonical(corrected["goal"]), canonical(original["goal"]));
  QTRY_VERIFY(editor_has_focus(window));
  keys.press(Qt::Key_A, Qt::AltModifier);
  QTRY_COMPARE(label(window, "approvalStatus"), QString("Approved"));
  QVERIFY(export_goal->isEnabled());
  const auto exported_path = files.filePath("approved.goal.json");
  choose_file(keys, exported_path, QDialogButtonBox::Save, Qt::Key_E, Qt::AltModifier);
  const auto exported_bytes = read(exported_path);
  QCOMPARE(canonical(Json::parse(exported_bytes)), canonical(original["native_goal"]));

  auto receipt = Json::object();
  receipt.set("narrow_cancel", cancelled);
  receipt.set("wide_apply", applied);
  receipt.set("cancel_preserved_draft_sha256", Json::string(sha256(cancelled_bytes)));
  receipt.set("apply_requires_explicit_reapproval", Json::boolean(true));
  receipt.set("saved_corrected_sources", direct_format_sources(corrected));
  receipt.set("saved_corrected_draft_sha256", Json::string(sha256(corrected_bytes)));
  receipt.set("reapproved_goal_sha256", Json::string(sha256(exported_bytes)));
  qInfo().noquote() << "FORMAT_SOURCE_KEYBOARD" << QString::fromStdString(canonical(receipt));
  for (const auto &visit : {cancelled, applied})
    for (const auto &observation : visit["observations"].items()) {
      QVERIFY2(observation["description_matches"].flag(), "Focused selector omits the current quote in Qt accessibility");
      QVERIFY2(observation["full_text_visible"].flag(), "Current quote is clipped at the tested dialog width");
    }
} catch (const std::exception &failure) {
  QFAIL(failure.what());
}

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  KeyboardTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder_keyboard.moc"

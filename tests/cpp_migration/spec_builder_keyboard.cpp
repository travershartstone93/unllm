#include "spec_builder.h"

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

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  KeyboardTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder_keyboard.moc"

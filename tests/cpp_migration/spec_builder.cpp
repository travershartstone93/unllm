#include "spec_builder.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTest>
#include <QTimer>

using unllm::native::Json;
using unllm::native::experiment::SpecBuilder;

namespace {
Json registry() { return Json::parse(unllm::native::read_file(SPEC_BUILDER_QUESTIONS)); }

QString fixture(const QString &name) {
  return QStringLiteral(SPEC_BUILDER_FIXTURES "/") + name;
}

template <class Widget>
Widget *control(SpecBuilder &window, const char *name) {
  auto *widget = window.findChild<Widget *>(name);
  if (!widget) qFatal("Missing spec builder control %s", name);
  return widget;
}

QString label(SpecBuilder &window, const char *name) {
  return control<QLabel>(window, name)->text();
}

QString readout(SpecBuilder &window, const char *name) {
  return control<QPlainTextEdit>(window, name)->toPlainText();
}

void click(SpecBuilder &window, const char *name) {
  QTest::mouseClick(control<QPushButton>(window, name), Qt::LeftButton);
}

void pick(SpecBuilder &window, const char *name, Qt::Key key) {
  auto *choices = control<QComboBox>(window, name);
  choices->setFocus();
  QTest::keyClick(choices, key);
}
} // namespace

class SpecBuilderTest : public QObject {
  Q_OBJECT

private slots:
  void open_and_advance();
  void revision_requires_fresh_dependent_answer();
  void unresolved_requirement_blocks_approval();
  void duration_uses_backend_validation();
  void literal_answer_preserves_spaces_and_unicode();
};

void SpecBuilderTest::open_and_advance() {
  SpecBuilder window(registry());
  window.show();

  const auto path = fixture("conditional.open.json");
  bool selected = false;
  QTimer::singleShot(0, &window, [&] {
    auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if (!dialog) return;
    dialog->selectFile(path);
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    if (buttons && buttons->button(QDialogButtonBox::Open)) {
      selected = true;
      QTest::mouseClick(buttons->button(QDialogButtonBox::Open), Qt::LeftButton);
    } else {
      dialog->reject();
    }
  });
  click(window, "openDraft");
  QVERIFY(selected);
  QCOMPARE(label(window, "draftFile"), QString("conditional.open.json"));
  QVERIFY(readout(window, "request").contains("Use every integer from -2 through 3."));
  QCOMPARE(label(window, "questionPrompt"), QString("What should the program return?"));
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(!control<QPushButton>(window, "submitAnswer")->isEnabled());

  pick(window, "answerOptions", Qt::Key_End);
  QCOMPARE(control<QComboBox>(window, "answerOptions")->currentData().toString(), QString("sum"));
  click(window, "submitAnswer");
  QCOMPARE(label(window, "questionPrompt"), QString("What should be added together?"));
  QVERIFY(readout(window, "requirements").contains("reduce = \"sum\""));
  QVERIFY(readout(window, "approvalBlockers").contains("R3"));
  QVERIFY(!control<QPushButton>(window, "approveDraft")->isEnabled());
}

void SpecBuilderTest::revision_requires_fresh_dependent_answer() {
  SpecBuilder window(registry());
  window.open_draft(fixture("conditional.open.json"));
  window.show();
  auto *approve = control<QPushButton>(window, "approveDraft");
  auto *options = control<QComboBox>(window, "answerOptions");

  pick(window, "answerOptions", Qt::Key_End);
  click(window, "submitAnswer");
  pick(window, "answerOptions", Qt::Key_End);
  click(window, "submitAnswer");
  QVERIFY(readout(window, "requirements").contains("map = \"square\""));
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(approve->isEnabled());
  click(window, "approveDraft");
  QCOMPARE(label(window, "approvalStatus"), QString("Approved"));

  pick(window, "revisionChoices", Qt::Key_Home);
  click(window, "reviseAnswer");
  QCOMPARE(label(window, "questionPrompt"), QString("What should the program return?"));
  QCOMPARE(options->currentData().toString(), QString("sum"));
  pick(window, "answerOptions", Qt::Key_Home);
  click(window, "submitAnswer");
  auto requirements = readout(window, "requirements");
  QVERIFY(requirements.contains("R3  [inactive]"));
  QVERIFY(requirements.contains("map = \"identity\""));
  QVERIFY(requirements.contains("Previous answer  \"square\""));
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));

  pick(window, "revisionChoices", Qt::Key_Home);
  click(window, "reviseAnswer");
  QVERIFY(!approve->isEnabled());
  pick(window, "answerOptions", Qt::Key_End);
  click(window, "submitAnswer");
  QCOMPARE(label(window, "questionPrompt"), QString("What should be added together?"));
  QCOMPARE(label(window, "previousAnswer"), QString("Previous answer  \"square\""));
  QCOMPARE(options->currentIndex(), -1);
  auto *submit = control<QPushButton>(window, "submitAnswer");
  QVERIFY(!submit->isEnabled());
  QVERIFY(!approve->isEnabled());
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  requirements = readout(window, "requirements");
  QVERIFY(requirements.contains("R3  [unresolved]"));
  QVERIFY(!requirements.contains("map ="));

  pick(window, "answerOptions", Qt::Key_Home);
  click(window, "submitAnswer");
  QVERIFY(readout(window, "requirements").contains("map = \"identity\""));
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  click(window, "approveDraft");
  QCOMPARE(label(window, "approvalStatus"), QString("Approved"));
}

void SpecBuilderTest::unresolved_requirement_blocks_approval() {
  SpecBuilder window(registry());
  window.open_draft(fixture("persistence.open.json"));
  window.show();
  pick(window, "answerOptions", Qt::Key_End);
  click(window, "submitAnswer");

  QCOMPARE(label(window, "questionPrompt"), QString("No guided question is available."));
  QVERIFY(readout(window, "requirements").contains("R4  [unresolved]  Keep durable result"));
  const auto blockers = readout(window, "approvalBlockers");
  QVERIFY(blockers.contains("R4: Persistence behavior unbound"));
  QVERIFY(!blockers.contains("R3"));
  QVERIFY(!control<QPushButton>(window, "approveDraft")->isEnabled());
  click(window, "approveDraft");
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
}

void SpecBuilderTest::duration_uses_backend_validation() {
  SpecBuilder window(registry());
  window.open_draft(fixture("dashboard.open.json"));
  window.show();
  auto *duration = control<QLineEdit>(window, "durationAnswer");
  QCOMPARE(label(window, "answerUnit"), QString("ms"));
  QTest::keyClicks(duration, "0");
  click(window, "submitAnswer");
  QVERIFY(label(window, "message").contains("in-domain integer"));
  QVERIFY(duration->isVisible());
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));

  QTest::keyClick(duration, Qt::Key_A, Qt::ControlModifier);
  QTest::keyClicks(duration, "25");
  click(window, "submitAnswer");
  QVERIFY(readout(window, "requirements").contains("cadence_ms = 25"));
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(control<QPushButton>(window, "approveDraft")->isEnabled());
}

void SpecBuilderTest::literal_answer_preserves_spaces_and_unicode() {
  SpecBuilder window(registry());
  window.open_draft(fixture("prefix.open.json"));
  window.show();
  auto *literal = control<QLineEdit>(window, "literalAnswer");
  QCOMPARE(label(window, "questionPrompt"), QString("What exact text should matching lines start with?"));
  const auto value = QString::fromUtf8(" café ");
  QApplication::clipboard()->setText(value);
  QTest::keyClick(literal, Qt::Key_V, Qt::ControlModifier);
  QCOMPARE(literal->text(), value);
  click(window, "submitAnswer");
  QVERIFY(readout(window, "requirements").contains(QString::fromUtf8("parameters.prefix = \" café \"")));
  QVERIFY(readout(window, "approvalBlockers").contains("No supported native goal profile selected"));
  QVERIFY(!control<QPushButton>(window, "approveDraft")->isEnabled());
}

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  SpecBuilderTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder.moc"

#include "spec_builder.h"

#include "goal_draft_review.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace unllm::native;
using namespace unllm::native::experiment;

namespace {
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

bool enabled(SpecBuilder &window, const char *name) {
  return control<QPushButton>(window, name)->isEnabled();
}

void pick(SpecBuilder &window, const char *name, Qt::Key key) {
  auto *choices = control<QComboBox>(window, name);
  choices->setFocus();
  QTest::keyClick(choices, key);
}

std::string read(const QString &path) {
  return read_file(QFile::encodeName(path).toStdString());
}

std::string canonical_file(const Json &value) { return canonical(value) + '\n'; }

bool choose_destination(SpecBuilder &window, const char *button, const QString &path) {
  bool selected = false;
  const bool overwrite = QFileInfo::exists(path);
  bool confirmed = !overwrite;
  QTimer deadline;
  deadline.setSingleShot(true);
  QObject::connect(&deadline, &QTimer::timeout, &window, [] {
    while (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
      dialog->reject();
  });
  QTimer::singleShot(0, &window, [&] {
    auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if (!dialog) return;
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    if (!buttons || !buttons->button(QDialogButtonBox::Save)) return;
    dialog->selectFile(path);
    if (overwrite) {
      QTimer::singleShot(0, dialog, [&] {
        auto *confirm = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (confirm && confirm->button(QMessageBox::Yes)) {
          confirmed = true;
          QTest::mouseClick(confirm->button(QMessageBox::Yes), Qt::LeftButton);
        }
      });
    }
    selected = true;
    QTest::mouseClick(buttons->button(QDialogButtonBox::Save), Qt::LeftButton);
  });
  deadline.start(2500);
  click(window, button);
  return selected && confirmed && deadline.isActive();
}

void answer(SpecBuilder &window, Qt::Key key) {
  pick(window, "answerOptions", key);
  click(window, "submitAnswer");
}
} // namespace

class PersistenceTest : public QObject {
  Q_OBJECT

private slots:
  void save_and_start_fresh_process();
};

void PersistenceTest::save_and_start_fresh_process() {
  const auto evidence = qEnvironmentVariable("UNLLM_V5_H5B_PERSISTENCE_OUTPUT");
  const QDir root(evidence.isEmpty() ? QDir::tempPath() : evidence);
  QTemporaryDir scratch(root.filePath("spec-builder-persistence-XXXXXX"));
  QVERIFY(scratch.isValid());
  scratch.setAutoRemove(evidence.isEmpty());
  const QDir files(scratch.path());
  if (!evidence.isEmpty())
    qInfo().noquote() << "Evidence directory" << scratch.path();

  SpecBuilder window(read_file(SPEC_BUILDER_QUESTIONS));
  window.show();
  QVERIFY(!enabled(window, "saveDraft"));
  QVERIFY(!enabled(window, "exportGoal"));
  window.open_draft(QStringLiteral(SPEC_BUILDER_FIXTURES "/conditional.open.json"));
  answer(window, Qt::Key_End);
  answer(window, Qt::Key_End);
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(!enabled(window, "exportGoal"));

  const auto good = files.filePath("original-goal.json");
  click(window, "exportGoal");
  QVERIFY(!QFileInfo::exists(good));
  click(window, "approveDraft");
  QVERIFY(enabled(window, "exportGoal"));
  QVERIFY(choose_destination(window, "exportGoal", good));
  QCOMPARE(label(window, "message"), QString("Approved goal exported."));
  const auto approved_bytes = read(good);
  const auto approved_draft = files.filePath("approved.draft.json");
  QVERIFY(choose_destination(window, "saveDraft", approved_draft));
  const auto draft_bytes = read(approved_draft);
  const auto before = Json::parse(draft_bytes);
  QCOMPARE(before["schema"].text(), std::string("unllm.application-draft/1"));
  QCOMPARE(before["guidance_revision"].integer(), 2);
  QVERIFY(!before.contains("approval_sha256"));
  QCOMPARE(approved_bytes, canonical_file(before["native_goal"]));
  QVERIFY(choose_destination(window, "exportGoal", approved_draft));
  QCOMPARE(read(approved_draft), draft_bytes);
  QVERIFY(label(window, "message").contains("Choose a separate goal file."));
  QVERIFY(enabled(window, "exportGoal"));
  QVERIFY(choose_destination(window, "exportGoal", good));
  QCOMPARE(label(window, "message"), QString("Approved goal exported."));
  QCOMPARE(read(good), approved_bytes);

  pick(window, "revisionChoices", Qt::Key_Home);
  click(window, "reviseAnswer");
  QVERIFY(!enabled(window, "exportGoal"));
  click(window, "exportGoal");
  QCOMPARE(read(good), approved_bytes);
  answer(window, Qt::Key_Home);
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(!enabled(window, "exportGoal"));
  click(window, "exportGoal");
  QCOMPARE(read(good), approved_bytes);

  click(window, "reviseAnswer");
  answer(window, Qt::Key_End);
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(!enabled(window, "approveDraft"));
  QVERIFY(!enabled(window, "exportGoal"));
  click(window, "exportGoal");
  QCOMPARE(read(good), approved_bytes);
  QVERIFY(choose_destination(window, "saveDraft", good));
  QVERIFY(label(window, "message").contains("Choose a new file or an existing typed draft."));
  QCOMPARE(read(good), approved_bytes);

  const auto blocked_path = files.filePath("blocked.draft.json");
  QVERIFY(choose_destination(window, "saveDraft", blocked_path));
  const auto blocked = Json::parse(read(blocked_path));
  QCOMPARE(blocked["guidance_revision"].integer(), 4);
  QCOMPARE(canonical(blocked["goal"]), canonical(before["goal"]));
  QCOMPARE(blocked["request"].text(), before["request"].text());
  QCOMPARE(blocked["native_goal"]["reduce"].text(), std::string("sum"));
  QVERIFY(!blocked["native_goal"].contains("map"));
  const auto parent = blocked["decisions"].at(1);
  const auto child = blocked["decisions"].at(2);
  QCOMPARE(canonical(parent["origin"]), canonical(before["decisions"].at(1)["origin"]));
  QCOMPARE(child["status"].text(), std::string("unresolved"));
  QCOMPARE(child["previous_answer"]["value"].text(), std::string("square"));
  QCOMPARE(canonical(child["previous_answer"]["origin"]),
           canonical(before["decisions"].at(2)["origin"]));

  QProcess resume;
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.insert("UNLLM_V5_H5B_RESUME_DIR", files.path());
  resume.setProcessEnvironment(environment);
  resume.setProcessChannelMode(QProcess::MergedChannels);
  resume.start(QCoreApplication::applicationFilePath(), {"--resume-probe"});
  QVERIFY(resume.waitForStarted(3000));
  QVERIFY(resume.waitForFinished(10000));
  const auto output = resume.readAll();
  QVERIFY2(resume.exitStatus() == QProcess::NormalExit && resume.exitCode() == 0,
           output.constData());
  qInfo().noquote() << output.trimmed();
  QCOMPARE(read(good), approved_bytes);
  QCOMPARE(read(files.filePath("resumed-goal.json")), approved_bytes);
}

class ResumeProbe : public QObject {
  Q_OBJECT

private slots:
  void reopen_and_reapprove();
};

void ResumeProbe::reopen_and_reapprove() {
  const auto directory = qEnvironmentVariable("UNLLM_V5_H5B_RESUME_DIR");
  QVERIFY(!directory.isEmpty());
  const QDir files(directory);
  SpecBuilder window(read_file(SPEC_BUILDER_QUESTIONS));
  window.show();
  window.open_draft(files.filePath("approved.draft.json"));
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(readout(window, "requirements").contains("map = \"square\""));
  QVERIFY(enabled(window, "reviseAnswer"));
  QVERIFY(!enabled(window, "exportGoal"));

  const auto blocked_path = files.filePath("blocked.draft.json");
  const auto blocked_bytes = read(blocked_path);
  window.open_draft(blocked_path);
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QCOMPARE(label(window, "questionPrompt"), QString("What should be added together?"));
  QCOMPARE(label(window, "previousAnswer"), QString("Previous answer  \"square\""));
  QVERIFY(readout(window, "approvalBlockers").contains("Confirm the now-applicable choice"));
  QCOMPARE(control<QComboBox>(window, "answerOptions")->currentIndex(), -1);
  QVERIFY(!enabled(window, "approveDraft"));
  QVERIFY(!enabled(window, "exportGoal"));

  answer(window, Qt::Key_End);
  QCOMPARE(label(window, "approvalStatus"), QString("Ready for approval"));
  QVERIFY(!enabled(window, "exportGoal"));
  const auto resumed_path = files.filePath("resumed.draft.json");
  QVERIFY(choose_destination(window, "saveDraft", resumed_path));
  const auto resumed = Json::parse(read(resumed_path));
  const auto archived = Json::parse(blocked_bytes);
  QCOMPARE(resumed["guidance_revision"].integer(), 5);
  QCOMPARE(canonical(resumed["decisions"].at(2)["previous_answer"]),
           canonical(archived["decisions"].at(2)["previous_answer"]));
  QCOMPARE(canonical(resumed["decisions"].at(2)["origin"]),
           canonical(archived["decisions"].at(2)["previous_answer"]["origin"]));
  QCOMPARE(read(blocked_path), blocked_bytes);

  const auto old_draft = Json::parse(read(files.filePath("approved.draft.json")));
  const auto old_review = decide_draft(old_draft);
  auto approval = Json::object();
  approval.set("review_sha256", old_review["review_sha256"]);
  approval.set("approve", Json::boolean(true));
  const auto stale = decide_draft(resumed, [&approval] { return approval; });
  QCOMPARE(stale["status"].text(), std::string("invalid_approval"));
  QVERIFY(!stale.contains("frozen_goal"));

  click(window, "approveDraft");
  QCOMPARE(label(window, "approvalStatus"), QString("Approved"));
  QVERIFY(enabled(window, "exportGoal"));
  QVERIFY(choose_destination(window, "exportGoal", blocked_path));
  QCOMPARE(read(blocked_path), blocked_bytes);
  QVERIFY(label(window, "message").contains("Choose a separate goal file."));
  SpecBuilder fresh(read_file(SPEC_BUILDER_QUESTIONS));
  fresh.open_draft(blocked_path);
  QCOMPARE(label(fresh, "approvalStatus"), QString("Approval blocked"));
  QCOMPARE(label(fresh, "previousAnswer"), QString("Previous answer  \"square\""));
  QVERIFY(enabled(fresh, "saveDraft"));

  QVERIFY(choose_destination(window, "exportGoal", files.filePath("resumed-goal.json")));
  QCOMPARE(label(window, "message"), QString("Approved goal exported."));
}

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  if (app.arguments().value(1) == "--resume-probe") {
    ResumeProbe probe;
    return QTest::qExec(&probe, QStringList{app.arguments().front()});
  }
  PersistenceTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder_persistence.moc"

#include "spec_builder.h"
#include "spec_catalog.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

using unllm::native::read_file;
using unllm::native::sha256;
using unllm::native::experiment::SpecBuilder;

namespace {
constexpr auto older_pin = "f63448e9085e98a6aaf5a076a97e44a69b2bad41fa791e0b28b11816b4d49f22";
constexpr auto pilot_pin = "d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63";
constexpr auto links_pin = "76372e65a2490ac784dd4c964ff814419ae798286f366fca3e3a075f0dec808d";
constexpr auto draft_pin = "07fde55b3de64336f0dcb5a0f039fc36d5805ed68afaca127165060e8347c2e8";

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

void edit(SpecBuilder &window, const char *name, const QString &value) {
  auto *field = control<QLineEdit>(window, name);
  field->setFocus();
  QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
  QTest::keyClicks(field, value);
}

QList<QTreeWidgetItem *> entries(QTreeWidget *tree, const QString &name) {
  return tree->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
}
} // namespace

class SpecBuilderCatalogTest : public QObject {
  Q_OBJECT

private slots:
  void browse_and_continue_data();
  void browse_and_continue();
  void reviewed_link_follows_visible_revision();
};

void SpecBuilderCatalogTest::browse_and_continue_data() {
  QTest::addColumn<QString>("queue");
  QTest::addColumn<bool>("pilot");
  QTest::addColumn<int>("category_count");
  QTest::addColumn<int>("subject_count");
  QTest::newRow("older-four-categories") << QString("v5-queue-XXN8JKxd") << false << 4 << 3;
  QTest::newRow("pilot-twelve-categories") << QString("v5-queue-XXH5XMi9") << true << 12 << 13;
}

void SpecBuilderCatalogTest::browse_and_continue() {
  QFETCH(QString, queue);
  QFETCH(bool, pilot);
  QFETCH(int, category_count);
  QFETCH(int, subject_count);
  const auto corpus_path = qEnvironmentVariable("UNLLM_V5_H5B_CORPUS");
  QVERIFY2(!corpus_path.isEmpty(), "Set UNLLM_V5_H5B_CORPUS to the mounted corpus root");
  const QDir corpus(corpus_path);
  const auto package = corpus.filePath("experiments/brick-miner/" + queue + "/stage/package");
  const auto draft = corpus.filePath("experiments/v5-h5b-category-view-1SU7fCy5/unsupported.open.json");
  QCOMPARE(sha256(read_file(QFile::encodeName(draft).toStdString())), std::string(draft_pin));
  const QString pin = pilot ? pilot_pin : older_pin;
  SpecBuilder window(read_file(SPEC_BUILDER_QUESTIONS));
  window.open_draft(draft);
  window.set_catalog_source({package, pin, SPEC_BUILDER_FEATURE_LINKS, links_pin});
  window.show();

  const auto request = readout(window, "request");
  const auto requirements = readout(window, "requirements");
  const auto blockers = readout(window, "approvalBlockers");
  const auto question = label(window, "questionPrompt");
  QVERIFY(!request.isEmpty());
  QCOMPARE(question, QString("How often should the monitors sample the measurements?"));
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(blockers.contains("R6"));
  edit(window, "durationAnswer", "25");

  click(window, "browseCatalog");
  auto *dialog = control<QDialog>(window, "catalogBrowser");
  QVERIFY(dialog->isVisible());
  auto *tree = control<QTreeWidget>(window, "catalogCategories");
  QCOMPARE(tree->topLevelItemCount(), category_count);
  QVERIFY(label(window, "catalogSummary").contains(
      QString("%1 categories · %2 distinct").arg(category_count).arg(subject_count)));
  const auto common = entries(tree, "number_option_prefix");
  QCOMPARE(common.size(), 1);
  QCOMPARE(common.front()->text(3), QString("Unassessed"));
  QCOMPARE(entries(tree, "line_xxh32").size(), pilot ? 2 : 0);
  QCOMPARE(entries(tree, "unllm::UniqueFifo").size(), pilot ? 2 : 0);

  const auto prefix_entries = entries(tree, "prefixed_lines");
  QCOMPARE(prefix_entries.size(), pilot ? 2 : 0);
  if (pilot) {
    for (auto *prefix : prefix_entries) {
      QCOMPARE(prefix->text(1), QString("x16"));
      QCOMPARE(prefix->text(3), QString("Reviewed · stream.literal_prefix.v1"));
      QCOMPARE(prefix->toolTip(3), QString("Typed field  parameters.prefix"));
    }
    edit(window, "catalogLinksPin", older_pin);
    click(window, "catalogLoad");
    QCOMPARE(tree->topLevelItemCount(), category_count);
    QVERIFY(label(window, "catalogDiagnostic").contains("Digest mismatch"));
    const auto unassessed_prefix = entries(tree, "prefixed_lines");
    QCOMPARE(unassessed_prefix.size(), 2);
    QCOMPARE(unassessed_prefix.front()->text(3), QString("Unassessed"));
    edit(window, "catalogLinksPin", links_pin);
  } else {
    QVERIFY(label(window, "catalogDiagnostic").contains("different generation"));
  }

  edit(window, "catalogPin", pilot ? older_pin : pilot_pin);
  click(window, "catalogLoad");
  QCOMPARE(tree->topLevelItemCount(), 0);
  QVERIFY(label(window, "catalogSummary").contains("Digest mismatch for manifest.json"));
  edit(window, "catalogPin", pin);
  click(window, "catalogLoad");
  QCOMPARE(tree->topLevelItemCount(), category_count);

  edit(window, "catalogQuery", "zero seed");
  click(window, "catalogSearch");
  QCOMPARE(tree->topLevelItemCount(), pilot ? 2 : 0);
  QCOMPARE(entries(tree, "line_xxh32").size(), pilot ? 2 : 0);
  edit(window, "catalogQuery", "acoustic spectrogram denoising");
  QTest::keyClick(control<QLineEdit>(window, "catalogQuery"), Qt::Key_Return);
  QCOMPARE(tree->topLevelItemCount(), 0);
  QVERIFY(label(window, "catalogSummary").contains("No matching categories."));
  for (const auto *name : {"catalogCustom", "catalogNotSure"}) {
    auto *choice = control<QPushButton>(window, name);
    QVERIFY(choice->isVisible());
    QVERIFY(choice->isEnabled());
  }
  click(window, pilot ? "catalogNotSure" : "catalogCustom");
  QVERIFY(!dialog->isVisible());

  QCOMPARE(readout(window, "request"), request);
  QCOMPARE(readout(window, "requirements"), requirements);
  QCOMPARE(readout(window, "approvalBlockers"), blockers);
  QCOMPARE(label(window, "questionPrompt"), question);
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QCOMPARE(control<QLineEdit>(window, "durationAnswer")->text(), QString("25"));
  click(window, "submitAnswer");
  QVERIFY(readout(window, "requirements").contains("cadence_ms = 25"));
  QVERIFY(readout(window, "requirements").contains("R6  [unsupported]  Provide offline speech recognition"));
  QVERIFY(readout(window, "approvalBlockers").contains("R6: No reviewed native mapping for this obligation"));
  QVERIFY(!readout(window, "approvalBlockers").contains("R2"));
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(!control<QPushButton>(window, "approveDraft")->isEnabled());
  click(window, "approveDraft");
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QCOMPARE(sha256(read_file(QFile::encodeName(draft).toStdString())), std::string(draft_pin));

  qInfo().noquote() << category_count << "categories and" << subject_count
                    << "distinct capabilities and class types.";
}

void SpecBuilderCatalogTest::reviewed_link_follows_visible_revision() {
  using unllm::native::Json;
  const QDir corpus(qEnvironmentVariable("UNLLM_V5_H5B_CORPUS"));
  auto draft = Json::parse(read_file(SPEC_BUILDER_FIXTURES "/prefix.open.json"));
  draft.set("guidance_revision", Json::number(0));
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  QFile file(QDir(scratch.path()).filePath("revisable-prefix.json"));
  QVERIFY(file.open(QIODevice::WriteOnly));
  const auto bytes = unllm::native::canonical(draft);
  QCOMPARE(file.write(bytes.data(), bytes.size()), static_cast<qint64>(bytes.size()));
  file.close();

  SpecBuilder window(read_file(SPEC_BUILDER_QUESTIONS));
  window.open_draft(file.fileName());
  window.set_catalog_source({corpus.filePath("experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"),
                             pilot_pin, SPEC_BUILDER_FEATURE_LINKS, links_pin});
  window.show();
  const auto tooltip = [&] {
    click(window, "browseCatalog");
    const auto prefix = entries(control<QTreeWidget>(window, "catalogCategories"), "prefixed_lines");
    const auto detail = prefix.isEmpty() ? QString{} : prefix.front()->toolTip(3);
    click(window, "catalogClose");
    return detail;
  };
  const QString field = "Typed field  parameters.prefix";
  const QString match = field + "\nMatches the current guided question.";
  QCOMPARE(tooltip(), match);
  edit(window, "literalAnswer", "abc");
  click(window, "submitAnswer");
  QCOMPARE(tooltip(), field);

  click(window, "reviseAnswer");
  QCOMPARE(label(window, "questionPrompt"), QString("What exact text should matching lines start with?"));
  QCOMPARE(tooltip(), match);
  click(window, "cancelRevision");
  QCOMPARE(tooltip(), field);
  click(window, "reviseAnswer");
  edit(window, "literalAnswer", "abcd");
  click(window, "submitAnswer");
  QCOMPARE(tooltip(), field);
  QVERIFY(readout(window, "requirements").contains("parameters.prefix = \"abcd\""));
  QVERIFY(!control<QPushButton>(window, "approveDraft")->isEnabled());
}

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  SpecBuilderCatalogTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder_catalog.moc"

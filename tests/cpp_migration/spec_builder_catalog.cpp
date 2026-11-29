#include "spec_builder.h"
#include "spec_catalog.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

#include <array>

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

bool save_as(SpecBuilder &window, const QString &path) {
  bool selected = false;
  QTimer timeout;
  timeout.setSingleShot(true);
  QObject::connect(&timeout, &QTimer::timeout, &window, [] {
    if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->reject();
  });
  QTimer::singleShot(0, &window, [&] {
    auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if (!dialog) return;
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    if (!buttons || !buttons->button(QDialogButtonBox::Save)) return;
    dialog->selectFile(path);
    selected = true;
    QTest::mouseClick(buttons->button(QDialogButtonBox::Save), Qt::LeftButton);
  });
  timeout.start(2500);
  click(window, "saveDraft");
  return selected && timeout.isActive() && QFile::exists(path);
}

std::string read(const QString &path) {
  return read_file(QFile::encodeName(path).toStdString());
}
} // namespace

class SpecBuilderCatalogTest : public QObject {
  Q_OBJECT

private slots:
  void browse_and_continue_data();
  void browse_and_continue();
  void reviewed_link_follows_visible_revision();
  void confirmed_category_questions_data();
  void confirmed_category_questions();
  void request_category_rankings();
  void matched_category_question_replay();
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

void SpecBuilderCatalogTest::confirmed_category_questions_data() {
  using unllm::native::Json;
  QTest::addColumn<QString>("fixture");
  const auto trial = qEnvironmentVariable("UNLLM_V5_H5B_CATEGORY_TRIAL");
  if (trial.isEmpty()) QSKIP("No pinned category-question trial supplied");
  const auto cases = Json::parse(read(QDir(trial).filePath("cases.json")));
  for (const auto &entry : cases.items()) {
    const auto id = entry["case"].text();
    QTest::newRow(id.c_str()) << QString::fromStdString(id);
  }
}

void SpecBuilderCatalogTest::confirmed_category_questions() {
  using unllm::native::Json;
  QFETCH(QString, fixture);
  const QDir trial(qEnvironmentVariable("UNLLM_V5_H5B_CATEGORY_TRIAL"));
  const QDir files(trial.filePath(fixture));
  const QDir corpus(qEnvironmentVariable("UNLLM_V5_H5B_CORPUS"));
  const auto config = Json::parse(read(files.filePath("case.json")));
  const auto str = [](const Json &value) { return QString::fromStdString(value.text()); };
  const auto inputs = corpus.filePath(str(config["inputs"]));
  const auto package = corpus.filePath(str(config["package"]));
  const auto pin = str(config["package_pin"]);
  const auto registry = read(QDir(inputs).filePath("questions.json"));
  QCOMPARE(sha256(registry), config["registry_pin"].text());
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  const QDir output(scratch.path());
  SpecBuilder window(registry);
  const auto link_source = [&](const QString &name, const QString &link_pin) {
    window.set_catalog_source({package, pin, {}, {}, files.filePath(name), link_pin});
  };
  const auto reference_pin = str(config["links_pin"]);
  link_source("links.json", reference_pin);
  window.open_request_text(QDir(inputs).filePath("request.txt"));
  window.show();
  click(window, "selectFileTask");
  const auto *dialog = control<QDialog>(window, "catalogBrowser");
  auto *fields = control<QComboBox>(window, "fileFieldChoice");
  auto *cite = control<QComboBox>(window, "fileSourceChoice");
  const auto question = str(config["question_id"]);
  const auto find_card = [&](const QString &id) -> bool {
    click(window, "browseCatalog");
    auto term = id.section('/', 1);
    edit(window, "catalogQuery", term.replace('_', ' '));
    click(window, "catalogSearch");
    auto *tree = control<QTreeWidget>(window, "catalogCategories");
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
      auto *item = tree->topLevelItem(i);
      if (item->data(0, Qt::UserRole).toString() != id) continue;
      tree->setCurrentItem(item);
      return true;
    }
    return false;
  };
  auto *use = control<QPushButton>(window, "catalogUseCategory");
  const auto category = str(config["category_id"]);
  const auto field_count = fields->count();
  const auto request = readout(window, "request");
  const auto requirements = readout(window, "requirements");
  const auto blockers = readout(window, "approvalBlockers");
  const auto before = output.filePath("before.json");
  QVERIFY(save_as(window, before));
  const auto draft_bytes = read(before);
  const auto is_suggested = [&] {
    return fields->itemData(0).toString() == question &&
           fields->itemText(0).startsWith("Suggested");
  };
  const auto draft_unchanged = [&] {
    return readout(window, "request") == request &&
           readout(window, "requirements") == requirements &&
           readout(window, "approvalBlockers") == blockers &&
           label(window, "approvalStatus") == "Approval blocked" &&
           !control<QPushButton>(window, "approveDraft")->isEnabled() &&
           !control<QPushButton>(window, "exportGoal")->isEnabled();
  };
  QVERIFY(!is_suggested());
  QVERIFY(find_card(category));
  QVERIFY(label(window, "catalogSummary").contains("Category questions use test data."));
  QVERIFY(use->isEnabled());
  QVERIFY(!is_suggested());
  click(window, "catalogUseCategory");
  QVERIFY(!dialog->isVisible());
  QVERIFY(is_suggested());
  QCOMPARE(fields->currentIndex(), -1);
  QCOMPARE(fields->count(), field_count);
  QVERIFY(!control<QPushButton>(window, "askFileQuestion")->isEnabled());
  QVERIFY(draft_unchanged());
  QVERIFY(find_card("application/reporting"));
  QVERIFY(use->isEnabled());
  click(window, "catalogUseCategory");
  QVERIFY(!is_suggested());
  QVERIFY(draft_unchanged());
  for (const auto *name : {"catalogCustom", "catalogNotSure"}) {
    QVERIFY(find_card(category));
    QVERIFY(use->isEnabled());
    click(window, "catalogUseCategory");
    QVERIFY(is_suggested());
    QVERIFY(find_card(category));
    click(window, name);
    QVERIFY(!is_suggested());
    QCOMPARE(fields->count(), field_count);
    QVERIFY(draft_unchanged());
  }
  for (const auto &variant : config["negative_controls"].items()) {
    link_source(str(variant["file"]), str(variant["pin"]));
    QVERIFY(find_card(category));
    QVERIFY(!use->isEnabled());
    QVERIFY2(label(window, "catalogDiagnostic").contains(str(variant["diagnostic"])),
             qPrintable(label(window, "catalogDiagnostic")));
    QVERIFY(!is_suggested());
    click(window, "catalogClose");
    QVERIFY(draft_unchanged());
  }
  const auto after = output.filePath("after.json");
  QVERIFY(save_as(window, after));
  QCOMPARE(read(after), draft_bytes);

  link_source("links.json", reference_pin);
  QVERIFY(find_card(category));
  QVERIFY(use->isEnabled());
  click(window, "catalogUseCategory");
  QVERIFY(is_suggested());
  fields->setCurrentIndex(0);
  for (int i = 0; i < cite->count(); ++i) {
    const auto value = str(config["source"]);
    if (cite->itemData(i).toString() == value || cite->itemText(i).endsWith(value))
      cite->setCurrentIndex(i);
  }
  QVERIFY(control<QPushButton>(window, "askFileQuestion")->isEnabled());
  click(window, "askFileQuestion");
  QCOMPARE(control<QLabel>(window, "questionPrompt")->property("questionId").toString(), question);
  QCOMPARE(label(window, "approvalStatus"), QString("Approval blocked"));
  QVERIFY(!control<QPushButton>(window, "exportGoal")->isEnabled());
  qInfo().noquote() << fixture << question << "opened by explicit citation; approval remains blocked";
}

void SpecBuilderCatalogTest::request_category_rankings() {
  using unllm::native::Json;
  const auto input = qEnvironmentVariable("UNLLM_V5_S4_RANK_CASES");
  if (input.isEmpty()) QSKIP("No frozen request ranking inputs supplied");
  const auto settings = Json::parse(read(input));
  const auto str = [](const Json &value) { return QString::fromStdString(value.text()); };
  const auto package = str(settings["package"]), pin = str(settings["catalog_sha256"]);
  const QDir base(str(settings["inputs"]));
  QTemporaryDir scratch;
  QVERIFY(scratch.isValid());
  for (const auto &entry : settings["cases"].items()) {
    const auto id = str(entry["id"]);
    const QDir files(base.filePath(id));
    const auto registry = read(files.filePath("questions.json"));
    const bool draft_input = entry["entry"].text() == "draft";
    const auto path = files.filePath(draft_input ? "draft.json" : "request.txt");
    const auto original = draft_input ? Json::parse(read(path))["request"].text() : read(path);
    SpecBuilder flat(registry), ranked(registry);
    flat.set_catalog_source({package, pin, {}, {}});
    ranked.set_catalog_source({package, pin, {}, {}, {}, {}, true});
    for (auto *window : {&flat, &ranked}) {
      if (draft_input) window->open_draft(path);
      else window->open_request_text(path);
      window->show();
      QCOMPARE(readout(*window, "request"), QString::fromStdString(original));
      QVERIFY(!control<QPushButton>(*window, "approveDraft")->isEnabled());
    }
    const auto cards = [](SpecBuilder &window, Json &destination) {
      const auto *tree = control<QTreeWidget>(window, "catalogCategories");
      for (int i = 0; i < tree->topLevelItemCount(); ++i)
        destination.push(Json::string(tree->topLevelItem(i)->data(0, Qt::UserRole).toString().toStdString()));
    };

    auto flat_first_page = Json::array();
    for (int sample = -1; sample < 20; ++sample) {
      for (auto *window : (sample % 2 == 0 ? std::array{&flat, &ranked}
                                         : std::array{&ranked, &flat})) {
        const bool adaptive = window == &ranked;
        QElapsedTimer elapsed;
        elapsed.start();
        click(*window, "browseCatalog");
        QApplication::processEvents();
        const auto first_ns = elapsed.nsecsElapsed();
        const auto *tree = control<QTreeWidget>(*window, "catalogCategories");
        QVERIFY(control<QDialog>(*window, "catalogBrowser")->isVisible());
        QVERIFY(!tree->currentItem());
        QVERIFY(!control<QPushButton>(*window, "catalogUseCategory")->isEnabled());
        QVERIFY(!label(*window, "catalogSummary").contains("Catalog unavailable"));
        auto first = Json::array();
        cards(*window, first);
        auto all = first.clone();
        if (adaptive) {
          QVERIFY(first.size() <= 3);
          QVERIFY(control<QPushButton>(*window, "catalogBrowseAll")->isVisible());
          QVERIFY(!control<QPushButton>(*window, "catalogNext")->isEnabled());
        } else {
          flat_first_page = first;
          QVERIFY(!control<QPushButton>(*window, "catalogBrowseAll")->isVisible());
          for (int page = 1; control<QPushButton>(*window, "catalogNext")->isEnabled(); ++page) {
            QVERIFY(page < 16);
            click(*window, "catalogNext");
            QApplication::processEvents();
            cards(*window, all);
          }
        }
        const auto complete_ns = elapsed.nsecsElapsed();
        if (sample >= 0) {
          auto receipt = Json::object();
          receipt.set("case", entry["id"]);
          receipt.set("arm", Json::string(adaptive ? "ranked" : "flat"));
          receipt.set("sample", Json::number(sample));
          receipt.set("cards", all);
          receipt.set("first_page", first);
          receipt.set("first_ns", Json::number(first_ns));
          receipt.set("complete_ns", Json::number(complete_ns));
          qInfo().noquote() << "S4_RANK_SAMPLE" << QString::fromStdString(unllm::native::canonical(receipt));
        }
        click(*window, "catalogNotSure");
        QCOMPARE(readout(*window, "request"), QString::fromStdString(original));
        QVERIFY(!control<QPushButton>(*window, "approveDraft")->isEnabled());
        QVERIFY(!control<QPushButton>(*window, "exportGoal")->isEnabled());
      }
    }

    click(ranked, "browseCatalog");
    click(ranked, "catalogBrowseAll");
    auto fallback = Json::array();
    cards(ranked, fallback);
    QCOMPARE(unllm::native::canonical(fallback), unllm::native::canonical(flat_first_page));
    if (entry.contains("manual_query")) {
      edit(ranked, "catalogQuery", str(entry["manual_query"]));
      click(ranked, "catalogSearch");
      QCOMPARE(label(ranked, "catalogSummary").section('\n', 1), QString("No matching categories."));
    }
    click(ranked, "catalogCustom");
    QCOMPARE(readout(ranked, "request"), QString::fromStdString(original));
    QCOMPARE(readout(ranked, "requirements"), readout(flat, "requirements"));
    QCOMPARE(readout(ranked, "approvalBlockers"), readout(flat, "approvalBlockers"));
    const auto flat_saved = QDir(scratch.path()).filePath(id + "-flat.json");
    const auto ranked_saved = QDir(scratch.path()).filePath(id + "-ranked.json");
    QVERIFY(save_as(flat, flat_saved));
    QVERIFY(save_as(ranked, ranked_saved));
    QCOMPARE(read(flat_saved), read(ranked_saved));
    const auto saved = Json::parse(read(ranked_saved));
    auto control_receipt = Json::object();
    control_receipt.set("case", entry["id"]);
    control_receipt.set("manual_browse_matches_flat", Json::boolean(true));
    control_receipt.set("manual_no_match_replayed", Json::boolean(entry.contains("manual_query")));
    control_receipt.set("draft_sha256", Json::string(sha256(read(ranked_saved))));
    control_receipt.set("request_sha256", Json::string(sha256(saved["request"].text())));
    control_receipt.set("requirements", saved["goal"]["requirements"]);
    control_receipt.set("question_id", Json::string(
        control<QLabel>(ranked, "questionPrompt")->property("questionId").toString().toStdString()));
    control_receipt.set("approval_blocked", Json::boolean(
        !control<QPushButton>(ranked, "approveDraft")->isEnabled()));
    ranked.set_catalog_source({package, QString(64, '0'), {}, {}, {}, {}, true});
    click(ranked, "browseCatalog");
    QCOMPARE(control<QTreeWidget>(ranked, "catalogCategories")->topLevelItemCount(), 0);
    QVERIFY(label(ranked, "catalogSummary").contains("Digest mismatch for manifest.json"));
    click(ranked, "catalogClose");
    control_receipt.set("wrong_pin_refused", Json::boolean(true));
    qInfo().noquote() << "S4_RANK_CONTROL"
                      << QString::fromStdString(unllm::native::canonical(control_receipt));
  }
}

void SpecBuilderCatalogTest::matched_category_question_replay() {
  using unllm::native::Json;
  const auto input = qEnvironmentVariable("UNLLM_V5_S4_MATCHED_CASES");
  if (input.isEmpty()) QSKIP("No frozen matched widget actions supplied");
  const auto settings = Json::parse(read(input));
  const auto str = [](const Json &value) { return QString::fromStdString(value.text()); };
  const auto package = str(settings["package"]), pin = str(settings["catalog_sha256"]);
  const QDir scratch_parent(qEnvironmentVariable("TMPDIR"));
  QTemporaryDir scratch(scratch_parent.filePath("s4-widget-XXXXXX"));
  QVERIFY(scratch.isValid());
  const QDir output(scratch.path());
  const auto active_question = [](SpecBuilder &window) {
    return control<QLabel>(window, "questionPrompt")->property("questionId").toString();
  };
  const auto ids = [](SpecBuilder &window, bool suggestions_only) {
    auto result = Json::array();
    const auto *fields = control<QComboBox>(window, "fileFieldChoice");
    for (int i = 0; i < fields->count(); ++i)
      if (!suggestions_only || fields->itemText(i).startsWith("Suggested · "))
        result.push(Json::string(fields->itemData(i).toString().toStdString()));
    return result;
  };
  const auto blocked = [](SpecBuilder &window) {
    return !control<QPushButton>(window, "approveDraft")->isEnabled() &&
           !control<QPushButton>(window, "exportGoal")->isEnabled();
  };

  for (const auto &entry : settings["cases"].items()) {
    const auto name = str(entry["id"]);
    const bool file_task = entry["kind"].text() == "request";
    const auto registry = read(str(entry["registry"]));
    QCOMPARE(sha256(registry), entry["registry_sha256"].text());
    SpecBuilder flat(registry), ranked(registry);
    flat.set_catalog_source({package, pin, {}, {}});
    ranked.set_catalog_source({package, pin, {}, {}, str(entry["links"]),
                               str(entry["links_sha256"]), true});
    const auto open = [&](SpecBuilder &window) {
      if (file_task) {
        window.open_request_text(str(entry["input"]));
        click(window, "selectFileTask");
      } else {
        window.open_draft(str(entry["input"]));
      }
      window.show();
      QApplication::processEvents();
    };
    const auto select = [&](SpecBuilder &window, const QString &category,
                            Json &seen, int &position) {
      auto *tree = control<QTreeWidget>(window, "catalogCategories");
      for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto *item = tree->topLevelItem(i);
        const auto id = item->data(0, Qt::UserRole).toString();
        if (!id.startsWith("application/")) continue;
        seen.push(Json::string(id.toStdString()));
        if (id == category) {
          position = static_cast<int>(seen.size());
          tree->setCurrentItem(item);
        }
      }
    };
    const auto choose_ranked = [&](const QString &category) {
      click(ranked, "browseCatalog");
      auto seen = Json::array();
      int position = 0;
      select(ranked, category, seen, position);
      if (!position) {
        click(ranked, "catalogBrowseAll");
        seen = Json::array();
        select(ranked, category, seen, position);
        while (!position && control<QPushButton>(ranked, "catalogNext")->isEnabled()) {
          click(ranked, "catalogNext");
          select(ranked, category, seen, position);
        }
      }
      return position && control<QPushButton>(ranked, "catalogUseCategory")->isEnabled();
    };

    auto context = Json::object();
    if (file_task) {
      open(ranked);
      const auto initial = output.filePath(name + "-category-before.json");
      QVERIFY(save_as(ranked, initial));
      const auto original_fields = ids(ranked, false);
      click(ranked, "browseCatalog");
      auto *tree = control<QTreeWidget>(ranked, "catalogCategories");
      QVERIFY(ids(ranked, true).size() == 0);
      if (auto *first = tree->topLevelItem(0)) {
        context.set("first_card", Json::string(first->data(0, Qt::UserRole).toString().toStdString()));
        tree->setCurrentItem(first);
        QVERIFY(control<QPushButton>(ranked, "catalogUseCategory")->isEnabled());
        click(ranked, "catalogUseCategory");
      } else {
        click(ranked, "catalogCustom");
      }
      context.set("first_card_advice", ids(ranked, true));
      QVERIFY(active_question(ranked).isEmpty());
      QVERIFY(blocked(ranked));

      QVERIFY(choose_ranked(str(entry["category"])));
      click(ranked, "catalogUseCategory");
      const auto intended_advice = unllm::native::canonical(ids(ranked, true));
      QVERIFY(choose_ranked(str(settings["switch_category"])));
      click(ranked, "catalogUseCategory");
      QVERIFY(ids(ranked, true).size() == 0);
      for (const auto *decline : {"catalogNotSure", "catalogCustom"}) {
        QVERIFY(choose_ranked(str(entry["category"])));
        click(ranked, "catalogUseCategory");
        QCOMPARE(unllm::native::canonical(ids(ranked, true)), intended_advice);
        click(ranked, "browseCatalog");
        click(ranked, decline);
        QVERIFY(ids(ranked, true).size() == 0);
        QCOMPARE(unllm::native::canonical(ids(ranked, false)),
                 unllm::native::canonical(original_fields));
        QVERIFY(blocked(ranked));
      }
      const auto after = output.filePath(name + "-category-after.json");
      QVERIFY(save_as(ranked, after));
      QCOMPARE(read(initial), read(after));
      context.set("switch_and_decline_clear", Json::boolean(true));
      context.set("category_actions_preserved_draft", Json::boolean(true));
    }

    std::array<std::string, 2> replied;
    for (int sample = -1; sample < 20; ++sample) {
      for (auto *window : (sample % 2 == 0 ? std::array{&flat, &ranked}
                                         : std::array{&ranked, &flat})) {
        const bool advice = window == &ranked;
        open(*window);
        const auto pre_request = readout(*window, "request");
        const auto pre_requirements = readout(*window, "requirements");
        QVERIFY(blocked(*window));
        QVERIFY(ids(*window, true).size() == 0);
        QElapsedTimer clock;
        clock.start();
        click(*window, "browseCatalog");
        QApplication::processEvents();
        const auto first_ns = clock.nsecsElapsed();
        auto *tree = control<QTreeWidget>(*window, "catalogCategories");
        QVERIFY(!tree->currentItem());
        QVERIFY(control<QDialog>(*window, "catalogBrowser")->isVisible());
        QVERIFY(!label(*window, "catalogSummary").contains("Catalog unavailable"));
        QVERIFY(!control<QLabel>(*window, "catalogDiagnostic")->isVisible());
        auto cards = Json::array();
        int position = 0;
        select(*window, str(entry["category"]), cards, position);
        const auto first_cards = cards.clone();
        const auto ranked_position = position;
        if (file_task) {
          if (advice && !position) {
            click(*window, "catalogBrowseAll");
            cards = Json::array();
            select(*window, str(entry["category"]), cards, position);
          }
          while (!position && control<QPushButton>(*window, "catalogNext")->isEnabled()) {
            click(*window, "catalogNext");
            select(*window, str(entry["category"]), cards, position);
          }
          QVERIFY(position);
          if (advice) QVERIFY(control<QPushButton>(*window, "catalogUseCategory")->isEnabled());
          click(*window, advice ? "catalogUseCategory" : "catalogClose");
        } else {
          click(*window, "catalogCustom");
        }
        QApplication::processEvents();
        const auto choice_ns = clock.nsecsElapsed();
        QCOMPARE(readout(*window, "request"), pre_request);
        QCOMPARE(readout(*window, "requirements"), pre_requirements);
        QVERIFY(blocked(*window));
        const auto offered = ids(*window, false);
        const auto suggested = ids(*window, true);
        const auto before = active_question(*window);
        if (file_task) {
          auto *fields = control<QComboBox>(*window, "fileFieldChoice");
          auto *sources = control<QComboBox>(*window, "fileSourceChoice");
          QVERIFY(before.isEmpty());
          QVERIFY(!control<QPushButton>(*window, "askFileQuestion")->isEnabled());
          fields->setCurrentIndex(fields->findData(str(entry["choose_question"])));
          const auto citation = str(entry["cite"]);
          for (int i = 0; i < sources->count(); ++i)
            if (sources->itemData(i).toString() == citation || sources->itemText(i).endsWith(citation))
              sources->setCurrentIndex(i);
          QVERIFY(control<QPushButton>(*window, "askFileQuestion")->isEnabled());
          click(*window, "askFileQuestion");
        }
        QApplication::processEvents();
        const auto ready_ns = clock.nsecsElapsed();
        QVERIFY(!active_question(*window).isEmpty());
        QVERIFY(!control<QPushButton>(*window, "submitAnswer")->isEnabled());
        QVERIFY(blocked(*window));
        if (sample >= 0) {
          auto row = Json::object();
          row.set("case", entry["id"]);
          row.set("arm", Json::string(advice ? "ranked" : "flat"));
          row.set("sample", Json::number(sample));
          row.set("first_cards", first_cards);
          row.set("cards_seen", cards);
          const auto measured_position = advice ? ranked_position : position;
          row.set("selected_rank", measured_position ? Json::number(measured_position) : Json{});
          row.set("used_flat_fallback", Json::boolean(advice && file_task && !ranked_position));
          row.set("available_fields", offered);
          row.set("contextual_suggestions", suggested);
          row.set("prior_question", Json::string(before.toStdString()));
          row.set("opened_question", Json::string(active_question(*window).toStdString()));
          row.set("first_ns", Json::number(first_ns));
          row.set("choice_ns", Json::number(choice_ns));
          row.set("ready_ns", Json::number(ready_ns));
          qInfo().noquote() << "S4_MATCH_SAMPLE" << QString::fromStdString(unllm::native::canonical(row));
        }
        if (sample == 19) {
          if (file_task) {
            auto *answer = control<QComboBox>(*window, "answerOptions");
            QCOMPARE(answer->currentIndex(), -1);
            answer->setCurrentIndex(answer->findData(str(entry["explicit_answer"])));
          } else {
            auto *answer = control<QLineEdit>(*window, "durationAnswer");
            QVERIFY(answer->text().isEmpty());
            edit(*window, "durationAnswer", str(entry["explicit_answer"]));
          }
          QVERIFY(control<QPushButton>(*window, "submitAnswer")->isEnabled());
          click(*window, "submitAnswer");
          QVERIFY(blocked(*window));
          const auto path = output.filePath(name + (advice ? "-ranked.json" : "-flat.json"));
          QVERIFY(save_as(*window, path));
          replied[advice] = read(path);
        }
      }
    }
    QCOMPARE(replied[0], replied[1]);
    const auto draft = Json::parse(replied[1]);
    auto result = draft["native_goal"];
    for (const auto &part : entry["value_path"].items()) result = result[part.text()];
    context.set("case", entry["id"]);
    context.set("requirements", draft["goal"]["requirements"]);
    context.set("manual_answer_recorded", result);
    context.set("manual_answer_draft_sha256", Json::string(sha256(replied[1])));
    context.set("drafts_match_after_explicit_answer", Json::boolean(true));
    context.set("approval_blocked", Json::boolean(true));
    qInfo().noquote() << "S4_MATCH_CONTROL" << QString::fromStdString(unllm::native::canonical(context));
  }
}

int main(int argc, char **argv) {
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc, argv);
  SpecBuilderCatalogTest tests;
  return QTest::qExec(&tests, argc, argv);
}

#include "spec_builder_catalog.moc"

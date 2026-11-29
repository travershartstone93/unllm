#include "spec_catalog.h"

#include "goal_discovery.h"

#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace unllm::native::experiment {
namespace {
constexpr int page_size = 16;
constexpr int suggestion_count = 3;

QString text(const Json &value) { return QString::fromStdString(value.text()); }

QLabel *status_label(const char *name) {
  auto *label = new QLabel;
  label->setObjectName(name);
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}

QLineEdit *input(const char *name, const QString &label) {
  auto *field = new QLineEdit;
  field->setObjectName(name);
  field->setAccessibleName(label);
  return field;
}

QPushButton *action(const char *name, const QString &label) {
  auto *button = new QPushButton(label);
  button->setObjectName(name);
  button->setAutoDefault(false);
  return button;
}

void add_members(QTreeWidgetItem *category, const Json &card) {
  for (const auto &member : card["members"].items()) {
    for (const auto &provider : member["providers"].items()) {
      const auto link = provider["feature_link"];
      const bool reviewed = link["status"].text() == "reviewed";
      const auto kind = member["kind"].text() == "class" ? "Class type" : "Row capability";
      auto *item = new QTreeWidgetItem(category, {text(member["id"]),
          text(provider["provider_id"]), kind, reviewed
              ? QString("Reviewed · %1").arg(text(link["question_id"])) : QString("Unassessed")});
      item->setToolTip(0, text(provider["description"]));
      const auto binding = text(provider["binding_id"]);
      item->setToolTip(1, binding.isEmpty() ? text(provider["qualification"])
                                          : binding + "\n" + text(provider["qualification"]));
      item->setData(1, Qt::UserRole, text(provider["logical_id"]));
      if (reviewed) {
        QStringList path;
        for (const auto &part : link["path"].items()) path.append(text(part));
        auto detail = QString("Typed field  %1").arg(path.join('.'));
        if (link["draft_question_matches"].flag())
          detail += "\nMatches the current guided question.";
        item->setToolTip(3, detail);
      }
    }
  }
}
} // namespace

SpecCatalog::SpecCatalog(Json registry, std::string registry_sha256,
                         std::function<void(const QStringList &)> select_questions, QWidget *parent)
    : QDialog(parent), registry_(std::move(registry)),
      registry_sha256_(std::move(registry_sha256)), select_questions_(std::move(select_questions)) {
  setObjectName("catalogBrowser");
  setWindowTitle("Browse catalog");
  resize(890, 660);
  auto *layout = new QVBoxLayout(this);
  auto *source = new QGroupBox("Catalog generation");
  auto *fields = new QFormLayout(source);
  package_ = input("catalogPackage", "Package directory");
  auto *package_row = new QHBoxLayout;
  auto *choose = action("catalogChoosePackage", "Choose…");
  package_row->addWidget(package_);
  package_row->addWidget(choose);
  pin_ = input("catalogPin", "Manifest SHA-256");
  links_ = input("catalogLinks", "Reviewed feature links file");
  auto *links_row = new QHBoxLayout;
  auto *choose_links = action("catalogChooseLinks", "Choose…");
  links_row->addWidget(links_);
  links_row->addWidget(choose_links);
  links_pin_ = input("catalogLinksPin", "Feature links SHA-256");
  auto *load = action("catalogLoad", "&Load generation");
  fields->addRow("Package directory", package_row);
  fields->addRow("Manifest SHA-256", pin_);
  fields->addRow("Optional feature links", links_row);
  fields->addRow("Feature links SHA-256", links_pin_);
  fields->addRow(QString{}, load);
  layout->addWidget(source);

  auto *search_row = new QHBoxLayout;
  query_ = input("catalogQuery", "Search categories and capabilities");
  query_->setPlaceholderText("Search categories and capabilities");
  query_->setClearButtonEnabled(true);
  auto *search = action("catalogSearch", "&Search");
  search_row->addWidget(query_);
  search_row->addWidget(search);
  layout->addLayout(search_row);

  summary_ = status_label("catalogSummary");
  summary_->setText("Choose a catalog package and enter its manifest SHA-256.");
  diagnostic_ = status_label("catalogDiagnostic");
  diagnostic_->hide();
  layout->addWidget(summary_);
  layout->addWidget(diagnostic_);
  categories_ = new QTreeWidget;
  categories_->setObjectName("catalogCategories");
  categories_->setAccessibleName("Catalog categories and capabilities");
  categories_->setHeaderLabels({"Category or capability", "Provider", "Kind or count", "Question link"});
  categories_->setColumnWidth(0, 245);
  categories_->setColumnWidth(1, 90);
  categories_->setColumnWidth(2, 215);
  categories_->header()->setStretchLastSection(true);
  layout->addWidget(categories_, 1);

  auto *pages = new QHBoxLayout;
  previous_ = action("catalogPrevious", "Previous page");
  next_ = action("catalogNext", "Next page");
  previous_->setEnabled(false);
  next_->setEnabled(false);
  pages->addWidget(previous_);
  pages->addWidget(next_);
  browse_all_ = action("catalogBrowseAll", "Browse all");
  browse_all_->hide();
  pages->addWidget(browse_all_);
  pages->addStretch();
  use_category_ = action("catalogUseCategory", "Use this category");
  use_category_->hide();
  use_category_->setEnabled(false);
  pages->addWidget(use_category_);
  auto *custom = action("catalogCustom", "&Custom");
  auto *not_sure = action("catalogNotSure", "&Not sure");
  auto *close = action("catalogClose", "Close");
  custom->setToolTip("Return to the draft without selecting a catalog category.");
  not_sure->setToolTip("Continue with the current guided question.");
  pages->addWidget(custom);
  pages->addWidget(not_sure);
  pages->addWidget(close);
  layout->addLayout(pages);

  connect(choose, &QPushButton::clicked, this, [this] {
    const auto path = QFileDialog::getExistingDirectory(this, "Choose catalog package", package_->text());
    if (!path.isEmpty()) package_->setText(path);
  });
  connect(choose_links, &QPushButton::clicked, this, [this] {
    const auto path = QFileDialog::getOpenFileName(this, "Choose reviewed feature links", links_->text(),
                                                   "JSON files (*.json)");
    if (!path.isEmpty()) links_->setText(path);
  });
  const auto first_page = [this] { load_page(0); };
  const auto manual_search = [this] {
    request_ = {};
    load_page(0);
  };
  connect(load, &QPushButton::clicked, this, first_page);
  connect(search, &QPushButton::clicked, this, manual_search);
  connect(query_, &QLineEdit::returnPressed, this, manual_search);
  connect(browse_all_, &QPushButton::clicked, this, [this, manual_search] {
    query_->clear();
    manual_search();
  });
  const auto disable_pages = [this] {
    previous_->setEnabled(false);
    next_->setEnabled(false);
  };
  connect(query_, &QLineEdit::textChanged, this, disable_pages);
  for (auto *field : {package_, pin_, links_, links_pin_})
    connect(field, &QLineEdit::textChanged, this, [this, disable_pages] {
      disable_pages();
      categories_->clear();
      select_questions_({});
      diagnostic_->hide();
      summary_->setText("Load the selected generation to browse its capabilities.");
    });
  connect(previous_, &QPushButton::clicked, this, [this] { load_page(offset_ - page_size); });
  connect(next_, &QPushButton::clicked, this, [this] { load_page(offset_ + page_size); });
  connect(categories_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem *item) {
    use_category_->setEnabled(item && item->data(0, Qt::UserRole + 1).isValid());
  });
  connect(use_category_, &QPushButton::clicked, this, [this] {
    const auto *item = categories_->currentItem();
    if (!item || !item->data(0, Qt::UserRole + 1).isValid()) return;
    select_questions_(item->data(0, Qt::UserRole + 1).toStringList());
    accept();
  });
  const auto decline = [this] {
    select_questions_({});
    accept();
  };
  connect(custom, &QPushButton::clicked, this, decline);
  connect(not_sure, &QPushButton::clicked, this, decline);
  connect(close, &QPushButton::clicked, this, &QDialog::reject);
}

void SpecCatalog::set_source(const CatalogSource &source) {
  select_questions_({});
  category_questions_ = source.category_questions;
  category_questions_pin_ = source.category_questions_pin;
  input_claim_authority_ = source.input_claim_authority;
  input_claim_authority_pin_ = source.input_claim_authority_pin;
  rank_request_ = source.rank_request;
  request_ = {};
  categories_->clear();
  use_category_->setVisible(!category_questions_.isEmpty());
  package_->setText(source.package);
  pin_->setText(source.pin);
  links_->setText(source.links);
  links_pin_->setText(source.links_pin);
}

void SpecCatalog::open_for(const Json &guidance, const Json &request) {
  guidance_ = guidance;
  request_ = rank_request_ && !request.text().empty() ? request : Json{};
  if (!request_.null()) query_->clear();
  load_page(0);
  open();
}

void SpecCatalog::load_page(int offset) {
  categories_->clear();
  use_category_->setEnabled(false);
  previous_->setEnabled(false);
  next_->setEnabled(false);
  diagnostic_->hide();
  summary_->setToolTip({});
  const auto ranking = !request_.null();
  browse_all_->setVisible(ranking);
  if (package_->text().isEmpty() || pin_->text().trimmed().isEmpty()) {
    summary_->setText("Choose a catalog package and enter its manifest SHA-256.");
    return;
  }

  try {
    auto selection = Json::object();
    if (ranking) selection.set("request", request_);
    else selection.set("query", Json::string(query_->text().toStdString()));
    selection.set("offset", Json::number(offset));
    selection.set("limit", Json::number(ranking ? suggestion_count : page_size));
    const FeatureLinkRequest links{QFile::encodeName(links_->text()).toStdString(),
        links_pin_->text().trimmed().toStdString(), registry_sha256_, registry_, guidance_};
    const bool has_links = !links.path.empty() || !links.pin.empty();
    const CategoryQuestionRequest category_questions{
        QFile::encodeName(category_questions_).toStdString(),
        category_questions_pin_.trimmed().toStdString(), registry_sha256_, registry_};
    const bool has_category_questions = !category_questions.path.empty() || !category_questions.pin.empty();
    const CatalogClaimRequest claim_authority{
        QFile::encodeName(input_claim_authority_).toStdString(), input_claim_authority_pin_.trimmed().toStdString()};
    const bool has_claim_authority = !claim_authority.path.empty() || !claim_authority.pin.empty();
    const auto report = discover(QFile::encodeName(package_->text()).toStdString(),
                                 pin_->text().trimmed().toStdString(),
                                 selection, has_links ? &links : nullptr,
                                 has_category_questions ? &category_questions : nullptr,
                                 has_claim_authority ? &claim_authority : nullptr);
    offset_ = offset;
    show_report(report);
  } catch (const std::exception &error) {
    select_questions_({});
    summary_->setText(QString("Catalog unavailable. %1").arg(QString::fromUtf8(error.what())));
  }
}

void SpecCatalog::show_report(const Json &report) {
  if (report.contains("category_parent_sha256"))
    summary_->setToolTip(QString("Catalog: %1\nReviewed category generation: %2")
                             .arg(text(report["generation_sha256"]), text(report["category_parent_sha256"])));
  const auto cards = report["categories"];
  for (const auto &card : cards.items()) {
    const auto counts = QString("%1 row capabilities · %2 class types")
        .arg(card["row_capabilities"].integer()).arg(card["class_types"].integer());
    auto *category = new QTreeWidgetItem(categories_, {text(card["label"]), {}, counts, {}});
    category->setData(0, Qt::UserRole, text(card["id"]));
    if (card.contains("reviewed_questions")) {
      QStringList questions;
      for (const auto &id : card["reviewed_questions"].items()) questions.append(text(id));
      category->setData(0, Qt::UserRole + 1, questions);
    }
    add_members(category, card);
    if (card["members_truncated"].flag())
      new QTreeWidgetItem(category, {QString("Showing %1 of %2 matching capabilities")
          .arg(card["members"].size()).arg(card["matching_members"].integer())});
    category->setExpanded(true);
  }

  const auto matches = report["matching_categories"].integer();
  const auto end = offset_ + static_cast<int>(cards.size());
  const auto total = QString("%1 categories · %2 distinct capabilities and class types")
      .arg(report["total_categories"].integer()).arg(report["distinct_subjects"].integer());
  const auto range = matches == 0 ? QString("No matching categories.")
      : QString("Showing %1–%2 of %3.").arg(offset_ + 1).arg(end).arg(matches);
  if (report["selection"].contains("request")) {
    summary_->setText(cards.size() ? "Suggested application categories"
                                   : "No application category suggestions.");
  } else {
    summary_->setText(total + "\n" + range);
    previous_->setEnabled(offset_ > 0);
    next_->setEnabled(end < matches && end <= 100000);
  }
  if (report["catalog_question_links"].text() == "quarantined") {
    diagnostic_->setText(QString("Feature links unassessed. %1")
        .arg(text(report["feature_links_diagnostic"])));
    diagnostic_->show();
  }
  const auto category_status = text(report["category_question_diagnostic"]);
  if (!category_status.isEmpty()) {
    select_questions_({});
    diagnostic_->setText(QString("Category questions unavailable. %1").arg(category_status));
    diagnostic_->show();
  } else if (report["category_question_scope"].text() == "consumer-fixture") {
    summary_->setText(summary_->text() + "\nCategory questions use test data.");
  }
}
} // namespace unllm::native::experiment

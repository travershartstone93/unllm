#pragma once

#include "unllm/symbolic/common.h"

#include <QDialog>
#include <QStringList>
#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

namespace unllm::native::experiment {
struct CatalogSource {
  QString package, pin, links, links_pin;
  QString category_questions = {}, category_questions_pin = {};
  bool rank_request = false;
  QString input_claim_authority = {}, input_claim_authority_pin = {};
};

class SpecCatalog : public QDialog {
public:
  SpecCatalog(Json registry, std::string registry_sha256,
              std::function<void(const QStringList &)> select_questions, QWidget *parent);
  void set_source(const CatalogSource &source);
  void open_for(const Json &guidance, const Json &request);

private:
  void load_page(int offset);
  void show_report(const Json &report);

  Json registry_, guidance_;
  std::string registry_sha256_;
  std::function<void(const QStringList &)> select_questions_;
  QString category_questions_, category_questions_pin_;
  QString input_claim_authority_, input_claim_authority_pin_;
  Json request_;
  bool rank_request_ = false;
  int offset_ = 0;

  QLineEdit *package_, *pin_, *links_, *links_pin_, *query_;
  QLabel *summary_, *diagnostic_;
  QTreeWidget *categories_;
  QPushButton *previous_, *next_, *use_category_, *browse_all_;
};
} // namespace unllm::native::experiment

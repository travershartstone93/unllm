#pragma once

#include "unllm/symbolic/common.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

namespace unllm::native::experiment {
struct CatalogSource {
  QString package, pin, links, links_pin;
};

class SpecCatalog : public QDialog {
public:
  SpecCatalog(Json registry, std::string registry_sha256, QWidget *parent);
  void set_source(const CatalogSource &source);
  void open_for(const Json &guidance);

private:
  void load_page(int offset);
  void show_report(const Json &report);

  Json registry_, guidance_;
  std::string registry_sha256_;
  int offset_ = 0;

  QLineEdit *package_, *pin_, *links_, *links_pin_, *query_;
  QLabel *summary_, *diagnostic_;
  QTreeWidget *categories_;
  QPushButton *previous_, *next_;
};
} // namespace unllm::native::experiment

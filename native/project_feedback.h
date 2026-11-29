#pragma once

#include "unllm/symbolic/common.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace unllm::native::experiment {

class ProjectFeedback : public QDialog {
public:
  ProjectFeedback(const QString &directory, QWidget *parent,
                  const std::string &expected_revision = {});

private:
  void refresh();
  void try_version();
  void accept_version();
  void decline_version();
  void report_error(const std::exception &error);

  std::filesystem::path root_;
  std::string revision_;
  QLabel *version_;
  QLabel *status_;
  QLineEdit *input_;
  QLineEdit *initial_result_;
  QSpinBox *output_limit_;
  QPlainTextEdit *output_;
  QPushButton *try_;
  QPushButton *yes_;
  QPushButton *no_;
};

} // namespace unllm::native::experiment

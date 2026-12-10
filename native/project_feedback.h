#pragma once

#include "unllm/symbolic/common.h"

#include <QDialog>

class QLabel;
class QComboBox;
class QFormLayout;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QSpinBox;

namespace unllm::native::experiment {

struct RevisionBuildSource {
  QString profile, pin, workspace;
};

class ProjectFeedback : public QDialog {
public:
  ProjectFeedback(const QString &directory, QWidget *parent,
                  const std::string &expected_revision = {}, const RevisionBuildSource &build = {});
  void reject() override;

private:
  void refresh();
  void try_version();
  void accept_version();
  void decline_version();
  void start_revision();
  void complete_revision(bool completed);
  void report_error(const std::exception &error);

  std::filesystem::path root_;
  std::string revision_;
  RevisionBuildSource build_;
  QString revision_job_;
  std::string build_request_, build_edit_;
  QLabel *version_;
  QLabel *status_;
  QLabel *satisfaction_;
  QFormLayout *reproduction_;
  QLineEdit *input_;
  QLineEdit *initial_result_;
  QSpinBox *output_limit_;
  QPlainTextEdit *output_;
  QPushButton *try_;
  QPushButton *yes_;
  QPushButton *no_;
  QPushButton *reload_;
  QWidget *revision_controls_;
  QComboBox *revision_requests_;
  QPushButton *revise_;
  QProcess *revision_process_;
};

} // namespace unllm::native::experiment

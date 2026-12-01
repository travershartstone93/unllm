#pragma once

#include "file_format_roles.h"
#include "goal_guidance.h"
#include "project_feedback.h"
#include "unllm/symbolic/common.h"

#include <QWidget>
#include <QStringList>
#include <thread>

class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QProcess;
class QStackedWidget;

namespace unllm::native::experiment {
class SpecCatalog;
struct CatalogSource;

class SpecBuilder : public QWidget {
public:
  explicit SpecBuilder(const std::string &registry_bytes, bool incremental_guidance = false);
  ~SpecBuilder() override;
  void open_draft(const QString &path);
  void open_request_text(const QString &path);
  void set_catalog_source(const CatalogSource &source);
  void set_format_proposals(bool enabled) { propose_formats_ = enabled; }
  void set_quick_start(bool enabled) { quick_start_ = enabled; }
  void set_review_project(const QString &directory);
  void set_delivery_source(const QString &profile, const QString &pin, const QString &workspace);
  void set_revision_source(const RevisionBuildSource &source);
  ApplicabilityCounts applicability_counts() const { return applicability_.counts(); }

private:
  void open_input(const QString &path, bool request_text);
  void discard_import_review();
  void start_import_review();
  void complete_import_review(std::size_t generation, DraftFormatRoles roles, const QString &error);
  void show_draft_text(const Json &draft);
  void show_draft(const Json &draft, bool answer_update = false);
  void show_file_options(const Json &draft);
  void suggest_file_questions(const QStringList &ids);
  void update_file_draft(bool select_profile);
  void reopen_file_review();
  void review_format_proposals();
  void review_file_source();
  void review_format_sources();
  void edit_typed_goal();
  void link_imported_field();
  void show_question(const Json &guidance, const Json &current_value = {});
  void update_actions();
  void begin_revision();
  void cancel_revision();
  void submit_answer(bool skip = false);
  void approve_draft();
  void save_draft();
  void export_goal();
  void build_approved_goal();
  void complete_delivery(bool completed);
  void present_review(const std::filesystem::path &project, const std::string &revision);
  bool can_export() const;
  bool delivery_supports_current_goal() const;
  void start_quick();
  void complete_quick(bool completed);
  void continue_in_guided();

  Json registry_;
  QuestionApplicability applicability_;
  Json decision_;
  Json guidance_;
  Json question_;
  Json source_review_;
  Json format_source_links_;
  Json imported_field_options_;
  Json format_proposals_;
  bool propose_formats_ = false;
  bool quick_start_ = false;
  enum class QuickPhase { guided, ready, running, offer, stopped };
  QuickPhase quick_phase_ = QuickPhase::guided;
  std::string revision_id_;
  QStringList suggested_questions_;
  QString review_project_;
  RevisionBuildSource revision_build_;
  QString delivery_profile_, delivery_pin_, delivery_workspace_, delivery_job_;
  bool scoped_eof_builder_ = false;
  std::string delivery_task_pin_;
  QProcess *delivery_process_;
  QProcess *quick_process_;
  QString quick_job_;
  std::string quick_request_pin_;

  enum class ImportReviewPhase { idle, pending, retry };
  ImportReviewPhase import_phase_ = ImportReviewPhase::idle;
  std::size_t import_generation_ = 0;
  std::string import_bytes_, reviewed_import_bytes_;
  DraftFormatRoles draft_format_roles_, import_seed_roles_;
  std::jthread import_worker_;

  SpecCatalog *catalog_;
  QLabel *file_;
  QPushButton *save_;
  QPushButton *review_project_button_;
  QPlainTextEdit *request_;
  QWidget *editor_mode_row_;
  QComboBox *editor_mode_;
  QGroupBox *question_panel_;
  QPlainTextEdit *typed_goal_;
  QPushButton *edit_typed_goal_;
  QPushButton *link_imported_field_;
  QLabel *quick_status_;
  QPushButton *quick_attempt_;
  QPushButton *continue_guided_;
  QPushButton *decline_guided_;
  QLabel *prompt_;
  QLabel *help_;
  QLabel *previous_;
  QPushButton *file_task_;
  QWidget *file_choices_;
  QComboBox *file_question_;
  QComboBox *file_source_;
  QPushButton *file_link_;
  QPushButton *reopen_sources_;
  QPushButton *review_formats_;
  QPushButton *review_source_;
  QStackedWidget *answers_;
  QComboBox *options_;
  QLineEdit *duration_;
  QLabel *unit_;
  QLineEdit *literal_;
  QPushButton *submit_;
  QPushButton *skip_;
  QPushButton *cancel_;
  QWidget *revision_controls_;
  QComboBox *revisions_;
  QPushButton *revise_;
  QPlainTextEdit *requirements_;
  QPlainTextEdit *blockers_;
  QLabel *status_;
  QPushButton *review_format_sources_;
  QPushButton *import_review_action_;
  QLabel *message_;
  QPushButton *approve_;
  QPushButton *export_;
  QPushButton *build_;
};
} // namespace unllm::native::experiment

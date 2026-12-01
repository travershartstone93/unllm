#include "spec_builder.h"

#include "file_format_proposals.h"
#include "file_run_review.h"
#include "guided_delivery_refusal.h"
#include "goal_citation_validation.h"
#include "goal_guidance.h"
#include "project_feedback.h"
#include "project_revision.h"
#include "semantic_task.h"
#include "spec_catalog.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QLockFile>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStringList>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <filesystem>
#include <map>
#include <set>

namespace unllm::native::experiment {
namespace {
QString text(const Json &value) { return QString::fromStdString(value.text()); }

QString explain_guided_refusal(const Json &task, const Json &checked, const Json &draft,
                               const std::filesystem::path &receipt) {
  const auto diagnosis = checked["diagnosis"];
  QStringList lines{"Delivery did not complete."};
  auto fields = diagnosis["unrecognized"];
  if (diagnosis["kind"].text() == "no_qualified_provider") {
    lines.append("The reviewed catalog has no qualified direct provider for this goal.");
    lines.append(QString("Direct lookup · %1 → %2")
                     .arg(text(task["input"]["port"]), text(task["output"]["port"])));
    fields = Json::array();
    for (const auto *name : {"role", "unit", "cardinality"})
      if (task["output"].contains(name))
        fields.push(Json::string("output." + std::string(name)));
  } else {
    lines.append("The catalog vocabulary does not recognize these confirmed fields.");
  }
  std::set<std::string> matched_sources;
  for (const auto &entry : fields.items()) {
    v5::check(entry.is_string(), "Invalid field in the checked refusal");
    const auto field = entry.text();
    const auto dot = field.find('.');
    v5::check(dot != field.npos, "Invalid field in the checked refusal");
    const auto side = field.substr(0, dot), name = field.substr(dot + 1);
    v5::check((side == "input" || side == "output") &&
                  (name == "role" || name == "unit" || name == "cardinality"),
              "Invalid field in the checked refusal");
    const auto value = required_text(task[side], name);
    lines.append(QString("%1 %2 · %3").arg(side == "output" ? "Output" : "Input",
                                           QString::fromStdString(name), QString::fromStdString(value)));
    for (const auto &decision : draft["decisions"].items()) {
      if (decision["status"].text() != "mapped") continue;
      for (const auto &binding : decision["bindings"].items()) {
        const auto path = binding["path"];
        if (path.is_array() && path.size() == 2 && path.at(0).text() == side &&
            path.at(1).text() == name && binding["value"].text() == value)
          matched_sources.insert(required_text(decision, "id"));
      }
    }
  }
  for (const auto &clause : draft["goal"]["requirements"].items())
    if (matched_sources.contains(clause["id"].text()))
      lines.append(QString("%1 · %2").arg(text(clause["id"]), text(clause["quote"])));
  lines.append("Saved gap receipt · " + QFile::decodeName(receipt.c_str()));
  return lines.join('\n');
}
QString display_value(const Json &value) {
  return QString::fromStdString(canonical(value));
}

void restore_keyboard_focus(QWidget *target) {
  if (!target || !target->isVisible() || !target->isEnabled()) return;
  target->window()->activateWindow();
  target->setFocus(Qt::OtherFocusReason);
}

QString choose_json_destination(QWidget *parent, const QString &title, const QString &suggestion) {
  const QPointer<QWidget> focused(parent->focusWidget());
  QString path;
  {
    QFileDialog dialog(parent, title, {}, "JSON files (*.json)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("json");
    dialog.selectFile(suggestion);
    if (dialog.exec() == QDialog::Accepted) path = dialog.selectedFiles().value(0);
  }
  restore_keyboard_focus(focused);
  return path;
}

enum class OutputKind { draft, goal };

void write_json(const QString &path, const Json &value, OutputKind kind) {
  const auto bytes = canonical(value) + '\n';
  if (bytes.size() > draft_file_limit) throw ResourceLimit("JSON exceeds the file size budget");
  const QFileInfo destination(path);
  QLockFile lock(destination.absoluteFilePath() + ".lock");
  if (!lock.tryLock()) throw Unsupported("Could not lock the destination.");
  if (destination.exists()) {
    if (!destination.isFile()) throw Unsupported("Choose a regular JSON file.");
    const auto existing = Json::parse(read_file(QFile::encodeName(path).toStdString(), draft_file_limit));
    const bool is_draft = existing["schema"].text() == application_draft_schema;
    if (kind == OutputKind::draft && !is_draft)
      throw Unsupported("Choose a new file or an existing typed draft.");
    if (kind == OutputKind::goal && is_draft)
      throw Unsupported("The selected file is a typed draft. Choose a separate goal file.");
  }
  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly) ||
      file.write(bytes.data(), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) ||
      !file.commit())
    throw Unsupported(file.errorString().toStdString());
}

Json submit_approval(const Json &decision) {
  auto approval = Json::object();
  approval.set("review_sha256", decision["review_sha256"]);
  approval.set("approve", Json::boolean(true));
  return decide_draft(decision["review"]["draft"], [&approval] { return approval; });
}

QLabel *plain_label(const char *name, const QString &value = {}) {
  auto *label = new QLabel(value);
  label->setObjectName(name);
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}

QPushButton *button(const char *name, const QString &label) {
  auto *control = new QPushButton(label);
  control->setObjectName(name);
  return control;
}

QPlainTextEdit *readout(const char *name, const QString &label) {
  auto *control = new QPlainTextEdit;
  control->setObjectName(name);
  control->setAccessibleName(label);
  control->setReadOnly(true);
  return control;
}

QString guidance_message(const Json &guidance) {
  const auto status = guidance["status"].text();
  if (status == "multiple_questions")
    return "The draft has several applicable questions. The backend requires a single question.";
  if (status == "question_inapplicable")
    return QString("The question %1 is unavailable for this draft.").arg(text(guidance["reason"]));
  if (status == "inconsistent_branch")
    return "The draft contains inconsistent conditional answers.";
  if (status == "revision_inapplicable")
    return "This answer cannot be revised for the current draft.";
  if (status == "no_question")
    return "No guided question is available.";
  return "Open a typed draft to see its next question.";
}

QString binding_text(const Json &binding) {
  QStringList path;
  for (const auto &key : binding["path"].items())
    path.append(text(key));
  return path.join('.') + " = " + display_value(binding["value"]);
}

QString requirements_text(const Json &draft) {
  std::map<std::string, Json> decisions;
  for (const auto &decision : draft["decisions"].items())
    decisions.emplace(decision["id"].text(), decision);
  QStringList rows;
  for (const auto *list : {"requirements", "derived"}) {
    for (const auto &requirement : draft["goal"][list].items()) {
      auto found = decisions.find(requirement["id"].text());
      const auto decision = found == decisions.end() ? Json{} : found->second;
      auto status = text(decision["status"]);
      if (status.isEmpty()) status = "unassessed";
      QStringList lines{QString("%1  [%2]  %3").arg(
          text(requirement["id"]), status, text(requirement["text"]))};
      if (decision.contains("reason"))
        lines.append(text(decision["reason"]));
      if (decision.contains("amendment")) {
        const auto amendment = decision["amendment"];
        lines.append(QString("EOF policy amendment · %1 → %2").arg(
            text(amendment["original"]), text(amendment["replacement"])));
        lines.append("Original source · " + text(amendment["source_quote"]));
      }
      for (const auto &binding : decision["bindings"].items())
        lines.append(binding_text(binding));
      if (decision.contains("previous_answer"))
        lines.append(QString("Previous answer  %1").arg(
            display_value(decision["previous_answer"]["value"])));
      rows.append(lines.join('\n'));
    }
  }
  for (const auto &assumption : draft["assumptions"].items())
    rows.append(QString("Assumption  %1\n%2").arg(binding_text(assumption), text(assumption["reason"])));
  return rows.join("\n\n");
}
} // namespace

SpecBuilder::SpecBuilder(const std::string &registry_bytes, bool incremental_guidance)
    : registry_(Json::parse(registry_bytes)),
      applicability_(incremental_guidance),
      delivery_process_(new QProcess(this)),
      quick_process_(new QProcess(this)),
      catalog_(new SpecCatalog(registry_, sha256(registry_bytes),
          [this](const QStringList &ids) { suggest_file_questions(ids); }, this)) {
  setWindowTitle("Interactive Specification Builder");
  resize(760, 690);
  auto *layout = new QVBoxLayout(this);
  auto *file_row = new QHBoxLayout;
  auto *open = button("openDraft", "&Open draft…");
  save_ = button("saveDraft", "&Save draft as…");
  save_->setToolTip("Save the typed draft and its submitted answers.");
  auto *browse = button("browseCatalog", "&Browse catalog…");
  review_project_button_ = button("reviewProject", "Review delivered &version…");
  review_project_button_->hide();
  file_ = plain_label("draftFile", "No draft open");
  file_row->addWidget(open);
  file_row->addWidget(save_);
  file_row->addWidget(file_, 1);
  file_row->addWidget(browse);
  file_row->addWidget(review_project_button_);
  layout->addLayout(file_row);

  auto *request_group = new QGroupBox("Original request");
  auto *request_layout = new QVBoxLayout(request_group);
  request_ = readout("request", "Original request");
  request_->setMaximumHeight(92);
  request_layout->addWidget(request_);
  auto *quick_actions = new QHBoxLayout;
  quick_attempt_ = button("quickAttempt", "Try &Quick");
  continue_guided_ = button("continueInGuided", "Continue in &Guided");
  decline_guided_ = button("declineGuided", "&Decline");
  for (auto *action : {quick_attempt_, continue_guided_, decline_guided_}) {
    action->hide();
    quick_actions->addWidget(action);
  }
  quick_actions->addStretch();
  request_layout->addLayout(quick_actions);
  quick_status_ = plain_label("quickStatus");
  quick_status_->setWordWrap(true);
  quick_status_->hide();
  request_layout->addWidget(quick_status_);
  layout->addWidget(request_group);

  editor_mode_row_ = new QWidget;
  auto *editor_mode_layout = new QHBoxLayout(editor_mode_row_);
  editor_mode_layout->setContentsMargins(0, 0, 0, 0);
  auto *editor_mode_label = plain_label("draftEditorModeLabel", "Editing &mode");
  editor_mode_ = new QComboBox;
  editor_mode_->setObjectName("draftEditorMode");
  editor_mode_->setAccessibleName("Draft editing mode");
  editor_mode_->addItem("Guided", false);
  editor_mode_->addItem("Expert", true);
  editor_mode_label->setBuddy(editor_mode_);
  editor_mode_layout->addWidget(editor_mode_label);
  editor_mode_layout->addWidget(editor_mode_);
  editor_mode_layout->addStretch();
  layout->addWidget(editor_mode_row_);

  auto *question_group = new QGroupBox("Guided question");
  question_panel_ = question_group;
  auto *question_layout = new QVBoxLayout(question_group);
  typed_goal_ = readout("expertTypedGoal", "Current typed goal");
  typed_goal_->setMaximumHeight(120);
  question_layout->addWidget(typed_goal_);
  edit_typed_goal_ = button("editTypedGoal", "Edit formal goal…");
  question_layout->addWidget(edit_typed_goal_);
  link_imported_field_ = button("linkImportedField", "Link an imported field…");
  question_layout->addWidget(link_imported_field_);
  prompt_ = plain_label("questionPrompt");
  help_ = plain_label("questionHelp");
  previous_ = plain_label("previousAnswer");
  question_layout->addWidget(prompt_);
  question_layout->addWidget(help_);
  question_layout->addWidget(previous_);
  file_task_ = button("selectFileTask", "Choose file-to-file task");
  file_task_->hide();
  question_layout->addWidget(file_task_);
  file_choices_ = new QWidget;
  auto *file_choices_layout = new QHBoxLayout(file_choices_);
  file_choices_layout->setContentsMargins(0, 0, 0, 0);
  file_question_ = new QComboBox;
  file_question_->setObjectName("fileFieldChoice");
  file_question_->setAccessibleName("File field");
  file_question_->setPlaceholderText("Choose a file field");
  file_source_ = new QComboBox;
  file_source_->setObjectName("fileSourceChoice");
  file_source_->setAccessibleName("Cited source requirement");
  file_source_->setPlaceholderText("Choose its source");
  for (auto *choice : {file_question_, file_source_}) {
    choice->setMinimumContentsLength(16);
    choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    file_choices_layout->addWidget(choice, 1);
  }
  file_link_ = button("askFileQuestion", "Ask about this field");
  file_choices_layout->addWidget(file_link_);
  question_layout->addWidget(file_choices_);
  reopen_sources_ = button("reopenFileSources", "Review file clauses separately");
  reopen_sources_->hide();
  question_layout->addWidget(reopen_sources_);
  review_formats_ = button("reviewFileFormats", "Review suggested file formats…");
  review_formats_->hide();
  question_layout->addWidget(review_formats_);
  review_source_ = button("reviewSourceClause", "Review source clause…");
  question_layout->addWidget(review_source_);
  answers_ = new QStackedWidget;
  options_ = new QComboBox;
  options_->setObjectName("answerOptions");
  options_->setPlaceholderText("Select an answer");
  answers_->addWidget(options_);

  auto *duration_row = new QWidget;
  auto *duration_layout = new QHBoxLayout(duration_row);
  duration_layout->setContentsMargins(0, 0, 0, 0);
  duration_ = new QLineEdit;
  duration_->setObjectName("durationAnswer");
  duration_row->setFocusProxy(duration_);
  unit_ = plain_label("answerUnit");
  duration_layout->addWidget(duration_);
  duration_layout->addWidget(unit_);
  answers_->addWidget(duration_row);

  literal_ = new QLineEdit;
  literal_->setObjectName("literalAnswer");
  answers_->addWidget(literal_);
  question_layout->addWidget(answers_);

  auto *answer_actions = new QHBoxLayout;
  submit_ = button("submitAnswer", "&Submit answer");
  skip_ = button("skipFileAnswer", "Skip answer");
  cancel_ = button("cancelRevision", "Cancel revision");
  answer_actions->addWidget(submit_);
  answer_actions->addWidget(skip_);
  answer_actions->addWidget(cancel_);
  answer_actions->addStretch();
  question_layout->addLayout(answer_actions);

  revision_controls_ = new QWidget;
  auto *revision_layout = new QHBoxLayout(revision_controls_);
  revision_layout->setContentsMargins(0, 0, 0, 0);
  revisions_ = new QComboBox;
  revisions_->setObjectName("revisionChoices");
  revisions_->setAccessibleName("Previously answered question");
  revisions_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  revise_ = button("reviseAnswer", "&Revise answer");
  revision_layout->addWidget(revisions_, 1);
  revision_layout->addWidget(revise_);
  question_layout->addWidget(revision_controls_);
  layout->addWidget(question_group);

  auto *review_group = new QGroupBox("Requirements and approval");
  auto *review_layout = new QVBoxLayout(review_group);
  requirements_ = readout("requirements", "Requirements");
  blockers_ = readout("approvalBlockers", "Approval blockers");
  blockers_->setMaximumHeight(92);
  blockers_->hide();
  review_layout->addWidget(requirements_, 1);
  review_layout->addWidget(blockers_);
  auto *approval_row = new QHBoxLayout;
  status_ = plain_label("approvalStatus", "Open a draft to review it.");
  review_format_sources_ = button("reviewFormatSources", "Review format sources…");
  review_format_sources_->hide();
  import_review_action_ = button("importReviewAction", "Cancel review");
  import_review_action_->hide();
  approve_ = button("approveDraft", "&Approve draft");
  export_ = button("exportGoal", "&Export goal…");
  build_ = button("buildVerifiedGoal", "Build and &verify");
  build_->hide();
  approval_row->addWidget(status_, 1);
  approval_row->addWidget(import_review_action_);
  approval_row->addWidget(review_format_sources_);
  approval_row->addWidget(approve_);
  approval_row->addWidget(export_);
  approval_row->addWidget(build_);
  review_layout->addLayout(approval_row);
  layout->addWidget(review_group, 1);

  message_ = plain_label("message");
  message_->hide();
  layout->addWidget(message_);

  connect(open, &QPushButton::clicked, this, [this] {
    const auto path = QFileDialog::getOpenFileName(this, "Open typed draft", {}, "JSON drafts (*.json)");
    if (!path.isEmpty()) open_draft(path);
  });
  connect(browse, &QPushButton::clicked, this, [this] {
    catalog_->open_for(question_, decision_["review"]["draft"]["request"]);
  });
  connect(review_project_button_, &QPushButton::clicked, this, [this] {
    try {
      ProjectFeedback dialog(review_project_, this, {}, revision_build_);
      dialog.exec();
    } catch (const std::exception &error) {
      message_->setText(QString("Could not review project.\n%1").arg(QString::fromUtf8(error.what())));
      message_->show();
    }
  });
  connect(save_, &QPushButton::clicked, this, &SpecBuilder::save_draft);
  connect(submit_, &QPushButton::clicked, this, [this] { submit_answer(); });
  connect(skip_, &QPushButton::clicked, this, [this] { submit_answer(true); });
  connect(file_task_, &QPushButton::clicked, this, [this] { update_file_draft(true); });
  connect(file_link_, &QPushButton::clicked, this, [this] { update_file_draft(false); });
  connect(reopen_sources_, &QPushButton::clicked, this, &SpecBuilder::reopen_file_review);
  connect(review_formats_, &QPushButton::clicked, this, &SpecBuilder::review_format_proposals);
  connect(review_source_, &QPushButton::clicked, this, &SpecBuilder::review_file_source);
  connect(review_format_sources_, &QPushButton::clicked, this, &SpecBuilder::review_format_sources);
  connect(editor_mode_, &QComboBox::currentIndexChanged, this, &SpecBuilder::update_actions);
  connect(edit_typed_goal_, &QPushButton::clicked, this, &SpecBuilder::edit_typed_goal);
  connect(link_imported_field_, &QPushButton::clicked, this, &SpecBuilder::link_imported_field);
  for (auto *choice : {file_question_, file_source_})
    connect(choice, &QComboBox::currentIndexChanged, this, [this] { update_actions(); });
  connect(revise_, &QPushButton::clicked, this, &SpecBuilder::begin_revision);
  connect(cancel_, &QPushButton::clicked, this, &SpecBuilder::cancel_revision);
  connect(approve_, &QPushButton::clicked, this, &SpecBuilder::approve_draft);
  connect(import_review_action_, &QPushButton::clicked, this, [this] {
    if (import_phase_ == ImportReviewPhase::pending) {
      ++import_generation_;
      import_worker_.request_stop();
      import_phase_ = ImportReviewPhase::retry;
      status_->setText("Review cancelled");
    } else if (import_phase_ == ImportReviewPhase::retry) {
      import_phase_ = ImportReviewPhase::pending;
      status_->setText("Review pending");
      message_->hide();
      start_import_review();
    }
    update_actions();
  });
  connect(export_, &QPushButton::clicked, this, &SpecBuilder::export_goal);
  connect(build_, &QPushButton::clicked, this, &SpecBuilder::build_approved_goal);
  connect(delivery_process_, &QProcess::finished, this, [this](int exit, QProcess::ExitStatus status) {
    complete_delivery(exit == 0 && status == QProcess::NormalExit);
  });
  connect(delivery_process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) complete_delivery(false);
  });
  connect(quick_attempt_, &QPushButton::clicked, this, &SpecBuilder::start_quick);
  connect(continue_guided_, &QPushButton::clicked, this, &SpecBuilder::continue_in_guided);
  connect(decline_guided_, &QPushButton::clicked, this, [this] {
    if (quick_phase_ != QuickPhase::offer) return;
    quick_phase_ = QuickPhase::stopped;
    quick_status_->setText(quick_status_->text() + "\nGuided review declined.");
    update_actions();
  });
  connect(quick_process_, &QProcess::finished, this, [this](int exit, QProcess::ExitStatus status) {
    complete_quick(exit == 0 && status == QProcess::NormalExit);
  });
  connect(quick_process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) complete_quick(false);
  });
  connect(options_, &QComboBox::currentIndexChanged, this, [this] { update_actions(); });
  connect(duration_, &QLineEdit::textChanged, this, [this] { update_actions(); });
  show_question({});
}

SpecBuilder::~SpecBuilder() {
  if (import_worker_.joinable()) {
    import_worker_.request_stop();
    import_worker_.join();
  }
}

void SpecBuilder::set_catalog_source(const CatalogSource &source) {
  catalog_->set_source(source);
}

void SpecBuilder::set_review_project(const QString &directory) {
  review_project_ = directory;
  review_project_button_->setVisible(!directory.isEmpty());
}

void SpecBuilder::set_revision_source(const RevisionBuildSource &source) {
  revision_build_ = source;
}

void SpecBuilder::set_delivery_source(const QString &profile, const QString &pin,
                                      const QString &workspace) {
  delivery_profile_ = profile;
  delivery_pin_ = pin;
  delivery_workspace_ = workspace;
  scoped_eof_builder_ = false;
  if (!profile.isEmpty()) {
    try {
      // The isolated scoped EOF trial authorizes the verified native builder.
      constexpr auto scoped_builder_pin =
          "aa1c97644f02f6689034f443cba74de6a49be6dc8212ea1f75a6bb4b976f0df6";
      const auto delivery = v5::pinned_json(profile.toStdString(), pin.toStdString());
      const auto bridge = v5::pinned_json(required_text(delivery["bridge"], "path"),
                                         required_text(delivery["bridge"], "sha256"));
      scoped_eof_builder_ = bridge["builder_sha256"].text() == scoped_builder_pin &&
          v5::sha256(v5::read_file(required_text(bridge, "builder"))) == scoped_builder_pin;
    } catch (const std::exception &) {
      // Ordinary delivery still reports its normal profile diagnostic.
    }
  }
  build_->setVisible(!profile.isEmpty());
  const auto current = decision_["review"]["draft"];
  if (current.null()) update_actions();
  else show_draft(current);
}

void SpecBuilder::open_draft(const QString &path) {
  open_input(path, false);
}

void SpecBuilder::open_request_text(const QString &path) {
  open_input(path, true);
}

void SpecBuilder::open_input(const QString &path, bool request_text) {
  try {
    const auto bytes = read_file(QFile::encodeName(path).toStdString(),
                                 request_text ? goal_request_byte_limit : draft_file_limit);
    const auto draft = request_text ? draft_from_request(bytes) : Json::parse(bytes);
    suggested_questions_.clear();
    if (!request_text && ace_format_roles_enabled()) {
      discard_import_review();
      quick_phase_ = QuickPhase::guided;
      quick_status_->hide();
      message_->hide();
      if (bytes == reviewed_import_bytes_) import_seed_roles_ = draft_format_roles_;
      draft_format_roles_.clear();
      reviewed_import_bytes_.clear();
      import_bytes_ = bytes;
      import_phase_ = ImportReviewPhase::pending;
      decision_ = guidance_ = source_review_ = imported_field_options_ = format_proposals_ = Json{};
      revision_id_.clear();
      blockers_->clear();
      blockers_->hide();
      show_draft_text(draft);
      show_question({});
      status_->setText("Review pending");
      start_import_review();
    } else {
      show_draft(draft);
      discard_import_review();
      draft_format_roles_.clear();
      reviewed_import_bytes_.clear();
      quick_phase_ = quick_start_ && request_text ? QuickPhase::ready : QuickPhase::guided;
      quick_status_->hide();
      message_->hide();
    }
    update_actions();
    file_->setText(QFileInfo(path).fileName());
    file_->setToolTip(path);
  } catch (const std::exception &error) {
    message_->setText(QString(request_text ? "Could not open request.\n%1" : "Could not open draft.\n%1")
                          .arg(QString::fromUtf8(error.what())));
    message_->show();
  }
}

void SpecBuilder::discard_import_review() {
  ++import_generation_;
  import_worker_.request_stop();
  import_phase_ = ImportReviewPhase::idle;
  import_bytes_.clear();
  import_seed_roles_.clear();
}

void SpecBuilder::start_import_review() try {
  // At most one worker and one pending import. On a switch, finish cancelling
  // the old parser before starting the newest import.
  if (import_worker_.joinable()) return;
  const auto generation = import_generation_;
  import_worker_ = std::jthread([this, generation, bytes = import_bytes_,
                                roles = std::move(import_seed_roles_)](std::stop_token stop) mutable {
    QString error;
    try {
      DraftFormatRoleScope review(roles, stop);
      (void)decide_draft(Json::parse(bytes));
    } catch (const std::exception &failure) {
      error = QString::fromUtf8(failure.what());
    }
    QMetaObject::invokeMethod(this, [this, generation, roles = std::move(roles), error]() mutable {
      complete_import_review(generation, std::move(roles), error);
    }, Qt::QueuedConnection);
  });
} catch (const std::exception &failure) {
  import_phase_ = ImportReviewPhase::retry;
  status_->setText("Review could not start");
  message_->setText(QString::fromUtf8(failure.what()));
  message_->show();
  update_actions();
}

void SpecBuilder::complete_import_review(std::size_t generation, DraftFormatRoles roles,
                                         const QString &error) {
  import_worker_.join();
  if (import_phase_ != ImportReviewPhase::pending) return;
  if (generation != import_generation_) {
    start_import_review();
    return;
  }
  try {
    if (!error.isEmpty()) throw Unsupported(error.toStdString());
    draft_format_roles_ = std::move(roles);
    show_draft(Json::parse(import_bytes_));
    reviewed_import_bytes_ = std::move(import_bytes_);
    import_phase_ = ImportReviewPhase::idle;
  } catch (const std::exception &failure) {
    decision_ = Json{};
    draft_format_roles_.clear();
    import_phase_ = ImportReviewPhase::retry;
    status_->setText("Review failed");
    message_->setText(QString::fromUtf8(failure.what()));
    message_->show();
  }
  update_actions();
}

void SpecBuilder::show_draft_text(const Json &draft) {
  request_->setPlainText(text(draft["request"]));
  const auto goal = draft["native_goal"];
  typed_goal_->setPlainText(goal.null() ? QString{} : display_value(goal));
  requirements_->setPlainText(requirements_text(draft));
}

void SpecBuilder::show_draft(const Json &draft, bool answer_update) {
  DraftFormatRoleScope roles(draft_format_roles_);
  auto decision = decide_draft(draft);
  const auto review = decision["review"];
  applicability_.set_goal(draft["native_goal"], answer_update);
  try {
    guidance_ = guide_draft(registry_, draft, {}, {}, &applicability_);
  } catch (...) {
    applicability_.set_goal(decision_["review"]["draft"]["native_goal"]);
    throw;
  }
  decision_ = std::move(decision);
  source_review_ = file_source_review_options(review);
  format_source_links_ = file_format_source_links(review);
  imported_field_options_ = imported_file_field_options(registry_, review);
  if (propose_formats_) format_proposals_ = file_format_proposals(registry_, draft);
  revision_id_.clear();
  show_draft_text(draft);

  QStringList issues;
  for (const auto &issue : review["blockers"].items()) {
    auto kind = text(issue["kind"]);
    kind.replace('_', ' ');
    issues.append(kind + "  ·  " + text(issue["detail"]));
  }
  if (!delivery_supports_current_goal())
    issues.append("Scoped EOF requires the pinned delimiter-history builder.");
  blockers_->setPlainText(issues.join('\n'));
  blockers_->setVisible(!issues.empty());

  revisions_->clear();
  std::set<std::string> seen;
  for (const auto &entry : draft["decisions"].items()) {
    const auto id = entry["origin"]["question_id"].text();
    if (id.empty() || !seen.insert(id).second) continue;
    const auto revision = guide_draft(registry_, draft, {}, id, &applicability_);
    if (revision["status"].text() != "question") continue;
    const auto question = revision["question"];
    revisions_->addItem(QString("%1  ·  %2").arg(text(question["obligation_id"]),
        text(question["descriptor"]["prompt"])), QString::fromStdString(id));
  }

  const auto status = decision_["status"].text();
  status_->setText(status == "blocked" || !delivery_supports_current_goal()
                       ? "Approval blocked" : "Ready for approval");
  show_file_options(draft);
  show_question(guidance_);
}

void SpecBuilder::show_file_options(const Json &draft) {
  const auto choices = file_goal_options(registry_, draft, &applicability_);
  file_task_->setVisible(choices["can_select"].flag());
  file_question_->clear();
  file_source_->clear();
  if (!choices["fields"].size()) return;
  const auto fields = choices["fields"].items();
  for (const auto &field : fields)
    if (suggested_questions_.contains(text(field["id"])))
      file_question_->addItem("Suggested · " + text(field["prompt"]), text(field["id"]));
  for (const auto &field : fields)
    if (!suggested_questions_.contains(text(field["id"])))
      file_question_->addItem(text(field["prompt"]), text(field["id"]));
  for (const auto &source : draft["goal"]["requirements"].items()) {
    const auto id = text(source["id"]);
    file_source_->addItem(id + "  " + text(source["quote"]), id);
  }
  file_question_->setCurrentIndex(-1);
  file_source_->setCurrentIndex(-1);
}

void SpecBuilder::suggest_file_questions(const QStringList &ids) {
  if (ids == suggested_questions_) return;
  suggested_questions_ = ids;
  if (import_phase_ != ImportReviewPhase::idle) return;
  const auto field = file_question_->currentData(), source = file_source_->currentData();
  show_file_options(decision_["review"]["draft"]);
  file_question_->setCurrentIndex(file_question_->findData(field));
  file_source_->setCurrentIndex(file_source_->findData(source));
  update_actions();
}

void SpecBuilder::update_file_draft(bool select_profile) {
  try {
    DraftFormatRoleScope roles(draft_format_roles_);
    const auto current = decision_["review"]["draft"];
    const auto draft = select_profile
        ? select_file_goal(registry_, current)
        : link_file_question(registry_, current,
                             file_question_->currentData().toString().toStdString(),
                             file_source_->currentData().toString().toStdString());
    show_draft(draft);
    message_->hide();
  } catch (const std::exception &error) {
    message_->setText(QString::fromUtf8(error.what()));
    message_->show();
  }
}

void SpecBuilder::reopen_file_review() try {
  DraftFormatRoleScope roles(draft_format_roles_);
  show_draft(reopen_file_sources(decision_["review"]["draft"]));
  message_->hide();
} catch (const std::exception &error) {
  message_->setText(QString::fromUtf8(error.what()));
  message_->show();
}

void SpecBuilder::review_format_proposals() try {
  const auto proposals = format_proposals_;
  const auto current = decision_["review_sha256"].text();
  QDialog dialog(this);
  dialog.setObjectName("fileFormatDialog");
  dialog.setWindowTitle("Suggested file formats");
  auto *layout = new QVBoxLayout(&dialog);
  std::vector<QComboBox *> values;
  for (const auto &proposal : proposals.items()) {
    auto *label = plain_label("formatEvidence", text(proposal["prompt"]) + "\n" +
                             text(proposal["source_quote"]));
    label->setWordWrap(true);
    layout->addWidget(label);
    auto *choice = new QComboBox;
    choice->setObjectName("fileFormatSelection");
    choice->setAccessibleName(text(proposal["prompt"]));
    choice->setProperty("proposal", QString::fromStdString(canonical(proposal)));
    choice->addItem("Leave this field open");
    for (const auto &option : proposal["options"].items()) {
      const auto value = text(option["value"]);
      const auto suggested = value == text(proposal["value"]);
      choice->addItem(text(option["label"]) + (suggested ? " (suggested)" : ""), value);
    }
    layout->addWidget(choice);
    values.push_back(choice);
  }
  auto *use = button("useSuggestedFormats", "Select suggested formats");
  layout->addWidget(use);
  connect(use, &QPushButton::clicked, &dialog, [&] {
    for (std::size_t i = 0; i < values.size(); ++i)
      values[i]->setCurrentIndex(values[i]->findData(text(proposals.at(i)["value"])));
  });
  auto *actions = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
  auto *apply = actions->button(QDialogButtonBox::Apply);
  apply->setObjectName("applySelectedFormats");
  connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
  connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  layout->addWidget(actions);
  if (dialog.exec() != QDialog::Accepted) return;
  if (decision_["review_sha256"].text() != current)
    throw Unsupported("The draft changed while reviewing file formats");
  DraftFormatRoleScope roles(draft_format_roles_);
  auto selections = Json::array();
  for (std::size_t i = 0; i < values.size(); ++i) {
    auto selection = Json::object();
    selection.set("question_id", proposals.at(i)["question_id"]);
    const auto value = values[i]->currentData();
    selection.set("value", value.isValid() ? Json::string(value.toString().toStdString()) : Json{});
    selections.push(selection);
  }
  show_draft(review_file_formats(registry_, decision_["review"]["draft"], selections));
  message_->hide();
} catch (const std::exception &error) {
  message_->setText(QString::fromUtf8(error.what()));
  message_->show();
}

void SpecBuilder::review_file_source() {
  const auto clauses = source_review_["sources"];
  const auto reviewed = source_review_["facts"];
  const auto review_pin = decision_["review_sha256"].text();
  QDialog dialog(this);
  dialog.setObjectName("sourceReviewDialog");
  dialog.setWindowTitle("Review source clause");
  dialog.resize(540, 420);
  auto *layout = new QVBoxLayout(&dialog);
  auto *source = new QComboBox;
  source->setObjectName("reviewSourceChoice");
  source->setAccessibleName("Cited source clause");
  source->setPlaceholderText("Choose a source clause");
  source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  source->setMinimumContentsLength(24);
  for (const auto &clause : clauses.items())
    source->addItem(text(clause["id"]) + "  " + text(clause["quote"]), text(clause["id"]));
  source->setCurrentIndex(-1);
  layout->addWidget(source);
  auto *quote = plain_label("reviewSourceQuote");
  layout->addWidget(quote);
  auto *instruction = plain_label("reviewSourceInstruction", "Select the facts that cover the whole clause.");
  layout->addWidget(instruction);
  auto *facts = new QListWidget;
  facts->setObjectName("reviewSourceFacts");
  facts->setAccessibleName("File facts");
  layout->addWidget(facts, 1);
  for (const auto &fact : reviewed.items()) {
    auto *item = new QListWidgetItem(binding_text(fact), facts);
    item->setData(Qt::UserRole, QString::fromStdString(canonical(fact["path"])));
    item->setCheckState(Qt::Unchecked);
  }
  auto *actions = new QDialogButtonBox;
  auto *confirm = actions->addButton("Confirm coverage", QDialogButtonBox::AcceptRole);
  confirm->setObjectName("confirmSourceCoverage");
  auto *amend = actions->addButton("Record EOF amendment", QDialogButtonBox::ActionRole);
  amend->setObjectName("amendRunEof");
  amend->setAutoDefault(false);
  auto *leave = actions->addButton("Leave unresolved", QDialogButtonBox::RejectRole);
  leave->setObjectName("leaveSourceUnresolved");
  layout->addWidget(actions);
  const auto update = [=] {
    bool substantive = false;
    std::set<std::string> paths;
    for (int i = 0; i < facts->count(); ++i) {
      const auto *item = facts->item(i);
      if (item->isHidden() || item->checkState() != Qt::Checked) continue;
      auto path = item->data(Qt::UserRole).toString().toStdString();
      substantive |= path != R"(["version"])";
      paths.insert(std::move(path));
    }
    const auto clause = source->currentIndex() < 0 ? Json{} : clauses.at(source->currentIndex());
    const auto conflict = clause["run_amendment"];
    const auto scope = clause["required_run_policy_path"];
    confirm->setEnabled(source->currentIndex() >= 0 && substantive && conflict.null() &&
                        !clause["run_action_unverified"].flag() &&
                        (scope.null() || paths.contains(canonical(scope))));
    amend->setVisible(!conflict.null());
    amend->setEnabled(!conflict.null() && covers_run_amendment(conflict, paths));
  };
  connect(facts, &QListWidget::itemChanged, &dialog, update);
  connect(source, &QComboBox::currentIndexChanged, &dialog, [=, this](int index) {
    DraftFormatRoleScope roles(draft_format_roles_);
    const auto clause = index < 0 ? Json{} : clauses.at(index);
    const auto source_text = clause["quote"].text();
    const bool correcting = clause["correct_format"].flag();
    quote->setText(QString::fromStdString(source_text));
    const auto conflict = clause["run_amendment"];
    const auto scope = clause["required_run_policy_path"];
    if (clause["run_action_unverified"].flag())
      instruction->setText("The requested EOF action is unresolved for this delimiter condition.");
    else if (!scope.null())
      instruction->setText(canonical(scope) == after_delimiter_eof_path
          ? "Confirm the separate EOF rule for input with at least one delimiter."
          : "Confirm the separate EOF rule for input without a delimiter.");
    else if (!conflict.null())
      instruction->setText(QString("The cited clause requires %1. Your EOF answer is %2. "
                                   "Revise the answer or explicitly amend this clause.")
                               .arg(text(conflict["original"]), text(conflict["replacement"])));
    else
      instruction->setText(correcting ? "Select the corrected format. Other reviewed facts are retained."
                                     : "Select the facts that cover the whole clause.");
    for (int i = 0; i < facts->count(); ++i) {
      auto *item = facts->item(i);
      const auto key = item->data(Qt::UserRole).toString().toStdString();
      item->setCheckState(Qt::Unchecked);
      item->setHidden((correcting && key != R"(["input_type"])" && key != R"(["output_type"])") ||
                      file_format_source_conflicts(source_text, Json::parse(key)));
    }
    update();
  });
  connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  constexpr int record_amendment = QDialog::Accepted + 1;
  connect(amend, &QPushButton::clicked, &dialog, [&] { dialog.done(record_amendment); });
  update();
  const int outcome = dialog.exec();
  if (outcome != QDialog::Accepted && outcome != record_amendment) return;
  try {
    if (decision_["review_sha256"].text() != review_pin)
      throw Unsupported("The draft changed while reviewing this clause.");
    DraftFormatRoleScope roles(draft_format_roles_);
    auto paths = Json::array();
    for (int i = 0; i < facts->count(); ++i) {
      const auto *item = facts->item(i);
      if (!item->isHidden() && item->checkState() == Qt::Checked)
        paths.push(Json::parse(item->data(Qt::UserRole).toString().toStdString()));
    }
    const auto amendment = outcome == record_amendment
        ? clauses.at(source->currentIndex())["run_amendment"] : Json{};
    const auto draft = confirm_file_source(decision_["review"]["draft"],
        source->currentData().toString().toStdString(), paths, amendment);
    show_draft(draft);
    message_->hide();
  } catch (const std::exception &error) {
    message_->setText(QString::fromUtf8(error.what()));
    message_->show();
  }
}

void SpecBuilder::review_format_sources() {
  const auto review_pin = decision_["review_sha256"].text();
  QDialog dialog(this);
  dialog.setObjectName("formatSourceReviewDialog");
  dialog.setWindowTitle("Review format sources");
  dialog.resize(640, 320);
  auto *layout = new QVBoxLayout(&dialog);
  std::map<std::string, QComboBox *> selectors;
  for (const auto *field : {"input_type", "output_type"}) {
    const auto link = format_source_links_[field];
    if (link.null()) continue;
    const auto name = QString::fromLatin1(field);
    const auto role = name == "input_type" ? "Input format" : "Output format";
    auto *group = new QGroupBox(QString("%1 · %2").arg(role, text(link["binding"]["value"])));
    auto *row = new QVBoxLayout(group);
    auto *source = new QComboBox;
    source->setObjectName(name + "Source");
    source->setAccessibleName(QString(role) + " source");
    const auto choices = link["choices"];
    for (const auto &choice : choices.items())
      source->addItem(text(choice["id"]), text(choice["id"]));
    source->setCurrentIndex(source->findData(text(link["source"]["id"])));
    auto *quote = plain_label("formatSourceQuote");
    quote->setObjectName(name + "Quote");
    const auto show_quote = [source, quote, choices](int index) {
      const auto current = index >= 0 ? text(choices.at(index)["quote"]) : QString{};
      quote->setText(current);
      source->setAccessibleDescription(source->accessibleName() + '\n' + current);
    };
    show_quote(source->currentIndex());
    connect(source, &QComboBox::currentIndexChanged, &dialog, show_quote);
    row->addWidget(source);
    row->addWidget(quote);
    layout->addWidget(group);
    selectors.emplace(field, source);
  }
  auto *error = plain_label("formatSourceReviewError");
  error->hide();
  layout->addWidget(error);
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
  auto *apply = buttons->button(QDialogButtonBox::Apply);
  apply->setObjectName("applyFormatSources");
  apply->setText("Apply source changes");
  apply->setEnabled(false);
  layout->addWidget(buttons);
  const auto initial_links = format_source_links_;
  const auto selection = [&] {
    auto changes = Json::object();
    for (const auto &[field, source] : selectors) {
      const auto chosen = source->currentData().toString();
      if (chosen != text(initial_links[field]["source"]["id"]))
        changes.set(field, Json::string(chosen.toStdString()));
    }
    return changes;
  };
  for (const auto &[field, source] : selectors)
    connect(source, &QComboBox::currentIndexChanged, &dialog, [&] {
      apply->setEnabled(selection().size());
      error->hide();
    });
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  connect(apply, &QPushButton::clicked, &dialog, [&] {
    try {
      if (review_pin != decision_["review_sha256"].text())
        throw Unsupported("The active draft changed. Reopen format source review.");
      DraftFormatRoleScope roles(draft_format_roles_);
      const auto revised = revise_file_format_sources(decision_["review"]["draft"], selection());
      show_draft(revised);
      message_->hide();
      dialog.accept();
    } catch (const std::exception &failure) {
      error->setText(QString::fromUtf8(failure.what()));
      error->show();
    }
  });
  dialog.exec();
  restore_keyboard_focus(review_format_sources_);
}

void SpecBuilder::show_question(const Json &guidance, const Json &current_value) {
  question_ = guidance;
  const auto question = guidance["question"], descriptor = question["descriptor"];
  const bool has_question = !question.null();
  answers_->setVisible(has_question);
  submit_->setVisible(has_question);
  skip_->setVisible(question.contains("source_obligation_id") && revision_id_.empty());
  file_choices_->setVisible(!has_question && file_question_->count() > 0);
  reopen_sources_->setVisible(!has_question && source_review_["can_reopen"].flag());
  review_formats_->setVisible(!has_question && propose_formats_ && format_proposals_.size() > 0);
  review_source_->setVisible(!has_question && source_review_["sources"].size() &&
                             source_review_["facts"].size());
  cancel_->setVisible(!revision_id_.empty());
  revision_controls_->setVisible(revision_id_.empty() && revisions_->count() > 0);
  prompt_->setText(has_question ? text(descriptor["prompt"]) : guidance_message(guidance));
  prompt_->setProperty("questionId", text(descriptor["id"]));
  help_->setVisible(has_question);
  help_->setText(text(descriptor["help"]));
  if (question.contains("source_obligation_id")) {
    const auto sources = decision_["review"]["draft"]["goal"]["requirements"];
    for (const auto &source : sources.items())
      if (source["id"].text() == question["source_obligation_id"].text())
        help_->setText(help_->text() + "\n" + text(source["id"]) + "  " + text(source["quote"]));
  }
  previous_->setVisible(question.contains("previous_answer"));
  previous_->setText(QString("Previous answer  %1").arg(
      display_value(question["previous_answer"]["value"])));

  const auto domain = descriptor["answer"];
  const auto type = domain["type"].text();
  if (type == "enum") {
    answers_->setCurrentWidget(options_);
    options_->setAccessibleName(prompt_->text());
    options_->clear();
    for (const auto &option : domain["options"].items())
      options_->addItem(text(option["label"]), text(option["value"]));
    options_->setCurrentIndex(options_->findData(text(current_value)));
  } else if (type == "integer") {
    answers_->setCurrentWidget(duration_->parentWidget());
    unit_->setText(text(domain["unit"]));
    duration_->setAccessibleName(prompt_->text() + " (" + unit_->text() + ")");
    duration_->setText(current_value.null() ? QString{} : display_value(current_value));
  } else if (type == "text") {
    answers_->setCurrentWidget(literal_);
    literal_->setAccessibleName(prompt_->text());
    literal_->setText(text(current_value));
  }
  update_actions();
  if (has_question) answers_->currentWidget()->setFocus();
}

void SpecBuilder::update_actions() {
  const auto type = question_["question"]["descriptor"]["answer"]["type"].text();
  submit_->setEnabled(type == "text" ||
      (type == "enum" && options_->currentIndex() >= 0) ||
      (type == "integer" && !duration_->text().isEmpty()));
  file_link_->setEnabled(file_question_->currentIndex() >= 0 && file_source_->currentIndex() >= 0);
  const bool import_ready = import_phase_ == ImportReviewPhase::idle;
  const bool editing_draft = quick_phase_ == QuickPhase::guided && import_ready;
  import_review_action_->setVisible(!import_ready);
  import_review_action_->setText(import_phase_ == ImportReviewPhase::pending
      ? "Cancel review" : "Retry review");
  const bool have_draft = !decision_["review"]["draft"].null();
  const bool expert = editor_mode_->currentData().toBool();
  editor_mode_row_->setVisible(editing_draft && have_draft);
  question_panel_->setEnabled(editing_draft);
  question_panel_->setTitle(expert ? "Expert fields" : "Guided question");
  typed_goal_->setVisible(editing_draft && have_draft && expert);
  edit_typed_goal_->setVisible(typed_goal_->isVisibleTo(this) &&
      decision_["review"]["draft"]["native_goal"]["version"].text() == v5::semantic_task_schema);
  edit_typed_goal_->setEnabled(revision_id_.empty());
  link_imported_field_->setVisible(!edit_typed_goal_->isHidden() && imported_field_options_.size());
  link_imported_field_->setEnabled(revision_id_.empty());
  file_link_->setText(expert ? "Edit this field" : "Ask about this field");
  submit_->setText(expert ? "Apply field value" : "&Submit answer");
  quick_attempt_->setVisible(quick_phase_ == QuickPhase::ready);
  continue_guided_->setVisible(quick_phase_ == QuickPhase::offer);
  decline_guided_->setVisible(quick_phase_ == QuickPhase::offer);
  review_format_sources_->setVisible(editing_draft && format_source_links_.size());
  review_format_sources_->setEnabled(revision_id_.empty());
  approve_->setEnabled(editing_draft && delivery_supports_current_goal() &&
                       decision_["status"].text() == "review_ready" && revision_id_.empty());
  save_->setEnabled(import_ready && have_draft);
  export_->setEnabled(can_export());
  build_->setEnabled(!delivery_profile_.isEmpty() && can_export() &&
                     delivery_process_->state() == QProcess::NotRunning);
}

void SpecBuilder::link_imported_field() {
  const auto options = imported_field_options_;
  const auto initial_review = decision_["review_sha256"].text();
  QDialog dialog(this);
  dialog.setObjectName("importedFieldDialog");
  dialog.setWindowTitle("Link imported field to source");
  dialog.resize(570, 230);
  auto *layout = new QVBoxLayout(&dialog);
  auto *choice = new QComboBox;
  choice->setObjectName("importedFieldChoice");
  choice->setAccessibleName("Imported field and source");
  choice->setPlaceholderText("Choose a field and its source");
  for (const auto &option : options.items())
    choice->addItem(QString("%1 · %2 · %3").arg(text(option["descriptor"]["prompt"]),
        text(option["value"]), text(option["source"]["id"])));
  choice->setCurrentIndex(-1);
  layout->addWidget(choice);
  auto *quote = plain_label("importedFieldQuote");
  layout->addWidget(quote);
  auto *error = plain_label("importedFieldError");
  error->hide();
  layout->addWidget(error);
  auto *actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
  auto *link = actions->addButton("Confirm field link", QDialogButtonBox::AcceptRole);
  link->setObjectName("confirmImportedField");
  link->setEnabled(false);
  layout->addWidget(actions);
  connect(choice, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
    link->setEnabled(index >= 0);
    const auto selected = index < 0 ? Json{} : options.at(index);
    quote->setText(text(selected["source"]["quote"]));
    error->hide();
  });
  connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  connect(link, &QPushButton::clicked, &dialog, [&] {
    try {
      if (decision_["review_sha256"].text() != initial_review)
        throw Unsupported("The active draft changed. Reopen the field link.");
      DraftFormatRoleScope roles(draft_format_roles_);
      const auto selected = options.at(choice->currentIndex());
      show_draft(link_imported_file_field(registry_, decision_["review"]["draft"],
          required_text(selected["descriptor"], "id"), required_text(selected["source"], "id")));
      message_->hide();
      dialog.accept();
    } catch (const std::exception &failure) {
      error->setText(QString::fromUtf8(failure.what()));
      error->show();
    }
  });
  dialog.exec();
}

void SpecBuilder::edit_typed_goal() {
  const auto initial = decision_["review"]["draft"];
  const auto initial_review = decision_["review_sha256"].text();
  auto goal = initial["native_goal"].clone();
  goal.erase("admission");

  QDialog dialog(this);
  dialog.setObjectName("formalGoalDialog");
  dialog.setWindowTitle("Edit formal goal");
  dialog.resize(650, 380);
  auto *layout = new QVBoxLayout(&dialog);
  auto *hint = plain_label("formalGoalHint",
      "Edit one previously answered file field. Review any affected source clauses again before approval.");
  layout->addWidget(hint);
  auto *editor = new QPlainTextEdit(display_value(goal));
  editor->setObjectName("formalGoalEditor");
  editor->setAccessibleName("Formal goal JSON");
  layout->addWidget(editor, 1);
  auto *error = plain_label("formalGoalError");
  error->hide();
  layout->addWidget(error);
  auto *actions = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
  auto *apply = actions->button(QDialogButtonBox::Apply);
  apply->setObjectName("applyFormalGoal");
  layout->addWidget(actions);
  connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  connect(apply, &QPushButton::clicked, &dialog, [&] {
    try {
      const auto bytes = editor->toPlainText().toUtf8();
      if (std::size_t(bytes.size()) > draft_file_limit)
        throw ResourceLimit("Formal goal exceeds the draft byte limit");
      if (bytes.contains('\0')) throw Unsupported("Formal goal contains a NUL byte");
      if (decision_["review_sha256"].text() != initial_review)
        throw Unsupported("The active draft changed. Reopen the formal editor.");
      DraftFormatRoleScope roles(draft_format_roles_);
      const auto revised = revise_file_goal(registry_, initial, Json::parse(bytes.toStdString()));
      if (canonical(revised) != canonical(initial)) show_draft(revised, true);
      message_->hide();
      dialog.accept();
    } catch (const std::exception &failure) {
      error->setText(QString::fromUtf8(failure.what()));
      error->show();
    }
  });
  editor->setFocus();
  dialog.exec();
}

void SpecBuilder::begin_revision() {
  try {
    DraftFormatRoleScope roles(draft_format_roles_);
    const auto id = revisions_->currentData().toString().toStdString();
    if (id.empty()) return;
    const auto draft = decision_["review"]["draft"];
    const auto revision = guide_draft(registry_, draft, {}, id, &applicability_);
    if (revision["status"].text() != "question") {
      message_->setText(guidance_message(revision));
      message_->show();
      return;
    }
    const auto obligation = revision["question"]["obligation_id"].text();
    for (const auto &entry : draft["decisions"].items()) {
      if (entry["id"].text() != obligation) continue;
      revision_id_ = id;
      message_->hide();
      show_question(revision, entry["bindings"].at(0)["value"]);
      return;
    }
  } catch (const std::exception &error) {
    message_->setText(QString::fromUtf8(error.what()));
    message_->show();
  }
}

void SpecBuilder::cancel_revision() {
  revision_id_.clear();
  message_->hide();
  show_question(guidance_);
}

void SpecBuilder::submit_answer(bool skip) {
  try {
    DraftFormatRoleScope roles(draft_format_roles_);
    const auto domain = question_["question"]["descriptor"]["answer"];
    const auto type = domain["type"].text();
    auto answer = Json::object();
    answer.set("question_sha256", question_["question_sha256"]);
    answer.set("action", Json::string(skip ? "skip" : "answer"));
    if (!skip && type == "integer") {
      bool ok = false;
      const auto value = duration_->text().toLongLong(&ok);
      if (!ok) throw Unsupported("Enter a whole number in the displayed unit.");
      answer.set("value", Json::number(value));
      answer.set("unit", domain["unit"]);
    } else if (!skip && type == "enum") {
      answer.set("value", Json::string(options_->currentData().toString().toStdString()));
    } else if (!skip && type == "text") {
      answer.set("value", Json::string(literal_->text().toStdString()));
    } else if (!skip) {
      return;
    }
    const auto result = guide_draft(registry_, decision_["review"]["draft"],
                                    [&answer] { return answer; }, revision_id_, &applicability_);
    if (result["status"].text() == "skipped") {
      message_->setText("Answer skipped. This field is still unresolved.");
      message_->show();
      return;
    }
    if (result["status"].text() != "answered") {
      message_->setText(result.contains("reason") ? text(result["reason"]) : guidance_message(result));
      message_->show();
      return;
    }
    const auto draft = result["review"]["draft"];
    show_draft(draft, true);
    message_->hide();
  } catch (const std::exception &error) {
    message_->setText(QString::fromUtf8(error.what()));
    message_->show();
  }
}

void SpecBuilder::approve_draft() {
  if (!approve_->isEnabled()) return;
  try {
    DraftFormatRoleScope roles(draft_format_roles_);
    decision_ = submit_approval(decision_);
    const auto status = decision_["status"].text();
    if (status == "approved") {
      status_->setText("Approved");
      message_->hide();
    } else {
      status_->setText(status == "blocked" ? "Approval blocked" : "Approval rejected");
      message_->setText(text(decision_["reason"]));
      message_->setVisible(!message_->text().isEmpty());
    }
    update_actions();
  } catch (const std::exception &error) {
    message_->setText(QString::fromUtf8(error.what()));
    message_->show();
  }
}

void SpecBuilder::save_draft() {
  const auto draft = decision_["review"]["draft"];
  if (draft.null()) return;
  const auto path = choose_json_destination(this, "Save typed draft", "application.draft.json");
  if (path.isEmpty()) return;
  try {
    write_json(path, draft, OutputKind::draft);
    file_->setText(QFileInfo(path).fileName());
    file_->setToolTip(path);
    message_->setText("Draft saved.");
  } catch (const std::exception &error) {
    message_->setText(QString("Could not save draft.\n%1").arg(QString::fromUtf8(error.what())));
  }
  message_->show();
}

bool SpecBuilder::can_export() const {
  return import_phase_ == ImportReviewPhase::idle && quick_phase_ == QuickPhase::guided && revision_id_.empty() &&
         delivery_supports_current_goal() && decision_["status"].text() == "approved";
}

bool SpecBuilder::delivery_supports_current_goal() const {
  return scoped_eof_builder_ || !has_scoped_eof(decision_["review"]["draft"]["native_goal"]);
}

void SpecBuilder::start_quick() try {
  if (quick_phase_ != QuickPhase::ready) return;
  const auto request = required_text(decision_["review"]["draft"], "request");
  const auto workspace = QFileInfo(delivery_workspace_).canonicalFilePath();
  v5::check(!delivery_profile_.isEmpty() && !delivery_pin_.isEmpty() &&
                !workspace.isEmpty() && QFileInfo(workspace).isDir(),
            "Quick needs a pinned delivery profile and a local workspace");
  QTemporaryDir job(workspace + "/quick-XXXXXX");
  v5::check(job.isValid(), "Could not create a private Quick job");
  QSaveFile input(job.filePath("request.txt"));
  v5::check(input.open(QIODevice::WriteOnly) &&
                input.write(request.data(), static_cast<qint64>(request.size())) ==
                    static_cast<qint64>(request.size()) && input.commit(),
            "Could not capture the Quick request");
  quick_request_pin_ = sha256(request);
  quick_job_ = job.path();
  job.setAutoRemove(false);
  set_review_project({});
  quick_phase_ = QuickPhase::running;
  quick_status_->setText("Quick is attempting the request…");
  quick_status_->show();
  update_actions();
  setEnabled(false);
  quick_process_->start(QCoreApplication::applicationDirPath() + "/v5-guided-file-delivery",
      {"--quick", delivery_profile_, delivery_pin_, quick_job_, QString::fromStdString(quick_request_pin_)});
} catch (const std::exception &error) {
  quick_status_->setText(QString("Quick could not start.\n%1").arg(QString::fromUtf8(error.what())));
  quick_status_->show();
}

void SpecBuilder::complete_quick(bool completed) try {
  quick_phase_ = QuickPhase::stopped;
  setEnabled(true);
  update_actions();
  if (!completed) {
    const auto error = quick_process_->readAllStandardError();
    throw Unsupported(error.isEmpty() ? quick_process_->errorString().toStdString() : error.toStdString());
  }
  const auto job = std::filesystem::canonical(QFile::encodeName(quick_job_).toStdString());
  const auto receipt = Json::parse(read_file(job / "quick.json", 65536));
  const auto raw = read_file(job / "cli/reply.json", 1024 * 1024);
  const auto reply = Json::parse(raw);
  v5::check(receipt["schema"].text() == "unllm.quick-file-attempt/1" &&
                receipt["request_sha256"].text() == quick_request_pin_ &&
                sha256(required_text(decision_["review"]["draft"], "request")) == quick_request_pin_ &&
                receipt["reply_sha256"].text() == sha256(raw) &&
                receipt["status"].text() == reply["status"].text(),
            "Quick result differs from the selected request or CLI reply");
  auto summary = QString("Quick result: %1\n%2").arg(text(reply["status"]), text(reply["text"]));
  const auto failure = receipt["failure"];
  if (failure["resource"].text() == "file_size") {
    summary += QString("\nStage: %1. File-size limit: %2 bytes.")
        .arg(text(failure["stage"])).arg(static_cast<qlonglong>(failure["limit_bytes"].integer()));
  }
  quick_status_->setText(summary);
  quick_status_->setToolTip(QFile::decodeName((job / "cli/reply.json").c_str()));
  if (receipt["offer_guided"].flag()) quick_phase_ = QuickPhase::offer;
  update_actions();
  if (receipt.contains("delivery")) {
    const auto delivery = receipt["delivery"];
    const auto project = job / "project";
    const auto revision = required_text(delivery, "revision_sha256");
    const auto attempt = v5::verified_stream_attempt(reply);
    v5::check(!receipt["offer_guided"].flag() && delivery["project"].text() == project.string() &&
                  std::filesystem::canonical(project) == project,
              "Quick review refers to a different project");
    v5::ProjectRevisionStore store(project);
    const auto version = store.open(revision);
    const auto artifacts = version["artifacts"];
    v5::check(store.current() == revision && version["artifact_profile"].text() == v5::quick_stream_profile &&
                  artifacts["request.txt"].text() == quick_request_pin_ &&
                  artifacts["delivery.json"].text() == receipt["reply_sha256"].text() &&
                  artifacts["project/program"].text() == delivery["program_sha256"].text() &&
                  delivery["program_sha256"].text() == attempt["binary_sha256"].text(),
              "Quick review differs from the delivered executable");
    present_review(project, revision);
  }
} catch (const std::exception &error) {
  quick_status_->setText(QString("Quick did not complete.\n%1").arg(QString::fromUtf8(error.what())));
}

void SpecBuilder::continue_in_guided() try {
  if (quick_phase_ != QuickPhase::offer) return;
  const auto guided = select_file_goal(registry_, decision_["review"]["draft"]);
  quick_phase_ = QuickPhase::guided;
  show_draft(guided);
} catch (const std::exception &error) {
  quick_phase_ = QuickPhase::offer;
  message_->setText(QString::fromUtf8(error.what()));
  message_->show();
  update_actions();
}

void SpecBuilder::build_approved_goal() try {
  if (!can_export() || delivery_profile_.isEmpty() ||
      delivery_process_->state() != QProcess::NotRunning)
    return;
  DraftFormatRoleScope roles(draft_format_roles_);
  const auto approved = submit_approval(decision_);
  v5::check(approved["status"].text() == "approved" &&
                approved["approval_sha256"].text() == decision_["approval_sha256"].text(),
            "Approve the current draft before building");
  const auto workspace = QFileInfo(delivery_workspace_).canonicalFilePath();
  v5::check(!workspace.isEmpty() && QFileInfo(workspace).isDir(),
            "Choose an existing local delivery workspace");
  QTemporaryDir job(workspace + "/file-build-XXXXXX");
  v5::check(job.isValid(), "Could not create a private file build job");
  const auto task = job.filePath("approved.json");
  write_json(task, approved["frozen_goal"], OutputKind::goal);
  delivery_task_pin_ = sha256(read_file(QFile::encodeName(task).toStdString(), draft_file_limit));
  delivery_job_ = job.path();
  job.setAutoRemove(false);
  message_->setText("Building and verifying the approved file goal…");
  message_->show();
  setEnabled(false);
  const auto program = QCoreApplication::applicationDirPath() + "/v5-guided-file-delivery";
  delivery_process_->start(program, {delivery_profile_, delivery_pin_, delivery_job_,
                                      QString::fromStdString(delivery_task_pin_)});
} catch (const std::exception &error) {
  message_->setText(QString("Could not start delivery.\n%1").arg(QString::fromUtf8(error.what())));
  message_->show();
}

void SpecBuilder::complete_delivery(bool completed) try {
  namespace fs = std::filesystem;
  setEnabled(true);
  update_actions();
  const auto diagnostic = delivery_process_->readAllStandardError();
  if (!completed) {
    if (delivery_process_->exitStatus() == QProcess::NormalExit &&
        delivery_process_->exitCode() == v5::guided_delivery_refusal_exit) {
      const auto job = fs::canonical(QFile::encodeName(delivery_job_).toStdString());
      const auto profile = v5::pinned_json(QFile::encodeName(delivery_profile_).toStdString(),
                                            delivery_pin_.toStdString());
      const auto bridge = v5::pinned_json(required_text(profile["bridge"], "path"),
                                           required_text(profile["bridge"], "sha256"));
      const auto catalog_pin = required_text(bridge, "catalog_sha256");
      const auto refusal = Json::parse(read_file(job / "failure.json", 65536));
      v5::check(refusal["schema"].text() == v5::guided_delivery_refusal_schema &&
                    refusal["task_sha256"].text() == delivery_task_pin_ &&
                    refusal["catalog_sha256"].text() == catalog_pin,
                "File refusal differs from the approved job");
      const auto task = v5::pinned_json(job / "approved.json", delivery_task_pin_);
      v5::check(decision_["status"].text() == "approved" &&
                    canonical(decision_["frozen_goal"]) == canonical(task),
                "File refusal differs from the current approved draft");
      const auto reply = v5::pinned_json(job / "cli/reply.json", required_text(refusal, "reply_sha256"));
      const auto path = job / "gap.json";
      const auto gap = v5::pinned_json(path, required_text(refusal, "gap_sha256"));
      const auto decision = v5::guided_refusal_decision(task, reply, delivery_task_pin_, catalog_pin);
      const auto checked = v5::check_semantic_refusal(task, catalog_pin, delivery_process_->exitCode(),
                                                       decision, gap, {});
      message_->setText(explain_guided_refusal(task, checked, decision_["review"]["draft"], path));
      message_->show();
      return;
    }
    throw Unsupported(diagnostic.isEmpty() ? delivery_process_->errorString().toStdString() :
                                            diagnostic.toStdString());
  }
  const auto job = fs::canonical(QFile::encodeName(delivery_job_).toStdString());
  const auto handoff = Json::parse(read_file(job / "handoff.json", 65536));
  const auto project = job / "project";
  v5::check(handoff["schema"].text() == "unllm.guided-file-delivery/1" &&
                handoff["project"].text() == project.string() &&
                fs::canonical(project) == project &&
                handoff["task_sha256"].text() == delivery_task_pin_,
            "Delivery handoff differs from the approved job");
  const auto revision = required_text(handoff, "revision_sha256");
  v5::ProjectRevisionStore store(project);
  const auto version = store.open(revision);
  v5::check(store.current() == revision &&
                version["artifacts"]["requirements.json"].text() == delivery_task_pin_ &&
                version["artifacts"]["project/program"].text() == handoff["program_sha256"].text(),
            "Verified revision differs from the delivery handoff");
  message_->setText("Verified build ready.");
  message_->show();
  present_review(project, revision);
} catch (const std::exception &error) {
  message_->setText(QString("Delivery did not complete.\n%1").arg(QString::fromUtf8(error.what())));
  message_->show();
}

void SpecBuilder::present_review(const std::filesystem::path &project, const std::string &revision) {
  const auto path = QFile::decodeName(project.c_str());
  ProjectFeedback dialog(path, this, revision, revision_build_);
  set_review_project(path);
  dialog.exec();
}

void SpecBuilder::export_goal() {
  if (!can_export()) return;
  const auto approved = decision_;
  const auto path = choose_json_destination(this, "Export approved goal", "approved-goal.json");
  if (path.isEmpty()) return;
  try {
    if (!can_export() || decision_["approval_sha256"].text() != approved["approval_sha256"].text())
      throw Unsupported("Approve the current draft before exporting.");
    DraftFormatRoleScope roles(draft_format_roles_);
    const auto checked = submit_approval(decision_);
    if (checked["status"].text() != "approved" ||
        checked["approval_sha256"].text() != approved["approval_sha256"].text() ||
        checked["frozen_goal_sha256"].text() != approved["frozen_goal_sha256"].text())
      throw Unsupported("Approve the current draft before exporting.");
    write_json(path, checked["frozen_goal"], OutputKind::goal);
    message_->setText("Approved goal exported.");
  } catch (const std::exception &error) {
    message_->setText(QString("Could not export goal.\n%1").arg(QString::fromUtf8(error.what())));
  }
  message_->show();
}
} // namespace unllm::native::experiment

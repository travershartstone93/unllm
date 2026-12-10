#include "spec_builder.h"

#include "goal_draft_review.h"
#include "spec_catalog.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>

#include <iostream>

int main(int argc, char **argv) try {
  QApplication app(argc, argv);
  QCoreApplication::setApplicationName("v5-spec-builder");
  QCommandLineParser parser;
  parser.setApplicationDescription("Browse a pinned catalog and review an application draft or request.");
  parser.addHelpOption();
  const QCommandLineOption catalog("catalog", "Catalog package directory to prefill", "PACKAGE");
  const QCommandLineOption pin("catalog-pin", "Manifest SHA-256 to verify", "SHA256");
  const QCommandLineOption links("feature-links", "Reviewed feature links file", "FILE");
  const QCommandLineOption links_pin("feature-links-pin", "Feature links SHA-256 to verify", "SHA256");
  const QCommandLineOption category_questions("category-question-links", "Reviewed category questions", "FILE");
  const QCommandLineOption category_questions_pin("category-question-links-pin", "Category questions SHA-256", "SHA256");
  const QCommandLineOption claim_authority("catalog-claim-authority", "Read a trial catalog's reviewed parent category view", "FILE");
  const QCommandLineOption claim_authority_pin("catalog-claim-authority-pin", "Catalog claim authority SHA-256", "SHA256");
  const QCommandLineOption rank_request("rank-request-categories", "Suggest application categories from the request");
  const QCommandLineOption request_text("request-text", "Open request text for guided review", "FILE");
  const QCommandLineOption format_proposals("propose-file-formats", "Offer cited file formats for review");
  const QCommandLineOption quick_start("quick-start", "Offer a Quick attempt before reviewing a file request");
  const QCommandLineOption review_project("review-project", "Review a delivered project version", "DIRECTORY");
  const QCommandLineOption delivery_profile("delivery-profile", "Pinned verified file delivery profile", "FILE");
  const QCommandLineOption delivery_pin("delivery-pin", "Verified file delivery profile SHA-256", "SHA256");
  const QCommandLineOption delivery_workspace("delivery-workspace", "Local directory for new delivery projects", "DIRECTORY");
  const QCommandLineOption revision_profile("revision-profile", "Pinned file revision verification profile", "FILE");
  const QCommandLineOption revision_pin("revision-pin", "File revision profile SHA-256", "SHA256");
  const QCommandLineOption revision_workspace("revision-workspace", "Local directory for file revision builds", "DIRECTORY");
  const QCommandLineOption incremental_guidance("incremental-guidance",
                                               "Reuse applicable question checks after a Guided answer");
  parser.addOptions({catalog, pin, links, links_pin, category_questions, category_questions_pin,
                     claim_authority, claim_authority_pin, rank_request,
                     request_text, format_proposals, quick_start, review_project,
                     delivery_profile, delivery_pin, delivery_workspace,
                     revision_profile, revision_pin, revision_workspace, incremental_guidance});
  parser.addPositionalArgument("registry", "Typed question registry", "QUESTIONS.json");
  parser.addPositionalArgument("draft", "Typed draft to open at launch", "[DRAFT.json]");
  parser.process(app);
  const auto paths = parser.positionalArguments();
  if (paths.size() < 1 || paths.size() > 2 ||
      (paths.size() == 2 && parser.isSet(request_text)) ||
      (parser.isSet(quick_start) && (!parser.isSet(request_text) || !parser.isSet(delivery_profile))))
    parser.showHelp(2);
  if (parser.isSet(catalog) != parser.isSet(pin) ||
      parser.isSet(links) != parser.isSet(links_pin) ||
      parser.isSet(category_questions) != parser.isSet(category_questions_pin) ||
      parser.isSet(claim_authority) != parser.isSet(claim_authority_pin) ||
      parser.isSet(delivery_profile) != parser.isSet(delivery_pin) ||
      parser.isSet(delivery_profile) != parser.isSet(delivery_workspace) ||
      parser.isSet(revision_profile) != parser.isSet(revision_pin) ||
      parser.isSet(revision_profile) != parser.isSet(revision_workspace))
    parser.showHelp(2);

  using namespace unllm::native;
  experiment::SpecBuilder builder(read_file(
      QFile::encodeName(paths.front()).toStdString(), experiment::question_registry_file_limit),
      parser.isSet(incremental_guidance));
  builder.set_catalog_source({parser.value(catalog), parser.value(pin),
                              parser.value(links), parser.value(links_pin),
                              parser.value(category_questions), parser.value(category_questions_pin),
                              parser.isSet(rank_request), parser.value(claim_authority),
                              parser.value(claim_authority_pin)});
  builder.set_format_proposals(parser.isSet(format_proposals));
  builder.set_quick_start(parser.isSet(quick_start));
  builder.set_review_project(parser.value(review_project));
  builder.set_delivery_source(parser.value(delivery_profile), parser.value(delivery_pin),
                              parser.value(delivery_workspace));
  builder.set_revision_source({parser.value(revision_profile), parser.value(revision_pin),
                               parser.value(revision_workspace)});
  if (parser.isSet(request_text)) builder.open_request_text(parser.value(request_text));
  else if (paths.size() == 2) builder.open_draft(paths.back());
  builder.show();
  return app.exec();
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}

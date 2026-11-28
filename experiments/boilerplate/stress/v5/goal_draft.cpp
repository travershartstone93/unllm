// H5b source capture, draft guidance and admission.
#include "goal_citation_validation.h"
#include "goal_discovery.h"
#include "goal_draft_review.h"
#include "goal_guidance.h"

#include <iostream>

using namespace unllm::native;
namespace {
experiment::ReadSubmission submission_file(const char *path) {
  if (!path) return {};
  return [path] { return Json::parse(read_file(path, 4096)); };
}
} // namespace

int main(int argc, char **argv) try {
  if (argc >= 2 && std::string_view(argv[1]) == "--confirm-source") {
    if (argc != 5)
      throw Unsupported("usage: v5-goal-draft --confirm-source DRAFT SOURCE_ID REVIEWED_PATHS_JSON");
    const auto draft = Json::parse(read_file(argv[2], experiment::draft_file_limit));
    std::cout << canonical(experiment::confirm_file_source(draft, argv[3], Json::parse(argv[4]))) << '\n';
    return 0;
  }
  if (argc >= 2 && std::string_view(argv[1]) == "--from-text") {
    if (argc != 3) throw Unsupported("usage: v5-goal-draft --from-text REQUEST.txt");
    std::cout << canonical(experiment::draft_from_request(
                     read_file(argv[2], experiment::goal_request_byte_limit))) << '\n';
    return 0;
  }
  if (argc >= 2 && std::string_view(argv[1]) == "--discover") {
    if (argc != 7 && argc != 9)
      throw Unsupported("usage: v5-goal-draft --discover PACKAGE PIN QUESTIONS.json DRAFT.json SELECTION.json [LINKS.json LINK_PIN]");
    auto selection = Json::parse(read_file(argv[6], 8192));
    const auto registry_bytes = read_file(argv[4], experiment::question_registry_file_limit);
    const auto registry = Json::parse(registry_bytes);
    const auto draft = Json::parse(read_file(argv[5], experiment::draft_file_limit));
    // Discovery receives no control over question applicability or approval.
    auto guidance = experiment::guide_draft(registry, draft);
    auto registry_pin = sha256(registry_bytes);
    const experiment::FeatureLinkRequest links{argc == 9 ? argv[7] : "",
        argc == 9 ? argv[8] : "", registry_pin, registry, guidance};
    auto result = experiment::discover(argv[2], argv[3], selection, argc == 9 ? &links : nullptr);
    result.set("question_registry_sha256", Json::string(registry_pin));
    result.set("guidance", guidance);
    std::cout << canonical(result) << '\n';
    return 0;
  }
  if (argc >= 2 && std::string_view(argv[1]) == "--revise-answer") {
    if (argc != 5 && argc != 6)
      throw Unsupported("usage: v5-goal-draft --revise-answer QUESTIONS.json DRAFT.json QUESTION_ID [ANSWER.json]");
    if (!*argv[4]) throw Unsupported("Expected a question ID to revise");
    const auto registry = Json::parse(read_file(argv[2], experiment::question_registry_file_limit));
    const auto draft = Json::parse(read_file(argv[3], experiment::draft_file_limit));
    std::cout << canonical(experiment::guide_draft(
        registry, draft, submission_file(argc == 6 ? argv[5] : nullptr), argv[4])) << '\n';
    return 0;
  }
  if (argc >= 2 && std::string_view(argv[1]) == "--guide") {
    if (argc != 4 && argc != 5)
      throw Unsupported("usage: v5-goal-draft --guide QUESTIONS.json DRAFT.json [ANSWER.json]");
    const auto registry = Json::parse(read_file(argv[2], experiment::question_registry_file_limit));
    const auto draft = Json::parse(read_file(argv[3], experiment::draft_file_limit));
    std::cout << canonical(experiment::guide_draft(
        registry, draft, submission_file(argc == 5 ? argv[4] : nullptr))) << '\n';
    return 0;
  }
  if (argc != 2 && argc != 3)
    throw Unsupported("usage: v5-goal-draft DRAFT.json [APPROVAL.json]");
  const auto draft = Json::parse(read_file(argv[1], experiment::draft_file_limit));
  std::cout << canonical(experiment::decide_draft(
      draft, submission_file(argc == 3 ? argv[2] : nullptr))) << '\n';
  return 0;
} catch (const std::exception &error) {
  auto out = Json::object();
  out.set("status", Json::string(argc >= 2 && std::string_view(argv[1]) == "--discover"
                                   ? "invalid_discovery" : "invalid_draft"));
  out.set("reason", Json::string(error.what()));
  std::cout << canonical(out) << '\n';
  return 2;
}

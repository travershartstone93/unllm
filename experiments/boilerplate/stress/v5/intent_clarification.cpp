// H5a pilot. The answer supplies intent only. All retained behavior evidence
// still goes through native grounding and the ordinary structured builder.
#include "algorithm_goal.h"
#include "file_intent_clarification.h"
#include "modal_scope_graph.h"
#include "unllm/symbolic/engine.h"
#include "unllm/symbolic/grounding.h"

#include <cstdlib>
#include <iostream>

namespace fs = std::filesystem;
using namespace unllm::native;
namespace {
struct Projection {
  std::string normalized;
  Json spans;
  std::vector<Mrs> readings;
  std::size_t parsed = 0;
  std::string stop = "no_readings";
};

Projection analyze(const fs::path &root, const std::string &source) {
  Projection result;
  SemanticParser parser(root);
  parser.observe_parse = [&](const std::string &normalized, const Json &spans,
                             bool fragment, const ParseResult &response) {
    result.parsed = response.analyses.size();
    if (!response.error.empty()) result.stop = "parser_error";
    else if (fragment) result.stop = "fragment_only";
    else if (response.reached_candidate_limit) result.stop = "candidate_limit";
    else if (!response.analyses.empty()) {
      result.normalized = normalized;
      result.spans = spans;
      for (const auto &reading : response.analyses)
        if (auto candidate = experiment::confirmed_creation(reading))
          result.readings.push_back(std::move(*candidate));
      result.stop = result.readings.size() == result.parsed ? "" : "scope_unresolved";
    }
  };
  try {
    parser.parse(source, [](const std::string &, bool) { return std::string{}; },
                 {}, after_ms(15000), true);
  } catch (const Unsupported &) {
    if (result.stop.empty()) throw;
  } catch (const ResourceLimit &) {
    if (result.stop != "parser_error") throw;
  }
  return result;
}

Json question(const std::string &source) {
  // Consent answers this question about the original text. Recheck scope on
  // resume without tying the ticket to ACE's internal graph representation.
  auto out = Json::object();
  out.set("schema", Json::string("unllm.creation-intent-question/2"));
  out.set("ask", Json::string("Do you want me to build the requested program?"));
  out.set("request_sha256", Json::string(sha256(source)));
  out.set("language", Json::string("cpp"));
  return out;
}

Json contract(const fs::path &root, const std::string &source,
              const Projection &projection) {
  Meaning meaning;
  meaning.act = "synthesis";
  for (const auto &reading : projection.readings) {
    auto m = translate(reading, projection.normalized, {}, {}, true);
    annotate_program(m.semantics, projection.spans, source);
    meaning.analyses.push(m.semantics);
  }
  auto intervals = interval_candidates(meaning, source);
  if (intervals.size() > 1)
    throw Ambiguous("The grammatical readings imply different interval goals");
  return intervals.size() ? intervals.at(0)["goal"] : ground_program(meaning, root);
}

Json run(const fs::path &root, const fs::path &logic, const fs::path &work,
         const fs::path &request_path, const fs::path &answer_path) {
  auto request = Json::parse(read_file(request_path, 32768));
  auto source = request.text();
  if (!request.is_string() || source.empty() || source.size() > AceClient::sentence_byte_limit ||
      source.find_first_of("\r\n\0", 0, 3) != std::string::npos)
    throw Unsupported("Expected a JSON string containing one bounded input line");
  auto out = Json::object();
  out.set("schema", Json::string("unllm.creation-intent-pilot/1"));
  out.set("request_sha256", Json::string(sha256(source)));
  out.set("intent", Json::string("unresolved"));
  out.set("grounding", Json::string("not_attempted"));
  out.set("construction", Json::string("not_attempted"));
  auto finish = [&](const std::string &status) {
    out.set("status", Json::string(status));
    return out;
  };
  auto projection = analyze(root, source);
  out.set("parsed_readings", Json::number(projection.parsed));
  out.set("eligible_readings", Json::number(projection.readings.size()));
  if (!projection.stop.empty()) {
    out.set("reason", Json::string(projection.stop));
    return finish(answer_path.empty() ? "outside_confirmation_scope"
                                      : "unexpected_clarification");
  }
  auto q = question(source);
  auto hash = digest(q);
  out.set("question", q);
  out.set("question_sha256", Json::string(hash));
  if (answer_path.empty()) return finish("clarify");

  Json answer;
  try {
    answer = Json::parse(read_file(answer_path, 4096));
    fields_only(answer, {"question_sha256", "build"});
    if (required_text(answer, "question_sha256") != hash ||
        !answer["build"].is_boolean())
      throw Unsupported("Expected a Boolean build choice bound to this question");
  } catch (const std::exception &error) {
    out.set("reason", Json::string(error.what()));
    return finish("invalid_clarification");
  }
  out.set("answer_sha256", Json::string(digest(answer)));
  if (!answer["build"].flag()) {
    out.set("intent", Json::string("declined"));
    return finish("closed_without_build");
  }
  out.set("intent", Json::string("confirmed"));

  Json spec;
  try {
    spec = contract(root, source, projection);
  } catch (const Ambiguous &error) {
    out.set("grounding", Json::string("ambiguous"));
    out.set("reason", Json::string(error.what()));
    return finish("grounding_stopped");
  } catch (const Unsupported &error) {
    out.set("grounding", Json::string("unsupported"));
    out.set("reason", Json::string(error.what()));
    return finish("grounding_stopped");
  }
  out.set("grounding", Json::string("grounded"));
  out.set("contract", spec);
  out.set("contract_sha256", Json::string(digest(spec)));
  auto build_request = Json::object();
  build_request.set("language", Json::string("cpp"));
  build_request.set("spec", spec);
  try {
    if (!fs::create_directory(work))
      throw Unsupported("The build work directory must be new");
    if (setenv("UNLLM_ARTIFACTS", (work / "artifacts").c_str(), 1) != 0)
      throw std::runtime_error("Cannot set the artifact directory");
    Engine engine(work / "facts.sqlite", root, logic);
    auto build = engine.ask(build_request, after_ms(180000));
    out.set("build", build);
    out.set("construction", build["status"]);
    return finish("build_attempted");
  } catch (const std::exception &error) {
    out.set("construction", Json::string("failed"));
    out.set("reason", Json::string(error.what()));
    return finish("build_stopped");
  }
}
} // namespace

int main(int argc, char **argv) try {
  const std::string_view mode = argc > 1 ? argv[1] : "";
  if (mode == "--file-request" || mode == "--file-request-proposals") {
    if (argc != 4 && argc != 5)
      throw Unsupported("usage: v5-intent-clarification --file-request[-proposals] QUESTIONS.json REQUEST.txt [SUBMISSIONS.json]");
    std::cout << canonical(experiment::clarify_file_request(
        argv[2], argv[3], argc == 5 ? fs::path(argv[4]) : fs::path{}, mode == "--file-request-proposals")) << '\n';
    return 0;
  }
  if (argc != 5 && argc != 6)
    throw Unsupported("usage: v5-intent-clarification ROOT LOGIC NEW_WORK REQUEST.json [ANSWER.json]");
  const auto work = fs::absolute(argv[3]);
  auto answer = argc == 6 ? fs::path(argv[5]) : fs::path{};
  std::cout << run(argv[1], argv[2], work, argv[4], answer).dump() << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

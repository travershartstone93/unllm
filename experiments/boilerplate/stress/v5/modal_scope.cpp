// H5a speech-act diagnostic. This tool cannot admit or build a program.
#include "modal_scope_graph.h"
#include "unllm/symbolic/grounding.h"
#include "unllm/symbolic/semantics.h"

#include <iostream>

using namespace unllm::native;
namespace {

Json inspect(SemanticParser &parser, const std::string &text) {
  std::map<std::string, int> votes;
  bool fragment = false, capped = false;
  std::string error;
  ParseStats stats;
  parser.observe_parse = [&](const std::string &, const Json &, bool fallback,
                             const ParseResult &response) {
    fragment = fallback;
    capped = response.reached_candidate_limit;
    error = response.error;
    votes.clear();
    for (const auto &reading : response.analyses)
      ++votes[std::string(experiment::scope_vote(reading))];
  };
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
  try {
    parser.parse(text, [](const std::string &, bool) { return std::string{}; },
                 {}, deadline, true, &stats);
  } catch (const Unsupported &) {
    if (stats.attempts == 0) throw;
  } catch (const Ambiguous &) {
    if (stats.attempts == 0) throw;
  } catch (const ResourceLimit &) {
    if (error.empty()) throw;
  }
  parser.observe_parse = {};

  const auto unanimous = votes.size() == 1 && !votes.contains("opaque");
  const char *reason = "consensus";
  if (!error.empty()) reason = "parser_error";
  else if (votes.empty()) reason = "no_readings";
  else if (fragment) reason = "fragment_only";
  else if (capped) reason = "candidate_limit";
  else if (!unanimous) reason = "unresolved_readings";
  auto counts = Json::object();
  for (const auto &[label, count] : votes) counts.set(label, Json::number(count));
  auto out = Json::object();
  out.set("request_sha256", Json::string(sha256(text)));
  out.set("lexical", Json::string(creation_request(text) ? "request" : "review"));
  out.set("scoped", Json::string(reason == std::string_view("consensus")
                                     ? votes.begin()->first : "review"));
  out.set("decision_reason", Json::string(reason));
  out.set("vote_counts", counts);
  out.set("parse_attempts", Json::number(stats.attempts));
  out.set("readings", Json::number(stats.readings));
  out.set("fragment", Json::boolean(fragment));
  out.set("candidate_limit", Json::boolean(capped));
  out.set("parser_error", error.empty() ? Json{} : Json::string(error));
  return out;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 3) throw Unsupported("usage: v5-modal-scope REPO REQUEST_ARRAY.json");
  SemanticParser parser(argv[1]);
  auto requests = Json::parse(read_file(argv[2], 512 * 1024));
  if (!requests.is_array() || requests.size() == 0 || requests.size() > 128)
    throw Unsupported("Expected an array of 1 to 128 requests");
  auto results = Json::array();
  for (const auto &request : requests.items()) {
    auto text = request.text();
    if (!request.is_string() || text.empty() || text.size() > AceClient::sentence_byte_limit ||
        text.find_first_of("\r\n\0", 0, 3) != std::string::npos)
      throw Unsupported("Expected a bounded single input line per request");
    results.push(inspect(parser, text));
  }
  auto report = Json::object();
  report.set("schema", Json::string("unllm.modal-scope-diagnostic/1"));
  report.set("cases", results);
  std::cout << report.dump() << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

// H5a speech-act diagnostic. This tool cannot admit or build a program.
#include "unllm/symbolic/grounding.h"
#include "unllm/symbolic/semantics.h"

#include <algorithm>
#include <iostream>
#include <set>
#include <string_view>

using namespace unllm::native;
namespace {
std::string_view argument(const Predication &ep, const std::string &name) {
  auto it = ep.args.find(name);
  return it == ep.args.end() ? std::string_view{} : it->second;
}

std::string_view property(const Mrs &mrs, std::string_view variable,
                          const std::string &name) {
  auto it = mrs.variables.find(std::string(variable));
  if (it == mrs.variables.end()) return {};
  auto value = it->second.find(name);
  return value == it->second.end() ? std::string_view{} : value->second;
}

// Accept an explicit qeq constraint or a direct label. Conflicting links
// cannot determine a scope edge.
std::string scope_label(const Mrs &mrs, std::string_view handle) {
  if (handle.empty()) return {};
  std::string label;
  for (const auto &constraint : mrs.hcons.items()) {
    if (constraint["hi"].text() != handle) continue;
    if (!label.empty() || constraint["relation"].text() != "qeq") return {};
    label = constraint["lo"].text();
  }
  return label.empty() ? std::string(handle) : label;
}

bool creation(const Predication &ep) {
  static const std::set<std::string> verbs{"write", "create", "generate",
                                           "build", "make"};
  return ep.predicate.find("_v_") != std::string::npos &&
         verbs.contains(lemma(ep.predicate));
}

bool negative(const Predication &ep) {
  return ep.predicate == "neg" || ep.predicate == "_never_a_1";
}

bool modal(const Predication &ep) {
  return ep.predicate == "_can_v_modal" || ep.predicate == "_could_v_modal" ||
         ep.predicate == "_will_v_modal" || ep.predicate == "_would_v_modal";
}

bool polite(const Mrs &mrs, const Predication &ep) {
  return std::any_of(mrs.rels.begin(), mrs.rels.end(), [&](const auto &marker) {
    return (marker.predicate == "polite" || marker.predicate == "_please_a_1") &&
           marker.label == ep.label && argument(marker, "ARG1") == argument(ep, "ARG0");
  });
}

const Predication *scope_event(const Mrs &mrs, const std::string &label,
                               bool root) {
  const Predication *match = nullptr;
  for (const auto &ep : mrs.rels) {
    if (ep.label != label) continue;
    if (root ? argument(ep, "ARG0") != mrs.index
             : !creation(ep) && !negative(ep) && !modal(ep))
      continue;
    if (match) return nullptr;
    match = &ep;
  }
  return match;
}

std::string_view vote(const Mrs &mrs) {
  auto force = property(mrs, mrs.index, "SF");
  auto *ep = scope_event(mrs, scope_label(mrs, mrs.top), true);
  const Predication *modal_event = nullptr;
  bool negated = false;
  std::set<std::string> seen;
  while (ep && seen.insert(ep->label).second) {
    if (creation(*ep)) {
      auto actor = property(mrs, argument(*ep, "ARG1"), "PERS");
      if (actor == "2" && force == "comm" && !modal_event)
        return negated ? "prohibition" : "request";
      if (force != "ques" || !modal_event) return "opaque";
      if (actor == "2") {
        if (polite(mrs, *ep) || polite(mrs, *modal_event))
          return negated ? "prohibition" : "request";
        return "review";
      }
      if ((actor == "1" || actor == "3") &&
          (modal_event->predicate == "_can_v_modal" ||
           modal_event->predicate == "_could_v_modal"))
        return "capability";
      return "opaque";
    }
    if (negative(*ep) && !negated)
      negated = true;
    else if (modal(*ep) && !modal_event)
      modal_event = ep;
    else
      break;
    ep = scope_event(mrs, scope_label(mrs, argument(*ep, "ARG1")), false);
  }
  return "opaque";
}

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
      ++votes[std::string(vote(reading))];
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

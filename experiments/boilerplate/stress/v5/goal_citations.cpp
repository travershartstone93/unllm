// H5a provenance check for the requirement/derivation portion of a G1 draft.
// This command neither interprets English nor admits a draft for construction.
#include "source_words.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>

using namespace unllm::native;
namespace {
void require(bool ok, const std::string &reason) {
  if (!ok)
    throw Unsupported(reason);
}
Json span(SourceSpan s) {
  auto v = Json::object();
  v.set("begin", Json::number(s.begin));
  v.set("end", Json::number(s.end));
  return v;
}
class ObligationGraph {
  std::set<std::string> names;
  std::map<std::string, std::set<std::string>> parents;

public:
  std::string insert(const Json &r) {
    auto id = required_text(r, "id");
    require(id.size() <= 128 && names.insert(id).second,
            "Invalid or duplicate obligation ID: " + id);
    required_text(r, "text");
    return id;
  }
  void derive(const Json &derived) {
    require(derived.is_array() && derived.size() <= 128,
            "Invalid derived obligations");
    for (auto r : derived.items()) {
      fields_only(r, {"id", "text", "from"});
      auto id = insert(r);
      auto refs = r["from"];
      require(refs.is_array() && refs.size() && refs.size() <= 128,
              "Missing or oversized derivation");
      for (auto parent : refs.items())
        require(parent.is_string() && parents[id].insert(parent.text()).second,
                "Duplicate or invalid derivation reference");
    }
    std::set<std::string> ready = names;
    for (const auto &[id, refs] : parents) {
      ready.erase(id);
      for (const auto &ref : refs)
        require(names.contains(ref), "Unknown obligation: " + ref);
    }
    // A derived obligation is grounded only after all its antecedents are.
    for (;;) {
      const auto previous = ready.size();
      for (const auto &[id, refs] : parents)
        if (std::includes(ready.begin(), ready.end(), refs.begin(), refs.end()))
          ready.insert(id);
      if (previous == ready.size())
        break;
    }
    require(ready == names, "Cycle in derived obligations");
  }
};
struct Located {
  size_t first, last;
}; // inclusive zero-based token indices
Json check_citations(const Json &input) {
  fields_only(input, {"request", "goal"});
  const auto request = required_text(input, "request");
  auto goal = input["goal"];
  require(request.size() <= 32768, "Request exceeds citation budget");
  require(goal["version"].is_integer() && goal["version"].integer() == 1 &&
              goal["kind"].text() == "application_goal",
          "Expected G1 application_goal version 1");
  auto requirements = goal["requirements"];
  require(requirements.is_array() && requirements.size() &&
              requirements.size() <= 128,
          "Expected one to 128 explicit obligations");
  SourceWords words(request);
  const auto &tokens = words.spans();
  require(!tokens.empty(), "Request has no visible tokens");
  std::map<size_t, size_t> ends;
  for (size_t i = 0; i < tokens.size(); ++i)
    ends.emplace(tokens[i].end, i);
  ObligationGraph graph;
  auto locations = Json::object(), ambiguous = Json::array();
  std::vector<bool> covered(tokens.size());
  for (auto r : requirements.items()) {
    fields_only(r, {"id", "text", "quote", "words"});
    auto id = graph.insert(r), quote = required_text(r, "quote");
    std::vector<Located> matches;
    if (r.contains("words")) {
      auto range = words.resolve(r["words"]);
      require(words.text(range) == quote,
              "Quote disagrees with specified words for " + id);
      matches.push_back({size_t(r["words"].at(0).integer() - 1),
                         size_t(r["words"].at(1).integer() - 1)});
    } else {
      for (size_t i = 0; i < tokens.size(); ++i) {
        const size_t start = tokens[i].begin;
        auto end = ends.find(start + quote.size());
        if (end != ends.end() &&
            request.compare(start, quote.size(), quote) == 0) {
          matches.push_back({i, end->second});
          if (matches.size() == 2)
            break;
        }
      }
    }
    require(!matches.empty(), "No whole-word source citation for " + id);
    if (matches.size() > 1) {
      ambiguous.push(Json::string(id));
      continue;
    }
    const auto [first, last] = matches.front();
    locations.set(id, span({tokens[first].begin, tokens[last].end}));
    std::fill(covered.begin() + first, covered.begin() + last + 1, true);
  }
  graph.derive(goal["derived"]);
  auto unquoted = Json::array();
  for (size_t i = 0; i < tokens.size();) {
    if (covered[i]) {
      ++i;
      continue;
    }
    const auto first = i++;
    while (i < tokens.size() && !covered[i])
      ++i;
    unquoted.push(span({tokens[first].begin, tokens[i - 1].end}));
  }
  auto result = Json::object();
  result.set("schema", Json::string("unllm.goal-citations/1"));
  result.set("stage", Json::string("source_provenance"));
  result.set("status", Json::string(ambiguous.size()  ? "ambiguous_quote"
                                    : unquoted.size() ? "review_unquoted_source"
                                                      : "located"));
  result.set("request_sha256", Json::string(sha256(request)));
  result.set("goal_sha256", Json::string(digest(goal)));
  result.set("locations", locations);
  result.set("unquoted", unquoted);
  result.set("ambiguous", ambiguous);
  result.set("admitted", Json::boolean(false));
  return result;
}
} // namespace
int main() try {
  auto result =
      check_citations(Json::parse(read_file("/dev/stdin", 512 * 1024)));
  std::cout << canonical(result) << '\n';
  return result["status"].text() == "located" ? 0 : 2;
} catch (const std::exception &e) {
  auto result = Json::object();
  result.set("schema", Json::string("unllm.goal-citations/1"));
  result.set("status", Json::string("invalid"));
  result.set("reason", Json::string(e.what()));
  result.set("admitted", Json::boolean(false));
  std::cout << canonical(result) << '\n';
  return 2;
}

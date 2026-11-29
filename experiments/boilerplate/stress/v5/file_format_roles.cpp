#include "file_format_roles.h"

#include "source_words.h"
#include "unllm/symbolic/mrs.h"

#include <algorithm>
#include <cstdlib>
#include <list>
#include <optional>
#include <set>
#include <string_view>

namespace unllm::native::experiment {
namespace {
thread_local DraftFormatRoleScope *draft_role_scope = nullptr;

std::string ascii_lower(std::string word) {
  for (auto &ch : word)
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
  return word;
}

struct Anchor {
  SourceSpan format, noun;
};

std::optional<Anchor> json_array_anchor(const std::string &quote) {
  if (quote.empty() || quote.size() > AceClient::sentence_byte_limit) return {};
  const SourceWords words(quote);
  const auto &spans = words.spans();
  std::optional<Anchor> anchor;
  bool quoted = false;
  for (std::size_t i = 0; i < spans.size(); ++i) {
    const auto token = ascii_lower(words.text(spans[i]));
    if (token == "\"" || token == "“" || token == "”") {
      quoted = !quoted;
      continue;
    }
    if (quoted) continue;
    if (token == "not" || token == "no" || token == "never" || token == "or" ||
        token == "if" || token == "unless" || token == "?" || token == ";" ||
        token.ends_with("n't") || token.ends_with("n’t") ||
        (token == "." && i + 1 < spans.size())) return {};
    if (token == "plain" && i + 1 < spans.size() &&
        (ascii_lower(words.text(spans[i + 1])) == "text" || words.text(spans[i + 1]) == "-")) return {};
    if (token != "json") continue;
    if (anchor || i + 1 == spans.size() || ascii_lower(words.text(spans[i + 1])) != "array") return {};
    anchor = Anchor{spans[i], spans[i + 1]};
  }
  if (quoted) return {};
  return anchor;
}

std::string argument(const Predication &prediction, const char *key) {
  const auto found = prediction.args.find(key);
  return found == prediction.args.end() ? std::string{} : found->second;
}

bool anchored(const Predication &prediction, SourceSpan span) {
  return prediction.span.size() == 2 &&
         prediction.span.at(0).integer() == static_cast<std::int64_t>(span.begin) &&
         prediction.span.at(1).integer() == static_cast<std::int64_t>(span.end);
}

std::set<std::string> array_entities(const Mrs &reading, const Anchor &anchor) {
  std::set<std::string> names, arrays, formatted;
  for (const auto &term : reading.rels) {
    if (term.predicate == "named" && anchored(term, anchor.format) &&
        ascii_lower(argument(term, "CARG")) == "json")
      names.insert(argument(term, "ARG0"));
    if (term.predicate == "_array_n_1" && anchored(term, anchor.noun))
      arrays.insert(argument(term, "ARG0"));
  }
  for (const auto &edge : reading.rels)
    if (edge.predicate == "compound" && names.contains(argument(edge, "ARG2")) &&
        arrays.contains(argument(edge, "ARG1")))
      formatted.insert(argument(edge, "ARG1"));
  return formatted;
}

std::string action_role(const std::string &predicate) {
  if (predicate.starts_with("_read_v_") || predicate == "_arrive_v_1" || predicate == "_supply_v_1")
    return "input";
  if (predicate.starts_with("_write_v_") || predicate == "_return_v_1" ||
      predicate == "_save_v_1" || predicate == "_produce_v_1")
    return "output";
  return {};
}

bool processor(const Mrs &reading, const std::string &entity) {
  return !entity.empty() && std::ranges::any_of(reading.rels, [&](const Predication &term) {
    return argument(term, "ARG0") == entity &&
           (term.predicate == "_counter_n_1" || term.predicate == "_program_n_1" ||
            term.predicate == "_application_n_1" || term.predicate == "_function_n_of");
  });
}

std::string relation_for(const Mrs &reading, const Predication &action, const std::string &array) {
  const auto &pred = action.predicate;
  const auto event = argument(action, "ARG0");
  if (pred == "_supply_v_1" && argument(action, "ARG1").starts_with("i") &&
      argument(action, "ARG2") == array) {
    if (processor(reading, argument(action, "ARG3"))) return "ARG2 supplied to processor ARG3";
    for (const auto &edge : reading.rels)
      if (edge.predicate.starts_with("_to_p") && argument(edge, "ARG1") == event &&
          processor(reading, argument(edge, "ARG2"))) return "ARG2 supplied to processor via " + edge.predicate;
    return {};
  }
  if ((pred.starts_with("_read_v_") || action_role(pred) == "output") &&
      argument(action, "ARG2") == array) return "ARG2";
  for (const auto &edge : reading.rels) {
    if (argument(edge, "ARG1") != event || argument(edge, "ARG2") != array) continue;
    if ((pred.starts_with("_read_v_") && edge.predicate.starts_with("_from_p")) ||
        (pred == "_arrive_v_1" && edge.predicate.starts_with("_in_p")) ||
        (pred.starts_with("_write_v_") && edge.predicate == "_as_p") ||
        (pred == "_save_v_1" && edge.predicate.starts_with("_in_p"))) return edge.predicate;
  }
  return {};
}

Json reading_evidence(const Mrs &reading, const Anchor &anchor, const std::string &quote) {
  const auto arrays = array_entities(reading, anchor);
  if (arrays.size() != 1) return {};
  const auto &array = *arrays.begin();
  std::set<std::string> directions;
  auto result = Json::object(), actions = Json::array();
  for (const auto &term : reading.rels) {
    if (term.predicate == "neg") return {};
    const auto role = action_role(term.predicate);
    if (role.empty()) continue;
    directions.insert(role);
    const auto relation = relation_for(reading, term, array);
    if (relation.empty() || term.span.size() != 2) continue;
    const auto begin = term.span.at(0).integer(), end = term.span.at(1).integer();
    if (begin < 0 || end <= begin || static_cast<std::size_t>(end) > quote.size()) continue;
    auto action = Json::object();
    action.set("role", Json::string(role));
    action.set("predicate", Json::string(term.predicate));
    action.set("span", term.span);
    action.set("quote", Json::string(quote.substr(begin, end - begin)));
    action.set("relation", Json::string(relation));
    actions.push(action);
  }
  if (directions.size() != 1 || !actions.size()) return {};
  result.set("role", Json::string(*directions.begin()));
  result.set("actions", actions);
  return result;
}
Json review_file_format_role(const std::string &quote, const std::filesystem::path &resources,
                             std::stop_token stop) {
  if (stop.stop_requested()) throw ProcessCancelled("Format role review cancelled");
  auto result = Json::object();
  const auto finish = [&](const char *status) {
    result.set("status", Json::string(status));
    return result;
  };
  const auto anchor = json_array_anchor(quote);
  if (!anchor) return finish("no_single_affirmative_format_anchor");
  auto span = Json::array();
  span.push(Json::number(anchor->format.begin));
  span.push(Json::number(anchor->format.end));
  result.set("format_span", span);
  result.set("format_quote", Json::string(quote.substr(anchor->format.begin,
                                                      anchor->format.end - anchor->format.begin)));
  try {
    AceClient client(resources, 4, 128, "root_informal");
    const auto parsed = client.parse(quote, after_ms(6000), stop);
    if (stop.stop_requested()) throw ProcessCancelled("Format role review cancelled");
    result.set("readings", Json::number(parsed.analyses.size()));
    if (!parsed.error.empty()) {
      result.set("diagnostic", Json::string(parsed.error));
      return finish("parser_error");
    }
    if (parsed.reached_candidate_limit) return finish("reading_limit");
    if (parsed.analyses.empty()) return finish("no_parse");
    std::set<std::string> directions, seen;
    auto actions = Json::array();
    std::size_t supported = 0;
    for (const auto &reading : parsed.analyses) {
      const auto evidence = reading_evidence(reading, *anchor, quote);
      if (evidence.null()) continue;
      ++supported;
      directions.insert(evidence["role"].text());
      for (const auto &action : evidence["actions"].items())
        if (seen.insert(canonical(action)).second) actions.push(action);
    }
    result.set("supported_readings", Json::number(supported));
    result.set("actions", actions);
    if (supported != parsed.analyses.size() || directions.size() != 1)
      return finish("no_unanimous_role");
    result.set("role", Json::string(*directions.begin()));
    return finish("role_evidence");
  } catch (const ProcessCancelled &) {
    throw;
  } catch (const std::exception &error) {
    result.set("diagnostic", Json::string(error.what()));
    return finish("parser_unavailable");
  }
}
} // namespace

Json file_format_role_evidence(const std::string &quote, const std::filesystem::path &resources) {
  return review_file_format_role(quote, resources, {});
}

bool ace_format_roles_enabled() {
  const auto *resources = std::getenv("UNLLM_ACE_FORMAT_ROLE_RESOURCES");
  return resources && *resources;
}

DraftFormatRoleScope::DraftFormatRoleScope(DraftFormatRoles &roles, std::stop_token stop)
    : roles_(roles), stop_(stop), previous_(draft_role_scope) {
  draft_role_scope = this;
}

DraftFormatRoleScope::~DraftFormatRoleScope() {
  draft_role_scope = previous_;
}

bool ace_file_format_source_conflicts(const std::string &quote, const std::string &field) {
  const auto *resources = std::getenv("UNLLM_ACE_FORMAT_ROLE_RESOURCES");
  if (!resources || !*resources) return false;
  const auto conflicts = [&](const std::string &role) {
    return (field == "input_type" && role == "output") ||
           (field == "output_type" && role == "input");
  };
  const auto scope = draft_role_scope;
  const auto stop = scope ? scope->stop_ : std::stop_token{};
  if (stop.stop_requested()) throw ProcessCancelled("Format role review cancelled");
  if (scope) {
    const auto reviewed = scope->roles_.find(quote);
    if (reviewed != scope->roles_.end()) return conflicts(reviewed->second);
  }
  // Cache capacity controls retention. A miss always reviews the quote.
  constexpr std::size_t capacity = 8;
  using Key = std::pair<std::string, std::string>;
  using Entry = std::pair<Key, Json>;
  static thread_local std::list<Entry> cache;
  Key key{resources, quote};
  const auto found = std::ranges::find(cache, key, &Entry::first);
  if (found == cache.end()) {
    auto reviewed = review_file_format_role(quote, resources, stop);
    if (stop.stop_requested()) throw ProcessCancelled("Format role review cancelled");
    if (cache.size() == capacity) cache.pop_back();
    cache.emplace_front(std::move(key), std::move(reviewed));
  } else {
    cache.splice(cache.begin(), cache, found);
  }
  const auto role = cache.front().second["role"].text();
  if (scope) scope->roles_.emplace(quote, role);
  return conflicts(role);
}
} // namespace unllm::native::experiment

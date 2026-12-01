#pragma once

#include "semantic_task.h"

#include <regex>

namespace unllm::native::experiment {
inline constexpr char run_eof_path[] = R"(["operation","trailing_run"])";
inline constexpr char run_empty_result_path[] = R"(["operation","empty_result"])";
inline constexpr char run_eof_issue[] = "run_eof_source_conflict";
inline constexpr char after_delimiter_eof_path[] = R"(["operation","after_delimiter_eof"])";
inline constexpr char without_delimiter_eof_path[] = R"(["operation","without_delimiter_eof"])";

inline bool delimited_run_goal(const Json &goal) {
  const auto operation = goal[v5::file_operation.key];
  return goal["version"].text() == v5::semantic_task_schema &&
         operation["kind"].text() == v5::consecutive_run_lengths &&
         operation["runs"].text() == "delimited";
}

// Locate an explicit condition on delimiter presence. This identifies the
// scope of a review answer and leaves the action to the reviewer.
inline const char *delimiter_scope_path(const std::string &quote) {
  if (quote.size() > 512) return nullptr;
  constexpr auto flags = std::regex::icase | std::regex::optimize;
  static const std::string delimiter = R"((?:markers?|delimiters?|boundar(?:y|ies))\b)";
  static const std::regex present(
      R"(\b(?:with|has|have|contains?|includes?)\s+(?:a|an|any|one|at\s+least\s+one)\s+)" +
          delimiter, flags);
  static const std::regex absent(
      R"(\b(?:without|no)\s+(?:(?:a|any)\s+)?)" + delimiter, flags);
  static const std::regex negated_presence(
      R"(\b(?:not|never)\s+(?:has|have|contains?|includes?)\s+)", flags);
  static const std::regex terminal(
      R"(\b(?:at\s+EOF|(?:at\s+)?(?:the\s+)?end\s+of\s+(?:the\s+)?(?:file|input)|after\s+(?:the\s+)?(?:last|final)\s+)" +
          delimiter + ")", flags);
  static const std::regex result(R"(\b(?:empty\s+(?:array|sequence)|length|counts?)\b|\[\])", flags);
  const bool has_delimiter = std::regex_search(quote, present);
  const bool lacks_delimiter = std::regex_search(quote, absent);
  if (has_delimiter == lacks_delimiter || std::regex_search(quote, negated_presence)) return nullptr;
  if (has_delimiter && std::regex_search(quote, terminal)) return after_delimiter_eof_path;
  if (lacks_delimiter && std::regex_search(quote, result)) return without_delimiter_eof_path;
  return nullptr;
}

inline bool needs_scoped_run_review(const Json &draft, const Json &locations) {
  const auto goal = draft["native_goal"];
  if (!delimited_run_goal(goal)) return false;
  const auto operation = goal[v5::file_operation.key];
  if (operation.contains("after_delimiter_eof") || operation.contains("without_delimiter_eof"))
    return true;
  const auto clauses = draft["goal"]["requirements"].items();
  return std::ranges::any_of(clauses, [&](const Json &source) {
    const auto path = delimiter_scope_path(source["quote"].text());
    return locations.contains(source["id"].text()) && path &&
           std::string_view(path) == after_delimiter_eof_path;
  });
}

inline void check_scoped_run_build_support(const Json &goal) {
  const auto operation = goal[v5::file_operation.key];
  if (!operation.contains("after_delimiter_eof") && !operation.contains("without_delimiter_eof")) return;
  const auto after = operation["after_delimiter_eof"].text();
  const auto without = operation["without_delimiter_eof"].text();
  const auto valid = [](const std::string &policy) { return policy == "include" || policy == "discard"; };
  if (!delimited_run_goal(goal) || !valid(after) || !valid(without))
    throw Unsupported("Review both EOF policies for delimiter-present and delimiter-absent input.");
  throw Unsupported("Scoped EOF remains unsupported by the file builder. After a delimiter: " +
                    after + ". Without a delimiter: " + without +
                    ". The current builder accepts one EOF rule and does not retain delimiter history.");
}

struct RunEofClaim {
  std::string_view policy, scope;
};

// These complete-clause forms cover an explicit terminal action or the
// equivalent no-marker condition. Other formulations remain for review.
inline RunEofClaim run_eof_claim(const std::string &quote) {
  if (quote.size() > 512) return {};
  constexpr auto flags = std::regex::icase | std::regex::optimize;
  static const std::string boundary = R"((?:at\s+EOF|at\s+the\s+end\s+of\s+(?:the\s+)?(?:file|input)))";
  static const std::string unfinished = R"(unfinished\s+(?:runs?|segments?|laps?))";
  static const std::string write = R"((?:write|emit|output|return))";
  static const std::string no_marker =
      R"((?:if\s+there\s+are\s+no|without)\s+(?:markers|delimiters),?\s+)";
  static const std::string empty = R"((?:an?\s+empty\s+(?:array|sequence)|\[\]))";
  static const std::regex drop_eof(
      R"((?:ignore|discard|omit)\s+(?:the\s+|any\s+)?(?:nonempty\s+)?)" +
      unfinished + "\\s+" + boundary + R"([.!]?)", flags);
  static const std::regex flush_eof(
      boundary + R"(,?\s+(?:also\s+)?)" + write +
      R"(\s+(?:the\s+)?length\s+of\s+(?:any|the|a)\s+nonempty\s+)" + unfinished + R"([.!]?)", flags);
  static const std::regex drop_without_marker(no_marker + write + "\\s+" + empty + R"([.!]?)", flags);
  static const std::regex flush_without_marker(
      no_marker + write +
      R"(\s+(?:one|a\s+single)\s+length\s+covering\s+all\s+(?:samples|readings|values|items),?\s+or\s+)" +
      empty + R"(\s+if\s+(?:there\s+are\s+no\s+(?:samples|readings|values|items)|(?:the\s+)?input\s+is\s+empty)[.!]?)", flags);
  if (std::regex_match(quote, drop_eof)) return {"discard", "end_of_file"};
  if (std::regex_match(quote, flush_eof)) return {"include", "end_of_file"};
  if (std::regex_match(quote, drop_without_marker)) return {"discard", "no_marker"};
  if (std::regex_match(quote, flush_without_marker)) return {"include", "no_marker"};
  return {};
}

inline Json run_eof_conflict(const Json &goal, const Json &source) {
  const auto operation = goal[v5::file_operation.key];
  if (!delimited_run_goal(goal)) return {};
  const auto answer = operation["trailing_run"].text();
  if (answer != "include" && answer != "discard") return {};
  const auto claim = run_eof_claim(source["quote"].text());
  if (claim.policy.empty() || claim.policy == answer) return {};
  auto conflict = Json::object();
  conflict.set("source_id", source["id"]);
  conflict.set("source_quote", source["quote"]);
  conflict.set("path", Json::parse(run_eof_path));
  conflict.set("scope", Json::string(std::string(claim.scope)));
  conflict.set("original", Json::string(std::string(claim.policy)));
  conflict.set("replacement", Json::string(answer));
  return conflict;
}
inline bool covers_run_amendment(const Json &conflict, const std::set<std::string> &paths) {
  return paths.contains(run_eof_path) &&
         (conflict["scope"].text() != "no_marker" || paths.contains(run_empty_result_path));
}
} // namespace unllm::native::experiment

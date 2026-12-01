#pragma once

#include "semantic_task.h"

#include <regex>

namespace unllm::native::experiment {
inline constexpr char run_eof_path[] = R"(["operation","trailing_run"])";
inline constexpr char run_empty_result_path[] = R"(["operation","empty_result"])";
inline constexpr char run_eof_issue[] = "run_eof_source_conflict";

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
  if (goal["version"].text() != v5::semantic_task_schema ||
      operation["kind"].text() != v5::consecutive_run_lengths ||
      operation["runs"].text() != "delimited") return {};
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

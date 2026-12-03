#pragma once

#include "reviewed_record_intake.h"

namespace v5 {

inline std::string scalar_meaning(std::string_view name) {
  std::string key;
  for (char c : name) {
    if (c >= 'A' && c <= 'Z') key += static_cast<char>(c + ('a' - 'A'));
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) key += c;
  }
  return key;
}

inline bool scalar_file_request(const std::string &request) {
  static const std::regex concept_words(R"(\b(?:checksum|unicode scalar value)\b)", std::regex::icase);
  return std::regex_search(request, concept_words);
}

inline RecordIntake ground_scalar_file(const std::string &request, const std::string &answer) {
  RecordIntake result;
  auto ask = [&](const std::string &field, const std::string &question) {
    result.questions.push(binding_admission::object({
        {"field", Json::string(field)}, {"question", Json::string(question)}}));
  };
  if (request.size() > 8192) {
    ask("request", "Provide at most 8192 bytes of file requirements.");
    return result;
  }

  using Pattern = std::pair<const char *, std::regex>;
  // A whole clause has to match. A recognized fragment cannot hide an
  // unsupported qualifier or a competing operation in the same clause.
  static const auto rules = [] {
    const std::pair<const char *, const char *> shapes[] = {
        {"purpose", R"(build a command-line utility for (?:the|a|an) [a-z]+(?: [a-z]+){0,7})"},
        {"paths", R"(it takes an input file and an output json file)"},
        {"raw", R"(read the input as raw bytes(?:, (?:up to and including|at most) ([0-9]+) bytes)?)"},
        {"scalar", R"(its input file contains one decimal json integer representing a unicode scalar value, surrounded only by optional json whitespace(?:, and is at most ([0-9]+) bytes)?)"},
        {"checksum", R"(write (?:its|the) standard ([a-z0-9-]+(?:/[a-z0-9-]+)?) checksum as an unsigned decimal json integer)"},
        {"property", R"(write a json boolean indicating whether that scalar has the unicode ([a-z][a-z0-9_ -]*) property)"},
        {"all_bytes", R"(include every byte in the checksum)"},
        {"raw_failure", R"(if the input is missing, unreadable or too long, exit with failure and preserve any existing output)"},
        {"scalar_rejections", R"(reject malformed input, surrogate code points, out-of-range values, missing files and longer inputs)"},
        {"failure", R"(on failure return nonzero and preserve any previous output)"},
        {"publication", R"(on success create or replace the output and (?:exit|return) zero)"},
        {"read_only", R"(leave the input unchanged)"}};
    std::vector<Pattern> patterns;
    for (const auto &[field, shape] : shapes) patterns.emplace_back(field, std::regex(shape, std::regex::icase));
    return patterns;
  }();

  auto citations = Json::object(), source_fields = Json::object(), captures = Json::object();
  for (const auto &[id, clause, citation] : record_source_clauses(request)) {
    citations.set(id, citation);
    std::smatch match;
    const auto pattern = std::ranges::find_if(rules, [&](const Pattern &rule) {
      return std::regex_match(clause, match, rule.second);
    });
    if (pattern == rules.end()) {
      ask(id + ".source", "This clause needs clarification: " + clause);
      continue;
    }
    const std::string field = pattern->first;
    if (source_fields.contains(field)) {
      ask(id + ".source", "Review the repeated requirement: " + clause);
      continue;
    }
    source_fields.set(field, Json::string(id));
    if (match.size() > 1 && match[1].matched) captures.set(field, Json::string(match[1].str()));
  }
  result.review.set("source_clauses", citations);
  result.review.set("grounded_fields", source_fields);
  if (!answer.empty())
    ask("answer", "This file-report review requires an explicit source clause for each rule.");

  const bool checksum = source_fields.contains("checksum");
  const bool property = source_fields.contains("property");
  if (checksum == property) {
    ask("file_report.meaning", "Name one checksum standard or one Unicode binary property.");
    return result;
  }
  const std::string domain = checksum ? "raw" : "scalar";
  const auto require = [&](const char *field, const char *question) {
    if (!source_fields.contains(field)) ask(field, question);
  };
  require("read_only", "Confirm that the input file must remain unchanged.");
  require("publication", "Confirm the successful output and exit behavior.");
  if (checksum) {
    require("paths", "Specify the input file and output JSON file.");
    require("raw", "Specify raw byte input and its inclusive byte limit.");
    require("all_bytes", "Specify whether the checksum covers every input byte.");
    require("raw_failure", "Specify failure and preservation for missing, unreadable and oversized inputs.");
  } else {
    require("scalar", "Specify the JSON scalar input grammar and inclusive byte limit.");
    require("scalar_rejections", "Specify the invalid inputs to reject.");
    require("failure", "Specify the failure status and output preservation.");
  }
  for (const auto *field : checksum ? std::initializer_list<const char *>{"scalar", "scalar_rejections", "failure"}
                                    : std::initializer_list<const char *>{"raw", "all_bytes", "raw_failure"}) {
    if (source_fields.contains(field)) ask(field, "This rule conflicts with the selected file input domain.");
  }
  const auto limit = record_limit(captures[domain].text());
  const auto meaning = scalar_meaning(captures[checksum ? "checksum" : "property"].text());
  if (source_fields.contains(domain) && !captures.contains(domain))
    ask("input.max_bytes", "Specify the inclusive input byte limit.");
  else if (source_fields.contains(domain) && (!limit || *limit > (checksum ? 4096 : 64)))
    ask("input.max_bytes", "Choose a byte bound within the reviewed file-report limit.");
  if (checksum && meaning != "crc32isohdlc" && meaning != "adler32")
    ask("file_report.meaning", "Specify an exact supported checksum standard, such as CRC-32/ISO-HDLC.");
  if (meaning.empty() || meaning.size() > 80) ask("file_report.meaning", "Name the exact file-report operation.");
  if (result.questions.size()) return result;

  const auto string = [](const std::string &s) { return Json::string(s); };
  using binding_admission::object;
  result.task = object({
      {"version", string("unllm.semantic-task/1")},
      {"input_type", string(checksum ? "application/octet-stream" : "application/json")},
      {"input", object({{"domain", string(checksum ? "raw_bytes" : "json_unicode_scalar")},
          {"max_bytes", Json::number(*limit)}, {"access", string("read_only")}})},
      {"output_type", string("application/json")},
      {"output", object({{"json_type", string(checksum ? "uint32" : "boolean")},
          {"publication", string("replace_on_success_preserve_on_failure")}})},
      {"file_report", object({{"kind", string(checksum ? "checksum" : "unicode_binary_property")},
          {"meaning", string(meaning)}})},
      {"admission", object({{"kind", string("cited_file_report")},
          {"request", string(request)}, {"source_clauses", citations}, {"fields", source_fields}})}});
  return result;
}

inline void validate_scalar_file(const Json &task) {
  fields_only(task, {"version", "input_type", "input", "output_type", "output", "file_report", "admission"});
  const auto admission = task["admission"];
  if (admission["kind"].text() == "cited_file_report") {
    const auto replay = ground_scalar_file(required_text(admission, "request"), {});
    check(!replay.task.null() && canonical(task) == canonical(replay.task),
          "Cited requirements differ from the confirmed scalar file report");
    return;
  }
  // A formal invocation can supply the same contract explicitly. The native
  // English route always goes through the citation replay above.
  fields_only(admission, {"kind"});
  check(admission["kind"].text() == "confirmed-typed-input", "Unconfirmed scalar file report");
  const auto report = task["file_report"], input = task["input"], output = task["output"];
  fields_only(report, {"kind", "meaning"});
  fields_only(input, {"domain", "max_bytes", "access"});
  fields_only(output, {"json_type", "publication"});
  const bool checksum = report["kind"].text() == "checksum";
  const auto meaning = required_text(report, "meaning");
  const auto limit = input["max_bytes"].integer(-1);
  check(task["version"].text() == "unllm.semantic-task/1" &&
        (checksum || report["kind"].text() == "unicode_binary_property") &&
        meaning == scalar_meaning(meaning) && meaning.size() <= 80 &&
        (!checksum || meaning == "crc32isohdlc" || meaning == "adler32") &&
        task["input_type"].text() == (checksum ? "application/octet-stream" : "application/json") &&
        input["domain"].text() == (checksum ? "raw_bytes" : "json_unicode_scalar") &&
        input["access"].text() == "read_only" && input["max_bytes"].is_integer() &&
        input["max_bytes"].dump() == std::to_string(limit) && limit >= 0 && limit <= (checksum ? 4096 : 64) &&
        task["output_type"].text() == "application/json" &&
        output["json_type"].text() == (checksum ? "uint32" : "boolean") &&
        output["publication"].text() == "replace_on_success_preserve_on_failure",
        "Invalid scalar file report domain, bound, result type or publication policy");
}

} // namespace v5

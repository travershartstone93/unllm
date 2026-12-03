#pragma once

#include "reviewed_record_intake.h"
#include "reviewed_named_file_intake.h"
#include "reviewed_scalar_names.h"

namespace v5 {


inline bool scalar_file_request(const std::string &request) {
  static const std::regex concept_words(
      R"(\b(?:checksum|unicode scalar value|unicode [a-z][a-z0-9_ -]{0,79} property)\b)", std::regex::icase);
  static const std::regex field_assignment(R"(\bfield is\b)", std::regex::icase);
  return std::regex_search(request, concept_words) ||
      (named_file_report_request(request) && std::regex_search(request, field_assignment));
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

  if (named_file_report_request(request)) return ground_named_file_report(request, answer);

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
  const auto meaning = scalar_operation_name(checksum, captures[checksum ? "checksum" : "property"].text());
  if (source_fields.contains(domain) && !captures.contains(domain))
    ask("input.max_bytes", "Specify the inclusive input byte limit.");
  else if (source_fields.contains(domain) && (!limit || *limit > (checksum ? 4096 : 64)))
    ask("input.max_bytes", "Choose a byte bound within the reviewed file-report limit.");
  if (meaning.empty()) ask("file_report.meaning", checksum
      ? "Specify one exact reviewed checksum standard."
      : "Specify one standard Unicode binary property name or alias.");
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

inline bool named_file_report(const Json &task) {
  return task["file_report"].contains("fields");
}

inline Json requested_file_fields(const Json &task) {
  const auto report = task["file_report"];
  if (named_file_report(task)) return report["fields"];
  auto fields = Json::array();
  fields.push(binding_admission::object({{"kind", report["kind"]}, {"meaning", report["meaning"]},
      {"json_type", task["output"]["json_type"]}}));
  return fields;
}

inline void validate_scalar_file(const Json &task) {
  fields_only(task, {"version", "input_type", "input", "output_type", "output", "file_report", "admission"});
  const auto admission = task["admission"];
  if (admission["kind"].text() == "cited_file_report") {
    const auto replay = ground_scalar_file(required_text(admission, "request"), {});
    check(!replay.task.null() && canonical(task) == canonical(replay.task),
          "Cited requirements differ from the confirmed file report");
  } else {
    fields_only(admission, {"kind"});
    check(admission["kind"].text() == "confirmed-typed-input", "Unconfirmed file report");
  }

  const auto report = task["file_report"], input = task["input"], output = task["output"];
  const bool named = named_file_report(task);
  if (named) fields_only(report, {"fields"});
  else fields_only(report, {"kind", "meaning"});
  fields_only(input, {"domain", "max_bytes", "access"});
  fields_only(output, {"json_type", "publication"});
  const bool raw = task["input_type"].text() == "application/octet-stream";
  const auto limit = input["max_bytes"].integer(-1);
  check(task["version"].text() == "unllm.semantic-task/1" &&
        (raw || task["input_type"].text() == "application/json") &&
        input["domain"].text() == (raw ? "raw_bytes" : "json_unicode_scalar") &&
        input["access"].text() == "read_only" && input["max_bytes"].is_integer() &&
        input["max_bytes"].dump() == std::to_string(limit) && limit >= 0 && limit <= (raw ? 4096 : 64) &&
        task["output_type"].text() == "application/json" &&
        output["json_type"].text() == (named ? "object" : raw ? "uint32" : "boolean") &&
        output["publication"].text() == "replace_on_success_preserve_on_failure",
        "Invalid file report domain, bound, result type or publication policy");
  const auto fields = requested_file_fields(task);
  check(fields.is_array() && fields.size() > 0 && fields.size() <= 8,
        "Specify between one and eight report fields");
  std::set<std::string> names;
  for (const auto &field : fields.items()) {
    if (named) {
      fields_only(field, {"name", "kind", "meaning", "json_type"});
      const auto name = required_text(field, "name");
      check(valid_report_field(name) && names.insert(name).second,
            "Invalid or duplicate JSON report field: " + name);
    }
    const auto meaning = required_text(field, "meaning");
    check(field["kind"].text() == (raw ? "checksum" : "unicode_binary_property") &&
          field["json_type"].text() == (raw ? "uint32" : "boolean") &&
          meaning == scalar_operation_name(raw, meaning),
          "Report operation crosses the input domain, JSON type or reviewed standard");
  }
}

} // namespace v5

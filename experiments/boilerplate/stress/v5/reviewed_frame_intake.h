#pragma once

#include "reviewed_record_intake.h"

namespace v5 {

inline bool frame_inventory_request(const std::string &request) {
  static const std::regex format(R"(\b(?:zstandard|zstd)\b)", std::regex::icase);
  static const std::regex object_report(R"(\bjson object\b)", std::regex::icase);
  return std::regex_search(request, format) && std::regex_search(request, object_report);
}

inline RecordIntake ground_frame_inventory(const std::string &request, const std::string &answer) {
  using binding_admission::object;
  RecordIntake result;
  auto ask = [&](const std::string &field, const std::string &question) {
    result.questions.push(object({{"field", Json::string(field)}, {"question", Json::string(question)}}));
  };
  if (request.size() > 8192) {
    ask("request", "Provide at most 8192 bytes of report requirements.");
    return result;
  }
  using Pattern = std::pair<const char *, std::regex>;
  static const auto rules = [] {
    const std::pair<const char *, const char *> shapes[] = {
        {"purpose", R"(build a command-line report(?: for (?:our|the|a|an) [a-z]+(?: [a-z]+){0,9})?)"},
        {"arguments", R"((?:the program|it) takes [a-z0-9_-]+\.zst and [a-z0-9_-]+\.json)"},
        {"input.max_bytes", R"(read at most ([0-9]+) bytes of input, rejecting a longer file, an unreadable file, or a file beginning with a skippable frame)"},
        {"input.frame", R"((?:inspect|read) the first standard frame without decompressing it)"},
        {"output.object", R"((?:write|produce) a json object(?: with (one|two|three|[1-8]) fields?)?)"},
        {"declared_size", R"rule(in ([a-z0-9_]{1,48}) put the unsigned size (?:promised by its header|declared in its header), the string "unknown" when the header omits that size, or the string "invalid" when that declaration cannot be read)rule"},
        {"compressed_extent", R"rule(in ([a-z0-9_]{1,48}) put the number of input bytes after the first complete compressed frame, or the string "invalid" if its compressed extent cannot be read)rule"},
        {"independent_fields", R"(preserve the distinction between an unreadable extent and a readable size declaration)"},
        {"success", R"(return zero when the report is written)"},
        {"failure", R"(on failure return nonzero and preserve any existing (?:report|output))"},
        {"input.read_only", R"((?:always )?leave the input unchanged)"}};
    std::vector<Pattern> compiled;
    for (const auto &[name, shape] : shapes)
      compiled.emplace_back(name, std::regex(shape, std::regex::icase));
    return compiled;
  }();

  auto clauses = Json::object(), source_fields = Json::object(), fields = Json::array();
  std::set<std::string> outputs;
  std::optional<std::int64_t> limit, field_count;
  for (const auto &[id, clause, citation] : record_source_clauses(request)) {
    clauses.set(id, citation);
    std::smatch match;
    const auto found = std::ranges::find_if(rules, [&](const Pattern &rule) {
      return std::regex_match(clause, match, rule.second);
    });
    if (found == rules.end()) {
      ask(id + ".source", "This clause needs clarification: " + clause);
      continue;
    }
    const std::string name = found->first;
    if (source_fields.contains(name)) {
      ask(id + ".source", "Review the repeated report requirement: " + clause);
      continue;
    }
    source_fields.set(name, Json::string(id));
    if (name == "input.max_bytes") {
      limit = record_limit(match[1].str());
    } else if (name == "output.object" && match[1].matched) {
      const auto count = normalized_algorithm(match[1].str());
      if (count == "one") field_count = 1;
      else if (count == "two") field_count = 2;
      else if (count == "three") field_count = 3;
      else field_count = record_limit(count);
    } else if (name == "declared_size" || name == "compressed_extent") {
      const auto output = match[1].str();
      const bool declared = name == "declared_size";
      if (!outputs.insert(output).second) ask(id + ".output", "Choose a distinct JSON field name.");
      fields.push(object({{"field", Json::string(name)}, {"output_name", Json::string(output)},
          {"unit", Json::string(declared ? "declared_uncompressed_bytes" : "compressed_first_frame_bytes")},
          {"projection", Json::string(declared ? "byte_count" : "remaining_input_bytes")},
          {"tags", Json::parse(declared ? R"(["known","unknown","invalid"])" : R"(["known","invalid"])")}}));
    }
  }
  result.review.set("source_clauses", clauses);
  result.review.set("grounded_fields", source_fields);
  result.review.set("frame_fields", fields);
  if (!answer.empty()) ask("answer", "State changes in the cited report requirements.");
  const auto require = [&](const char *field, const char *question) {
    if (!source_fields.contains(field)) ask(field, question);
  };
  require("arguments", "Specify the Zstandard input file and JSON output file.");
  require("input.frame", "Confirm which frame to inspect and whether to decompress it.");
  require("output.object", "Specify how to publish the report fields.");
  require("success", "Specify the exit status when the report is published.");
  require("failure", "Specify how a failure affects the existing output.");
  require("input.read_only", "Specify whether the input file may change.");
  if (!limit || *limit < 1 || *limit > 4096)
    ask("input.max_bytes", "Specify a reviewed bound from 1 to 4096 bytes, including the input refusal rules.");
  if (!fields.size() || (field_count && *field_count != static_cast<std::int64_t>(fields.size())))
    ask("output.fields", "Specify the meaning and failure tags of each JSON field.");
  if (source_fields.contains("independent_fields") && fields.size() < 2)
    ask("independent_fields", "Specify both the declaration and extent fields.");
  if (result.questions.size()) return result;

  result.task = object({
      {"schema", Json::string("unllm.frame-inventory-task/1")},
      {"input_type", Json::string("application/zstd")},
      {"max_input_bytes", Json::number(*limit)}, {"first_frame", Json::string("standard")},
      {"output_type", Json::string("application/json")},
      {"publication", Json::string("replace_on_success_preserve_on_failure")},
      {"fields", fields}, {"admission", object({{"request", Json::string(request)},
        {"source_clauses", clauses}, {"fields", source_fields}})}});
  return result;
}
} // namespace v5

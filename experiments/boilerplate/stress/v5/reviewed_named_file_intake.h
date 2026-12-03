#pragma once

#include "reviewed_record_intake.h"
#include "reviewed_scalar_names.h"
#include <unicode/utf8.h>

namespace v5 {

inline bool named_file_report_request(const std::string &request) {
  static const std::regex object(R"(\bwrite a json object\b)", std::regex::icase);
  return std::regex_search(request, object);
}

inline bool valid_report_field(const std::string &name) {
  if (name.empty() || name.size() > 64) return false;
  const auto length = static_cast<int32_t>(name.size());
  const auto *bytes = reinterpret_cast<const uint8_t *>(name.data());
  for (int32_t i = 0; i < length;) {
    UChar32 code_point;
    U8_NEXT(bytes, i, length, code_point);
    if (code_point < 0x20 || code_point == 0x7f) return false;
  }
  return true;
}

inline RecordIntake ground_named_file_report(const std::string &request, const std::string &answer) {
  using binding_admission::object;
  RecordIntake result;
  auto ask = [&](const std::string &field, const std::string &question) {
    result.questions.push(object({{"field", Json::string(field)}, {"question", Json::string(question)}}));
  };

  using Pattern = std::pair<const char *, std::regex>;
  static const auto rules = [] {
    const std::pair<const char *, const char *> shapes[] = {
        {"context", R"((?:two|multiple|several) [a-z]+(?: [a-z]+){0,5} use different checksum standards)"},
        {"purpose", R"(build a command-line (?:tool|utility)( so i can (?:send|share|use|compare) both results from the same [a-z]+)?)"},
        {"paths", R"((?:it|the program) takes (?:a source|an input) file and (?:a report path|an output path|an output json file))"},
        {"input.scope", R"(read (?:every|all) byte[s]? of the (?:input|source)(?:, including zero bytes)?)"},
        {"input.max_bytes", R"(accept empty files and files (?:up to and including|up to|at most) ([0-9]+) bytes)"},
        {"output.shape", R"((?:in the report )?write a json object with (one|two|three|four|five|six|seven|eight|[1-8]) unsigned decimal integers?)"},
        {"read_only", R"(leave the (?:source|input) unchanged)"},
        {"publication", R"(create or replace the (?:report|output) and exit zero on success)"},
        {"failure", R"(for missing, unreadable,? or oversized input, exit nonzero and preserve the previous (?:report|output)(?:, including its absence)?)"}};
    std::vector<Pattern> compiled;
    for (const auto &[name, shape] : shapes)
      compiled.emplace_back(name, std::regex(shape, std::regex::icase));
    return compiled;
  }();
  const std::string key = R"key(("[^"\\]*(?:\\.[^"\\]*)*"|[a-z0-9_][a-z0-9_.-]{0,63}))key";
  static const std::regex field_start("^(?:the )?" + key + " field is ", std::regex::icase);
  static const std::regex assignment("(?:the )?" + key +
      R"((?: field is )(the |its )?([a-z0-9-]+(?:/[a-z0-9-]+)?)( of the (?:whole|complete) (?:input|source)| over all input bytes)?)" +
      "(?=$| and (?:the )?" + key + " field is )",
      std::regex::icase);
  static constexpr std::string_view cardinal_names[] = {
      "", "one", "two", "three", "four", "five", "six", "seven", "eight"};

  auto clauses = Json::object(), source_fields = Json::object(), field_citations = Json::array();
  auto fields = Json::array();
  std::set<std::string> names, standards;
  std::optional<std::int64_t> limit, count;
  bool both = false;
  for (const auto &[id, clause, citation] : record_source_clauses(request, true)) {
    clauses.set(id, citation);
    std::smatch matched;
    const auto pattern = std::ranges::find_if(rules, [&](const Pattern &rule) {
      return std::regex_match(clause, matched, rule.second);
    });
    if (pattern != rules.end()) {
      const std::string part = pattern->first;
      if (source_fields.contains(part)) {
        ask(id + ".source", "Review the repeated report requirement: " + clause);
        continue;
      }
      source_fields.set(part, Json::string(id));
      if (part == "input.max_bytes") limit = record_limit(matched[1].str());
      if (part == "output.shape") {
        const auto size = normalized_algorithm(matched[1].str());
        const auto word = std::ranges::find(cardinal_names, size);
        if (word == std::end(cardinal_names)) count = record_limit(size);
        else count = word - std::begin(cardinal_names);
      }
      if (part == "purpose") both = matched[1].matched;
      continue;
    }
    if (!std::regex_search(clause, field_start)) {
      ask(id + ".source", "This clause needs clarification: " + clause);
      continue;
    }
    std::size_t offset = 0;
    auto add_field = [&](const std::smatch &field) {
      auto name = field[1].str();
      if (name.starts_with('"')) {
        try { name = Json::parse(name).text(); }
        catch (const std::exception &) { name.clear(); }
      }
      if (!valid_report_field(name)) {
        ask(id + ".field", "Give this report field a valid JSON name.");
        return;
      }
      const auto standard = field[3].str();
      const auto meaning = scalar_operation_name(true, standard);
      const auto begin = citation["begin"].integer() + static_cast<std::int64_t>(offset);
      const auto text = field[0].str();
      field_citations.push(object({{"name", Json::string(name)}, {"standard", Json::string(standard)},
          {"clause", Json::string(id)}, {"begin", Json::number(begin)},
          {"end", Json::number(begin + static_cast<std::int64_t>(text.size()))},
          {"quote", Json::string(text)}}));
      if (!names.insert(name).second) {
        ask(id + ".field", "Assign exactly one operation to the JSON field " + name + ".");
        return;
      }
      if (meaning.empty()) {
        ask(id + ".field", "Specify an exact reviewed checksum standard for " + name + ".");
        return;
      }
      standards.insert(meaning);
      fields.push(object({{"name", Json::string(name)}, {"kind", Json::string("checksum")},
                          {"meaning", Json::string(meaning)}, {"json_type", Json::string("uint32")}}));
    };
    while (offset < clause.size()) {
      std::smatch field;
      if (!std::regex_search(clause.cbegin() + offset, clause.cend(), field, assignment,
                             std::regex_constants::match_continuous) ||
          (!field[4].matched && normalized_algorithm(field[2].str()) != "its ")) {
        ask(id + ".field", "Name a report field and specify its standard over the complete input: " +
                           clause.substr(offset));
        break;
      }
      add_field(field);
      offset += field.length();
      if (offset != clause.size()) offset += std::string_view(" and ").size();
    }
  }
  result.review.set("source_clauses", clauses);
  result.review.set("grounded_fields", source_fields);
  result.review.set("field_citations", field_citations);
  if (!answer.empty()) ask("answer", "State changes in the cited file or report requirements.");
  const auto require = [&](const char *field, const char *message) {
    if (!source_fields.contains(field)) ask(field, message);
  };
  require("paths", "Specify a single input file and a JSON report destination.");
  require("input.scope", "Specify that each checksum uses every byte of the same input.");
  require("read_only", "Specify how to preserve the input.");
  require("publication", "Specify when to create or replace the report.");
  require("failure", "Specify how failed input affects the report.");
  if (!limit || *limit > 4096) ask("input.max_bytes", "Specify an inclusive byte limit from 0 to 4096.");
  if (!count || *count != static_cast<std::int64_t>(fields.size()) || !fields.size() || (both && *count != 2))
    ask("output.fields", "Specify the declared number of distinct unsigned JSON fields and their standards.");
  if (source_fields.contains("context") && standards.size() != fields.size())
    ask("output.standards", "The different-standard requirement needs distinct checksum standards.");
  if (result.questions.size()) return result;

  result.task = object({
      {"version", Json::string("unllm.semantic-task/1")},
      {"input_type", Json::string("application/octet-stream")},
      {"input", object({{"domain", Json::string("raw_bytes")}, {"max_bytes", Json::number(*limit)},
                        {"access", Json::string("read_only")}})},
      {"output_type", Json::string("application/json")},
      {"output", object({{"json_type", Json::string("object")},
          {"publication", Json::string("replace_on_success_preserve_on_failure")}})},
      {"file_report", object({{"fields", fields}})},
      {"admission", object({{"kind", Json::string("cited_file_report")}, {"request", Json::string(request)},
          {"source_clauses", clauses}, {"fields", source_fields}, {"field_citations", field_citations}})}});
  return result;
}

} // namespace v5

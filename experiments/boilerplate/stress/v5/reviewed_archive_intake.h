#pragma once

#include "reviewed_record_intake.h"

namespace v5 {
inline RecordIntake ground_archive_record_intake(const std::string &request,
                                                 const std::string &answer,
                                                 const PartialClauseReview &partial_review = {}) {
  using binding_admission::object;
  RecordIntake result;
  auto ask = [&](const std::string &field, const std::string &message) {
    result.questions.push(object({{"field", Json::string(field)}, {"question", Json::string(message)}}));
  };
  if (request.size() > 8192) {
    ask("request", "Provide the file rules in a bounded request of at most 8192 bytes.");
    return result;
  }
  if (!answer.empty()) ask("answer", "State any unresolved archive rule in the request.");
  constexpr auto icase = std::regex_constants::icase;
  struct Rule {
    const char *field;
    std::regex grammar;
    const char *clarification;
  };
  static const Rule rules[] = {
      {"invocation", std::regex(R"(build a cli tool program input\.zip output\.json(?: for an? [a-z-]+(?: [a-z-]+){0,3})?)", icase),
       "Is this a ZIP input and JSON output command with two paths?"},
      {"input.member_selection", std::regex(R"((?:consider|read) regular-file entry names in (?:the order the zip reader reports them|reported archive order))", icase),
       "Which members and order should the ZIP reader produce?"},
      {"input.encoding", std::regex(R"(use each reported name's utf-8 bytes as one record)", icase),
       "Should each record be the UTF-8 bytes of one reported name?"},
      {"input.directories", std::regex(R"(ignore directory entries)", icase), nullptr},
      {"input.bound_and_failure", std::regex(R"(every selected name may contain at most ([0-9]+(?:,[0-9]{3})*) bytes; if any exceeds that limit or the input cannot be read, exit nonzero and preserve both the input and any existing output)", icase),
       "What is the byte limit per name and what should happen on oversized or unreadable input?"},
      {"composition.map", std::regex(R"(compute the standard ([a-z0-9-]+) for each such name, expressed as a lowercase hexadecimal string)", icase),
       "Which algorithm and representation should the digest use for each name?"},
      {"composition.reduction", std::regex(R"(return the zero-based position of the first (?:largest|maximum) digest by bytewise lexicographic order, as a json array containing one integer)", icase),
       "Which digest position, comparison, and JSON shape should the program return?"},
      {"composition.empty", std::regex(R"(write \[([0-9]+)\] when the archive contains no regular files)", icase),
       "What should the singleton output contain for an empty selection?"},
      {"output.publication", std::regex(R"(on success create or replace output and leave input unchanged)", icase),
       "Should successful publication replace the output while preserving the input?"},
      {"invocation.arguments", std::regex(R"(the executable receives only input and output)", icase), nullptr}
  };
  auto citations = Json::object(), obligations = Json::array(), fields = Json::object();
  auto partial_evidence=Json::object();
  std::optional<std::int64_t> maximum, empty;
  std::string algorithm;
  for (const auto &[id, clause, citation] : record_source_clauses(request)) {
    obligations.push(Json::string(id));
    citations.set(id, citation);
    if (partial_review) {
      const auto evidence=partial_review(RecordSourceClause{id,clause,citation});
      if (!evidence.null()) {
        verify_partial_clause_review(evidence,RecordSourceClause{id,clause,citation});
        if (reviewed_partial_target(evidence["fact"],"exclude_selection","all_matching","entry",Json::parse("[\"directory\"]")) &&
            !fields.contains("input.directories")) {
          fields.set("input.directories",Json::string(id));
          partial_evidence.set(id,evidence);
        } else ask(id+".source","The partial exclusion does not uniquely match the reviewed ZIP regular-file selection.");
        continue;
      }
    }
    std::smatch capture;
    const auto rule = std::ranges::find_if(rules, [&](const Rule &r) {
      return std::regex_match(clause, capture, r.grammar);
    });
    if (rule == std::end(rules) || fields.contains(rule->field)) {
      ask(id + ".source", "This clause has no single supported interpretation: " + clause);
      continue;
    }
    fields.set(rule->field, Json::string(id));
    const std::string_view field(rule->field);
    if (field == "input.bound_and_failure") {
      maximum = record_limit(capture[1].str());
      if (!maximum) ask(rule->field, "The byte limit is outside the supported integer range.");
    } else if (field == "composition.map") {
      algorithm = normalized_algorithm(capture[1].str());
      if (algorithm.empty() || algorithm.size() > 32)
        ask(rule->field, "The algorithm identifier is outside the supported form.");
    } else if (field == "composition.empty") {
      empty = record_limit(capture[1].str());
      if (empty != 0) ask(rule->field, "The reviewed positional operation emits zero on empty input.");
    }
  }
  result.review.set("citations", citations);
  if (partial_review) result.review.set("partial_requirement_evidence",partial_evidence);
  result.review.set("field_sources", fields);
  for (const auto &rule : rules)
    if (rule.clarification && !fields.contains(rule.field)) ask(rule.field, rule.clarification);
  if (result.questions.size()) return result;
  auto task = Json::parse(R"({
    "version":"unllm.semantic-task/1","input_type":"application/zip","output_type":"application/json",
    "input":{"port":"strings","role":"ordered_text_records","cardinality":"sequence","access":"read_only",
             "member_selection":{"filter":"regular_files","order":"archive_entry_order","duplicates":"preserve",
                                 "zero_length":"include","pathname_bytes":"reported","entry_name_domain":"utf8"}},
    "composition":{"map":{"operator":"bounded_record_digest","encoding":"lowercase_hex","order":"input"},
      "reduction":{"operator":"first_lexicographic_maximum","comparison":"lexicographic_stored_bytes",
                   "position_origin":0,"multiple_matches":"first","empty_result":0}},
    "output":{"port":"integers","cardinality":"singleton","publication":"replace_on_success_preserve_on_failure"},
    "parameters":{}
  })");
  task["input"].set("record_guard", object({{"max_bytes", Json::number(*maximum)}}));
  task["composition"]["map"].set("algorithm", Json::string(algorithm));
  auto cite = [&](std::initializer_list<const char *> names) {
    auto ids = Json::array();
    for (const auto *name : names)
      if (fields.contains(name)) ids.push(fields[name]);
    return ids;
  };
  task.set("admission", object({
      {"kind", Json::string("confirmed-typed-input")}, {"goal_id", Json::string("file." + sha256(request))},
      {"obligation_ids", obligations}, {"input_access_obligations", cite({"output.publication", "input.bound_and_failure"})},
      {"input_member_selection_obligations", cite({"input.member_selection", "input.encoding", "input.directories"})},
      {"input_record_guard_obligations", cite({"input.bound_and_failure"})},
      {"record_map_obligations", cite({"composition.map", "input.encoding"})},
      {"record_reduction_obligations", cite({"composition.reduction", "composition.empty"})},
      {"output_publication_obligations", cite({"output.publication", "input.bound_and_failure"})}}));
  result.task = task;
  return result;
}
} // namespace v5

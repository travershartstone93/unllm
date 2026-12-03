#pragma once

#include "reviewed_report_facts.h"

namespace v5 {

inline bool scalar_file_request(const std::string &request) {
  return unllm::file_report::request_hint(request);
}

inline RecordIntake ground_scalar_file(const std::string &request, const std::string &answer) {
  using namespace report_intake;
  RecordIntake result;
  auto ask = [&](const std::string &field, const std::string &question, Json evidence = {}) {
    auto item = object({{"field", Json::string(field)}, {"question", Json::string(question)}});
    if (!evidence.null()) item.set("source", evidence);
    result.questions.push(item);
  };
  if (request.size() > 8192) {
    ask("request", "Provide at most 8192 bytes of file-report requirements.");
    return result;
  }

  static const std::regex bound(
      R"(\b(?:at most|up to(?: and including)?|no more than|as large as|through|within|maximum(?: of|:)?|limit(?: of|:| to)?|cap(?: of|:| at)?)\s+([0-9][0-9,]*)\s+(?:input\s+)?bytes?\b|\b([0-9][0-9,]*)(?:-|\s+)bytes?\s+(?:maximum|limit|cap)\b)",
      std::regex::icase);
  static const std::regex count(
      R"(\b(one|two|three|four|five|six|seven|eight|[0-9]+)\s+(?:(?:named|unsigned|decimal|json)\s+)*(?:integers?|fields?|keys?|entries|booleans?)\b)",
      std::regex::icase);
  static constexpr std::string_view number_words[] = {"", "one", "two", "three", "four", "five", "six", "seven", "eight"};
  static const std::regex input_context(
      R"(\b(?:input|source|holds?|contains?|takes?|parse|read[s]?|accepts?)\b)", std::regex::icase);
  static const std::regex material(
      R"(\b(?:must|should|require(?:d|s)?|return|exit|accept|reject|read|write|output|report|input|property|checksum|adler|crc|preserve|leave|replace|field|key)\b)",
      std::regex::icase);
  static const std::regex directive(
      R"(^\s*(?:please\s+)?(?:use|compute|emit|check|require|set|strip|remove|discard|convert|change|send|upload)\b|\b(?:must|shall|must not|should not|never)\b)",
      std::regex::icase);
  static const std::regex json_destination(
      R"(\b(?:report|save|put|write|output|destination|return|emit|fields?|keys?)\b)", std::regex::icase);
  static const std::regex name_choice(
      R"(\bunicode\b[^.;]{0,64}\bor\b[^.;]{0,58}\bpropert(?:y|ies)\b|\bpropert(?:y|ies)\b\s+[a-z0-9_-]+\s+or\s+[a-z0-9_-]+)",
      std::regex::icase);
  static const std::regex wrong_exit(
      R"(\bsuccess(?:ful)?\b[^.;]{0,80}\b(?:exit[s]?|return[s]?)\s+[1-9][0-9]*\b|\b(?:on failure|on error)\b[^.;]{0,80}\b(?:exit[s]?|return[s]?)\s+(?:0|zero)\b|\b(?:do not|never)\s+(?:replace|create|write)\s+(?:the\s+)?(?:report|output|destination)\b)",
      std::regex::icase);
  static const std::regex unknown_standard(
      R"(\b(?:crc(?:-?[0-9]+)?(?:/[a-z0-9-]+)?|[a-z]+-?(?:16|32|64))\b)",
      std::regex::icase);
  static const std::regex surrogate(R"(\bsurrogates?\b)", std::regex::icase);
  static const std::regex scalar_range(R"(\b(?:out.of.range|outside (?:the )?(?:scalar|unicode) range|beyond (?:the )?unicode range)\b)",
                                       std::regex::icase);

  auto clauses = Json::object(), grounded = Json::object(), links_json = Json::array();
  auto observations = Json::array();
  std::array<bool, Context + 1> facts{};
  std::vector<Operation> mentions;
  std::vector<FieldLink> links;
  std::optional<std::int64_t> maximum, declared_count;
  std::size_t declared_labels = 0;
  bool limit_conflict = false, count_conflict = false, missing_assignment = false;
  bool explicit_property = false, unknown_operation = false, prior_obligation = false;
  bool rejects_surrogate = false, rejects_range = false;
  bool operation_choice = false;
  for (const auto &clause : record_source_clauses(request, true)) {
    clauses.set(clause.id, clause.citation);
    const auto names = labels(clause.statement);
    auto text = clause.statement;
    for (const auto &name : names)
      text.replace(name.name_range.begin, name.name_range.end - name.name_range.begin,
                   name.name_range.end - name.name_range.begin, ' ');
    const auto found = operations(clause, names);
    const auto bound_fields = associations(clause, names, found);
    mentions.insert(mentions.end(), found.begin(), found.end());
    links.insert(links.end(), bound_fields.begin(), bound_fields.end());
    declared_labels += names.size();
    missing_assignment |= names.size() != bound_fields.size();
    explicit_property |= std::ranges::any_of(unllm::file_report::words(text), [](const auto &word) {
      return word.key == "property" || word.key == "properties";
    });
    bool covered = !found.empty() || !names.empty(), context = false;
    const bool input_clause = std::regex_search(text, input_context);
    std::smatch part;
    bool object_clause = false;
    for (const auto &rule : fact_rules()) {
      if (!std::regex_search(text, part, rule.phrase)) continue;
      if (rule.fact == Context) {
        context = true;
        continue;
      }
      if ((rule.fact == DecimalJson || rule.fact == ScalarValue || rule.fact == CodePoint) && !input_clause) continue;
      if (rule.fact == JsonEncoding && !std::regex_search(text, json_destination)) continue;
      facts[rule.fact] = covered = true;
      grounded.set(rule.name, cite(clause, span(part)));
      object_clause |= rule.fact == ObjectValue;
      if (rule.fact == Failure || rule.fact == InputRejection) {
        if (std::regex_search(text, part, surrogate)) {
          rejects_surrogate = true;
          grounded.set("input.reject_surrogate", cite(clause, span(part)));
        }
        if (std::regex_search(text, part, scalar_range)) {
          rejects_range = true;
          grounded.set("input.reject_out_of_range", cite(clause, span(part)));
        }
      }
    }
    for (std::sregex_iterator it(text.begin(), text.end(), bound), end; it != end; ++it) {
      const auto &limit = *it;
      const auto value = record_limit(limit[1].matched ? limit[1].str() : limit[2].str());
      limit_conflict |= !value || (maximum && *maximum != *value);
      if (value) maximum = value;
      grounded.set("input.max_bytes", cite(clause, span(limit)));
      covered = true;
    }
    if (object_clause && std::regex_search(text, part, count)) {
      const auto word = folded_name(part[1].str());
      const auto known = std::ranges::find(number_words, word);
      const auto value = known == std::end(number_words) ? record_limit(word)
          : std::optional<std::int64_t>(known - std::begin(number_words));
      count_conflict |= !value || (declared_count && *declared_count != *value);
      if (value) declared_count = value;
      grounded.set("output.field_count", cite(clause, span(part)));
    }

    const auto scope = scope_question(text);
    if (!scope.empty()) ask(clause.id + ".scope", scope, clause.citation);
    if (std::regex_search(text, wrong_exit))
      ask(clause.id + ".status", "Resolve the exit or publication policy in this clause.", clause.citation);
    if (std::regex_search(text, name_choice)) {
      operation_choice = true;
      ask(clause.id + ".operation", "Choose one Unicode binary property for this result.", clause.citation);
    }

    if (!found.empty() || !names.empty()) {
      for (std::sregex_iterator it(text.begin(), text.end(), unknown_standard), end; it != end; ++it) {
        auto range = span(*it);
        const bool bound_name = std::ranges::any_of(names, [&](const auto &name) { return name.range.contains(range); });
        const bool known = std::ranges::any_of(found, [&](const auto &operation) { return operation.range.contains(range); });
        if (!bound_name && !known) {
          unknown_operation = true;
          ask(clause.id + ".operation", "Specify the full reviewed standard for this operation.", cite(clause, range));
        }
      }
    }
    if (!covered) {
      if ((context || (!prior_obligation && !std::regex_search(text, material))) &&
            !std::regex_search(text, directive)) {
        observations.push(cite(clause, {0, text.size()}));
      } else {
        ask(clause.id + ".source", "Review this requirement before building the report.", clause.citation);
      }
    }
    prior_obligation |= covered;
  }

  auto operations_json = Json::array();
  for (const auto &op : mentions) {
    auto evidence = op.citation.clone();
    evidence.set("meaning", Json::string(op.meaning));
    operations_json.push(evidence);
  }
  for (const auto &field : links) links_json.push(field.citation);
  result.review.set("source_clauses", clauses);
  result.review.set("grounded_fields", grounded);
  result.review.set("operation_mentions", operations_json);
  result.review.set("field_citations", links_json);
  result.review.set("context", observations);
  if (!answer.empty()) ask("answer", "State changes in the cited file or report requirements.");
  facts[ScalarValue] |= facts[CodePoint] && rejects_surrogate && rejects_range;

  std::map<std::pair<bool, std::string>, Json> distinct;
  for (const auto &op : mentions) distinct[{op.checksum, op.meaning}] = op.citation;
  const bool named = facts[ObjectValue] || !links.empty();
  const bool checksum = !distinct.empty() ? distinct.begin()->first.first : !explicit_property && !facts[ScalarValue];
  const bool mixed = std::ranges::any_of(distinct, [&](const auto &entry) { return entry.first.first != checksum; });
  if (mixed)
    ask("file_report.domain", "Checksum and Unicode property operations require different input domains.");
  if (distinct.empty() && !unknown_operation)
    ask("file_report.meaning", checksum ? "Specify an exact reviewed checksum standard."
                                       : "Specify one standard Unicode binary property name or alias.");
  if (!named && distinct.size() > 1 && !mixed && !operation_choice)
    ask("file_report.meaning", "Choose one operation for the scalar output or map each operation to a named JSON field.");

  auto fields = Json::array();
  std::set<std::string> used_names, assigned;
  if (named) {
    for (const auto &link : links) {
      assigned.insert(link.operation.meaning);
      if (!valid_report_field(link.name) || !used_names.insert(link.name).second) {
        ask("output.fields", "Assign exactly one operation to each valid JSON field name.", link.citation);
        continue;
      }
      fields.push(object({{"name", Json::string(link.name)},
          {"kind", Json::string(link.operation.checksum ? "checksum" : "unicode_binary_property")},
          {"meaning", Json::string(link.operation.meaning)},
          {"json_type", Json::string(link.operation.checksum ? "uint32" : "boolean")}}));
    }
    if (!unknown_operation && (missing_assignment || links.empty() || assigned.size() != distinct.size()))
      ask("output.association", "State which operation belongs to each named JSON field.");
    if (count_conflict || (declared_count && declared_labels &&
          *declared_count != static_cast<std::int64_t>(declared_labels)))
      ask("output.field_count", "Reconcile the declared field count with the explicit field assignments.");
    if (facts[Distinct] && used_names.size() == links.size() && links.size() != assigned.size())
      ask("output.standards", "The different-standard requirement needs distinct checksum standards.");
  }
  auto require = [&](Fact fact, const char *name, const char *message) {
    if (!facts[fact]) ask(name, message);
  };
  require(SourcePath, "input.path", "Specify the source input file.");
  if (!facts[ReportPath] && !facts[Replacement])
    ask("output.path", "Specify the report file or destination path.");
  require(JsonEncoding, "output.json", "Specify the JSON report encoding.");
  require(ReadOnly, "input.read_only", "Specify whether to leave the source unchanged.");
  require(Replacement, "output.replacement", "Specify whether to create or replace the report on success.");
  if (!facts[Failure] || !facts[Preserve])
    ask("failure.policy", "Specify the failure exit and what happens to any existing or absent report.");
  if (!maximum || limit_conflict || *maximum > (checksum ? 4096 : 64))
    ask("input.max_bytes", "Specify one inclusive byte limit within the reviewed input domain.");
  facts[BoolValue] |= facts[TrueValue] && facts[FalseValue];
  if (checksum) {
    require(CompleteBytes, "input.complete_bytes", "Specify whether the checksum covers every input byte.");
    if (facts[ScalarValue] || facts[BoolValue])
      ask("file_report.domain", "The stated scalar domain or boolean result conflicts with the checksum report.");
    if (!named) require(UnsignedInteger, "output.uint32", "Specify an unsigned JSON integer result.");
  } else {
    if (!facts[ScalarValue] || !facts[DecimalJson])
      ask("input.unicode_scalar", "Specify one Unicode scalar represented by a decimal JSON integer.");
    if (facts[CompleteBytes] || facts[UnsignedInteger])
      ask("file_report.domain", "The raw-byte input or unsigned result conflicts with the Unicode property report.");
    if (!named) require(BoolValue, "output.boolean", "Specify a JSON boolean result.");
  }
  if (result.questions.size()) return result;

  const auto kind = Json::string(checksum ? "checksum" : "unicode_binary_property");
  result.task = object({
      {"version", Json::string("unllm.semantic-task/1")},
      {"input_type", Json::string(checksum ? "application/octet-stream" : "application/json")},
      {"input", object({{"domain", Json::string(checksum ? "raw_bytes" : "json_unicode_scalar")},
                        {"max_bytes", Json::number(*maximum)}, {"access", Json::string("read_only")}})},
      {"output_type", Json::string("application/json")},
      {"output", object({{"json_type", Json::string(named ? "object" : checksum ? "uint32" : "boolean")},
                         {"publication", Json::string("replace_on_success_preserve_on_failure")}})},
      {"file_report", named ? object({{"fields", fields}})
                            : object({{"kind", kind}, {"meaning", Json::string(distinct.begin()->first.second)}})},
      {"admission", object({{"kind", Json::string("cited_file_report")}, {"request", Json::string(request)},
          {"source_clauses", clauses}, {"fields", grounded}, {"field_citations", links_json}})}});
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

inline bool replay_legacy_report_citations(const Json &task, const Json &replayed) {
  // Earlier approvals stored a clause ID for each fact. Re-ground their
  // source and compare the entire typed goal before accepting that format.
  const auto old = task["admission"], current = replayed["admission"];
  const auto source_clauses = current["source_clauses"];
  const auto fields = old["fields"];
  if (!fields.is_object() || !fields.size() ||
      canonical(old["source_clauses"]) != canonical(source_clauses)) return false;
  for (const auto &[name, ref] : fields.members())
    if (name.empty() || !ref.is_string() || !source_clauses.contains(ref.text())) return false;
  fields_only(old, {"kind", "request", "source_clauses", "fields", "field_citations"});
  const auto citations = old["field_citations"];
  const auto requested = requested_file_fields(task);
  if (named_file_report(task)) {
    if (!citations.is_array() || citations.size() != requested.size()) return false;
    const auto request = required_text(old, "request");
    for (std::size_t i = 0; i < requested.size(); ++i) {
      const auto span = citations.at(i), field = requested.at(i);
      const auto clause = source_clauses[span["clause"].text()];
      const auto begin = span["begin"].integer(-1), end = span["end"].integer(-1);
      const bool checksum = field["kind"].text() == "checksum";
      if (clause.null() || !span["begin"].is_integer() || !span["end"].is_integer() ||
          begin < clause["begin"].integer() || end > clause["end"].integer() || end <= begin ||
          end > static_cast<std::int64_t>(request.size()) ||
          span["quote"].text() != request.substr(begin, end - begin) ||
          span["name"].text() != field["name"].text() ||
          scalar_operation_name(checksum, span["standard"].text()) != field["meaning"].text())
        return false;
    }
  } else if (old.contains("field_citations")) {
    return false;
  }
  auto typed = task.clone(), grounded = replayed.clone();
  typed.erase("admission");
  grounded.erase("admission");
  return canonical(typed) == canonical(grounded);
}

inline void validate_scalar_file(const Json &task) {
  fields_only(task, {"version", "input_type", "input", "output_type", "output", "file_report", "admission"});
  const auto admission = task["admission"];
  if (admission["kind"].text() == "cited_file_report") {
    const auto replay = ground_scalar_file(required_text(admission, "request"), {});
    check(!replay.task.null() && (canonical(task) == canonical(replay.task) ||
          replay_legacy_report_citations(task, replay.task)),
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

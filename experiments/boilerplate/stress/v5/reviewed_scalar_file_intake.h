#pragma once

#include "reviewed_ascii_file_intake.h"
#include "reviewed_report_facts.h"
#include "guided_file_report.h"
#include "editable_guided_file.h"

namespace v5 {

inline bool scalar_file_request(const std::string &request) {
  return unllm::file_report::request_hint(request);
}

inline std::optional<std::int64_t> report_integer(std::string_view text) {
  std::int64_t value{};
  const auto [end, status] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (status != std::errc{} || end != text.data() + text.size()) return {};
  return value;
}

inline Json saved_report_answers(const Json &state) {
  if (state.contains("answers")) {
    const auto answers = state["answers"];
    check(answers.is_array() && !state.contains("answer") && answers.size() > 1 && answers.size() <= 8,
          "Invalid saved report answers");
    for (const auto &answer : answers.items())
      check(answer.is_string() && !answer.text().empty() && answer.text().size() <= 256,
            "Invalid saved report answer");
    return answers.clone();
  }
  auto answers = Json::array();
  if (state.contains("answer")) answers.push(Json::string(required_text(state, "answer")));
  return answers;
}

inline void record_report_answers(Json &state, const Json &answers) {
  if (answers.size() == 1) state.set("answer", answers.at(0));
  if (answers.size() > 1) state.set("answers", answers);
}

inline RecordIntake ground_scalar_file_answers(const std::string &request, const Json &answers) {
  if (ascii_file_request(request)) return ground_ascii_file(request, answers);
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
      R"(\b(?:at most|up to(?: and including)?|no more than|as large as|through|within|maximum(?: of|:)?|limit(?: of|:| to)?|limited to|cap(?: of|:| at)?)\s+([0-9][0-9,]*)\s+(?:input\s+)?bytes?\b|\b([0-9][0-9,]*)(?:-|\s+)bytes?\s+(?:maximum|limit|cap)\b|\b(?:limit|cap)\s+(?:the\s+)?(?:input|source)(?:\s+file)?\s+to\s+([0-9][0-9,]*)\s+bytes?\b|\b(?:reject|refuse)\s+(?:an?\s+|the\s+)?(?:(?:input|source)(?:\s+file)?|file)\s+(?:larger|longer)\s+than\s+([0-9][0-9,]*)\s+bytes?\b)",
      std::regex::icase);
  static const std::regex count(
      R"(\b(one|two|three|four|five|six|seven|eight|[0-9]+)\s+(?:(?:named|signed|unsigned|decimal|json|integer)\s+)*(?:integers?|fields?|keys?|entries|booleans?)\b)",
      std::regex::icase);
  static constexpr std::string_view number_words[] = {"", "one", "two", "three", "four", "five", "six", "seven", "eight"};
  const auto quantity = [&](const std::string &text) -> std::optional<std::int64_t> {
    const auto word = folded_name(text);
    const auto known = std::ranges::find(number_words, word);
    if (known == std::end(number_words)) return record_limit(word);
    return known - std::begin(number_words);
  };
  static const std::regex integer_array(
      R"(\b(?:json\s+)?array\s+(?:containing|holding|of|with)\s+(?:exactly\s+)?(one|two|three|four|five|six|seven|eight|[0-9]+)\s+(?:whole\s+numbers?|(?:(?:json|signed|unsigned)\s+)*integers?)\b)",
      std::regex::icase);
  static const std::regex integer_input_shape(
      R"(\bjson\s+array\b|\b(?:input|source|operands?)\b[^.;]{0,50}\b(?:integer|number)s?\b)",
      std::regex::icase);
  static const std::regex word_width(
      R"(\b(?:(?:integer|word)\s+is\s+(unsigned|signed)\s+([0-9]+)(?:-|\s+)bit|(?:(unsigned|signed)\s+([0-9]+)(?:-|\s+)bit|([0-9]+)(?:-|\s+)bit\s+(unsigned|signed))\s+(?:integer|word))\b)",
      std::regex::icase);
  static const std::regex word_arity(
      R"(\b(one|two|three|four|five|six|seven|eight|[0-9]+)\s+(?:(?:unsigned|signed)\s+[0-9]+(?:-|\s+)bit|[0-9]+(?:-|\s+)bit\s+(?:unsigned|signed))\s+(?:integer|word)s?\b)",
      std::regex::icase);
  static const std::regex singleton_array(R"(\bsingle(?:-|\s+)element\s+array\b)", std::regex::icase);
  static const std::regex word_reference(R"(\barray\s+(?:containing|holding|with)\s+(?:that|this)\s+(?:integer|word|value)\b)",
                                        std::regex::icase);
  static const std::regex word_subject(R"(\b(?:stores?|represents?|holds?)\b[^.;]{0,65}\bas\s+an?\s)",
                                      std::regex::icase);
  static const std::regex immutable_input(R"(^\s*preserve\s+(?:the\s+)?(?:input|source)(?:\s+file)?\s*$)",
                                          std::regex::icase);
  static const std::regex word_position_contract(
      R"(^positions?\s+(?:start|begin)\s+at\s+(?:one|1)\s+from\s+the\s+searched\s+end\s*,?\s*and\s+(?:use|return)\s+(?:zero|0)\s+(?:when|if)\s+no\s+bit\s+matches$)",
      std::regex::icase);
  static const std::regex word_overflow_contract(
      R"policy(^(?:use|return|write)\s+(?:zero|0)\s+for\s+"([^"\\]+)"\s+(?:when|if)\s+the\s+next\s+power\s+of\s+two\s+does\s+not\s+fit\s+in\s+64\s+bits$)policy",
      std::regex::icase);
  static const std::regex operand_range(
      R"(\b(?:from\s+(-?[0-9]+)\s+(?:through\s+(-?[0-9]+)\b(?![.,][0-9])|to\s+(-?[0-9]+)\s+inclusive\b)|between\s+(-?[0-9]+)\s+and\s+(-?[0-9]+)\s+inclusive\b))",
      std::regex::icase);
  static const std::regex unstated_inclusivity(
      R"(\b(?:between|from)\s+-?[0-9]+\b|\b(?:inclusive|exclusive)\s+(?:range|bounds?)\b)",
      std::regex::icase);
  static const std::regex operand_unit(
      R"(^these\s+(?:are|represent)\s+(?:(?:the|two)\s+)*([a-z][a-z-]*)\s+in\s+([a-z][a-z-]*)$)",
      std::regex::icase);
  static const std::regex described_operands(
      R"(\b(?:tool|utility|program)\s+to\s+(?:compare|combine|process|evaluate)\s+(?:the\s+)?two\s+(?:[a-z-]+\s+){0,3}([a-z-]+)$)",
      std::regex::icase);
  static const std::regex array_anchor(R"(\bjson\s+array\b|\b(?:source|input)\s+json\b[^.;]{0,64}\barray\b)",
                                       std::regex::icase);
  static const std::regex object_anchor(R"(\b(?:json\s+(?:object|dictionary|map)|object\s+in\s+json)\b)",
                                        std::regex::icase);
  static const std::regex array_reference(R"(^\s*(?:it|the\s+array|the\s+input)\s+(?:contains?|holds?|has)\b)",
                                           std::regex::icase);
  static const std::regex numeric_reference(
      R"(\b(?:both|each|every|all|(?:the\s+)?two)\s+(?:(?:of\s+the)\s+)?(?:integers?|operands?|values?|numbers?)\b|^\s*each\s+(?:must|can|is|may)\b)",
      std::regex::icase);
  static const std::regex declared_only_field(R"(\b(?:its|the)\s+only\s+field\s+is\s+(?:an?\s+)?integer\b)",
                                              std::regex::icase);
  static const std::regex unnamed_result(
      R"(^\s*(?:its|the|an?)\s+(?:integer|boolean)\s+(?:field|result)\s+(?:gives?|holds?|contains?|reports?)\s+)",
      std::regex::icase);
  static const std::regex named_field(
      R"field(\b(?:field|key|entry)\s+(?:named|called)\s+"([^"\\]+)")field", std::regex::icase);
  static const std::regex reject_outside(
      R"(\b(?:outside|beyond)\s+(?:the\s+)?(?:stated|specified|allowed)\s+range\b[^.;]{0,65}\b(?:invalid|fail|rejected)\b)",
      std::regex::icase);
  static const std::regex integer_source(
      R"(\b(?:source|input)\s+is\s+the\s+first\s+(?:argument|path|file)\b|\bfirst\s+(?:argument|path|file)\s+is\s+the\s+(?:source|input)\b)",
      std::regex::icase);
  static const std::regex integer_destination(
      R"(\b(?:destination|result|output|report)\s+is\s+the\s+second\s+(?:argument|path|file)\b|\bsecond\s+(?:argument|path|file)\s+is\s+the\s+(?:destination|result|output|report)\b|\bresult\s+path\b)",
      std::regex::icase);
  static const std::regex source_order(
      R"(\b(?:first\s+(?:argument|path|file)\s+is\s+the\s+(?:source|input)(?:\s+(?:file|path))?|first\s+(?:is\s+)?the\s+(?:source|input)|(?:source|input)\s+(?:file|path)\s+first|(?:source|input)\s+is\s+the\s+first\s+(?:argument|path|file))\b)",
      std::regex::icase);
  static const std::regex destination_order(
      R"(\b(?:second\s+(?:argument|path|file)\s+is\s+the\s+(?:destination|result|output|report)(?:\s+(?:file|path))?|second\s+(?:is\s+)?the\s+(?:destination|result|output|report)|(?:destination|result|output|report)\s+(?:file|path)\s+second|(?:destination|result|output|report)\s+is\s+the\s+second\s+(?:argument|path|file))\b)",
      std::regex::icase);
  static const std::regex following_destination(R"(\bthen\s+the\s+(?:destination|result|output|report)\b)",
                                                 std::regex::icase);
  static const std::regex file_pair(R"(\btwo\s+(?:filenames|paths|arguments)\b)", std::regex::icase);
  static const std::regex exact_result(
      R"(\b(?:values?|results?|answers?)\s+(?:(?:must|should)\s+)?(?:be|are)\s+exact\b|\bexact\s+(?:integer|json\s+integer)\s+(?:results?|values?|arithmetic)\b)",
      std::regex::icase);
  static const std::regex numeric_qualifier(
      R"(\b(?:round|rounded|rounding|approximate|truncate|fractional|floating.point)\b|\b(?:do not|don't|never|not)\b[^.;]{0,35}\b(?:calculate|compute|put|write|read|accept|include|use|set|assign|report|store|emit|greatest common divisor|least common multiple|gcd|lcm|product|sum|bitwise)\b|\b(?:one of|only the first|only the second|at least|at most|up to)\b[^.;]{0,22}\b(?:number|integer|operand|value)s?\b)",
      std::regex::icase);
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
  std::vector<FieldLink> unnamed;
  std::optional<std::int64_t> maximum, declared_count;
  std::optional<std::int64_t> operand_count;
  std::optional<std::pair<std::int64_t, std::int64_t>> range;
  std::set<std::string> operands{"numbers", "integers", "values", "operands", "inputs"};
  std::set<std::string> declared_names;
  std::map<std::string, Json> overflow_fields;
  Json word_positions;
  std::optional<std::int64_t> width, word_count;
  bool unsigned_word = false, conflicting_word = false;
  bool numeric_conflict = false;
  bool input_array_section = false, output_object_section = false;
  std::size_t declared_labels = 0;
  bool limit_conflict = false, count_conflict = false, missing_assignment = false;
  bool explicit_property = false, unknown_operation = false, prior_obligation = false;
  bool rejects_surrogate = false, rejects_range = false;
  bool operation_choice = false;
  const auto source = record_source_clauses(request, true);
  const bool has_array = std::ranges::any_of(source, [&](const auto &clause) {
    return std::regex_search(clause.statement, array_anchor) && !std::regex_search(clause.statement, object_anchor);
  });
  const bool linked_word = has_array && std::ranges::any_of(source, [&](const auto &clause) {
    return std::regex_search(clause.statement, array_anchor) && std::regex_search(clause.statement, word_reference);
  });
  const bool integer_input = has_array || std::regex_search(request, integer_input_shape);
  const bool word_input = integer_input && std::regex_search(request, word_width);
  for (const auto &clause : source) {
    std::smatch alias;
    if (integer_input && (std::regex_match(clause.statement, alias, operand_unit) ||
                          std::regex_search(clause.statement, alias, described_operands)))
      operands.insert(folded_name(alias[1].str()));
  }
  for (const auto &clause : source) {
    clauses.set(clause.id, clause.citation);
    std::smatch policy;
    if (word_input && std::regex_match(clause.statement, policy, word_position_contract)) {
      word_positions = cite(clause, span(policy));
      continue;
    }
    if (word_input && std::regex_match(clause.statement, policy, word_overflow_contract)) {
      overflow_fields[policy[1].str()] = cite(clause, span(policy));
      continue;
    }
    const auto found_labels = [&](bool bare) {
      auto parsed = labels(clause.statement, bare);
      if (integer_input) {
        std::erase_if(parsed, [&](const auto &label) {
          const char first = clause.statement[label.name_range.begin];
          const auto spelling = folded_name(label.name);
          if (first == '"' || first == '\x60') return false;
          return spelling == "only" || spelling == "integer" || spelling == "signed" ||
                 spelling == "unsigned" || spelling == "each" || spelling == "every";
        });
      }
      return parsed;
    };
    auto names = found_labels(false);
    auto found = operations(clause, names, integer_input, word_input);
    const bool integer_clause = std::ranges::any_of(found, [](const auto &op) {
      return op.kind == Kind::integer || op.kind == Kind::word;
    });
    if (integer_clause) {
      names = found_labels(true);
      found = operations(clause, names, integer_input, word_input);
    }
    auto text = clause.statement;
    for (const auto &name : names)
      text.replace(name.name_range.begin, name.name_range.end - name.name_range.begin,
                   name.name_range.end - name.name_range.begin, ' ');
    const auto bound_fields = associations(clause, names, found, operands);
    if (integer_clause && names.empty() && found.size() == 1 && std::regex_search(text, policy, unnamed_result)) {
      const auto form = span(policy);
      const auto proposed = associations(clause, {{form, form, {}, true}}, found, operands);
      if (proposed.size() == 1) unnamed.push_back(proposed.front());
    }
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
      if (rule.fact == CompleteBytes && integer_input && std::regex_search(text, bound)) continue;
      if (rule.fact == JsonEncoding && (word_input || !std::regex_search(text, json_destination))) continue;
      if (rule.fact == IntegerValues && (!integer_input ||
          !(output_object_section || std::regex_search(text, json_destination)))) continue;
      facts[rule.fact] = covered = true;
      if (!(word_input && ((rule.fact == SourcePath && grounded.contains("input.argument_order")) ||
                           (rule.fact == ReportPath && grounded.contains("output.argument_order")))))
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
    if (integer_input) {
      if (std::regex_search(text, part, array_anchor) && !std::regex_search(text, object_anchor)) {
        input_array_section = true;
        output_object_section = false;
        if (!std::regex_search(text, integer_array)) grounded.set("input.array_encoding", cite(clause, span(part)));
        covered = true;
      }
      if (std::regex_search(text, part, object_anchor)) {
        input_array_section = false;
        output_object_section = true;
        object_clause = true;
        covered = facts[ObjectValue] = facts[JsonEncoding] = true;
        if (!grounded.contains("output.object")) grounded.set("output.object", cite(clause, span(part)));
        if (!grounded.contains("output.json")) grounded.set("output.json", cite(clause, span(part)));
      }
      if (output_object_section) {
        for (std::sregex_iterator it(clause.statement.begin(), clause.statement.end(), named_field), end; it != end; ++it) {
          declared_names.insert((*it)[1].str());
          grounded.set("output.named_field." + (*it)[1].str(), cite(clause, span(*it)));
          covered = true;
        }
      }
      if (std::regex_search(text, part, integer_source)) {
        covered = facts[SourcePath] = true;
        if (!grounded.contains("input.path")) grounded.set("input.path", cite(clause, span(part)));
      }
      if (std::regex_search(text, part, integer_destination)) {
        covered = facts[ReportPath] = true;
        if (!grounded.contains("output.path")) grounded.set("output.path", cite(clause, span(part)));
      }
      if (std::regex_search(text, part, reject_outside)) {
        grounded.set("input.reject_outside_domain", cite(clause, span(part)));
        covered = true;
      }
      if (word_input && has_array && !std::regex_search(text, object_anchor) && !integer_clause &&
          (input_clause || std::regex_search(text, array_anchor) || (input_array_section &&
           std::regex_search(text, array_reference)) || (linked_word && std::regex_search(text, word_subject)))) {
        for (std::sregex_iterator it(text.begin(), text.end(), word_width), end; it != end; ++it) {
          const auto &match = *it;
          const auto sign = match[1].matched ? match[1] : match[3].matched ? match[3] : match[6];
          const auto bits = match[2].matched ? match[2] : match[4].matched ? match[4] : match[5];
          const bool stated_unsigned = folded_name(sign.str()) == "unsigned";
          const auto stated_width = record_limit(bits.str());
          conflicting_word |= !stated_width || (width &&
              (*width != *stated_width || unsigned_word != stated_unsigned));
          width = stated_width;
          unsigned_word = stated_unsigned;
          if (!conflicting_word) grounded.set("input.word_width", cite(clause, span(match)));
          covered = true;
        }
        if (std::regex_search(text, part, word_arity)) {
          const auto stated_count = quantity(part[1].str());
          conflicting_word |= !stated_count || (word_count && word_count != stated_count);
          word_count = stated_count;
          grounded.set("input.word_array", cite(clause, span(part)));
          covered = true;
        }
        if (std::regex_search(text, array_anchor) && std::regex_search(text, part, singleton_array)) {
          conflicting_word |= word_count && *word_count != 1;
          word_count = 1;
          grounded.set("input.word_array", cite(clause, span(part)));
          covered = true;
        }
      }
      if (std::regex_match(text, part, immutable_input)) {
        facts[ReadOnly] = covered = true;
        grounded.set("input.read_only", cite(clause, span(part)));
      }
      const bool first_source = std::regex_search(text, part, source_order);
      if (first_source) {
        covered = facts[SourcePath] = true;
        const auto evidence = cite(clause, span(part));
        grounded.set("input.argument_order", evidence);
        if (word_input || !grounded.contains("input.path")) grounded.set("input.path", evidence);
      }
      if (std::regex_search(text, part, destination_order) ||
          (first_source && std::regex_search(text, part, following_destination))) {
        covered = facts[ReportPath] = true;
        const auto evidence = cite(clause, span(part));
        grounded.set("output.argument_order", evidence);
        if (word_input || !grounded.contains("output.path")) grounded.set("output.path", evidence);
      }
      if (output_object_section && std::regex_search(text, part, declared_only_field)) {
        count_conflict |= declared_count && *declared_count != 1;
        declared_count = 1;
        facts[IntegerValues] = covered = true;
        grounded.set("output.field_count", cite(clause, span(part)));
        grounded.set("output.integer", cite(clause, span(part)));
      }
    }
    for (std::sregex_iterator it(text.begin(), text.end(), bound), end; it != end; ++it) {
      const auto &limit = *it;
      const auto value = record_limit(limit[1].matched ? limit[1].str() : limit[2].matched ? limit[2].str() :
                                      limit[3].matched ? limit[3].str() : limit[4].str());
      limit_conflict |= !value || (maximum && *maximum != *value);
      if (value) maximum = value;
      grounded.set("input.max_bytes", cite(clause, span(limit)));
      covered = true;
    }
    if ((object_clause || (integer_input && output_object_section && facts[IntegerValues])) &&
        std::regex_search(text, part, count)) {
      const auto value = quantity(part[1].str());
      count_conflict |= !value || (declared_count && *declared_count != *value);
      if (value) declared_count = value;
      grounded.set("output.field_count", cite(clause, span(part)));
    }
    const bool direct_arity = integer_input && std::regex_search(text, array_anchor) &&
        std::regex_search(text, part, integer_array);
    const bool linked_arity = integer_input && input_array_section && std::regex_search(text, array_reference) &&
        std::regex_search(text, part, count) && !std::regex_search(text, json_destination);
    if (direct_arity || linked_arity) {
      const auto value = quantity(part[1].str());
      numeric_conflict |= !value || (operand_count && operand_count != value);
      if (value) operand_count = value;
      grounded.set("input.integer_array", cite(clause, span(part)));
      covered = true;
    }
    if (integer_input && has_array && !integer_clause && !std::regex_search(text, object_anchor) &&
        (input_clause || direct_arity || std::regex_search(text, numeric_reference))) {
      bool stated = false;
      for (std::sregex_iterator it(text.begin(), text.end(), operand_range), end; it != end; ++it) {
        const auto &match = *it;
        const auto lo = report_integer(match[1].matched ? match[1].str() : match[4].str());
        const auto hi = report_integer(match[2].matched ? match[2].str() :
                                       match[3].matched ? match[3].str() : match[5].str());
        numeric_conflict |= !lo || !hi;
        if (lo && hi) {
          const auto interval = std::pair{*lo, *hi};
          numeric_conflict |= range && *range != interval;
          range = interval;
        }
        grounded.set("input.integer_range", cite(clause, span(match)));
        stated = covered = true;
      }
      numeric_conflict |= !stated && std::regex_search(text, unstated_inclusivity);
    }
    if (integer_input && std::regex_match(text, part, operand_unit)) {
      grounded.set("input.quantity_context", cite(clause, span(part)));
      covered = true;
    }
    if (integer_input && std::regex_search(text, part, exact_result)) {
      grounded.set("output.exact", cite(clause, span(part)));
      covered = true;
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
  result.review.set("source_clauses", clauses);
  result.review.set("grounded_fields", grounded);
  result.review.set("operation_mentions", operations_json);
  result.review.set("context", observations);
  facts[ScalarValue] |= facts[CodePoint] && rejects_surrogate && rejects_range;

  std::map<std::pair<Kind, std::string>, Json> distinct;
  for (const auto &op : mentions) distinct[{op.kind, op.meaning}] = op.citation;
  const bool named = facts[ObjectValue] || !links.empty();
  const auto kind = !distinct.empty() ? distinct.begin()->first.first : word_input ? Kind::word :
      operand_count ? Kind::integer : !explicit_property && !facts[ScalarValue] ? Kind::checksum : Kind::unicode;
  const bool checksum = kind == Kind::checksum, integer = kind == Kind::integer, word = kind == Kind::word;
  const bool can_answer_destination = (word || integer) && !facts[ReportPath] &&
      grounded.contains("input.argument_order") && std::regex_search(request, file_pair);
  std::erase_if(unnamed, [&](const FieldLink &slot) {
    return std::ranges::count_if(mentions, [&](const Operation &op) { return op.meaning == slot.operation.meaning; }) != 1 ||
        std::ranges::any_of(links, [&](const FieldLink &link) { return link.operation.meaning == slot.operation.meaning; });
  });
  auto accepted_answers = Json::array();
  bool answered_destination = false;
  for (const auto &answer : answers.items()) {
    constexpr std::string_view range_field = "input.integer_range=", bytes_field = "input.max_bytes=";
    constexpr std::string_view named_prefix = "output.field.";
    bool accepted = false;
    const auto text = answer.text();
    const std::string_view reply = text;
    if (integer && !range && !numeric_conflict && reply.starts_with(range_field)) {
      const auto value = reply.substr(range_field.size());
      const auto separator = value.find("..");
      if (separator != value.npos) {
        const auto low = report_integer(value.substr(0, separator)), high = report_integer(value.substr(separator + 2));
        if (low && high && *low <= *high) { range = {*low, *high}; accepted = true; }
      }
    } else if ((integer || word) && !maximum && !limit_conflict && reply.starts_with(bytes_field)) {
      const auto value = report_integer(reply.substr(bytes_field.size()));
      if (value && *value >= 0 && *value <= 128) { maximum = value; accepted = true; }
    } else if (can_answer_destination && !answered_destination && reply == "output.path=second") {
      facts[ReportPath] = answered_destination = accepted = true;
    } else if ((integer || word) && !missing_assignment && reply.starts_with(named_prefix)) {
      const auto delimiter = reply.find('=');
      if (delimiter != reply.npos && delimiter > named_prefix.size()) {
        const auto meaning = reply.substr(named_prefix.size(), delimiter - named_prefix.size());
        const auto name = std::string(reply.substr(delimiter + 1));
        auto slot = std::ranges::find_if(unnamed, [&](const FieldLink &item) {
          return item.operation.meaning == meaning;
        });
        if (slot != unnamed.end() && valid_report_field(name) && !declared_names.contains(name) &&
            std::ranges::none_of(links, [&](const FieldLink &link) { return link.name == name; })) {
          slot->name = name;
          slot->citation.set("name", Json::string(name));
          slot->citation.set("name_source", Json::string("review_answer"));
          links.push_back(*slot);
          unnamed.erase(slot);
          ++declared_labels;
          accepted = true;
        }
      }
    }
    if (accepted) accepted_answers.push(answer);
    else ask("answer", "Answer an open typed field using the offered choice. Cited requirements cannot be overwritten.");
  }
  record_report_answers(result.review, accepted_answers);
  if ((integer || word) && accepted_answers.size())
    std::ranges::stable_sort(links, {}, [](const FieldLink &link) { return link.citation["begin"].integer(); });
  for (const auto &field : links) links_json.push(field.citation);
  result.review.set("field_citations", links_json);
  const bool mixed = std::ranges::any_of(distinct, [&](const auto &entry) { return entry.first.first != kind; });
  if (mixed)
    ask("file_report.domain", "The cited operations require different input domains.");
  if (distinct.empty() && !unknown_operation)
    ask("file_report.meaning", word ? "Specify the word operation for each result."
                                       : integer ? "Specify the integer operation for each result."
                                       : checksum ? "Specify an exact reviewed checksum standard."
                                       : "Specify one standard Unicode binary property name or alias.");
  if (!named && distinct.size() > 1 && !mixed && !operation_choice)
    ask("file_report.meaning", "Choose one operation for the scalar output or map each operation to a named JSON field.");

  auto fields = Json::array();
  std::set<std::string> used_names, assigned;
  bool uses_positions = false;
  if (named) {
    for (const auto &link : links) {
      assigned.insert(link.operation.meaning);
      if (!valid_report_field(link.name) || !used_names.insert(link.name).second) {
        ask("output.fields", "Assign exactly one operation to each valid JSON field name.", link.citation);
        continue;
      }
      auto field = object({{"name", Json::string(link.name)},
          {"kind", Json::string(kind_name(link.operation.kind))},
          {"meaning", Json::string(link.operation.meaning)},
          {"json_type", Json::string(link.operation.kind == Kind::word
              ? word_result_type(link.operation.meaning) : result_type(link.operation.kind))}});
      if (link.operation.kind == Kind::integer && link.operation.meaning == "sub") {
        if (!link.operation.reverse_operands)
          ask("output.operand_order", "Specify which input is subtracted from which for this field.", link.citation);
        else if (*link.operation.reverse_operands)
          field.set("operand_order", Json::parse("[1,0]"));
      }
      if (link.operation.kind == Kind::word) {
        const auto condition = word_policy(link.operation.meaning);
        if (!condition.empty()) {
          const bool overflow = condition == "zero_on_overflow";
          const auto source = overflow ? overflow_fields.find(link.name) : overflow_fields.end();
          if ((overflow && source == overflow_fields.end()) || (!overflow && word_positions.null())) {
            ask("output.word_policy", overflow
                ? "Specify the field result when the computed power does not fit in the word."
                : "Specify the searched end, position numbering and the result when no bit matches.", link.citation);
          } else {
            grounded.set("output.policy." + link.name, overflow ? source->second : word_positions);
            field.set("word_policy", Json::string(std::string(condition)));
            if (overflow) overflow_fields.erase(source);
            else uses_positions = true;
          }
        }
      }
      fields.push(field);
    }
    for (const auto &slot : unnamed) {
      const auto key = "output.field." + slot.operation.meaning;
      ask(key, "Name this result with --file-answer " + key + "=NAME.", slot.citation);
    }
    if (!unknown_operation && (missing_assignment || assigned.size() + unnamed.size() != distinct.size()))
      ask("output.association", "State which operation belongs to each named JSON field.");
    if (count_conflict || (declared_count && declared_labels &&
          *declared_count != static_cast<std::int64_t>(declared_labels)))
      ask("output.field_count", "Reconcile the declared field count with the explicit field assignments.");
    if (!std::ranges::all_of(declared_names, [&](const auto &name) { return used_names.contains(name); }))
      ask("output.fields", "Resolve the declared field names and their operation assignments.");
    if (!overflow_fields.empty() || (!word_positions.null() && !uses_positions))
      ask("output.word_policy", "Identify the fields to which the cited word-result policy applies.");
    if (facts[Distinct] && used_names.size() == links.size() && links.size() != assigned.size())
      ask("output.standards", "The different-standard requirement needs distinct checksum standards.");
  }
  auto require = [&](Fact fact, const char *name, const char *message) {
    if (!facts[fact]) ask(name, message);
  };
  require(SourcePath, "input.path", "Specify the source input file.");
  if (!facts[ReportPath] && ((integer || word) || !facts[Replacement]))
    ask("output.path", can_answer_destination
        ? "Confirm the second filename is the report with --file-answer output.path=second."
        : "Specify the report file or destination path.");
  require(JsonEncoding, "output.json", "Specify the JSON report encoding.");
  require(ReadOnly, "input.read_only", "Specify whether to leave the source unchanged.");
  require(Replacement, "output.replacement", "Specify whether to create or replace the report on success.");
  if (!facts[Failure] || !facts[Preserve])
    ask("failure.policy", "Specify the failure exit and what happens to any existing or absent report.");
  if (!maximum || limit_conflict || *maximum > (checksum ? 4096 : (integer || word) ? 128 : 64))
    ask("input.max_bytes", (integer || word) && !maximum && !limit_conflict
         ? "Specify the input byte cap with --file-answer input.max_bytes=BYTES."
         : "Specify one inclusive byte limit within the reviewed input domain.");
  facts[BoolValue] |= facts[TrueValue] && facts[FalseValue];
  if (integer || word) {
    static const std::regex alternative(R"(\bor\b)", std::regex::icase);
    static const std::regex conditional(R"(\b(?:if|when|whenever|unless|except|only if)\b)", std::regex::icase);
    for (const auto &clause : source) {
      const auto clause_links = std::ranges::count_if(mentions, [&](const auto &operation) {
        return (operation.kind == Kind::integer || operation.kind == Kind::word) &&
            operation.citation["clause"].text() == clause.id;
      });
      auto text = clause.statement;
      for (const auto &op : mentions)
        if (op.citation["clause"].text() == clause.id)
          std::fill(text.begin() + op.range.begin, text.begin() + op.range.end, ' ');
      for (const auto &field : labels(clause.statement, true))
        std::fill(text.begin() + field.name_range.begin, text.begin() + field.name_range.end, ' ');
      if (std::regex_search(clause.statement, numeric_qualifier) ||
          (clause_links > 0 && std::regex_search(text, conditional)) ||
          (std::regex_search(text, array_anchor) && std::regex_search(text, alternative)) ||
          (clause_links > 1 && std::regex_search(text, alternative)))
        ask(clause.id + ".integer_scope", "Review the integer operands, exactness or operation scope.", clause.citation);
    }
  }
  if (word) {
    if (!width || *width != 64 || !unsigned_word || conflicting_word)
      ask("input.word_width", "Specify an unsigned 64-bit input word.");
    if (range || numeric_conflict)
      ask("input.word_range", "Resolve the additional range separately from the unsigned word domain.");
    if (!word_count || *word_count != 1)
      ask("input.word_array", "Specify exactly one word in the input JSON array.");
    const auto result_matches = [&](const Json &field) {
      return field["json_type"].text() == "boolean" ? facts[BoolValue] : facts[IntegerValues] || facts[UnsignedInteger];
    };
    if (!facts[ObjectValue] || fields.size() == 0 || facts[CompleteBytes] ||
        !std::ranges::all_of(fields.items(), result_matches))
      ask("output.word_type", "Specify the JSON object and the integer or boolean type of its named results.");
  } else if (integer) {
    if (!operand_count || *operand_count != 2)
      ask("input.integer_array", "Specify exactly two JSON integer operands.");
    if (!range || numeric_conflict || range->first > range->second)
      ask("input.integer_range", !range && !numeric_conflict
           ? "Specify the inclusive range with --file-answer input.integer_range=LOW..HIGH."
           : "Specify one inclusive range for the JSON integer operands.");
    if (!facts[ObjectValue] || !facts[IntegerValues] || facts[BoolValue] || facts[ScalarValue] ||
        facts[CompleteBytes] || facts[UnsignedInteger])
      ask("output.integer", "Specify a JSON object with integer results for the operands.");
  } else if (checksum) {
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

  auto input = object({{"domain", Json::string(checksum ? "raw_bytes" :
                                              integer ? "json_integer_array" :
                                              word ? "json_unsigned_word_array" : "json_unicode_scalar")},
                       {"max_bytes", Json::number(*maximum)}, {"access", Json::string("read_only")}});
  if (integer) input.set("operands", object({{"count", Json::number(*operand_count)},
      {"minimum", Json::number(range->first)}, {"maximum", Json::number(range->second)}}));
  if (word) input.set("operands", object({{"count", Json::number(*word_count)}, {"width", Json::number(*width)}}));
  auto admission = object({{"kind", Json::string("cited_file_report")}, {"request", Json::string(request)},
      {"source_clauses", clauses}, {"fields", grounded}, {"field_citations", links_json}});
  record_report_answers(admission, accepted_answers);
  result.task = object({
      {"version", Json::string("unllm.semantic-task/1")},
      {"input_type", Json::string(checksum ? "application/octet-stream" : "application/json")},
      {"input", input},
      {"output_type", Json::string("application/json")},
      {"output", object({{"json_type", Json::string(named ? "object" : result_type(kind))},
                         {"publication", Json::string("replace_on_success_preserve_on_failure")}})},
      {"file_report", named ? object({{"fields", fields}})
                            : object({{"kind", Json::string(kind_name(kind))}, {"meaning", Json::string(distinct.begin()->first.second)}})},
      {"admission", admission}});
  return result;
}

inline RecordIntake ground_scalar_file(const std::string &request, const std::string &answer) {
  auto answers = Json::array();
  if (!answer.empty()) answers.push(Json::string(answer));
  return ground_scalar_file_answers(request, answers);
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

inline bool replay_report_without_argument_citations(const Json &task, const Json &replayed) {
  // Older integer reports cited each path without separately citing its ordinal.
  // Compare every other byte of the freshly grounded goal and its evidence.
  const auto old_fields = task["admission"]["fields"];
  auto compatible = replayed.clone();
  auto admission = compatible["admission"];
  auto fields = admission["fields"];
  if (compatible["input"]["domain"].text() != "json_integer_array" ||
      !fields.contains("input.argument_order") || !fields.contains("output.argument_order") ||
      old_fields.contains("input.argument_order") || old_fields.contains("output.argument_order"))
    return false;
  fields.erase("input.argument_order");
  fields.erase("output.argument_order");
  admission.set("fields", fields);
  compatible.set("admission", admission);
  return canonical(task) == canonical(compatible);
}

inline void validate_scalar_file(const Json &task) {
  fields_only(task, {"version", "input_type", "input", "output_type", "output", "file_report", "admission"});
  const auto admission = task["admission"];
  if (admission["kind"].text() == "editable_guided_file_report") {
    const auto replay = ground_editable_file(required_text(admission, "request"), admission["actions"],
                                             admission["editor_actions"]);
    check(!replay.task.null() && canonical(task) == canonical(replay.task),
          "Edited interpretation, source evidence or approval differs from the saved report");
    return;
  }
  if (admission["kind"].text() == "guided_file_report") {
    const auto replay = ground_guided_file(required_text(admission, "request"), admission["actions"]);
    check(!replay.task.null() && canonical(task) == canonical(replay.task),
          "Guided interpretation or approval differs from the cited file report");
    return;
  }
  if (task["input"]["domain"].text() == ascii_file_domain) {
    check(admission["kind"].text() == "cited_file_report", "Expected cited ASCII file requirements");
    const auto request = required_text(admission, "request");
    const auto replay = ground_ascii_file(request, saved_report_answers(admission));
    check(ascii_file_request(request) && !replay.task.null() && canonical(task) == canonical(replay.task),
          "Cited requirements differ from the confirmed ASCII file report");
    return;
  }
  if (admission["kind"].text() == "cited_file_report") {
    const auto replay = ground_scalar_file_answers(required_text(admission, "request"), saved_report_answers(admission));
    check(!replay.task.null() && (canonical(task) == canonical(replay.task) ||
          replay_report_without_argument_citations(task, replay.task) ||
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
  const bool integer = input["domain"].text() == "json_integer_array";
  const bool word = input["domain"].text() == "json_unsigned_word_array";
  if (integer) {
    fields_only(input, {"domain", "max_bytes", "access", "operands"});
    const auto operands = input["operands"];
    fields_only(operands, {"count", "minimum", "maximum"});
    const auto low = operands["minimum"], high = operands["maximum"];
    check(named && operands["count"].dump() == "2" &&
          low.is_integer() && low.dump() == std::to_string(low.integer()) &&
          high.is_integer() && high.dump() == std::to_string(high.integer()) &&
          low.integer() <= high.integer(), "Invalid file report operand count or inclusive integer range");
  } else if (word) {
    fields_only(input, {"domain", "max_bytes", "access", "operands"});
    const auto operands = input["operands"];
    fields_only(operands, {"count", "width"});
    check(named && operands["count"].dump() == "1" && operands["width"].dump() == "64",
          "Expected a single unsigned 64-bit JSON word");
  } else {
    fields_only(input, {"domain", "max_bytes", "access"});
  }
  fields_only(output, {"json_type", "publication"});
  const bool raw = task["input_type"].text() == "application/octet-stream";
  const auto kind = word ? report_intake::Kind::word : integer ? report_intake::Kind::integer :
                    raw ? report_intake::Kind::checksum : report_intake::Kind::unicode;
  const auto limit = input["max_bytes"].integer(-1);
  check(task["version"].text() == "unllm.semantic-task/1" &&
        (raw || task["input_type"].text() == "application/json") &&
        ((integer || word) ? !raw : input["domain"].text() == (raw ? "raw_bytes" : "json_unicode_scalar")) &&
        input["access"].text() == "read_only" && input["max_bytes"].is_integer() &&
        input["max_bytes"].dump() == std::to_string(limit) && limit >= 0 &&
        limit <= (raw ? 4096 : (integer || word) ? 128 : 64) &&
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
      if (integer) {
        fields_only(field, {"name", "kind", "meaning", "json_type", "operand_order"});
        check(!field.contains("operand_order") || field["operand_order"].dump() == "[1,0]" ||
              field["operand_order"].dump() == "[0,1]", "Invalid ordered operand projection");
      } else if (word) fields_only(field, {"name", "kind", "meaning", "json_type", "word_policy"});
      else fields_only(field, {"name", "kind", "meaning", "json_type"});
      const auto name = required_text(field, "name");
      check(valid_report_field(name) && names.insert(name).second,
            "Invalid or duplicate JSON report field: " + name);
    }
    const auto meaning = required_text(field, "meaning");
    const auto type = field["json_type"].text();
    const auto policy = report_intake::word_policy(meaning);
    check(field["kind"].text() == report_intake::kind_name(kind) &&
          (word ? (type == "uint64" || type == "boolean") &&
                  (policy.empty() ? !field.contains("word_policy") : field["word_policy"].text() == policy)
                : type == report_intake::result_type(kind)) &&
          ((integer || word) ? unllm::file_report::integer_meaning(meaning)
                             : meaning == scalar_operation_name(raw, meaning)),
          "Report operation crosses the input domain, JSON type or reviewed standard");
  }
}

} // namespace v5

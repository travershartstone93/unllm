#pragma once

#include "reviewed_record_intake.h"
#include "reviewed_scalar_names.h"
#include <map>
#include <unicode/utf8.h>

namespace v5 {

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

namespace report_intake {
using binding_admission::object;

struct Range {
  std::size_t begin, end;
  bool contains(Range other) const { return begin <= other.begin && other.end <= end; }
};

inline Range span(const std::smatch &match, std::size_t item = 0) {
  const auto begin = static_cast<std::size_t>(match.position(item));
  return {begin, begin + match.length(item)};
}

inline Json cite(const RecordSourceClause &clause, Range range) {
  const auto base = clause.citation["begin"].integer();
  return object({{"clause", Json::string(clause.id)},
      {"begin", Json::number(base + range.begin)}, {"end", Json::number(base + range.end)},
      {"quote", Json::string(clause.statement.substr(range.begin, range.end - range.begin))}});
}

enum class Kind { checksum, unicode, integer, word };

inline const char *kind_name(Kind kind) {
  switch (kind) {
    case Kind::checksum: return "checksum";
    case Kind::unicode: return "unicode_binary_property";
    case Kind::integer: return "integer_operation";
    case Kind::word: return "native_word_operation";
  }
  throw std::logic_error("Unknown file report operation kind");
}

inline const char *result_type(Kind kind) {
  switch (kind) {
    case Kind::checksum: return "uint32";
    case Kind::unicode: return "boolean";
    case Kind::integer: return "integer";
    case Kind::word: return "uint64";
  }
  throw std::logic_error("Unknown file report result type");
}

inline const char *word_result_type(std::string_view meaning) {
  return meaning == "bit_has_single_bit" ? "boolean" : "uint64";
}

inline std::string_view word_policy(std::string_view meaning) {
  if (meaning == "bit_ceil") return "zero_on_overflow";
  if (meaning.starts_with("bit_first_")) return "one_based_from_searched_end_zero_when_absent";
  return {};
}

struct Operation {
  Range range;
  Kind kind;
  std::string meaning;
  Json citation;
  std::optional<bool> reverse_operands;
};

struct FieldLink {
  std::string name;
  Operation operation;
  Json citation;
};

struct Label {
  Range range;
  Range name_range;
  std::string name;
  bool before;
};

inline std::vector<Label> labels(const std::string &text, bool integer = false) {
  static const std::string key = R"key(("[^"\\]*(?:\\.[^"\\]*)*"|`[^`]+`|[a-z0-9_][a-z0-9_.-]{0,63}))key";
  static const std::regex after_name(key +
      R"(\s+(?:field|key|entry)\s+(?:(?:should|must)\s+)?(?:is|be|holds?|contains?|gets?|stores?|reports?|means|=)\s*)",
      std::regex::icase);
  static const std::regex before_name(
      R"(\b(?:field|key|entry)\s+(?:(?:named|called)\s+)?)" + key +
      R"(\s*(?:is\b|holds?\b|contains?\b|gets?\b|stores?\b|gives?\b|:|=|(?=counts?\b)))", std::regex::icase);
  static const std::regex assignment(
      R"((?:^|[,;]|\band\b|\bwith\b)\s*)" + key + R"(\s*[:=]\s*)", std::regex::icase);
  static const std::regex projection(
      R"(\b(?:under|into|in|as|to|for)\s+(?:the\s+)?(?:json\s+)?(?:field|key|entry)\s+(?:(?:named|called)\s+)?)" + key,
      std::regex::icase);
  static const std::regex projection_before_marker(
      R"(\b(?:under|into|in|as|to|for)\s+(?:the\s+)?)" + key + R"(\s+(?:field|key|entry)\b)",
      std::regex::icase);
  static const std::regex named_projection(
      R"(\b(?:under|as|into|for)\s+("[^"\\]*(?:\\.[^"\\]*)*"|`[^`]+`))", std::regex::icase);
  static const std::regex addressed_key(
      R"(\bfor\s+("[^"\\]*(?:\\.[^"\\]*)*"|`[^`]+`)\s*[, :]?\s*(?:use|compute|store|report|put|write)\b\s*)",
      std::regex::icase);
  static const std::regex specified_key(
      R"(\b(?:use|set|assign)\s+("[^"\\]*(?:\\.[^"\\]*)*")\s+(?:for|as|to)\s*)",
      std::regex::icase);
  static const std::regex bare_projection(
      R"(\b(?:in|into|under|as)\s+)" + key + R"(\s*(?=$|[,;]|\band\b))", std::regex::icase);

  std::vector<Label> result;
  auto collect = [&](const std::regex &rule, bool before, bool after_delimiter = false) {
    for (std::sregex_iterator it(text.begin(), text.end(), rule), end; it != end; ++it) {
      const auto &match = *it;
      auto range = span(match);
      if (after_delimiter) range.begin = span(match, 1).begin;
      if (std::ranges::any_of(result, [&](const Label &existing) {
            return existing.range.contains(range) || range.contains(existing.range);
          })) continue;
      auto name = match[1].str();
      if (name.starts_with('"')) {
        try { name = Json::parse(name).text(); }
        catch (const std::exception &) { name.clear(); }
      } else if (name.starts_with('`')) {
        name = name.substr(1, name.size() - 2);
      }
      result.push_back({range, span(match, 1), name, before});
    }
  };
  collect(after_name, true);
  collect(before_name, true);
  collect(assignment, true, true);
  collect(addressed_key, true);
  collect(specified_key, true);
  collect(projection, false);
  collect(projection_before_marker, false);
  collect(named_projection, false);
  if (integer) {
    collect(bare_projection, false);
    std::ranges::sort(result, {}, [](const Label &label) { return label.range.begin; });
  }
  return result;
}

inline std::vector<Operation> operations(const RecordSourceClause &clause, const std::vector<Label> &fields,
                                         bool integer_input, bool word_input = false) {
  const auto &text = clause.statement;
  auto words = unllm::file_report::words(text);
  std::vector<Operation> result;
  const auto covered = [&](Range range) {
    return std::ranges::any_of(fields, [&](const Label &field) { return field.range.contains(range); }) ||
        std::ranges::any_of(result, [&](const Operation &operation) { return operation.range.contains(range); });
  };
  auto candidate = [&](std::size_t begin, std::size_t end, Kind kind) {
    if (begin >= end || end > words.size()) return false;
    const Range range{words[begin].begin, words[end - 1].end};
    const auto name = text.substr(range.begin, range.end - range.begin);
    if (covered(range) || name.find_first_of(",;:.+=\n") != name.npos) return false;
    const auto meaning = kind == Kind::integer
        ? std::string(unllm::file_report::integer_operation(name))
        : scalar_operation_name(kind == Kind::checksum, name);
    if (meaning.empty()) return false;
    result.push_back({range, kind, meaning, cite(clause, range), {}});
    return true;
  };
  if (word_input) {
    // File-independent semantic terms, with no provider identities.
    static const auto vocabulary = [] {
      const std::pair<const char *, const char *> phrases[] = {
        {"bit_width", R"(\b(?:bit width|(?:minimum|fewest) (?:number of )?(?:binary digits|bits) (?:needed|required) to (?:store|represent) (?:(?:the|this) )?(?:value|number|word|integer))\b)"},
        {"bit_count_zeros", R"(\b(?:(?:number|count) of (?:zero|clear) bits|counts? (?:the )?(?:zero bits|zeros)(?=\s+(?:across|among|in)\b))\b)"},
        {"bit_leading_zeros", R"(\b(?:(?:count|number) of leading (?:zero bits|zeros?)|leading zero count)\b)"},
        {"bit_leading_ones", R"(\b(?:(?:count|number) of leading (?:one bits|ones?)|leading one count)\b)"},
        {"bit_trailing_zeros", R"(\b(?:(?:count|number) of trailing (?:zero bits|zeros?)|trailing zero count)\b)"},
        {"bit_trailing_ones", R"(\b(?:(?:count|number) of trailing (?:one bits|ones?)|trailing one count)\b)"},
        {"bit_first_leading_zero", R"(\b(?:first leading zero position|position of the most significant zero bit)\b)"},
        {"bit_first_leading_one", R"(\b(?:first leading one position|position of the most significant one bit)\b)"},
        {"bit_first_trailing_zero", R"(\b(?:first trailing zero position|position of the least significant zero bit)\b)"},
        {"bit_first_trailing_one", R"(\b(?:first trailing one position|position of the least significant one bit)\b)"},
        {"bit_floor", R"(\b(?:bit floor|largest (?:integer )?power of two (?:no greater than|less than or equal to) the (?:value|number|word))\b)"},
        {"bit_ceil", R"(\b(?:bit ceiling|smallest (?:integer )?power of two (?:no smaller than|greater than or equal to) the (?:value|number|word))\b)"},
        {"bit_has_single_bit", R"(\b(?:whether exactly one bit is set|has exactly one set bit)\b)"},
      };
      std::vector<std::pair<const char *, std::regex>> rules;
      for (const auto &[meaning, phrase] : phrases) rules.emplace_back(meaning, std::regex(phrase, std::regex::icase));
      return rules;
    }();
    for (const auto &[meaning, phrase] : vocabulary)
      for (std::sregex_iterator it(text.begin(), text.end(), phrase), end; it != end; ++it) {
        const auto range = span(*it);
        if (!covered(range)) result.push_back({range, Kind::word, meaning, cite(clause, range), {}});
      }
  }
  if (integer_input) {
    static const std::string position = R"((?:the\s+)?(first|second)(?:\s+(?:integer|operand|number|value))?)";
    static const std::regex difference(R"(\b)" + position + R"(\s+minus\s+)" + position + R"(\b)",
                                       std::regex::icase);
    static const std::regex subtract(R"(\bsubtract\s+)" + position + R"(\s+from\s+)" + position + R"(\b)",
                                     std::regex::icase);
    const auto collect = [&](const std::regex &form, bool from) {
      for (std::sregex_iterator it(text.begin(), text.end(), form), end; it != end; ++it) {
        const auto range = span(*it);
        auto first = folded_name((*it)[1].str()), second = folded_name((*it)[2].str());
        if (first == second || covered(range)) continue;
        if (from) std::swap(first, second);
        result.push_back({range, Kind::integer, "sub", cite(clause, range), first == "second"});
      }
    };
    collect(difference, false);
    collect(subtract, true);
  }
  for (std::size_t i = 0; i < words.size(); ++i) {
    for (auto length = std::min<std::size_t>(4, words.size() - i); length > 0; --length)
      if (candidate(i, i + length, Kind::checksum)) break;
    if (integer_input) {
      for (auto length = std::min<std::size_t>(3, words.size() - i); length > 0; --length)
        if (candidate(i, i + length, Kind::integer)) break;
    }
    if (words[i].key != "property" && words[i].key != "properties") continue;
    for (auto length = std::min<std::size_t>(5, i); length > 0; --length)
      if (candidate(i - length, i, Kind::unicode)) break;
    for (auto length = std::min<std::size_t>(5, words.size() - i - 1); length > 0; --length)
      if (candidate(i + 1, i + 1 + length, Kind::unicode)) break;
  }
  static const std::regex property_test(
      R"(\b(?:true|false|boolean|tests?|checks?)\b)", std::regex::icase);
  if (std::regex_search(text, property_test)) {
    for (std::size_t i = 0; i < words.size(); ++i) {
      const auto spelling = std::string_view(text).substr(words[i].begin, words[i].end - words[i].begin);
      if (spelling.find('_') != spelling.npos) candidate(i, i + 1, Kind::unicode);
    }
  }
  return result;
}

inline std::vector<FieldLink> associations(const RecordSourceClause &clause, const std::vector<Label> &fields,
                                           const std::vector<Operation> &operations,
                                           const std::set<std::string> &operands) {
  static const std::regex glue(
      R"(^[\s:"'`-]*(?:(?:the|its|a|an|standard|value|of|checksum|result|for|called|named|has|unicode|property|goes|belongs|should|be|placed|written)[\s:"'`-]+)*$)",
      std::regex::icase);
  static const std::regex operand_phrase(
      R"(^\s+of\s+(?:(?:the|both|these|those)\s+)*(?:two\s+)?([a-z][a-z-]*)\s*(?:goes\s+|belongs\s+|is\s+(?:placed|written)\s+)?$)",
      std::regex::icase);
  static const std::regex result_link(
      R"(^\s*(?:,\s*)?(?:and\s+)?(?:then\s+)?(?:put|write|store|save|report)\s+(?:the\s+)?(?:result|value)\s+$)",
      std::regex::icase);
  static const std::regex next_field(R"((?:[,;]|\band\b)\s*$)", std::regex::icase);
  static const std::regex whole_word(R"(^\s*(?:(?:among|across|in) all 64 bits|(?:across|among|in) the full 64-bit word|in the (?:value|word|number))\s*$)",
                                     std::regex::icase);
  static const std::regex zero_width(R"(^\s*(?:,?\s*with zero requiring (?:zero|0) (?:digits|bits)|\((?:zero|0) for (?:zero|0)\))\s*$)",
                                     std::regex::icase);
  const auto word_tail = [](const Operation &operation, const std::string &tail) {
    return std::regex_match(tail, whole_word) ||
        (operation.meaning == "bit_width" && std::regex_match(tail, zero_width));
  };
  std::vector<FieldLink> result;
  for (const auto &field : fields) {
    const Operation *selected = nullptr;
    std::size_t applied_end = field.range.end;
    for (const auto &op : operations) {
      if ((field.before && op.range.begin < field.range.end) ||
          (!field.before && field.range.begin < op.range.end)) continue;
      const auto start = field.before ? field.range.end : op.range.end;
      const auto end = field.before ? op.range.begin : field.range.begin;
      const auto between = clause.statement.substr(start, end - start);
      std::smatch operands_named;
      if (!std::regex_match(between, glue) && !(op.kind == Kind::word && !field.before && word_tail(op, between)) &&
          (op.kind != Kind::integer || field.before ||
           !(std::regex_match(between, result_link) ||
             (std::regex_match(between, operands_named, operand_phrase) &&
              operands.contains(folded_name(operands_named[1].str())))))) continue;
      auto operand_end = op.range.end;
      if (field.before && (op.kind == Kind::integer || op.kind == Kind::word)) {
        auto limit = clause.statement.size();
        for (const auto &following : fields)
          if (following.range.begin >= op.range.end) limit = std::min(limit, following.range.begin);
        auto tail = clause.statement.substr(op.range.end, limit - op.range.end);
        if (limit != clause.statement.size()) tail = std::regex_replace(tail, next_field, "");
        if (tail.find_first_not_of(" \t\r\n") != tail.npos) {
          const bool named_operand = std::regex_match(tail, operands_named, operand_phrase) &&
              operands.contains(folded_name(operands_named[1].str()));
          if (!named_operand && !(op.kind == Kind::word && word_tail(op, tail))) continue;
          operand_end += tail.size();
        }
      }
      if (selected) { selected = nullptr; break; }
      selected = &op;
      applied_end = std::max(field.range.end, operand_end);
    }
    if (!selected) continue;
    const Range range{std::min(field.range.begin, selected->range.begin),
                      applied_end};
    auto citation = cite(clause, range);
    citation.set("name", Json::string(field.name));
    citation.set("standard", selected->citation["quote"]);
    if (selected->reverse_operands) {
      citation.set("operand_order", Json::parse(*selected->reverse_operands ? "[1,0]" : "[0,1]"));
    }
    result.push_back({field.name, *selected, citation});
  }
  return result;
}

enum Fact {
  SourcePath, ReportPath, CompleteBytes, ScalarValue, CodePoint, DecimalJson, JsonWhitespace, JsonEncoding,
  UnsignedInteger, BoolValue, TrueValue, FalseValue, ObjectValue, ReadOnly, Replacement, Failure, InputRejection,
  Preserve, Distinct, IntegerValues, Context
};

struct Rule {
  Fact fact;
  const char *name;
  std::regex phrase;
};

inline const std::vector<Rule> &fact_rules() {
  static const auto result = [] {
    const std::tuple<Fact, const char *, const char *> fragments[] = {
      {SourcePath, "input.path", R"(\b(?:input|source)\s+(?:file|path|first|second|argument)\b|\bfirst\s+(?:file|path|argument)\b|\breads?\s+(?:(?:the|a|my|an|one|source|input)\s+)*file\b)"},
      {ReportPath, "output.path", R"(\b(?:report|output|destination)\s+(?:json\s+)?(?:file|path|first|second|argument)\b|\b(?:second|another|separate)\s+(?:json\s+)?(?:file|path|argument)\b)"},
      {CompleteBytes, "input.complete_bytes", R"(\b(?:each|every|all|raw|exact)\s+(?:raw\s+)?bytes?\b|\b(?:entire|whole|complete)\s+(?:input|source|file|contents)\b|\bbyte.for.byte\b)"},
      {ScalarValue, "input.unicode_scalar", R"(\b(?:a|one|single)\s+unicode scalar(?: value)?\b|\bunicode scalar\s+(?:value|number)\b)"},
      {CodePoint, "input.unicode_code_point", R"(\b(?:a|one|single)\s+unicode code[ -]?point\b)"},
      {DecimalJson, "input.decimal_json", R"(\b(?:decimal\s+json|json\s+decimal)\s+integer\b|\bjson\s+integer(?:\s+in\s+decimal)?\b|\bjson[ -]+(?:encoded|formatted)\s+decimal\s+integer\b)"},
      {JsonWhitespace, "input.json_whitespace", R"(\bjson whitespace\b|\bwhitespace around json tokens\b)"},
      {JsonEncoding, "output.json", R"(\bjson\b)"},
      {UnsignedInteger, "output.unsigned_integer", R"(\bunsigned\s+(?:(?:decimal|json)\s+)*integers?\b|\bnon.negative\s+(?:(?:decimal|json)\s+)*integers?\b)"},
      {BoolValue, "output.boolean", R"(\b(?:boolean|booleans)\b|\btrue\b[^.;]{0,160}\bfalse\b|\bfalse\b[^.;]{0,160}\btrue\b)"},
      {TrueValue, "output.true", R"(\b(?:put|write|return|emit|output|report|save|produce)\s+(?:json\s+)?true\b|\btrue\s+if\b)"},
      {FalseValue, "output.false", R"(\b(?:put|write|return|emit|output|report|save|produce)\s+(?:json\s+)?false\b|\botherwise\s+(?:(?:put|write|return|emit|output|report)\s+)?false\b|\bfalse\s+otherwise\b)"},
      {ObjectValue, "output.object", R"(\bjson\s+(?:object|dictionary|map)\b)"},
      {IntegerValues, "output.integer", R"(\binteger\s+(?:fields?|values?|results?)\b|\bfields?\s+(?:with|as|of|holding|containing)\s+(?:json\s+)?integers?\b|\bjson\s+integers?\b)"},
      {ReadOnly, "input.read_only", R"(\b(?:leav(?:e|ing)|keep(?:ing)?|preserv(?:e|ing))\s+(?:the\s+)?(?:original\s+)?(?:input|source)(?:\s+file)?\s+(?:alone|intact|unchanged|untouched)\b|\b(?:never|do not)\s+(?:modify|alter|change|overwrite|write to)\s+(?:the\s+)?(?:input|source)\b)"},
      {Replacement, "output.replacement", R"(\b(?:create[s]?\s+or\s+replace[s]?|replace[s]?\s+or\s+create[s]?)\s+(?:(?:the|a|existing|json)\s+)*(?:report|output|destination|result)\b|\b(?:success|successful)\b[^.;]{0,75}\b(?:replace[s]?|overwrite[s]?)\s+(?:(?:the|existing|any|json)\s+)*(?:report|output|destination|result)\b|\b(?:replace[s]?|overwrite[s]?)\s+(?:(?:the|existing|any|json)\s+)*(?:report|output|destination|result)\s+on\s+success\b)"},
      {Failure, "failure.status", R"(\b(?:exit|return|status)\b[^.;]{0,26}\b(?:nonzero|non-zero|failure)\b|\b(?:nonzero|non-zero|non zero|failure)\s+(?:exit\s+)?(?:status|code)\b|\b(?:must fail|fail with|fail for|fail without|fails without)\b)"},
      {InputRejection, "failure.input", R"(\b(?:reject|refuse)\b[^.;]{0,84}\b(?:malformed|invalid|surrogate|missing|oversized|unreadable|out-of-range)\b)"},
      {Preserve, "failure.preserve", R"(\b(?:preserve|keep)\s+(?:(?:any|the|an?|prior|existing|previous|old)\s+)*(?:report|output|destination|result)\b|\bleave\s+(?:(?:any|the|an?|prior|existing|previous|old)\s+)*(?:report|output|destination|result)\s+(?:alone|unchanged|intact|untouched|as it was)(?:, including when absent)?\b|\bwithout\s+(?:creating\s+or\s+(?:overwriting|changing)|(?:overwriting|changing)\s+or\s+creating|changing|touching)\s+(?:the\s+)?(?:report|output|destination|result)\b)"},
      {Distinct, "output.distinct", R"(\bdifferent\s+checksum\s+standards\b|\bdistinct\s+checksum\s+standards\b)"},
      {Context, "context", R"(^\s*(?:i|we|our|my)\b|\b(?:make|build|create|generate)\s+(?:a|an|the)\s+(?:small\s+)?(?:command.line\s+|cli\s+)?(?:report\s+)?(?:utility|tool|program|checker)\b|^\s*(?:make|build|create|generate)\s+(?:a|the)\s+(?:command.line|cli)\s+report$)"}};
    std::vector<Rule> rules;
    for (const auto &[fact, name, phrase] : fragments)
      rules.push_back({fact, name, std::regex(phrase, std::regex::icase)});
    return rules;
  }();
  return result;
}

inline std::string scope_question(const std::string &text) {
  static const std::regex unsupported(
      R"(\b(?:first|last|only the first|only the last)\s+(?:[0-9]+|few|one|two)\s+bytes?\b|\b(?:prefix|suffix|subset|each line|per record|per line|header only)\b|\b(?:skip|strip|truncate|omit|ignore|normalize|remove)\b[^.;]{0,26}\b(?:bytes?|whitespace|input|records?)\b|\b(?:append|delete|erase|remove)\b[^.;]{0,35}\b(?:report|output|destination)\b|\b(?:delete|erase)\s+(?:the\s+)?(?:input|source)\b|\b(?:except|unless|instead|however)\b|\b(?:no|without)\s+(?:json\s+)?whitespace\b|\b(?:reject|disallow)\s+empty\b|\bnot\s+(?:all|every)\b|\b(?:in|as)\s+(?:hexadecimal|hex|base64)\b)",
      std::regex::icase);
  static const std::regex conflicting_failure(
      R"(\b(?:on|after|if)\s+(?:a\s+)?(?:fail(?:ure)?|error)\b[^.;]{0,75}\b(?:overwrite|replace|create|append|delete)\b|\b(?:overwrite|replace|create|append|delete)\b[^.;]{0,45}\bon (?:failure|error)\b)",
      std::regex::icase);
  static const std::regex additional_action(
      R"(\b(?:and|then|also|must|should)\s+(?:then\s+)?(?:upload|send|email|post|transmit|truncate|append|rename|delete|erase)\b)",
      std::regex::icase);
  static const std::regex crossed_paths(
      R"(\b(?:input|source)\s+(?:(?:file|path|argument)\s+)?(?:is\s+the\s+)?second\b|\b(?:report|output|destination|result)\s+(?:(?:file|path|argument)\s+)?(?:is\s+the\s+)?first\b|\bfirst\s+(?:(?:file|path|argument)\s+is\s+|is\s+)?the\s+(?:report|output|destination|result)\b|\bsecond\s+(?:(?:file|path|argument)\s+is\s+|is\s+)?the\s+(?:source|input)\b)",
      std::regex::icase);
  static const std::regex surrogate_input(R"(\b(?:allow|accept)\s+(?:any\s+)?surrogates?\b)", std::regex::icase);
  static const std::regex array_report(
      R"(\b(?:write|return|emit|produce|output|save|put)\s+(?:(?:a|an|the)\s+)?json\s+(?:array|list)\b)",
      std::regex::icase);
  static const std::regex reversed_predicate(
      R"(\bfalse\b[^.;]{0,25}\b(?:if|when)\b(?:(?!\b(?:not|never|without|lacks?|otherwise)\b)[^.;]){0,55}\b(?:has|possesses|satisfies|matches|is)\b(?!\s+not)|\btrue\b[^.;]{0,25}\b(?:if|when)\b[^.;]{0,55}\b(?:does not have|lacks?|is not)\b)",
      std::regex::icase);
  if (std::regex_search(text, crossed_paths)) return "Resolve the argument order. This interface takes the input first.";
  if (std::regex_search(text, surrogate_input)) return "Resolve the input domain. Unicode scalar values exclude surrogates.";
  if (std::regex_search(text, array_report)) return "Resolve the array result. This route supports a scalar or named JSON object.";
  if (std::regex_search(text, reversed_predicate)) return "Resolve the test polarity. This result is true when the property holds.";
  if (std::regex_search(text, conflicting_failure)) return "Resolve whether failure changes the destination report.";
  if (std::regex_search(text, additional_action)) return "Review the additional program action in this clause.";
  if (std::regex_search(text, unsupported)) return "Review the scope qualifier in this clause before building the report.";
  return {};
}

} // namespace report_intake
} // namespace v5

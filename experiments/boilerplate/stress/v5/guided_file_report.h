#pragma once

#include "reviewed_ascii_file_intake.h"
#include <functional>
#include <limits>

namespace v5 {

inline bool guided_file_candidate(std::string_view request) {
  return unllm::file_report::guided_report_hint(request);
}

namespace guided_report {
using namespace report_intake;
using Rx = std::regex;
constexpr auto icase = Rx::icase;

struct Field {
  std::string name, meaning;
  Json source;
  std::optional<bool> reverse;
  Json byte_assertions = Json::array();
};

struct Draft {
  Json clauses = Json::object(), facts = Json::object(), summaries = Json::array(), issues = Json::array();
  std::vector<Field> fields;
  std::set<std::string> mapped;
  std::string source, destination, first, second, first_label, second_label;
  std::vector<std::string> failures;
  std::optional<std::int64_t> maximum, low, high;
  unsigned output_count = 0;
  bool raw = false, ascii = false, signed_pair = false, c_locale = false, repetitions = false,
       accepts_empty = false, zero_empty = false, json_whitespace = false, publish = false,
       failure_exit = false, failure_keep = false, failure_absent = false, readonly = false;
};

inline std::string trim(std::string_view text) {
  const auto start = text.find_first_not_of(" \t\r\n");
  if (start == text.npos) return {};
  return std::string(text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1));
}

inline void issue(Draft &draft, const std::string &field, const std::string &message, const Json &source = {}) {
  auto result = object({{"field", Json::string(field)}, {"question", Json::string(message)}});
  if (!source.null()) result.set("evidence", source);
  draft.issues.push(result);
}

inline void add_fact(Draft &draft, const std::string &key, const RecordSourceClause &clause,
                     std::string summary) {
  auto sources = draft.facts[key].clone();
  if (sources.null()) sources = Json::array();
  sources.push(clause.citation);
  draft.facts.set(key, sources);
  draft.summaries.push(object({{"field", Json::string(key)}, {"summary", Json::string(summary)},
      {"source_id", Json::string(clause.id)}, {"evidence", clause.citation}}));
}

inline bool assign(std::string &field, const std::string &value) {
  if (value.empty() || (!field.empty() && field != value)) return false;
  field = value;
  return true;
}

template <typename T>
inline bool assign(std::optional<T> &field, T value) {
  if (field && *field != value) return false;
  field = value;
  return true;
}

inline std::optional<std::int64_t> number(const std::string &text) {
  std::int64_t value{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) return {};
  return value;
}

inline unsigned cardinal(std::string_view text) {
  constexpr std::array<std::string_view, 8> words{"one", "two", "three", "four", "five", "six", "seven", "eight"};
  std::string key = folded_name(text);
  if (key.size() == 1 && key[0] >= '1' && key[0] <= '8') return key[0] - '0';
  const auto found = std::ranges::find(words, key);
  return found == words.end() ? 0 : static_cast<unsigned>(found - words.begin() + 1);
}

inline std::string role_name(std::string name) {
  static const Rx suffix(R"(\s+(?:file(?:name)?|path|argument)$)", icase);
  static const Rx article(R"(^(?:the|an?)\s+)", icase);
  return folded_name(std::regex_replace(std::regex_replace(trim(name), suffix, ""), article, ""));
}

inline bool paths(Draft &draft, const RecordSourceClause &clause) {
  static const Rx ordered(
      R"(^\s*(?:(?:its|the) arguments are|give it|(?:it|the tool) takes(?: two (?:file )?(?:paths|filenames|arguments)[,:])?)\s+(?:the )?([a-z]+(?: (?:file(?:name)?|path))?)(?: first)?(?:\s*,\s*then|\s+and\s+then|\s+and)\s+(?:the )?([a-z]+(?: (?:file(?:name)?|path))?)(?: second)?\s*$)", icase);
  static const Rx ordered_marker(R"(\b(?:first|then)\b)", icase);
  std::smatch match;
  if (!std::regex_match(clause.statement, match, ordered) || !std::regex_search(clause.statement, ordered_marker))
    return false;
  const auto source = role_name(match[1].str()), destination = role_name(match[2].str());
  if (source == destination || destination == "input" || destination == "source" ||
      source == "output" || source == "report" || source == "result" || source == "destination" ||
      !assign(draft.source, source) || !assign(draft.destination, destination))
    return false;
  add_fact(draft, "input.argument_order", clause, "First filename: " + source + " (read only).");
  add_fact(draft, "output.argument_order", clause, "Second filename: " + destination + " (the result).");
  return true;
}

inline bool domain(Draft &draft, const RecordSourceClause &clause) {
  const auto &text = clause.statement;
  static const Rx raw(R"(^read (?:the )?([a-z]+(?: file)?) as (?:raw )?bytes$)", icase);
  static const Rx pair(R"(^the ([a-z]+(?: file)?) (?:is|contains) (?:a )?json array (?:containing|of|with) (?:exactly )?two signed integers(?:,\s*([a-z ]+) first and ([a-z ]+) second)?$)", icase);
  static const Rx range(R"(^(?:both(?: (?:integers|values|operands))? (?:can|may) range|(?:both|each)(?: (?:integer|value|operand))? (?:is|are|must be)) (?:from|between) (-?[0-9]{1,20}) (?:to|and|through) (-?[0-9]{1,20})(?:,\s*|\s+)inclusive$)", icase);
  static const Rx limit(R"(^(?:(?:the )?(?:input |file )?limit is|(?:reject|refuse) (?:input |source )?files (?:over|larger than)|(?:accept|read) (?:zero|0) (?:through|to)) ([0-9]{1,3}) bytes(?:,\s*all (?:seven-bit ascii|in the ascii range 0 (?:through|to) 127))?$)", icase);
  static const Rx ascii(R"(\bascii\b)", icase);
  static const Rx empty(R"(^(?:an?|the) empty ([a-z]+(?: file)?) (?:is fine|is (?:accepted|allowed)|may be read)$)", icase);
  static const Rx whitespace(R"(^allow json whitespace$)", icase);
  std::smatch match;
  if (std::regex_match(text, match, raw)) {
    if (!assign(draft.source, role_name(match[1].str()))) return false;
    draft.raw = true;
    add_fact(draft, "input.type", clause, "Read the whole input as raw bytes.");
    return true;
  }
  if (std::regex_match(text, match, pair)) {
    if (!assign(draft.source, role_name(match[1].str()))) return false;
    if (match[2].matched) {
      const auto first = role_name(match[2].str()), second = role_name(match[3].str());
      if (first == second || !assign(draft.first, first) || !assign(draft.second, second)) return false;
      draft.first_label = trim(match[2].str());
      draft.second_label = trim(match[3].str());
    }
    draft.signed_pair = true;
    auto description = std::string("Read a JSON array of exactly two signed integers.");
    if (match[2].matched) description += " First: " + trim(match[2].str()) + ". Second: " + trim(match[3].str()) + ".";
    add_fact(draft, "input.operands", clause, description);
    return true;
  }
  if (std::regex_match(text, match, range)) {
    const auto low = number(match[1].str()), high = number(match[2].str());
    if (!low || !high || *low > *high || !assign(draft.low, *low) || !assign(draft.high, *high)) return false;
    add_fact(draft, "input.integer_range", clause, "Each operand is in [" + std::to_string(*low) +
             ", " + std::to_string(*high) + "], inclusive.");
    return true;
  }
  if (std::regex_match(text, match, limit)) {
    const auto maximum = number(match[1].str());
    if (!maximum || *maximum > 128 || !assign(draft.maximum, *maximum)) return false;
    add_fact(draft, "input.max_bytes", clause, "Accept at most " + std::to_string(*maximum) + " input bytes.");
    if (std::regex_search(text, ascii)) {
      draft.ascii = true;
      add_fact(draft, "input.ascii_range", clause, "Every byte must be seven-bit ASCII (0 through 127).");
    }
    return true;
  }
  if (std::regex_match(text, match, empty)) {
    if (!assign(draft.source, role_name(match[1].str()))) return false;
    draft.accepts_empty = true;
    add_fact(draft, "input.empty", clause, "Accept an empty input file.");
    return true;
  }
  if (std::regex_match(text, whitespace)) {
    draft.json_whitespace = true;
    add_fact(draft, "input.json_whitespace", clause, "Allow JSON whitespace.");
    return true;
  }
  return false;
}

inline std::optional<bool> operand_pair(const Draft &draft, const std::string &left, const std::string &right) {
  const auto first = role_name(left), second = role_name(right);
  if ((first == draft.first && second == draft.second && !first.empty() && !second.empty()) ||
      (first == "first" && second == "second")) return false;
  if ((first == draft.second && second == draft.first && !first.empty() && !second.empty()) ||
      (first == "second" && second == "first")) return true;
  return {};
}

inline std::string ascii_category(const std::string &phrase, Json &assertions) {
  // Translate category wording independently of availability. The existing
  // verifier still binds the category to a checked C-locale classifier.
  static const Rx alphanumeric(R"(^letters or (?:decimal )?digits$)", icase);
  static const Rx blank(R"(^blanks?(\s*\((?:ordinary )?space or horizontal tab\))?$)", icase);
  static const Rx name(R"(^(?:the )?[a-z]+(?:[ -][a-z]+){0,2}(?: characters?)?$)", icase);
  static const Rx unsupported(R"(\b(?:only|not|except|without|before|after|distinct|unique|unless)\b)", icase);
  if (std::regex_match(phrase, alphanumeric)) return "alphanumeric";
  std::smatch expansion;
  if (std::regex_match(phrase, expansion, blank)) {
    if (expansion[1].matched)
      for (int byte = 0; byte < 128; ++byte)
        assertions.push(object({{"byte", Json::number(byte)}, {"matches", Json::boolean(byte == 9 || byte == 32)}}));
    return "blank";
  }
  if (phrase.find('(') != phrase.npos || !std::regex_match(phrase, name) ||
      std::regex_search(phrase, unsupported)) return {};
  return ascii_class_key(phrase);
}

inline std::string render(const Draft &draft, const Field &field) {
  if (field.meaning == "sub") {
    if (!field.reverse.has_value()) return field.name + ": difference, operand order open.";
    const auto one = draft.first_label.empty() ? "first operand" : draft.first_label;
    const auto two = draft.second_label.empty() ? "second operand" : draft.second_label;
    return field.name + ": " + (*field.reverse ? two + " minus " + one : one + " minus " + two) + ".";
  }
  if (field.meaning == "add") return field.name + ": exact sum of both input integers.";
  return field.name + ": count every occurrence of " + field.meaning + " bytes in the C locale.";
}

inline bool output_fields(Draft &draft, const RecordSourceClause &clause) {
  static const Rx c_locale(R"(^in the c locale,\s*)", icase);
  static const Rx assignment(R"map(^(.+?)\s+(?:contributes? to|in|under|as)\s+("(?:[^"\\]|\\.)+")(.*)$)map", icase);
  static const Rx continuation(R"(^(?:,\s*)?(?:and\s+)?(.+)$)", icase);
  static const Rx subtract(R"(^put (?:the )?([a-z ]+?) minus (?:the )?([a-z ]+)$)", icase);
  static const Rx difference(R"(^put (?:the )?difference of (?:the )?(?:(?:two|both) )?(?:[a-z]+ )?(?:balances|operands|values|integers)$)", icase);
  static const Rx sum(R"(^(?:put )?(?:their sum|(?:the )?sum of (?:both|the two) (?:integers|operands|values|balances))$)", icase);
  auto text = clause.statement;
  std::smatch match;
  const bool ascii = std::regex_search(text, match, c_locale);
  std::size_t offset = ascii ? match.length() : 0;
  text = text.substr(offset);
  std::vector<Field> fields;
  while (std::regex_match(text, match, assignment)) {
    const auto expression = trim(match[1].str()), name = Json::parse(match[2].str()).text();
    const auto rest = match[3].str();
    const auto tail = trim(rest);
    if (!valid_report_field(name)) return false;
    const auto mapping = cite(clause, {offset, offset + span(match, 2).end});
    Field field{name, {}, mapping, {}};
    std::smatch op;
    if (ascii) field.meaning = ascii_category(expression, field.byte_assertions);
    else if (std::regex_match(expression, op, subtract)) {
      field.reverse = operand_pair(draft, op[1].str(), op[2].str());
      if (!field.reverse.has_value()) return false;
      field.meaning = "sub";
    } else if (std::regex_match(expression, difference)) field.meaning = "sub";
    else if (std::regex_match(expression, sum)) field.meaning = "add";
    if (field.meaning.empty()) return false;
    fields.push_back(std::move(field));
    if (tail.empty()) {
      for (const auto &f : fields) {
        if (std::ranges::any_of(draft.fields, [&](const auto &existing) { return existing.name == f.name; }))
          return false;
        draft.fields.push_back(f);
        add_fact(draft, "output.field." + std::to_string(draft.fields.size()), clause, render(draft, f));
      }
      draft.c_locale |= ascii;
      return true;
    }
    if (!(tail.starts_with(",") || folded_name(tail.substr(0, 3)) == "and") ||
        !std::regex_match(tail, op, continuation)) return false;
    offset += span(match, 3).begin + rest.find(tail) + span(op, 1).begin;
    text = op[1].str();
  }
  return false;
}

inline bool output_shape(Draft &draft, const RecordSourceClause &clause) {
  static const Rx shape(R"(^(?:write|report|output) (?:(?:one|a) json object with ([a-z0-9]+) (?:exact )?integer (?:fields|results)|the ([a-z0-9]+) integer (?:counts|totals|results) as fields of (?:one|a) json object)(?:,\s*zero for each (?:if|when) the (?:file|input) is empty)?$)", icase);
  static const Rx repetitions(R"(^(?:count|include) (?:every|each) occurrence, including repeats$)", icase);
  static const Rx empty(R"(\bzero for each\b)", icase);
  std::smatch match;
  if (std::regex_match(clause.statement, match, repetitions)) {
    draft.repetitions = true;
    add_fact(draft, "output.repetitions", clause, "Count occurrences, including repeats.");
    return true;
  }
  if (!std::regex_match(clause.statement, match, shape)) return false;
  const auto count = cardinal(match[1].matched ? match[1].str() : match[2].str());
  if (!count || (draft.output_count && draft.output_count != count)) return false;
  draft.output_count = count;
  draft.zero_empty |= std::regex_search(clause.statement, empty);
  add_fact(draft, "output.json_object", clause, "Write one JSON object with " + std::to_string(count) +
           " integer fields." + (draft.zero_empty ? " Use zero for each on empty input." : ""));
  return true;
}

inline bool failure_conditions(Draft &draft, std::string reasons) {
  static const Rx join(R"(,\s*(?:or\s+)?|\s+or\s+)", icase);
  static const std::map<std::string, std::string> terms{
      {"amissing", "missing"}, {"missing", "missing"}, {"unreadableinput", "unreadable"},
      {"unreadable", "unreadable"}, {"badjson", "json"}, {"malformedjson", "json"},
      {"awrongcountofbalances", "arity"}, {"awrongcountofintegers", "arity"}, {"awrongcountofvalues", "arity"},
      {"avalueoutsidetherange", "range"}, {"anoutofrangevalue", "range"},
      {"toomanybytes", "size"}, {"atoolongfile", "size"}, {"oversizedinput", "size"},
      {"abyteoutsideascii", "ascii"}, {"anonasciibyte", "ascii"},
      {"awritefailure", "write"}, {"afailedwrite", "write"}, {"apublicationfailure", "write"}};
  std::vector<std::string> failures;
  for (std::sregex_token_iterator it(reasons.begin(), reasons.end(), join, -1), end; it != end; ++it) {
    const auto term = terms.find(folded_name(it->str()));
    if (term == terms.end()) return false;
    failures.push_back(term->second);
  }
  draft.failures.insert(draft.failures.end(), failures.begin(), failures.end());
  return !failures.empty();
}

inline bool policy(Draft &draft, const RecordSourceClause &clause) {
  static const Rx success(R"(^(?:(?:on success[, ]+)?create or replace the ([a-z]+)(?: file)? and (?:exit|return) (?:zero|0)(?: on success)?|success creates or replaces the ([a-z]+)(?: file)? and (?:exits|returns) (?:zero|0))$)", icase);
  static const Rx readonly(R"(^(?:preserve the ([a-z]+)(?: file)?|leave the ([a-z]+)(?: file)? (?:unchanged|intact|as you found it))$)", icase);
  static const Rx failed(R"(^(.+?) must (?:make it )?(?:return|exit) nonzero(.*)$)", icase);
  static const Rx existing(R"(^(?: and |failure must )preserve the (?:existing|old|previous) ([a-z]+)(?: file)?(?:, including leaving it absent if it did not exist| or leave it absent if it was absent)$)", icase);
  std::smatch match;
  if (std::regex_match(clause.statement, match, success)) {
    if (!assign(draft.destination, role_name(match[1].matched ? match[1].str() : match[2].str()))) return false;
    draft.publish = true;
    add_fact(draft, "output.success", clause, "Create or replace the result atomically and exit zero on success.");
    return true;
  }
  if (std::regex_match(clause.statement, match, readonly)) {
    if (!assign(draft.source, role_name(match[1].matched ? match[1].str() : match[2].str()))) return false;
    draft.readonly = true;
    add_fact(draft, "input.read_only", clause, "Preserve the input file byte for byte.");
    return true;
  }
  const auto keep = [&](const std::string &text) {
    std::smatch match;
    if (!std::regex_match(text, match, existing) || !assign(draft.destination, role_name(match[1].str())))
      return false;
    draft.failure_keep = draft.failure_absent = true;
    add_fact(draft, "output.failure", clause, "Preserve the existing result on failure, or leave it absent.");
    return true;
  };
  if (keep(clause.statement)) return true;
  if (!std::regex_match(clause.statement, match, failed) ||
      (match[2].length() && !keep(match[2].str())) || !failure_conditions(draft, match[1].str())) return false;
  draft.failure_exit = true;
  add_fact(draft, "failure.exit", clause, "Exit nonzero on the stated input or write failures.");
  return true;
}

inline bool introduction(const std::string &text) {
  static const Rx neutral(R"(^(?:make|build|create) (?:a|an) (?:[a-z]+(?:-[a-z]+)? ){0,3}(?:tool|program|utility)(?: for [a-z]+(?: arriving at the (?:[a-z]+ ){0,2}[a-z]+)?| to (?:audit|inspect|summarize|check) (?:a|the) (?:[a-z]+ ){0,4}[a-z]+)?$)", icase);
  static const Rx unsafe(R"(\b(?:delete|erase|upload|publish|append|replace|overwrite|send|truncate|instead|unless)\b)", icase);
  return std::regex_match(text, neutral) && !std::regex_search(text, unsafe);
}

inline Draft copy_draft(const Draft &draft) {
  auto copy = draft;
  copy.facts = draft.facts.clone();
  copy.summaries = draft.summaries.clone();
  return copy;
}

inline bool interpret_fragment(Draft &draft, const RecordSourceClause &fragment) {
  return paths(draft, fragment) || domain(draft, fragment) || output_fields(draft, fragment) ||
         output_shape(draft, fragment) || policy(draft, fragment);
}

using UnmappedSource = std::function<void(Draft &, const RecordSourceClause &)>;

inline Draft extract(const std::string &request, const UnmappedSource &unmapped = {}) {
  Draft draft;
  for (const auto &clause : record_source_clauses(request, true)) {
    draft.clauses.set(clause.id, clause.citation);
    // Treat semicolon-separated instructions as independent. Commit a clause
    // only after every fragment is accounted for, for useful partial review.
    auto next = copy_draft(draft);
    auto raw = clause.statement;
    std::size_t offset = 0;
    bool covered = true, context_only = false;
    for (;;) {
      const auto semicolon = raw.find(';');
      const auto text = trim(raw.substr(0, semicolon));
      const auto begin = offset + raw.find(text);
      const RecordSourceClause fragment{clause.id, text, cite(clause, {begin, begin + text.size()})};
      context_only = semicolon == raw.npos && text == clause.statement && introduction(text);
      if (!interpret_fragment(next, fragment) && !context_only) {
        covered = false;
        break;
      }
      if (semicolon == raw.npos) break;
      offset += semicolon + 1;
      raw = raw.substr(semicolon + 1);
    }
    if (covered) {
      if (!context_only) next.mapped.insert(clause.id);
      draft = std::move(next);
    } else if (unmapped) {
      unmapped(draft, clause);
    } else {
      issue(draft, "source." + clause.id,
            "This source has an unsupported or conflicting detail. Inspect its original wording before approval.",
            clause.citation);
    }
  }
  return draft;
}

inline void validate_profile(Draft &draft) {
  if (!draft.facts.contains("input.argument_order") || draft.source.empty() || draft.destination.empty())
    issue(draft, "input.argument_order", "Specify the input filename first and the result filename second.");
  if (!draft.maximum)
    issue(draft, "input.max_bytes", "State an inclusive input file limit of at most 128 bytes.");
  if (!draft.output_count || draft.fields.size() != draft.output_count)
    issue(draft, "output.fields", "Provide one named operation for each stated JSON integer field.");
  if (!draft.publish || !draft.readonly || !draft.failure_exit || !draft.failure_keep || !draft.failure_absent)
    issue(draft, "output.policy", "State success, nonzero exit, source preservation and both destination failure outcomes.");
  const std::set<std::string> reasons(draft.failures.begin(), draft.failures.end());
  if (draft.raw && draft.ascii && !draft.signed_pair) {
    const std::set<std::string> required{"missing", "unreadable", "size", "ascii", "write"};
    if (!draft.c_locale || !draft.repetitions || !draft.accepts_empty || !draft.zero_empty || reasons != required ||
        draft.low || draft.high || draft.json_whitespace ||
        std::ranges::any_of(draft.fields, [](const auto &field) { return field.meaning == "add" || field.meaning == "sub"; }))
      issue(draft, "file.profile", "Resolve the ASCII count, locale, empty input and input rejection requirements.");
  } else if (draft.signed_pair && !draft.raw && !draft.ascii) {
    const std::set<std::string> required{"missing", "unreadable", "json", "arity", "range", "write"};
    if (!draft.low || !draft.high || !draft.json_whitespace || reasons != required ||
        draft.c_locale || draft.repetitions || draft.accepts_empty || draft.zero_empty ||
        std::ranges::any_of(draft.fields, [](const auto &field) { return field.meaning != "add" && field.meaning != "sub"; }))
      issue(draft, "file.profile", "Resolve the signed two-operand input, inclusive range and all rejection requirements.");
  } else {
    issue(draft, "file.profile", "Choose one reviewed file shape in the original wording: bounded ASCII counts or two signed integers producing named results.");
  }
}

} // namespace guided_report

inline RecordIntake render_guided_file(const std::string &request, const Json &actions, guided_report::Draft draft) {
  using namespace guided_report;
  check(request.size() <= 8192 && request.find('\0') == request.npos &&
        actions.is_array() && actions.size() <= 64, "Invalid bounded Guided file review");
  validate_profile(draft);
  std::set<std::string> confirmations;
  bool approved = false;
  for (const auto &value : actions.items()) {
    check(value.is_string() && !approved && value.text().size() < 96, "Invalid or post-approval Guided action");
    const auto action = value.text();
    const auto equal = action.find('=');
    check(equal != action.npos, "Expected one Guided FIELD=VALUE action");
    const auto field = action.substr(0, equal), answer = action.substr(equal + 1);
    if (field.starts_with("source.")) {
      const auto id = field.substr(7);
      check(answer == "confirm" && draft.mapped.contains(id) && confirmations.insert(id).second,
            "That source is unresolved or already confirmed");
    } else if (field.starts_with("output.order.")) {
      const auto ordinal = number(field.substr(13));
      check(ordinal && *ordinal >= 1 && static_cast<std::size_t>(*ordinal) <= draft.fields.size() &&
            (answer == "first-minus-second" || answer == "second-minus-first"), "Invalid operand order choice");
      auto &target = draft.fields[static_cast<std::size_t>(*ordinal) - 1];
      check(target.meaning == "sub" && !target.reverse.has_value(), "This field does not have an open subtraction order");
      target.reverse = answer == "second-minus-first";
    } else {
      check(action == "review.approval=build" && draft.issues.size() == 0 &&
            std::ranges::none_of(draft.fields, [](const auto &field) {
              return field.meaning == "sub" && !field.reverse.has_value();
            }), "Resolve the open requirements before approval");
      approved = true;
    }
  }

  RecordIntake result;
  result.questions = draft.issues.clone();
  auto reviews = Json::array(), fields = Json::array(), field_citations = Json::array();
  for (auto summary : draft.summaries.items()) {
    const auto id = required_text(summary, "source_id");
    const auto key = summary["field"].text();
    if (key.starts_with("output.field.")) {
      const auto ordinal = number(key.substr(13));
      if (ordinal && *ordinal > 0 && static_cast<std::size_t>(*ordinal) <= draft.fields.size())
        summary.set("summary", Json::string(render(draft, draft.fields[static_cast<std::size_t>(*ordinal) - 1])));
    }
    summary.set("confirmed", Json::boolean(approved || confirmations.contains(id)));
    if (!confirmations.contains(id) && !approved)
      summary.set("confirm", Json::string("source." + id + "=confirm"));
    reviews.push(summary);
  }
  for (std::size_t i = 0; i < draft.fields.size(); ++i) {
    const auto &field = draft.fields[i];
    const auto key = "output.order." + std::to_string(i + 1);
    auto goal = object({{"name", Json::string(field.name)}, {"meaning", Json::string(field.meaning)},
        {"kind", Json::string(draft.ascii ? ascii_class_count : "integer_operation")},
        {"json_type", Json::string(draft.ascii ? "uint64" : "integer")}});
    if (draft.ascii) goal.set("byte_assertions", field.byte_assertions);
    auto cite = object({{"name", Json::string(field.name)}, {"meaning", Json::string(field.meaning)}, {"source", field.source}});
    if (field.meaning == "sub") {
      if (!field.reverse.has_value()) {
        auto choices = Json::array();
        for (const auto reverse : {false, true}) {
          auto alternate = field;
          alternate.reverse = reverse;
          const auto value = reverse ? "second-minus-first" : "first-minus-second";
          choices.push(object({{"label", Json::string(render(draft, alternate))},
              {"description", Json::string("Choose the subtraction order for this field.")},
              {"answer", Json::string(key + "=" + value)}}));
        }
        result.questions.push(object({{"field", Json::string(key)}, {"evidence", field.source}, {"choices", choices},
          {"question", Json::string("Which operand is subtracted for \"" + field.name + "\"?")}}));
      } else {
        goal.set("operand_order", Json::parse(*field.reverse ? "[1,0]" : "[0,1]"));
        cite.set("operand_order", goal["operand_order"]);
        for (const auto &action : actions.items()) if (action.text().starts_with(key + "="))
          cite.set("confirmed_answer", action);
      }
    }
    fields.push(goal);
    field_citations.push(cite);
  }
  if (!approved && result.questions.size() == 0) {
    auto choices = Json::array();
    choices.push(object({{"label", Json::string("Approve and build")}, {"answer", Json::string("review.approval=build")},
        {"description", Json::string("Confirm the complete cited interpretation.")}}));
    result.questions.push(object({{"field", Json::string("review.approval")},
        {"question", Json::string("Review the cited interpretation, then approve it to build.")}, {"choices", choices}}));
  }
  result.review = object({{"review_mode", Json::string("guided-file-report/1")}, {"guided_actions", actions},
      {"source_clauses", draft.clauses}, {"grounded_fields", draft.facts}, {"source_reviews", reviews},
      {"field_citations", field_citations}, {"interpreted_fields", fields}, {"approved", Json::boolean(approved)}});
  if (!approved) return result;
  auto input = object({{"domain", Json::string(draft.ascii ? ascii_file_domain : "json_integer_array")},
      {"access", Json::string("read_only")}, {"max_bytes", Json::number(*draft.maximum)}});
  if (draft.ascii) input.set("locale", Json::string("C"));
  else input.set("operands", object({{"count", Json::number(2)},
      {"minimum", Json::number(*draft.low)}, {"maximum", Json::number(*draft.high)}}));
  result.task = object({{"version", Json::string("unllm.semantic-task/1")},
      {"input_type", Json::string(draft.ascii ? "application/octet-stream" : "application/json")},
      {"output_type", Json::string("application/json")}, {"input", input},
      {"output", object({{"json_type", Json::string("object")}, {"publication", Json::string("replace_on_success_preserve_on_failure")}})},
      {"file_report", object({{"fields", fields}})},
      {"admission", object({{"kind", Json::string("guided_file_report")}, {"request", Json::string(request)},
          {"actions", actions}, {"source_clauses", draft.clauses}, {"fields", draft.facts}, {"field_citations", field_citations}})}});
  return result;
}

inline RecordIntake ground_guided_file(const std::string &request, const Json &actions) {
  return render_guided_file(request, actions, guided_report::extract(request));
}

} // namespace v5

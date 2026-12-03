#pragma once

#include "guided_file_report.h"

namespace v5::guided_edit {
using namespace guided_report;

enum class Kind { locale, classification, arithmetic, filenames, limit, ascii, keep, absent };

struct Proposal {
  Kind kind;
  std::string action, label;
  std::string first{}, second{};
  bool reverse = false;
  bool explicit_blanks = false;
};

struct Span {
  std::string key;
  RecordSourceClause source;
};

inline std::vector<Span> edit_spans(const RecordSourceClause &clause) {
  static const Rx qualifier(R"(^\s*(?:but|except|unless|provided|only|however)\b)", icase);
  const auto &text = clause.statement;
  std::vector<Range> ranges;
  std::size_t begin = 0;
  bool quoted = false;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (quoted && c == '\\' && i + 1 < text.size()) { ++i; continue; }
    if (c == '"') { quoted = !quoted; continue; }
    if (quoted || (c != ';' && c != ',')) continue;
    if (c == ',' && !std::regex_search(text.substr(i + 1), qualifier)) continue;
    ranges.push_back({begin, i});
    begin = i + 1;
  }
  ranges.push_back({begin, text.size()});
  std::vector<Span> result;
  for (const auto range : ranges) {
    const auto raw = text.substr(range.begin, range.end - range.begin);
    const auto fragment = trim(raw);
    if (fragment.empty()) continue;
    const auto start = range.begin + raw.find(fragment);
    const auto key = ranges.size() == 1 ? clause.id : clause.id + "." + std::to_string(result.size() + 1);
    result.push_back({key, {clause.id, fragment, cite(clause, {start, start + fragment.size()})}});
  }
  return result;
}

struct NamedExpression {
  std::string name, expression;
};

inline std::optional<NamedExpression> named_expression(const std::string &text) {
  static const Rx key(R"field("(?:[^"\\]|\\.)+")field");
  std::sregex_iterator it(text.begin(), text.end(), key), end;
  if (it == end) return {};
  const auto quoted = *it;
  if (++it != end) return {};
  auto name = Json::parse(quoted.str()).text();
  if (!valid_report_field(name)) return {};
  static const Rx named_first(R"(^for (?:the )?(?:field|key) (?:called|named)\s*$)", icase);
  static const Rx named_last(R"(\s+(?:under|in|as|into)\s+(?:(?:the )?(?:json )?(?:key|field)(?: called| named)?\s*)?$)", icase);
  const auto span = report_intake::span(quoted);
  const auto before = text.substr(0, span.begin);
  auto after = trim(text.substr(span.end));
  if (std::regex_match(before, named_first) && after.starts_with(',')) {
    after = trim(after.substr(1));
    return NamedExpression{std::move(name), std::move(after)};
  }
  if (!after.empty()) return {};
  std::smatch connector;
  if (std::regex_search(before, connector, named_last))
    return NamedExpression{std::move(name), trim(before.substr(0, connector.position()))};
  if (folded_name(before.substr(0, 5)) == "call")
    return NamedExpression{std::move(name), trim(before)};
  return {};
}

inline std::string ordinal_operand(std::string wording) {
  static const Rx article(R"(^(?:the )?(?:(?:amount|value|number|operand|one)\s+(?:at (?:the )?|in (?:the )?)?)?)", icase);
  wording = trim(std::regex_replace(trim(wording), article, "", std::regex_constants::format_first_only));
  const auto key = folded_name(wording);
  if (key == "start" || key == "firstposition") return "first";
  if (key == "end" || key == "secondposition" || key == "last") return "second";
  return wording;
}

inline std::optional<Proposal> propose(const Draft &draft, const Span &span) {
  const auto &words = span.source.statement;
  const auto action = "interpret." + span.key + "=";
  static const Rx locale(R"(^(?:use|apply) (?:the )?c[- ]locale (?:classification|character classification)$)", icase);
  static const Rx filenames(R"(^the first (?:argument|filename|path) is (?:the )?([a-z]+(?: (?:file(?:name)?|path))?) and the second(?: (?:argument|filename|path))? is (?:the )?([a-z]+(?: (?:file(?:name)?|path))?)$)", icase);
  static const Rx limit(R"(^(?:an? )?([0-9]{1,3})[- ]byte (?:ceiling|limit|cap)(?: applies)?$)", icase);
  static const Rx ascii(R"(^(?:all bytes|the (?:data|input)) (?:are|must be) (?:seven-bit ascii|ascii in the range 0 (?:through|to) 127)$)", icase);
  static const Rx keep(R"(^(?:on error|if it fails), (?:keep|preserve) the (?:existing|old|previous) ([a-z]+)(?: file)?$)", icase);
  static const Rx absent(R"(^if (?:it|the (?:report|result|destination|output)) did not exist, leave it absent$)", icase);
  std::smatch match;
  if (draft.raw && !draft.signed_pair && std::regex_match(words, locale))
    return Proposal{Kind::locale, action + "C-locale", "Use C locale for ASCII classification."};
  if (std::regex_match(words, match, filenames))
    return Proposal{Kind::filenames, action + "ordered-filenames", "Read " + match[1].str() +
        " from the first filename and write " + match[2].str() + " to the second.", match[1].str(), match[2].str()};
  if (std::regex_match(words, match, limit)) {
    const auto value = number(match[1].str());
    if (value && *value <= 128)
      return Proposal{Kind::limit, action + "byte-limit-" + std::to_string(*value),
          "Accept at most " + std::to_string(*value) + " input bytes.", std::to_string(*value)};
  }
  if (draft.raw && !draft.signed_pair && std::regex_match(words, ascii))
    return Proposal{Kind::ascii, action + "seven-bit-ASCII", "Accept only bytes 0 through 127."};
  if (std::regex_match(words, match, keep))
    return Proposal{Kind::keep, action + "keep-result", "Keep the existing " + match[1].str() + " on failure.", match[1].str()};
  if (std::regex_match(words, absent))
    return Proposal{Kind::absent, action + "leave-absent", "Leave a missing result absent on failure."};

  const auto named = named_expression(words);
  if (!named) return {};
  auto expression = named->expression;
  // Short typed expression forms, independently of how the enclosing
  // requirement phrases the file format, roles or failure policy.
  static const Rx context(R"(^for (?:the )?(?:[a-z]+ ){0,3}(?:audit|inspection|report),\s*)", icase);
  static const Rx count(R"(^(?:report|count|write) (?:how many bytes are|the number of) (.+)$)", icase);
  static const Rx total(R"(^call the total of (.+)$)", icase);
  static const Rx blanks(R"(^(?:spaces? and horizontal tabs?|spaces? or horizontal tabs?|horizontal tabs? and spaces?)$)", icase);
  static const Rx subtract(R"(^(?:take )?(.+?) (?:and subtract|minus) (.+)$)", icase);
  static const Rx plus(R"(^(?:put |write |report )?(?:both [a-z]+ added together|(?:the )?sum of both [a-z]+|both [a-z]+ summed)$)", icase);
  expression = std::regex_replace(expression, context, "", std::regex_constants::format_first_only);
  if (draft.raw && !draft.signed_pair &&
      (std::regex_match(expression, match, count) || std::regex_match(expression, match, total))) {
    auto category = match[1].str();
    const bool explicit_blanks = std::regex_match(category, blanks);
    if (explicit_blanks) category = "blanks (space or horizontal tab)";
    auto assertions = Json::array();
    const auto meaning = ascii_category(category, assertions);
    if (meaning.empty()) return {};
    return Proposal{Kind::classification, action + "count-" + meaning, "Count " + category +
        " and write the total as " + Json::string(named->name).dump() + ".", named->name, meaning, false, explicit_blanks};
  }
  if (draft.signed_pair && !draft.raw && std::regex_match(expression, match, subtract)) {
    const auto reverse = operand_pair(draft, ordinal_operand(match[1].str()), ordinal_operand(match[2].str()));
    if (!reverse.has_value()) return {};
    return Proposal{Kind::arithmetic, action + (*reverse ? "second-minus-first" : "first-minus-second"),
        std::string(*reverse ? "Subtract the first value from the second" : "Subtract the second value from the first") +
        " and write the result as " + Json::string(named->name).dump() + ".", named->name, "sub", *reverse};
  }
  if (draft.signed_pair && !draft.raw && std::regex_match(expression, plus))
    return Proposal{Kind::arithmetic, action + "add-both", "Add the two values and write the sum as " +
        Json::string(named->name).dump() + ".", named->name, "add"};
  return {};
}

inline bool apply(Draft &draft, const RecordSourceClause &source, const Proposal &choice) {
  switch (choice.kind) {
    case Kind::locale:
      draft.c_locale = true;
      add_fact(draft, "input.locale", source, choice.label);
      return true;
    case Kind::filenames: {
      // Reuse the existing ordinal role validator rather than assigning
      // first/second from the wording of the menu.
      auto roles = source;
      roles.statement = "Its arguments are the " + choice.first + " and then the " + choice.second;
      return paths(draft, roles);
    }
    case Kind::limit: {
      const auto value = number(choice.first);
      if (!value || *value < 0 || *value > 128 || !assign(draft.maximum, *value)) return false;
      add_fact(draft, "input.max_bytes", source, choice.label);
      return true;
    }
    case Kind::ascii:
      draft.ascii = true;
      add_fact(draft, "input.ascii_range", source, choice.label);
      return true;
    case Kind::keep:
      if (!assign(draft.destination, role_name(choice.first))) return false;
      draft.failure_keep = true;
      add_fact(draft, "output.failure", source, choice.label);
      return true;
    case Kind::absent:
      draft.failure_absent = true;
      add_fact(draft, "output.failure", source, choice.label);
      return true;
    case Kind::arithmetic:
    case Kind::classification:
      if (std::ranges::any_of(draft.fields, [&](const auto &field) { return field.name == choice.first; }))
        return false;
      Field field{choice.first, choice.second, source.citation, {}};
      if (choice.second == "sub") field.reverse = choice.reverse;
      if (choice.explicit_blanks)
        (void)ascii_category("blanks (space or horizontal tab)", field.byte_assertions);
      draft.fields.push_back(field);
      add_fact(draft, "output.field." + std::to_string(draft.fields.size()), source, choice.label);
      return true;
  }
  return false;
}

inline void mark_origin(Draft &draft, std::size_t begin, const char *origin) {
  auto summaries = Json::array();
  std::size_t i = 0;
  for (auto row : draft.summaries.items()) {
    if (i++ >= begin) row.set("origin", Json::string(origin));
    summaries.push(row);
  }
  draft.summaries = summaries;
}

inline bool amend(Draft &draft, const RecordSourceClause &source, const std::string &replacement) {
  if (replacement.empty() || replacement.size() > 256 ||
      replacement.find_first_of(";\r\n") != replacement.npos) return false;
  const auto original = source.citation;
  std::string text = replacement;
  if (text.ends_with('.')) text.pop_back();
  const auto field_start = draft.fields.size();
  const RecordSourceClause translated{source.id, text, original};
  if (!interpret_fragment(draft, translated)) return false;
  // Generated offsets refer to the amendment wording. Keep original
  // offsets on every source citation and store the replacement separately.
  for (auto i = field_start; i < draft.fields.size(); ++i) draft.fields[i].source = original;
  return true;
}

inline bool asks_for_limit(const std::string &text) {
  static const Rx unspecified(R"(^(?:ask for|let me supply|leave open) (?:an?|the) (?:input )?(?:file )?byte limit(?: before building)?$)", icase);
  return std::regex_match(text, unspecified);
}

struct Edit {
  std::string mode, value, action;
};

inline std::map<std::string, Edit> decode(const Json &actions) {
  check(actions.is_array() && actions.size() <= 32, "Invalid editable review actions");
  static const Rx key(R"(^(interpret|supply|amend)\.(S[1-9][0-9]*(?:\.[1-9][0-9]*)?)$)");
  std::map<std::string, Edit> edits;
  for (const auto &item : actions.items()) {
    const auto action = item.text(), separator = action.substr(0, action.find('='));
    const auto equal = action.find('=');
    std::smatch match;
    check(item.is_string() && action.size() <= 288 && equal != action.npos && equal + 1 < action.size() &&
          std::regex_match(separator, match, key) &&
          edits.emplace(match[2].str(), Edit{match[1].str(), action.substr(equal + 1), action}).second,
          "Expected one interpretation, value or amendment per source fragment");
  }
  return edits;
}

inline void offer(Draft &draft, const Span &fragment, const std::optional<Proposal> &choice) {
  auto choices = Json::array();
  if (choice) choices.push(object({{"label", Json::string(choice->label)},
      {"description", Json::string("Confirm this interpretation of the cited text.")},
      {"answer", Json::string(choice->action)}, {"origin", Json::string("user_interpretation")}}));
  if (asks_for_limit(fragment.source.statement) && !draft.maximum)
    choices.push(object({{"label", Json::string("Enter the file limit in bytes (0 through 128)")},
        {"description", Json::string("Replace NUMBER with the value you want.")},
        {"answer", Json::string("supply." + fragment.key + "=NUMBER")}, {"origin", Json::string("supplied_value")}}));
  const auto example = draft.signed_pair
      ? "For example, Put the second minus the first in \"difference\"."
      : "For example, In the C locale, blanks contribute to \"blank_count\".";
  choices.push(object({{"label", Json::string("Amend this exact source fragment")},
      {"description", Json::string(std::string("Enter one new requirement in place of this fragment. Both versions are kept. ") + example)},
      {"answer", Json::string("amend." + fragment.key + "=REQUIREMENT")}, {"origin", Json::string("amendment")}}));
  draft.issues.push(object({{"field", Json::string("source." + fragment.key)},
      {"question", Json::string("Resolve this original source fragment before approval.")},
      {"evidence", fragment.source.citation}, {"choices", choices}}));
}

inline Draft extract_edited(const std::string &request, const Json &actions, Json &records) {
  auto edits = decode(actions);
  const auto edit_source = [&](Draft &draft, const RecordSourceClause &source) {
    auto covered = true;
    for (const auto &fragment : edit_spans(source)) {
      auto candidate = copy_draft(draft);
      if (interpret_fragment(candidate, fragment.source)) {
        draft = std::move(candidate);
        continue;
      }
      auto proposal = propose(draft, fragment);
      if (proposal) {
        auto test = copy_draft(draft);
        if (!apply(test, fragment.source, *proposal)) proposal.reset();
      }
      const auto edit = edits.find(fragment.key);
      if (edit == edits.end()) {
        offer(draft, fragment, proposal);
        covered = false;
        continue;
      }
      candidate = copy_draft(draft);
      const auto before = candidate.summaries.size();
      const auto &submitted = edit->second;
      const char *origin = "user_interpretation";
      auto value = submitted.value;
      if (submitted.mode == "interpret") {
        check(proposal && proposal->action == submitted.action && apply(candidate, fragment.source, *proposal),
              "That interpretation conflicts with the cited source or was not offered.");
        value = proposal->label;
      } else if (submitted.mode == "supply") {
        origin = "supplied_value";
        const auto maximum = number(value);
        check(asks_for_limit(fragment.source.statement) && !draft.maximum && maximum && *maximum >= 0 && *maximum <= 128,
              "Enter a byte limit from 0 through 128 only where the source leaves it open.");
        const Proposal limit{Kind::limit, submitted.action, "User-supplied byte limit: " + std::to_string(*maximum) + ".",
                             std::to_string(*maximum)};
        check(apply(candidate, fragment.source, limit), "The supplied value conflicts with a previous fact.");
        value = std::to_string(*maximum);
      } else {
        origin = "amendment";
        check(amend(candidate, fragment.source, value),
              "The amended fragment must state a supported requirement without conflicting with the other sources.");
      }
      mark_origin(candidate, before, origin);
      draft = std::move(candidate);
      records.push(object({{"kind", Json::string(origin)}, {"source_id", Json::string(source.id)},
          {"fragment", Json::string(fragment.key)}, {"original", fragment.source.citation},
          {"value", Json::string(value)}, {"action", Json::string(submitted.action)}}));
      edits.erase(edit);
    }
    if (covered) draft.mapped.insert(source.id);
  };
  auto draft = extract(request, edit_source);
  check(edits.empty(), "The edited fragment no longer matches an unresolved source.");
  return draft;
}

} // namespace v5::guided_edit

namespace v5 {

inline RecordIntake ground_editable_file(const std::string &request, const Json &actions, const Json &editor) {
  using binding_admission::object;
  check(request.size() <= 8192 && request.find('\0') == request.npos, "Invalid bounded editable file review");
  auto records = Json::array();
  auto draft = guided_edit::extract_edited(request, editor, records);
  const auto mapped = draft.mapped;
  auto intake = render_guided_file(request, actions, std::move(draft));
  auto reviews = Json::array();
  for (auto row : intake.review["source_reviews"].items()) {
    if (!row.contains("origin")) row.set("origin", Json::string("inferred"));
    if (!mapped.contains(row["source_id"].text())) {
      row.erase("confirm");
      row.set("source_open", Json::boolean(true));
    }
    reviews.push(row);
  }
  intake.review.set("review_mode", Json::string("guided-file-report/2"));
  intake.review.set("source_reviews", reviews);
  intake.review.set("editor_actions", editor);
  intake.review.set("source_edits", records);
  if (!intake.task.null()) {
    auto admission = intake.task["admission"];
    admission.set("kind", Json::string("editable_guided_file_report"));
    admission.set("editor_actions", editor);
    admission.set("source_edits", records);
    intake.task.set("admission", admission);
  }
  return intake;
}

inline bool has_unmapped_guided_source(const RecordIntake &intake) {
  return intake.review["review_mode"].text() == "guided-file-report/1" && intake.task.null() &&
      std::ranges::any_of(intake.questions.items(), [](const Json &question) {
        return question["field"].text().starts_with("source.");
      });
}

inline bool guided_editor_action(const std::string &answer) {
  return answer.starts_with("interpret.") || answer.starts_with("supply.") || answer.starts_with("amend.");
}

} // namespace v5

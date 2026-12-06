#pragma once

#include "reviewed_report_facts.h"

namespace v5 {

inline constexpr auto ascii_file_domain = "ascii_bytes";
inline constexpr auto ascii_class_count = "ascii_class_count";

inline bool ascii_file_request(std::string_view request) {
  return unllm::file_report::ascii_count_report(unllm::file_report::words(request));
}

// Normalize category phrases, not provider names. The same spelling rules apply
// to the request, the answer and the producer's documented classification.
inline std::string ascii_class_key(std::string_view phrase) {
  const auto tokens = unllm::file_report::words(phrase);
  std::string key;
  for (const auto &token : tokens) {
    auto word = token.key;
    if (word == "the" || word == "a" || word == "an" || word == "character" || word == "characters") continue;
    if (word == "printing") word = "printable";
    if (word.ends_with("digits")) word.pop_back();
    if (!key.empty()) key += ' ';
    key += word;
  }
  return key;
}

struct AsciiCount {
  std::string meaning;
  Json citation;
  Json assertions = Json::array();
};

inline RecordIntake ground_ascii_file(const std::string &request, const Json &answers) {
  using namespace report_intake;
  using Rx = std::regex;
  constexpr auto insensitive = Rx::icase;
  static const Rx roles(R"(^(?:it|the (?:tool|program)) takes two (?:file )?(?:paths|filenames|arguments), the ([a-z]+)(?: file)? first and the (?:json )?(?:report|output|result) second$)", insensitive);
  static const Rx raw(R"(^read the ([a-z]+)(?: file)? as raw bytes$)", insensitive);
  static const Rx domain(R"(^(?:accept|read) (?:zero|0) (?:through|to) ([0-9]{1,3}) bytes, all in the ascii range 0 (?:through|to) 127$)", insensitive);
  static const Rx count_start(R"(^(?:in the c locale, )?count (.+)$)", insensitive);
  static const Rx count_join(R"(\s+and\s+count\s+)", insensitive);
  static const Rx count_term(R"(^(?:(?:the )?([a-z]+(?:[ -][a-z]+){0,3}) characters?|a class of characters)(?:,\s+(including|excluding) the (?:ordinary )?space(?: as ([a-z]+))?)?$)", insensitive);
  static const Rx c_locale(R"(^(?:use|classify bytes in) the c locale$)", insensitive);
  static const Rx totals(R"fields(^(?:put|write) the (?:(one|two|three|four|five|six|seven|eight|[1-8]) )?integer totals? in a json object under ("[^"\\]+")(.*)$)fields", insensitive);
  static const Rx next_name(R"fields(^\s*(?:(?:,\s*(?:and\s+)?)|(?:and\s+))("[^"\\]+")(.*)$)fields", insensitive);
  static const Rx repeats(R"(^count occurrences, including repeats$)", insensitive);
  static const Rx empty(R"(^empty input gives zero(?: for (both|each|all(?: totals?)?))?$)", insensitive);
  static const Rx success(R"(^create or replace the (?:report|output|result) and exit zero on success$)", insensitive);
  static const Rx absence(R"(^if the (?:report|output|result) did not exist, leave it absent on failure$)", insensitive);
  static const Rx preserve(R"(^preserve the ([a-z]+)(?: file)?$)", insensitive);
  static const Rx failure(R"(^if the ([a-z]+)(?: file)? is (.+), exit nonzero and preserve the previous (?:report|output|result)$)", insensitive);
  static const Rx failure_join(R"(,\s*(?:or\s+)?|\s+or\s+)", insensitive);
  static const Rx tool(R"(^(?:build|make|create) (?:a|an) (?:command-line )?(?:tool|program|utility)(?: to (?:audit|inspect|summarize|analyze|check|classify) (?:a|an|the) (?:[a-z]+ ){0,5}[a-z]+)?$)", insensitive);
  static const Rx unspecified(R"(^a class of characters$)", insensitive);
  static const Rx answer_class(R"(^[a-z]+(?: [a-z]+){0,3}$)");

  RecordIntake result;
  auto clauses = Json::object(), facts = Json::object(), mentions = Json::array();
  auto citations = Json::array(), context = Json::array(), accepted = Json::array();
  auto open_choices = Json::array();
  std::vector<AsciiCount> counts;
  std::vector<std::pair<std::string, Json>> names;
  std::string source, read_source, failed_source, preserved_source;
  std::optional<int> max_bytes;
  bool empty_both = false;
  std::set<std::string> seen;
  const auto ask = [&](std::string field, std::string question, const Json &evidence = {}) {
    auto entry = object({{"field", Json::string(field)}, {"question", Json::string(question)}});
    if (!evidence.null()) entry.set("evidence", evidence);
    result.questions.push(entry);
  };
  const auto record = [&](const std::string &fact, const Json &evidence) {
    if (!seen.insert(fact).second)
      ask(fact, "Review repeated or competing requirements for this field.", evidence);
    else facts.set(fact, evidence);
  };

  for (const auto &clause : record_source_clauses(request, true)) {
    clauses.set(clause.id, clause.citation);
    const auto &text = clause.statement;
    const auto literal = cite(clause, {0, text.size()});
    std::smatch part;
    if (std::regex_match(text, part, roles)) {
      source = folded_name(part[1].str());
      record("input.argument_order", literal);
      record("output.argument_order", literal);
    } else if (std::regex_match(text, part, raw)) {
      read_source = folded_name(part[1].str());
      record("input.raw_bytes", literal);
    } else if (std::regex_match(text, part, domain)) {
      max_bytes = std::stoi(part[1].str());
      record("input.ascii_range", literal);
      record("input.max_bytes", cite(clause, span(part, 1)));
    } else if (std::regex_match(text, part, repeats)) {
      record("output.occurrences", literal);
    } else if (std::regex_match(text, part, empty)) {
      empty_both = folded_name(part[1].str()) == "both";
      record("output.empty", literal);
    } else if (std::regex_match(text, part, success)) {
      record("output.replacement", literal);
    } else if (std::regex_match(text, part, absence)) {
      record("failure.absent", literal);
    } else if (std::regex_match(text, part, preserve)) {
      preserved_source = folded_name(part[1].str());
      record("input.read_only", literal);
    } else if (std::regex_match(text, part, failure)) {
      failed_source = folded_name(part[1].str());
      const auto terms = part[2].str();
      std::set<std::string> reasons;
      for (std::sregex_token_iterator it(terms.begin(), terms.end(), failure_join, -1), end; it != end; ++it)
        reasons.insert(folded_name(it->str()));
      const std::set<std::string> supported{
          "missing", "unreadable", "toolong", "containsanybyteabove127", "ifwritingfails"};
      if (reasons == supported) {
        record("failure.status", literal);
        record("failure.preserve", literal);
      } else {
        ask(clause.id + ".failure", "Review the complete set of failures and report preservation.", literal);
      }
    } else if (std::regex_match(text, part, totals)) {
      record("output.json_object", literal);
      if (!names.empty()) continue;
      const auto quantity = folded_name(part[1].str());
      auto rest = part[3].str();
      names.emplace_back(Json::parse(part[2].str()).text(), cite(clause, span(part, 2)));
      auto offset = span(part, 3).begin;
      while (std::regex_match(rest, part, next_name)) {
        const auto name = span(part, 1);
        names.emplace_back(Json::parse(part[1].str()).text(), cite(clause, {offset + name.begin, offset + name.end}));
        offset += span(part, 2).begin;
        rest = part[2].str();
      }
      if ((names.size() == 1 && !rest.empty()) ||
          (names.size() > 1 && folded_name(rest) != "respectively"))
        ask("output.order", "Specify how the named fields correspond to the counts, in order.", literal);
      if (!quantity.empty()) {
        constexpr std::array<std::string_view, 8> cardinal{"one", "two", "three", "four", "five", "six", "seven", "eight"};
        const auto found = std::ranges::find(cardinal, quantity);
        const auto stated = found == cardinal.end() ? std::stoi(quantity) : found - cardinal.begin() + 1;
        if (names.size() != static_cast<std::size_t>(stated))
          ask("output.field_count", "The stated count and named report fields must agree.", literal);
      }
    } else if (std::regex_match(text, c_locale)) {
      record("input.locale", literal);
    } else if (std::regex_match(text, part, count_start)) {
      const auto body_begin = span(part, 1).begin;
      const auto body = part[1].str();
      if (body_begin != 6) record("input.locale", cite(clause, {0, body_begin - 6}));
      std::size_t offset = 0;
      for (std::sregex_token_iterator it(body.begin(), body.end(), count_join, -1), end; it != end; ++it) {
        const auto term = it->str();
        offset = body.find(term, offset);
        const auto evidence = cite(clause, {body_begin + offset, body_begin + offset + term.size()});
        offset += term.size();
        std::smatch category;
        if (!std::regex_match(term, category, count_term)) {
          ask(clause.id + ".count", "Review the full classifier and any condition on the count.", evidence);
          continue;
        }
        const auto key = std::regex_match(term, unspecified) ? std::string{} : ascii_class_key(category[1].str());
        AsciiCount count{key, evidence};
        if (category[2].matched) {
          if (key.empty() || (category[3].matched && ascii_class_key(category[3].str()) != key)) {
            ask(clause.id + ".space", "Review which classifier must include or exclude ordinary space.", evidence);
            continue;
          }
          count.assertions.push(object({{"byte", Json::number(32)},
              {"matches", Json::boolean(folded_name(category[2].str()) == "including")}}));
        }
        auto mention = evidence.clone();
        if (!key.empty()) mention.set("meaning", Json::string(key));
        mentions.push(mention);
        counts.push_back(std::move(count));
      }
    } else if (std::regex_match(text, tool)) {
      context.push(literal);
    } else {
      ask(clause.id + ".source", "Review this requirement before building the ASCII count report.", literal);
    }
  }

  if (source.empty() || source != read_source || source != failed_source || source != preserved_source)
    ask("input.path", "Cite the same first input file in the read, preservation and failure requirements.");
  if (!max_bytes || *max_bytes > 128)
    ask("input.max_bytes", "Specify an inclusive ASCII file limit of at most 128 bytes.");
  for (auto fact : {"input.locale", "output.occurrences", "output.empty", "output.replacement", "failure.status",
                    "failure.absent", "failure.preserve"})
    if (!facts.contains(fact)) ask(fact, "State this requirement for the ASCII file report.");
  if (counts.empty() || counts.size() != names.size() || names.size() > 8)
    ask("output.fields", "Provide one named integer field per count, up to eight.");
  if (empty_both && names.size() != 2)
    ask("output.empty", "Clarify which fields are zero for empty input.", facts["output.empty"]);

  auto fields = Json::array();
  const auto submitted = answers.items();
  std::set<std::string> distinct_names, resolved_answers;
  for (std::size_t i = 0; i < std::min(counts.size(), names.size()); ++i) {
    const auto &[name, name_evidence] = names[i];
    auto &count = counts[i];
    if (!valid_report_field(name) || !distinct_names.insert(name).second) {
      ask("output.fields", "Choose distinct, valid JSON field names.", name_evidence);
      continue;
    }
    const auto question = "output.class." + std::to_string(i + 1);
    const auto prefix = question + "=";
    const auto found = std::ranges::find_if(submitted, [&](const Json &answer) {
      return answer.text().starts_with(prefix);
    });
    auto citation = object({{"name", Json::string(name)}, {"field", name_evidence}, {"operation", count.citation}});
    if (count.meaning.empty() && found != submitted.end()) {
      const auto key = found->text().substr(prefix.size());
      if (std::regex_match(key, answer_class) && ascii_class_key(key) == key) {
        resolved_answers.insert(found->text());
        count.meaning = key;
        citation.set("meaning_source", Json::string("review_answer"));
      }
    }
    if (count.meaning.empty()) {
      auto evidence = citation.clone();
      open_choices.push(Json::string(question));
      ask(question, "Choose the ASCII character class to count for \"" + name + "\".", evidence);
    } else {
      citation.set("meaning", Json::string(count.meaning));
      fields.push(object({{"name", Json::string(name)}, {"kind", Json::string(ascii_class_count)},
          {"meaning", Json::string(count.meaning)}, {"json_type", Json::string("uint64")},
          {"byte_assertions", count.assertions}}));
    }
    citations.push(citation);
  }
  for (const auto &answer : submitted)
    if (resolved_answers.erase(answer.text())) accepted.push(answer);
  if (accepted.size() != answers.size())
    ask("answer", "Choose an open character class. A cited classifier cannot be replaced.");

  const auto save_answers = [&](Json &state) {
    if (accepted.size() == 1) state.set("answer", accepted.at(0));
    if (accepted.size() > 1) state.set("answers", accepted);
  };
  result.review = object({{"source_clauses", clauses}, {"grounded_fields", facts}, {"operation_mentions", mentions},
      {"field_citations", citations}, {"context", context}, {"open_classifier_choices", open_choices}});
  save_answers(result.review);
  if (result.questions.size()) return result;
  auto admission = object({{"kind", Json::string("cited_file_report")}, {"request", Json::string(request)},
      {"source_clauses", clauses}, {"fields", facts}, {"field_citations", citations}});
  save_answers(admission);
  result.task = object({{"version", Json::string("unllm.semantic-task/1")},
      {"input_type", Json::string("application/octet-stream")}, {"output_type", Json::string("application/json")},
      {"input", object({{"domain", Json::string(ascii_file_domain)}, {"max_bytes", Json::number(*max_bytes)},
                        {"access", Json::string("read_only")}, {"locale", Json::string("C")}})},
      {"output", object({{"json_type", Json::string("object")},
                         {"publication", Json::string("replace_on_success_preserve_on_failure")}})},
      {"file_report", object({{"fields", fields}})}, {"admission", admission}});
  return result;
}

} // namespace v5

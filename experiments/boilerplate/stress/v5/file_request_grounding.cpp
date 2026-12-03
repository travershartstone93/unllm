#include "file_request_grounding.h"

#include "file_request_facts.h"
#include "goal_draft_review.h"
#include "semantic_task.h"
#include <algorithm>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <tuple>

namespace unllm::native::experiment {
namespace {
constexpr auto maximum_role = "first_maximum_record_position";
constexpr auto pair_role = "first_adjacent_equal_pair_position";
constexpr auto later_pair_role = "second_in_first_adjacent_equal_pair_position";

using Fact = FileFact;
struct Result {
  std::map<std::string, Fact> fields;
  std::size_t ordinal = 0;
  std::string source;
  bool transformed = false;
};

std::string normalized_clause(std::string text) {
  for (auto &c : text)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  std::istringstream words(text);
  std::string term, normalized;
  while (words >> term) {
    if (!normalized.empty()) normalized += ' ';
    normalized += term;
  }
  if (normalized.ends_with('.')) normalized.pop_back();
  return normalized;
}

enum class Clause {
  maximum, transformed_maximum, ordinal_pair, pair, tie, pair_coordinate, no_pair, origin,
  empty_output, empty_position
};

struct Rule {
  Clause kind;
  std::regex pattern;
};

const auto &grammar() {
  const std::string record = R"((?:records?|rows?|entries|entry|labels?|codes?|scans?|lines?|items?|ids?|identifiers?|tokens?|names?))";
  const std::string ordinal = R"((first|second|third|fourth|fifth|sixth|seventh|eighth))";
  const std::string count = R"((one|two|three|four|five|six|seven|eight|[1-8]))";
  const std::string output_ordinal =
      "the " + ordinal + R"( (?:output )?(?:number|value|position|index) (?:locates|locates the position of|gives the position of|reports the position of|is the position of|is the index of) )";
  const std::string pair = R"(the (first|last) pair of (?:consecutive|adjacent) (?:identical|equal) )" + record;
  const std::string fallback = "((?:the )?(?:number|count) of " + record + "|-1|minus one|negative one)";
  static const std::vector<Rule> rules{
      {Clause::maximum, std::regex("(?:" + output_ordinal + R"(|(?:report|return|write) the (?:position|index) of )the (?:greatest|largest|maximum) )" + record + R"( (?:in|using) (?:case-sensitive,? )?lexicographic (?:ascii )?byte order)")},
      {Clause::transformed_maximum, std::regex(R"((?:report|return|write) the (zero|one)-based (?:position|index) in (?:the )?(?:original|source) input of the (?:greatest|largest|maximum) (?:resulting|cleaned|transformed) )" + record)},
      {Clause::ordinal_pair, std::regex(output_ordinal + pair)},
      {Clause::pair, std::regex(R"((?:find|locate) the (first|last) time two (?:consecutive|adjacent) )" + record + R"( have (?:exactly )?the same )" + record + R"(,? and (?:report|return|write) the (?:position|index|line number) of the (first|earlier|second|later) )" + record + R"( in (?:that|the) pair)")},
      {Clause::tie, std::regex(R"((?:use|choose|report) (?:its|the) (earliest|first|latest|last) occurrence if it appears more than once)")},
      {Clause::tie, std::regex(R"(on a tie,? (?:use|choose|report) (?:its|the) (earliest|first|latest|last) (?:position|occurrence))")},
      {Clause::pair_coordinate, std::regex(R"((?:use|choose|report) the (first|earlier|second|later) )" + record + R"( (?:of|in) (?:the|that) pair)")},
      {Clause::no_pair, std::regex(R"(if (?:there is no (?:such )?pair|no (?:such )?pair exists|no pair is found),? (?:use|report|return|write) )" + fallback + R"((?: for (?:that|the) )" + ordinal + R"( (?:number|position|value|index))?)")},
      {Clause::origin, std::regex(R"((?:number (?:the )?(?:lines|records|rows|items|positions) starting at |(?:positions|indices|indexes|line numbers|record positions) (?:start|begin) at )(zero|one|0|1))")},
      {Clause::empty_output, std::regex(R"((?:an|the) empty (?:input(?: file)?|file|manifest|log|sequence|list|[a-z]+ log) (?:gives|returns|produces|yields) )" + count + R"( (?:zero|zeros|zeroes))")},
      {Clause::empty_position, std::regex(R"(for no )" + record + R"( (?:report|return|write) (?:zero|0))")},
  };
  return rules;
}

std::size_t number(std::string_view word) {
  constexpr std::array names{"zero", "one", "two", "three", "four", "five", "six", "seven", "eight"};
  constexpr std::array ordered{"", "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth"};
  if (word.size() == 1 && word.front() >= '0' && word.front() <= '8') return word.front() - '0';
  for (std::size_t i = 1; i < names.size(); ++i)
    if (names[i] == word || ordered[i] == word) return i;
  return 0;
}

bool later(std::string_view value) {
  return value == "later" || value == "second" || value == "latest" || value == "last";
}

bool positional_clause(const std::string &text) {
  const auto says = [&](std::string_view term) { return text.find(term) != text.npos; };
  return ((says("consecutive") || says("adjacent")) &&
          (says("position") || says("pair") || says("index")) &&
          (says("same") || says("identical") || says("equal"))) ||
         ((says("greatest") || says("maximum") || says("largest")) &&
          (says("position") || says("number") || says("index")));
}

Json field(const Json &goal, const Json &path) {
  auto value = goal;
  for (const auto &part : path.items())
    value = part.is_integer() ? value.at(part.integer()) : value[part.text()];
  return value;
}

Json link(const std::string &path, const Json &value, const std::vector<std::string> &sources) {
  auto item = Json::object(), cited = Json::array();
  for (const auto &id : sources) cited.push(Json::string(id));
  item.set("path", Json::parse(path));
  item.set("value", value);
  item.set("source_ids", cited);
  return item;
}

struct Reading {
  FileRequestFacts file;
  std::vector<Result> results;
  FileIssues unresolved;
  Fact empty_result, origin, fallback;
  std::size_t fallback_ordinal = 0;
  std::optional<std::size_t> current;
  void record(Fact &fact, const Json &value, const std::string &id) {
    record_file_fact(fact, value, id, unresolved);
  }

  void add_result(bool pair, std::size_t ordinal, const std::string &id,
                  std::string_view occurrence = {}, std::string_view coordinate = {},
                  bool transformed = false) {
    Result result{{}, ordinal, id, transformed};
    auto &facts = result.fields;
    if (!transformed)
      record(facts["comparison"], Json::string(pair ? "adjacent_stored_byte_equality" :
                                                    "lexicographic_stored_bytes"), id);
    if (pair && !occurrence.empty())
      record(facts["multiple_matches"], Json::string(std::string(occurrence)), id);
    if (!pair || !coordinate.empty())
      record(facts["role"], Json::string(!pair ? maximum_role :
                                       later(coordinate) ? later_pair_role : pair_role), id);
    if (!pair) record(facts["nonempty_no_match"], Json::string("not-applicable"), id);
    results.push_back(result);
    current = results.size() - 1;
  }

  void parse(const std::string &text, const std::string &quote, const std::string &id) {
    if (text.size() > 1024) {
      unresolved[id] = "This clause exceeds the positional grammar's per-clause limit.";
      return;
    }
    std::smatch match;
    for (const auto &rule : grammar()) {
      if (!std::regex_match(text, match, rule.pattern)) continue;
      switch (rule.kind) {
      case Clause::maximum:
        add_result(false, number(match[1].str()), id);
        break;
      case Clause::transformed_maximum:
        add_result(false, 0, id, {}, {}, true);
        record(origin, Json::number(number(match[1].str())), id);
        break;
      case Clause::ordinal_pair:
        add_result(true, number(match[1].str()), id, match[2].str());
        break;
      case Clause::pair:
        add_result(true, 0, id, match[1].str(), match[2].str());
        break;
      case Clause::tie:
        if (current && results[*current].fields["role"].value.text() == maximum_role)
          record(results[*current].fields["multiple_matches"],
                 Json::string(later(match[1].str()) ? "last" : "first"), id);
        else
          unresolved[id] = "The cited occurrence needs an unambiguous maximum result.";
        break;
      case Clause::pair_coordinate:
        if (current && results[*current].fields["comparison"].value.text() == "adjacent_stored_byte_equality")
          record(results[*current].fields["role"], Json::string(later(match[1].str()) ? later_pair_role : pair_role), id);
        else
          unresolved[id] = "The cited line needs an unambiguous pair result.";
        break;
      case Clause::no_pair: {
        const auto response = match[1].str();
        const bool minus_one = response == "-1" || response == "minus one" || response == "negative one";
        const auto ordinal = number(match[2].str());
        if (fallback_ordinal && ordinal && fallback_ordinal != ordinal)
          unresolved[id] = "The no-pair clause names a different result position.";
        else if (ordinal) fallback_ordinal = ordinal;
        record(fallback, Json::string(minus_one ? "minus_one" : "input_record_count"), id);
        break;
      }
      case Clause::origin:
        record(origin, Json::number(number(match[1].str())), id);
        break;
      case Clause::empty_output:
        record(empty_result, Json::number(number(match[1].str())), id);
        break;
      case Clause::empty_position:
        record(empty_result, Json::number(1), id);
        break;
      }
      return;
    }
    if (!file.read(text, quote, id, unresolved))
      unresolved[id] = "The file request left this clause unresolved.";
  }
};

Json options(std::initializer_list<std::pair<Json, const char *>> choices) {
  auto values = Json::array();
  for (const auto &[value, label] : choices) {
    auto option = Json::object();
    option.set("value", value);
    option.set("label", Json::string(label));
    values.push(option);
  }
  return values;
}

void ask(Fact &fact, const Json &answers, Json pending, Json answered,
         const std::string &id, const std::string &source, const std::string &path,
         const std::string &prompt, const Json &choices, const Json &linked_paths = {}) {
  if (!fact.value.null()) return;
  auto question = Json::object();
  question.set("id", Json::string(id));
  const auto field_path = Json::parse(path);
  question.set("path", field_path.size() > 2 ? Json::parse(R"(["operation","results"])") : field_path);
  question.set("fact_path", field_path);
  question.set("source_id", Json::string(source));
  question.set("prompt", Json::string(prompt));
  question.set("options", choices);
  if (!linked_paths.null()) question.set("linked_paths", linked_paths);
  if (!answers.contains(id)) {
    pending.push(question);
    return;
  }
  const auto answer = answers[id];
  const auto alternatives = choices.items();
  if (!std::ranges::any_of(alternatives, [&](const auto &choice) {
        return canonical(choice["value"]) == canonical(answer);
      }))
    throw Unsupported("Choose a displayed answer for " + id);
  fact.value = answer;
  question.set("value", answer);
  answered.push(question);
}

void report_issue(Json blockers, const std::string &id, const std::string &detail,
                  const char *kind = "positional_source_conflict") {
  auto blocker = Json::object();
  blocker.set("kind", Json::string(kind));
  blocker.set("source_id", Json::string(id));
  blocker.set("detail", Json::string(detail));
  blockers.push(blocker);
}

Json materialize(Reading &reading, const Json &answers) {
  auto goal = Json::parse(R"({"version":"unllm.semantic-task/1","input":{},"output":{},"parameters":{}})");
  auto grounds = Json::array(), questions = Json::array(), answered = Json::array();
  const auto size = reading.results.size();
  const auto count = static_cast<std::int64_t>(size);
  if (size == 1 && reading.results[0].ordinal == 0) reading.results[0].ordinal = 1;
  std::ranges::sort(reading.results, {}, &Result::ordinal);
  for (std::size_t i = 0; i < size; ++i)
    if (reading.results[i].ordinal != i + 1)
      reading.unresolved[reading.results[i].source] = "Give each result a distinct, explicit place in the output.";

  if (size && reading.file.result_count.value.is_integer() &&
      reading.file.result_count.value.integer() != count)
    for (const auto &id : reading.file.result_count.sources)
      reading.unresolved[id] = "The output count does not match the stated result clauses.";
  if (reading.empty_result.value.is_integer() && reading.empty_result.value.integer() != count)
    for (const auto &id : reading.empty_result.sources)
      reading.unresolved[id] = "The number of empty-input results must match the output count.";

  auto order_sources = reading.file.output_sources;
  for (const auto &result : reading.results) order_sources.push_back(result.source);
  if (size)
    order_sources.insert(order_sources.end(), reading.file.position_title.begin(),
                         reading.file.position_title.end());
  auto bind = [&](const std::string &path, const Json &value, const std::vector<std::string> &sources) {
    const auto parsed = Json::parse(path);
    auto parent = goal;
    for (std::size_t i = 0; i + 1 < parsed.size(); ++i) {
      const auto key = parsed.at(i).text();
      if (!parent.contains(key)) parent.set(key, Json::object());
      parent = parent[key];
    }
    parent.set(parsed.at(parsed.size() - 1).text(), value);
    if (!sources.empty()) grounds.push(link(path, value, sources));
  };
  auto text = [&](const auto *path, const auto *value, const auto &sources) {
    if (!sources.empty()) bind(path, Json::string(value), sources);
  };
  for (const auto &id : reading.file.json_layout) {
    auto &output_type = reading.file.fields[R"(["output_type"])"];
    if (output_type.value.text() == "application/json")
      reading.record(output_type, output_type.value, id);
    else
      reading.unresolved[id] = "Identify the JSON output this formatting clause refers to.";
  }
  auto &input_fields = reading.file.fields;
  auto &guard = input_fields[R"(["input","record_guard"])"];
  auto &transform = reading.file.transform;
  constexpr auto zip_domain_path = R"(["input","member_selection","entry_name_domain"])";
  const bool zip = input_fields[R"(["input_type"])"].value.text() == "application/zip";
  if (!transform.value.null()) {
    const auto anchor = transform.sources.front();
    ask(guard, answers, questions, answered, "records.ascii_guard", anchor,
        R"(["input","record_guard"])", "Should a byte above 127 reject the whole input before the transform?",
        options({{Json::string(ascii_byte_records), "Reject the whole input"}}),
        zip ? Json::parse(R"([["input","member_selection","entry_name_domain"]])") : Json{});
    auto sources = transform.sources;
    sources.insert(sources.end(), reading.file.transform_scope.begin(), reading.file.transform_scope.end());
    if (transform.value.text() == "ascii_whitespace_collapsed_record_sequence")
      sources.insert(sources.end(), reading.file.whitespace_scope.begin(), reading.file.whitespace_scope.end());
    else
      for (const auto &id : reading.file.whitespace_scope)
        reading.unresolved[id] = "The whitespace definition needs a matching whitespace transform.";
    bind(R"(["operation","preprocess","role"])", transform.value, sources);
    text(R"(["operation","preprocess","cardinality"])", "per_input_item", transform.sources);
    text(R"(["operation","preprocess","order"])", "input", transform.sources);
  } else {
    for (const auto &id : reading.file.transform_scope)
      reading.unresolved[id] = "Which per-record transform does this clause qualify?";
  }
  if (!guard.value.null()) {
    if (zip) bind(zip_domain_path, Json::string("ascii"), guard.sources);
    text(R"(["output","write_failure_policy"])", v5::preserve_on_write_failure,
         reading.file.guarded_destination);
  } else {
    for (const auto &id : reading.file.guarded_destination)
      reading.unresolved[id] = "Identify the failure that must preserve the destination.";
  }
  auto &filter = input_fields[R"(["input","member_selection","filter"])"];
  for (const auto &id : reading.file.zip_exclusions) {
    if (filter.value.text() == "regular_files") reading.record(filter, filter.value, id);
    else reading.unresolved[id] = "Specify which archive entries provide the records.";
  }
  auto &measure_cardinality = input_fields[R"(["output","cardinality"])"];
  for (const auto &id : reading.file.cleaned_empty_output) {
    if (filter.value.text() == "regular_files" && measure_cardinality.value.text() == "per_input_item")
      reading.record(measure_cardinality, measure_cardinality.value, id);
    else reading.unresolved[id] = "Identify the per-member result that yields the empty list.";
  }
  if (size) {
    text(R"(["output","cardinality"])", "sequence", reading.file.output_sources);
    text(R"(["output","role"])", v5::ordered_record_positions, order_sources);
    text(R"(["operation","kind"])", v5::ordered_record_positions, order_sources);
  }
  if (!reading.file.measurement.empty()) {
    auto &fields = reading.file.fields;
    const auto &sources = reading.file.measurement;
    const auto &anchor = sources.front();
    auto &unit = fields[R"(["output","unit"])"];
    ask(unit, answers, questions, answered, "measurement.unit", anchor,
        R"(["output","unit"])", "What unit should each record's length use?",
        options({{Json::string("byte"), "Bytes"},
                 {Json::string("unicode_code_point"), "Unicode code points"}}));
    ask(fields[R"(["output","order"])"], answers, questions, answered, "measurement.order", anchor,
        R"(["output","order"])", "In what order should the record lengths appear?",
        options({{Json::string("input"), "Input record order"},
                 {Json::string("ascending"), "Shortest to longest"}}));
    if (!unit.value.null()) {
      auto measured_sources = sources;
      measured_sources.insert(measured_sources.end(), reading.file.measurement_title.begin(),
                              reading.file.measurement_title.end());
      text(R"(["output","role"])", unit.value.text() == "byte" ? v5::record_byte_length
                                                               : "record_code_point_length", measured_sources);
    }
    if (size)
      reading.unresolved[anchor] = "A measurement cannot share this positional result list.";
  }
  for (const auto &[path, fact] : reading.file.fields)
    if (!fact.value.null()) bind(path, fact.value, fact.sources);

  if (size) {
    const auto anchor = reading.results.front().source;
    ask(reading.origin, answers, questions, answered, "positions.origin", anchor,
        R"(["operation","results",0,"position_origin"])", "Should the first input record be numbered 0 or 1?",
        options({{Json::number(0), "Start at 0"}, {Json::number(1), "Start at 1"}}));
    text(R"(["output","unit"])", "record_index", order_sources);
  }

  auto results = Json::array();
  const auto pairs = std::ranges::count_if(reading.results, [](const auto &result) {
    const auto compare = result.fields.find("comparison");
    return compare != result.fields.end() && compare->second.value.text() == "adjacent_stored_byte_equality";
  });
  bool fallback_linked = false;
  for (std::size_t i = 0; i < size; ++i) {
    auto &result = reading.results[i];
    auto &fields = result.fields;
    const bool pair = fields["comparison"].value.text() == "adjacent_stored_byte_equality";
    const auto index = std::to_string(i);
    const auto prefix = "positions." + std::to_string(i + 1);
    const auto base = std::string(R"(["operation","results",)") + index;
    auto prompt = [&](const char *name, const char *message, const Json &choices) {
      ask(fields[name], answers, questions, answered, prefix + "." + name, result.source,
          base + ",\"" + name + "\"]", message, choices);
    };
    if (result.transformed) {
      if (transform.value.null())
        reading.unresolved[result.source] = "Specify the transform that produces the records to compare.";
      fields["comparison"] = reading.file.lexical_comparison;
      prompt("comparison", "How should the transformed records be compared?",
             options({{Json::string("lexicographic_stored_bytes"), "Unsigned lexicographic byte order"}}));
    }
    if (pair) {
      if (!reading.fallback.value.null() &&
          (reading.fallback_ordinal ? reading.fallback_ordinal == result.ordinal : pairs == 1)) {
        fields["nonempty_no_match"] = reading.fallback;
        fallback_linked = true;
      }
      prompt("role", "Which record in the matching pair should supply the position?",
             options({{Json::string(pair_role), "The earlier record"},
                      {Json::string(later_pair_role), "The later record"}}));
      prompt("nonempty_no_match", "What should this result contain if no adjacent pair matches?",
             options({{Json::string("input_record_count"), "The number of input records"},
                      {Json::string("minus_one"), "Minus one"}}));
    } else {
      prompt("multiple_matches", "If several records share the maximum, which occurrence should supply the position?",
             options({{Json::string("first"), "The earliest occurrence"},
                      {Json::string("last"), "The latest occurrence"}}));
    }
    fields["position_origin"] = reading.origin;
    if (!reading.empty_result.value.null()) {
      fields["empty_result"] = {Json::number(0), reading.empty_result.sources};
    } else if (pair && fields["nonempty_no_match"].value.text() == "input_record_count" &&
               !reading.file.empty_record_count.value.null()) {
      auto sources = reading.file.empty_record_count.sources;
      const auto fallback = fields["nonempty_no_match"].sources;
      sources.insert(sources.end(), fallback.begin(), fallback.end());
      fields["empty_result"] = {Json::number(0), std::move(sources)};
    }
    prompt("empty_result", "What should this result contain for an empty input file?",
           options({{Json::number(0), "Zero"}, {Json::number(-1), "Minus one"}}));
    auto row = Json::object();
    for (const auto &[name, fact] : fields) {
      if (fact.value.null()) continue;
      row.set(name, fact.value);
      if (!fact.sources.empty())
        grounds.push(link(base + ",\"" + name + "\"]", fact.value, fact.sources));
    }
    if (result.ordinal)
      grounds.push(link(base + "]", row, {result.source}));
    results.push(row);
  }
  if (!fallback_linked)
    for (const auto &id : reading.fallback.sources)
      reading.unresolved[id] = "This fallback does not identify one adjacent-pair result.";
  if (size) goal["operation"].set("results", results);
  auto unresolved = Json::object();
  for (const auto &[id, reason] : reading.unresolved) unresolved.set(id, Json::string(reason));
  auto out = Json::object();
  out.set("goal", goal);
  out.set("facts", grounds);
  out.set("questions", questions);
  out.set("answers", answered);
  out.set("unresolved", unresolved);
  return out;
}

} // namespace

Json read_file_request(const Json &clauses, const Json &answers) {
  std::vector<std::tuple<std::string, std::string, std::string>> sentences;
  bool json_output = false, position_signal = false;
  for (const auto &clause : clauses.items()) {
    const auto quote = required_text(clause, "quote");
    const auto text = normalized_clause(quote);
    json_output |= text.find("json array") != std::string::npos;
    position_signal |= positional_clause(text);
    sentences.emplace_back(text, quote, required_text(clause, "id"));
  }
  if (!json_output) return {};
  Reading reading;
  for (const auto &[text, quote, id] : sentences) reading.parse(text, quote, id);
  if (!position_signal && reading.file.measurement.empty()) return {};
  return materialize(reading, answers);
}

void check_grounded_file_review(const Json &draft, Json blockers) {
  const auto goal = draft["native_goal"];
  if (goal["version"].text() != v5::semantic_task_schema) return;
  // Re-parse the full original clauses so shortened or displaced saved quotes
  // cannot hide a contradiction in the approving draft.
  const auto original = draft_from_request(required_text(draft, "request"));
  const auto clauses = original["goal"]["requirements"];
  auto reading = read_file_request(clauses);
  if (reading.null()) return;
  const auto required = reading["goal"]["operation"]["results"];
  const auto actual = v5::position_requirements(goal);
  if (actual.size() != required.size()) {
    report_issue(blockers, "", "The result list does not have the stated number of positions.");
    return;
  }
  auto comparable = goal.clone();
  if (required.size() && comparable["operation"].is_object())
    comparable["operation"].set("results", actual);
  auto answers = Json::object();
  const auto decisions = draft["decisions"].items();
  while (true) {
    const auto previous = answers.size();
    for (const auto &question : reading["questions"].items()) {
      const auto id = required_text(question, "id");
      const auto value = field(comparable, question["fact_path"]);
      const auto options = question["options"].items();
      if (value.null() || !std::ranges::any_of(options, [&](const auto &option) {
            return canonical(option["value"]) == canonical(value);
          })) continue;
      const auto descriptor_pin = digest(question);
      if (std::ranges::any_of(decisions, [&](const auto &entry) {
            return entry["id"].text() == "field." + id && entry["status"].text() == "mapped" &&
                   entry["origin"]["descriptor_sha256"].text() == descriptor_pin &&
                   entry["origin"]["question_id"].text() == id;
          }))
        answers.set(id, value);
    }
    if (answers.size() == previous) break;
    reading = read_file_request(clauses, answers);
  }
  for (const auto &[id, reason] : reading["unresolved"].members())
    report_issue(blockers, id, reason.text());
  for (const auto &question : reading["questions"].items())
    report_issue(blockers, question["source_id"].text(), required_text(question, "prompt"),
                 "unanswered_file_question");
  for (const auto &fact : reading["facts"].items()) {
    const auto path = fact["path"];
    if (path.size() == 3 && path.at(0).text() == "operation" && path.at(1).text() == "results")
      continue; // The result anchor is represented by its constituent facts.
    if (v5::adjacent_pair_task(goal) && path.size() == 2 &&
        ((path.at(0).text() == "output" &&
          (path.at(1).text() == "role" || path.at(1).text() == "cardinality")) ||
         path.at(0).text() == "operation"))
      continue;
    const auto value = field(comparable, path);
    // A previously saved positional goal already carried these endpoint
    // semantics through its pinned LF framing claim.
    if (value.null() && actual.size() && path.at(0).text() == "input" &&
        (path.at(1).text() == "role" || v5::lf_boundary_field(path.at(1).text())) &&
        goal["input"]["record_framing"].text() == v5::lf_delimited_bytes) continue;
    if (canonical(value) != canonical(fact["value"]))
      report_issue(blockers, fact["source_ids"].at(0).text(),
                   path.size() == 4 ? "Result " + std::to_string(path.at(2).integer() + 1) +
                                          " contradicts the cited " + path.at(3).text() + "."
                                    : "The file goal differs from the cited " + canonical(path) + ".");
  }
  if (answers.size()) {
    const auto resolved = reading["goal"]["operation"]["results"];
    for (std::size_t i = 0; i < resolved.size(); ++i)
      for (const auto &[key, value] : resolved.at(i).members())
        if (canonical(actual.at(i)[key]) != canonical(value))
          report_issue(blockers, "", "A saved result differs from the reviewed positional answers.");
  }
}
} // namespace unllm::native::experiment

#pragma once

#include "reviewed_row_file_intake.h"
#include "unllm/catalog_search_choice.h"
#include <array>
#include <charconv>

namespace v5 {
namespace bitwise_intake {
inline constexpr auto icase = std::regex_constants::icase;
inline const std::string articles = "(?:an? |the )?";
inline const std::string identifier = "(?:id|identifier|key)";
inline const std::string role_phrase = "(?:[a-z][a-z0-9_-]{0,44} mask|mask of bits to (?:clear|keep|set)|mask)";
inline const std::regex by_row(
    "^each (?:input )?(?:row|record|entry) (?:has|contains|holds|supplies) " + articles + identifier +
    "(?:, | and )" + articles + "(" + role_phrase + "),? and " + articles + "(" + role_phrase + ")" +
    "(?:,? in that order)?$", icase);
inline const std::regex by_unknown_pair(
    "^each (?:input )?(?:row|record|entry) (?:has|contains|holds|supplies) " + articles + identifier +
    "(?:, | and )(?:two|a pair of) (?:signed (?:integer )?)?(?:integers|masks)$", icase);

inline std::string lowered(std::string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

inline std::string role_label(const std::string &phrase) {
  constexpr std::string_view prefix = "mask of bits to ";
  if (phrase.starts_with(prefix)) return phrase.substr(prefix.size()) + " mask";
  return phrase;
}

inline std::optional<unsigned> reference(const std::string &text, const std::array<std::string, 2> &roles) {
  auto term = lowered(text);
  if (term.starts_with("the ")) term.erase(0, 4);
  if (term == "marked bits" || term == "bits marked for clearing") term = "clear mask";
  constexpr std::string_view marked_in = "bits marked in ";
  if (term.starts_with(marked_in)) term.erase(0, marked_in.size());
  if (term == "first mask" || term == "first operand") return 0;
  if (term == "second mask" || term == "second operand") return 1;
  term = role_label(term);
  for (unsigned i = 0; i < roles.size(); ++i)
    if (term == roles[i]) return i;
  return {};
}

struct Relation {
  enum Kind { conjunction, disjunction, exclusive, clear } kind;
  std::string first, second;
};

inline std::optional<Relation> relation_from(const std::string &text) {
  // Recognize a complete row result. Operand references must still join to a
  // separately cited declaration. Any remaining transform stays in review.
  static const std::string result_prefix =
      "(?:for each (?:row|record|entry),? )?(?:return|report|emit|compute|calculate|output) (?:the )?";
  static const std::regex binary(result_prefix +
      R"((?:bitwise )?(exclusive or|xor|and|or) (?:of|between) ([a-z][a-z0-9 _-]{0,65}) and ([a-z][a-z0-9 _-]{0,65}))", icase);
  static const std::regex clearing(result_prefix +
      R"(bits of ([a-z][a-z0-9 _-]{0,65}) that (?:remain|are left) after (?:clearing|removing) ([a-z][a-z0-9 _-]{0,65}))", icase);
  std::smatch match;
  if (std::regex_match(text, match, clearing))
    return Relation{Relation::clear, match[1].str(), match[2].str()};
  if (!std::regex_match(text, match, binary)) return {};
  const auto connective = lowered(match[1].str());
  const auto kind = connective == "and" ? Relation::conjunction :
                    connective == "or" ? Relation::disjunction : Relation::exclusive;
  return Relation{kind, match[2].str(), match[3].str()};
}

inline Json table_for(Relation::Kind kind, unsigned first, unsigned second) {
  auto values = Json::array();
  for (unsigned bits = 0; bits < 4; ++bits) {
    const bool a = (bits & (2u >> first)) != 0, b = (bits & (2u >> second)) != 0;
    const bool holds = kind == Relation::clear ? a && !b : kind == Relation::conjunction ? a && b :
                       kind == Relation::disjunction ? a || b : a != b;
    values.push(Json::boolean(holds));
  }
  return values;
}

inline std::optional<std::int64_t> signed_bound(const std::string &text) {
  std::int64_t value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) return {};
  return value;
}
} // namespace bitwise_intake

inline RecordIntake ground_bitwise_rows(const std::string &request, const std::string &answer) {
  using namespace bitwise_intake;
  using binding_admission::object;
  const auto str = Json::string;
  RecordIntake intake;
  RowFileReview review(intake);
  if (request.size() > unllm::row_file::request_limit) {
    review.ask("request", "Review the row-file requirements in at most 8192 bytes. The original request is preserved.");
    return intake;
  }

  static const std::regex purpose(
      R"((?:please )?(?:build|create|write|make|generate) (?:a |an |the )?(?:command-line |file )?(?:tool|utility|program|application) (?:for|to process) (?:rows of |records of )?(signed )?(?:integer )?(?:feature |bit )?masks(?: (?:in|from) (?:a |the )?(?:json )?file)?)", icase);
  static const std::regex source(
      R"((?:read|accept|load|use) (?:a |the )?(?:json )?(?:input )?file(?: (?:of|containing) (?:rows|records))?)", icase);
  static const std::regex destination(
      R"((?:write|save|emit) (?:a |the |one )?(?:json (?:result|output) file|(?:results|output) (?:to|in|as) (?:a |the )?(?:json )?file))", icase);
  static const std::regex identity_order(
      R"((?:keep|preserve|retain) (?:the )?(?:original |input |same )?(?:row )?(?:ids|identifiers|keys) (?:and (?:the )?(?:original |input |same )?(?:row )?order|in (?:the )?(?:original |input |same )?order))", icase);
  static const std::regex range(
      R"((?:both (?:inputs|operands|masks) are (?:signed )?(?:integers|whole numbers) from|each (?:input|operand|mask) (?:is|must be)(?: an integer)? (?:between|from)) (-?[0-9]+) (?:through|to|and) (-?[0-9]+)(?: inclusive)?)", icase);
  static const std::regex signed_rule(
      R"((?:use|apply) signed bitwise (?:meaning|semantics|arithmetic|operations)(?: for negative (?:values|numbers|inputs))?)", icase);
  static const std::regex explicit_width(R"(\b[0-9]+[- ]bit\b)", icase);
  static const std::regex failure(
      R"(if (?:any|a|an) (?:input )?(?:row|record|entry) is (?:malformed|invalid)(?: or (?:outside (?:those|the|these) bounds|out of range))?,? (?:leave|keep|preserve) (?:the )?(?:existing |previous |prior )?(?:output|result|destination) file(?: (?:untouched|unchanged|intact))?)", icase);

  struct Operation { std::string source; Relation relation; };
  std::vector<Operation> operations;
  for (const auto &clause : record_source_clauses(request)) {
    review.cite(clause);
    if (clause.statement.size() > 512) {
      review.ask(clause.id + ".source", "This clause needs separate review: " + clause.statement);
      continue;
    }
    const auto text = lowered(clause.statement);
    std::smatch match;
    const auto claim = [&](const std::string &field, const Json &value) { review.claim(field, value, clause.id); };
    if (std::regex_match(text, match, purpose)) {
      claim("purpose", str("row_file"));
      if (match[1].matched) claim("input.signed", Json::boolean(true));
      if (unllm::row_file::Words(text).any({"json"})) claim("file.format", str("json"));
    } else if (std::regex_match(text, match, by_row)) {
      claim("input.identity", str("row_id"));
      const auto first = role_label(match[1].str()), second = role_label(match[2].str());
      if (first == second || first == "mask" || second == "mask" ||
          first == "second mask" || second == "first mask") {
        review.ask("input.roles", "Name both masks and state their order in each input row.");
      } else {
        auto roles = Json::array();
        roles.push(str(first)); roles.push(str(second));
        claim("input.roles", roles);
      }
    } else if (std::regex_match(text, by_unknown_pair)) {
      claim("input.identity", str("row_id"));
    } else if (std::regex_match(text, source) || std::regex_match(text, destination)) {
      claim(std::regex_match(text, source) ? "input.container" : "output.container", str("file"));
      if (unllm::row_file::Words(text).any({"json"})) claim("file.format", str("json"));
    } else if (const auto operation = relation_from(text)) {
      operations.push_back({clause.id, *operation});
    } else if (std::regex_match(text, identity_order)) {
      claim("output.identity", str("preserve"));
      claim("output.order", str("input_order"));
    } else if (std::regex_match(text, match, range)) {
      const auto lower = signed_bound(match[1].str()), upper = signed_bound(match[2].str());
      constexpr auto limit = unllm::standard_program::sql::postgres_magnitude;
      if (!lower || !upper || *lower > *upper || *lower < -limit || *upper > limit) {
        review.ask("input.range", "State an ordered integer interval within the signed scalar wire's supported range.");
      } else {
        claim("input.range", object({{"minimum", Json::number(*lower)}, {"maximum", Json::number(*upper)}}));
      }
    } else if (std::regex_match(text, signed_rule)) {
      claim("input.signed", Json::boolean(true));
    } else if (std::regex_search(text, explicit_width)) {
      review.ask("input.width", "The fixed-width requirement is unresolved: " + clause.statement);
    } else if (std::regex_match(text, failure)) {
      claim("output.invalid_input", str("preserve"));
    } else {
      review.ask(clause.id + ".source", "This row-file requirement remains unresolved: " + clause.statement);
    }
  }

  const auto ordered_roles = review.value("input.roles");
  std::array<std::string, 2> roles;
  if (ordered_roles.size() == 2)
    for (unsigned i = 0; i < roles.size(); ++i) roles[i] = ordered_roles.at(i).text();

  if (operations.size() > 1) {
    review.ask("operation", "Specify one result for each row. More than one result clause was found.");
  } else if (operations.size() == 1 && ordered_roles.size() == 2) {
    const auto &step = operations.front();
    const auto first = reference(step.relation.first, roles), second = reference(step.relation.second, roles);
    if (!first || !second || *first == *second) {
      review.ask("operation.operands", "Identify which declared masks the result uses and in which roles.");
    } else {
      auto references = Json::array();
      references.push(Json::number(*first)); references.push(Json::number(*second));
      review.claim("operation.operands", references, step.source);
      review.claim("operation", table_for(step.relation.kind, *first, *second), step.source);
      review.claim("output.cardinality", str("one_per_row"), step.source);
    }
  }
  review.require("input.identity", "Which value identifies each row?");
  review.require("input.roles", "Which mask comes first and which comes second in each row?");
  review.require("input.signed", "Should negative inputs use signed bitwise semantics?");
  review.require("input.range", "State inclusive lower and upper bounds for the input integers.");
  if (operations.empty()) review.ask("operation", "Which bitwise result should be written for each row?");
  review.require("output.identity", "Should the output keep the row IDs?");
  review.require("output.order", "Should the output preserve input row order?");
  review.require("output.invalid_input", "What should happen to the existing output if a row is invalid?");
  if (!review.confirm_wire(answer, "[" + roles[0] + ", " + roles[1] + "] as signed JSON integers")) return intake;

  const auto domain = review.value("input.range");
  auto operands = Json::array();
  for (auto role : roles) {
    std::ranges::replace(role, ' ', '_');
    std::ranges::replace(role, '-', '_');
    operands.push(object({{"role", str(role)}, {"minimum", domain["minimum"]}, {"maximum", domain["maximum"]}}));
  }
  intake.task = object({{"version", str(unllm::signed_bitwise_goal_version)}, {"operands", operands},
      {"truth_table", review.value("operation")}, {"result", str("signed_integer")},
      {"publication", str("atomic_ordered_rows")}});
  return intake;
}
} // namespace v5

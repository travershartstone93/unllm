#pragma once

#include "reviewed_record_intake.h"
#include "standard_program_build.h"
#include "standard_program_sql.h"

namespace v5 {
namespace row_report {
inline constexpr auto icase = std::regex_constants::icase;
inline bool input_clause(std::string_view text) {
  static const std::regex source(R"(^(?:(?:i (?:have|use)|read|open|load|use|input is) )?(?:a |an |the )?json (?:input )?file(?:$| ))", icase);
  return std::regex_search(text.begin(), text.end(), source);
}

enum class Law { unspecified, totient, population_variance };
enum class Input { unspecified, signed_integer, number_series };
struct Meaning {
  Law law;
  Input input;
  const char *operation;
  const char *name;
};
inline constexpr Meaning meanings[]{
    {Law::totient, Input::signed_integer, "euler_totient", "Euler totient of the absolute value"},
    {Law::population_variance, Input::number_series, "var_pop", "population variance"}};

inline Json standard_goal(const Json &descriptor) {
  return binding_admission::object({{"version", Json::string(standard_goal_version)},
      {"operation", descriptor["operation"]}, {"standard_sha256", descriptor["standard_sha256"]},
      {"signature", descriptor["signature"]}});
}

struct Provider {
  Json goal, domain, proof;
};

inline std::vector<Provider> applicable(const binding_admission::Package &pkg, const Meaning &meaning) {
  const auto view = pkg.manifest["interfaces"]["standard_programs"];
  if (view.null()) return {};
  check(view["version"].text() == "unllm.standard-program-bindings/1" &&
            view["records"].text() == "standard-programs.json", "Unsupported standard file projection");
  const auto data = pkg.json("standard-programs.json");
  const auto records = data["bindings"];
  check(data["schema"].text() == view["version"].text() && records.is_array() && records.size() <= 2500,
        "Invalid standard file projection");
  std::vector<Provider> found;
  for (const auto &row : records.items()) {
    if (row["operation"].text() != meaning.operation) continue;
    const auto goal = standard_goal(row);
    const auto inventory = pkg.json("qualified-bindings.json")["records"];
    Json member;
    for (const auto &entry : inventory.items()) {
      if (entry["binding"]["logical_id"].text() != row["logical_id"].text()) continue;
      check(member.null(), "Duplicate qualified row-report binding");
      member = entry;
    }
    if (member.null()) continue;
    const auto manifest = required_text(member, "manifest");
    const auto directory = fs::path(manifest).parent_path();
    const auto contract_path = (directory / "contract.json").generic_string();
    const auto scope_path = (directory / "scope.json").generic_string();
    const auto claim = pkg.json(contract_path)["claims"]["postconditions"];
    const auto candidate = pkg.json(scope_path)["candidate"];
    if (claim["status"].text() != "observed" || claim["evidence"].size() == 0) continue;
    std::string source_pin;
    Json domain;
    if (meaning.input == Input::signed_integer) {
      const auto source = candidate["source_claim"]["descriptor"];
      const auto relative = fs::path(required_text(source, "member"));
      if (relative.is_absolute() || relative.lexically_normal() != relative || *relative.begin() == ".." ||
          row["standard_anchor"].text() != "pari:euler_totient" ||
          claim["detail"].text() != "Count the invertible residue classes modulo the input's absolute value")
        continue;
      const auto source_path = (directory / "upstream" / relative).generic_string();
      source_pin = pkg.pin(source_path);
      const auto signed_text = read_file(pkg.root / source_path, 64 * 1024);
      if (source_pin != source["sha256"].text() || sha256(signed_text) != source_pin ||
          signed_text.find(R"(\phi(0) := 2)") == std::string::npos) continue;
      domain = candidate["profile"]["scope"];
      if (domain["exclude_zero"].flag() || domain["minimum"].integer(1) > 0 ||
          domain["maximum"].integer(-1) < 0) continue;
    } else {
      const auto standard = candidate["source_claim"]["origin"]["independent_rule_review"];
      const auto signature = row["signature"], args = signature["arguments"];
      if (!row["standard_anchor"].text().starts_with("sql:") ||
          standard["semantic_group"].text() != "statistics.population_variance" ||
          standard["source_meaning"].text() != claim["detail"].text() ||
          signature["schema"].text() != unllm::standard_program::sql::schema ||
          signature["kind"].text() != "aggregate" || args.size() != 1 ||
          args.at(0)["type"].text() != "DOUBLE" || signature["result"]["type"].text() != "DOUBLE")
        continue;
      domain = signature["domain"];
    }
    auto proof = binding_admission::object({{"meaning", Json::string(meaning.name)},
        {"postcondition", claim["detail"]}, {"contract_sha256", Json::string(pkg.pin(contract_path))},
        {"scope_sha256", Json::string(pkg.pin(scope_path))}, {"standard_anchor", row["standard_anchor"]}});
    if (!source_pin.empty()) proof.set("signed_meaning_sha256", Json::string(source_pin));
    found.push_back({goal, domain, proof});
  }
  return found;
}
} // namespace row_report

inline RecordIntake ground_row_report(const std::string &request, const std::string &answer,
                                     const binding_admission::Package &catalog,
                                     const std::vector<RecordSourceClause> &clauses) {
  using namespace row_report;
  RecordIntake result;
  auto cite = Json::object(), fields = Json::object();
  const auto ask = [&](const std::string &field, const std::string &message) {
    result.questions.push(binding_admission::object({{"field", Json::string(field)}, {"question", Json::string(message)}}));
  };
  if (request.size() > 8192) {
    ask("request", "Provide at most 8192 bytes of file requirements.");
    return result;
  }
  const auto set = [&](const std::string &name, const std::string &id) {
    if (fields.contains(name)) ask(name, "More than one clause states this requirement. Confirm one consistent rule.");
    else fields.set(name, Json::string(id));
  };
  static const std::regex json_source(
      R"((?:(?:i (?:have|use)|read|open|load|use|input is) )?(?:a |an |the )?json (?:input )?file(?: of (?:[a-z]+ ){0,3}(?:readings|measurements|records|rows))?(?:(?: with| containing) (?:one|a) signed (?:whole number|integer) (?:per id|for each id))?)", icase);
  static const std::regex series(
      R"(each row (?:has|contains|holds) (?:an?|the) (?:row )?id and (?:one|a) (?:series|sequence|list) of (?:finite )?numbers)", icase);
  static const std::regex coprime(
      R"((?:for each (?:number|integer|value),? )?(?:count|report the count of) (?:the )?integers from (?:one|1) (?:through|to) (?:its|the number's) absolute value that are (?:relatively prime|coprime) to (?:it|that number)(?: (?:in|to) (?:the|an?) (?:output json|json output) file)?)", icase);
  static const std::regex variance(
      R"((?:for each (?:series|row),? )?(?:write|report|calculate|compute|return) (?:its|the) population variance(?: (?:in|to) (?:the|an?) (?:output json|json output) file)?)", icase);
  static const std::regex output(R"((?:write|save|return) (?:the )?(?:results|output) (?:in|to|as) (?:the|an?) (?:output )?json file)", icase);
  static const std::regex keep(
      R"((?:keep|preserve|retain) (?:the )?(?:row )?ids (?:in (?:the same |input )?order|and (?:the )?(?:original |input )?row order)(?: in (?:the|an?) (?:output json|json output) file)?)", icase);
  static const std::regex invalid(
      R"(if (?:a|any|one) (?:input )?row is invalid,? (?:leave|keep) (?:the )?(?:existing )?(?:output|destination) file (?:untouched|unchanged))", icase);
  static const std::regex zero_clause(
      R"((?:for zero,? |if (?:the (?:input|number|value)|it) is zero,? )(?:write|return|output) (two|2))", icase);
  static const std::regex specifies_input(R"( signed (?:whole number|integer) )", icase);
  static const std::regex specifies_output(R"( (?:output json|json output) file$)", icase);
  Input input = Input::unspecified;
  Law law = Law::unspecified;
  for (const auto &[id, text, citation] : clauses) {
    cite.set(id, citation);
    if (std::regex_match(text, json_source)) {
      set("input.format", id);
      if (std::regex_search(text, specifies_input)) {
        set("input.role", id);
        input = Input::signed_integer;
      }
    } else if (std::regex_match(text, series)) {
      set("input.role", id);
      input = Input::number_series;
    } else if (std::regex_match(text, coprime) || std::regex_match(text, variance)) {
      set("operation", id);
      law = std::regex_match(text, coprime) ? Law::totient : Law::population_variance;
      if (std::regex_search(text, specifies_output)) set("output.format", id);
    } else if (std::regex_match(text, zero_clause)) {
      set("operation.zero", id);
    } else if (std::regex_match(text, keep)) {
      set("output.row_identity_and_order", id);
      if (std::regex_search(text, specifies_output)) set("output.format", id);
    } else if (std::regex_match(text, output)) {
      set("output.format", id);
    } else if (std::regex_match(text, invalid)) {
      set("output.invalid_input", id);
    } else {
      ask(id + ".source", "This requirement needs a supported interpretation: " + text);
    }
  }
  result.review.set("citations", cite);
  result.review.set("field_sources", fields);
  const auto missing = [&](const char *field, const char *prompt) {
    if (!fields.contains(field)) ask(field, prompt);
  };
  missing("input.format", "Which JSON file supplies the rows?");
  missing("input.role", "Does each ID carry one signed integer or one series of numbers?");
  missing("operation", "Which exact operation should apply to each row, including the variance definition if applicable?");
  missing("output.format", "Confirm a JSON result file.");
  missing("output.row_identity_and_order", "Should the output retain the row IDs and their input order?");
  missing("output.invalid_input", "What should happen to the destination if any row is invalid?");
  if (law == Law::totient) missing("operation.zero", "What result is required for zero?");
  else if (fields.contains("operation.zero"))
    ask("operation.zero", "This per-value zero rule does not establish a compatible series operation.");
  const auto meaning = std::ranges::find(meanings, law, &Meaning::law);
  if (meaning != std::end(meanings) && input != Input::unspecified && input != meaning->input)
    ask("input.role", "The stated row input does not match the operation.");
  if (result.questions.size() || meaning == std::end(meanings)) return result;
  const auto candidates = applicable(catalog, *meaning);
  result.review.set("qualified_candidate_count", Json::number(candidates.size()));
  if (candidates.size() != 1) {
    result.review.set("lookup_status", Json::string(candidates.empty() ? "no_qualified_provider" : "ambiguous"));
    ask("catalog", candidates.empty() ? "The reviewed catalog has no compatible implementation of the requested operation." :
        "More than one reviewed contract matches this request. Specify the intended input bounds.");
    return result;
  }
  const auto &selected = candidates.front();
  result.review.set("reviewed_domain", selected.domain);
  result.review.set("meaning_evidence", selected.proof);
  result.review.set("wire", Json::string("unllm.standard-arguments/1 -> unllm.standard-results/1"));
  if (answer != "row-domain=reviewed") {
    const auto limits = meaning->input == Input::signed_integer ?
        "one signed integer from " + selected.domain["minimum"].dump() + " through " + selected.domain["maximum"].dump() :
        "one nonempty finite numeric series with at most " + selected.domain["maximum_series_length"].dump() +
            " values and absolute magnitude at most " + selected.domain["maximum_scalar_absolute_numeric"].dump();
    ask("row-domain", "The qualified contract accepts " + limits +
        ". Each input row uses id and arguments in the standard JSON envelope. Confirm these bounds and wire with --file-answer row-domain=reviewed.");
    return result;
  }
  result.review.set("explicit_answer", binding_admission::object({
      {"field", Json::string("row-domain")}, {"value", Json::string("reviewed")}}));
  result.task = selected.goal;
  return result;
}
} // namespace v5

#pragma once

#include "binding_qualification.h"
#include "record_file_goal.h"
#include <algorithm>
#include <cctype>
#include <optional>
#include <functional>
#include <regex>

namespace v5 {
struct RecordIntake {
  Json task;
  Json review = Json::object();
  Json questions = Json::array();
};

struct RecordSourceClause {
  std::string id, statement;
  Json citation;
};

// Opt-in internal development input. No installed route constructs this
// callback. Its caller must establish the graph evidence and any explicit
// whole-clause confirmation; this reviewer still binds the fact to its own
// typed input role and accounts for the other source obligations.
using PartialClauseReview = std::function<Json(const RecordSourceClause &)>;
inline bool reviewed_partial_target(const Json &fact,const char *kind,
                                    const char *quantifier,const char *entity,
                                    const Json &modifiers) {
  return fact.is_object() && fact["kind"].text()==kind &&
    fact["quantifier"].text()==quantifier &&
    fact["target"]["kind"].text()==entity &&
    canonical(fact["target"]["modifiers"])==canonical(modifiers);
}
inline void verify_partial_clause_review(const Json &review,const RecordSourceClause &clause) {
  const auto mode=review["mode"].text();
  check(review["source_sha256"].text()==sha256(clause.citation["quote"].text()) &&
    (mode=="unanimous"||mode=="explicit_whole_clause_confirmation") &&
    review["graph_sha256"].is_string() && review["graph_sha256"].text().size()==64 &&
    review["fact"].is_object(),"Partial requirement crosses source review");
}
inline std::vector<RecordSourceClause> record_source_clauses(const std::string &request) {
  std::vector<RecordSourceClause> clauses;
  for (std::size_t position = 0; position < request.size();) {
    auto end = request.find('.', position);
    while (end != request.npos && end + 1 < request.size() &&
           !std::isspace(static_cast<unsigned char>(request[end + 1])))
      end = request.find('.', end + 1);
    const auto next = end == request.npos ? request.size() : end + 1;
    const auto begin = request.find_first_not_of(" \t\r\n", position);
    if (begin == request.npos) break;
    const auto last = request.find_last_not_of(" \t\r\n.", next - 1);
    position = next;
    if (last == request.npos || last < begin || begin >= next) continue;
    const auto quote_end = end == request.npos ? last + 1 : next;
    clauses.push_back({"S" + std::to_string(clauses.size() + 1),
                       request.substr(begin, last - begin + 1),
                       binding_admission::object({{"begin", Json::number(begin)},
                           {"end", Json::number(quote_end)},
                           {"quote", Json::string(request.substr(begin, quote_end - begin))}})});
  }
  return clauses;
}

inline std::string normalized_algorithm(std::string algorithm) {
  std::erase(algorithm, '-');
  std::ranges::transform(algorithm, algorithm.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return algorithm;
}

inline Json reviewed_record_families(const binding_admission::Package &package) {
  const auto view = package.manifest["interfaces"]["family_semantic_observations"];
  if (view["version"].text() != "unllm.family-semantic-observations/1" ||
      view["ports"].text() != "semantic-ports.json") return {};
  const auto members = package.json(required_text(view, "evidence"));
  check(members["schema"].text() == view["version"].text(), "Record operation evidence schema differs");
  return members;
}

inline std::optional<std::int64_t> record_limit(std::string_view text) {
  std::string digits;
  for (const char c : text) if (c != ',') digits.push_back(c);
  std::int64_t maximum{};
  const auto [end, result] = std::from_chars(digits.data(), digits.data() + digits.size(), maximum);
  if (result != std::errc{} || end != digits.data() + digits.size() || maximum < 0) return {};
  return maximum;
}

inline std::string reviewed_digest_role(const binding_admission::Package &package,
                                       std::string algorithm) {
  algorithm = normalized_algorithm(std::move(algorithm));
  const auto members = reviewed_record_families(package);
  if (members.null()) return {};
  std::set<std::string> roles;
  for (const auto &[id, member] : members.members()) {
    const auto facts = member["facts"], binding = member["binding"];
    if (member["disposition"].text() != "selectable" ||
        facts["operator"].text() != "bounded_record_digest" ||
        binding["id"].text() != id || binding["from"].text() != "strings" ||
        binding["to"].text() != "strings") continue;
    check(fs::path(id).filename() == id && id != "." && id != "..", "Invalid record operation identity");
    const auto scope_path = "evidence/family-batch/" + id + "/scope.json";
    check(facts["witness_sha256"]["scope.json"].text() == package.pin(scope_path),
          "Record algorithm evidence differs from the manifest");
    const auto scope = package.json(scope_path);
    if (scope["schema"].text() != "unllm.bounded-record-digest/1" ||
        scope["algorithm"].text() != algorithm ||
        scope["output"]["encoding"].text() != "lowercase_hex" ||
        scope["output"]["order"].text() != "input_order" ||
        scope["output"]["cardinality"].text() != "one_per_input" ||
        facts["output"]["role_status"].text() != "observed") continue;
    roles.insert(required_text(facts["output"], "role"));
  }
  return roles.size() == 1 ? *roles.begin() : std::string{};
}

inline RecordIntake ground_record_intake(const std::string &request, const std::string &answer,
                                        const binding_admission::Package &catalog,
                                        const PartialClauseReview &partial_review = {}) {
  RecordIntake result;
  result.review.set("request", Json::string(request));
  auto ask = [&](const std::string &field, const std::string &message) {
    result.questions.push(binding_admission::object({
        {"field", Json::string(field)}, {"question", Json::string(message)}}));
  };
  if (request.size() > 8192) {
    ask("request", "Provide the file rules in a bounded request of at most 8192 bytes.");
    return result;
  }
  constexpr auto ignore_case = std::regex_constants::icase;
  static const std::regex source(
      R"((?:read a file containing lf-delimited byte records|read lf-delimited byte records from a file)(?:,? with (?:no record exceeding ([0-9]+(?:,[0-9]{3})*) bytes|at most ([0-9]+(?:,[0-9]{3})*) bytes per record))?)",
      ignore_case);
  static const std::regex limit_clause(
      R"((?:limit each record to ([0-9]+(?:,[0-9]{3})*) bytes|allow at most ([0-9]+(?:,[0-9]{3})*) bytes per record))", ignore_case);
  static const std::regex map(
      R"((?:hash each record's exact bytes using ([a-z0-9-]+)|calculate the ([a-z0-9-]+) digest of each record's exact bytes)(?:,? (without including|excluding|including) (?:its|the) lf separator)?)",
      ignore_case);
  static const std::regex include_separator("including", ignore_case);
  static const std::regex sink(
      R"((?:write|output) one lowercase hexadecimal digest per (?:input )?record(?: (in the same order|in input order))? as a json array of strings)",
      ignore_case);
  auto citations = Json::object(), obligations = Json::array();
  std::string input_id, limit_id, map_id, output_id, operation, separator_id, order_id;
  auto limit_citations = Json::array(), partial_evidence = Json::object();
  std::optional<std::int64_t> max_bytes;
  bool conflicting_limit = false, excludes_lf = false, output_order = false;
  auto register_limit = [&](std::string_view text, const std::string &id) {
    limit_citations.push(Json::string(id));
    const auto value = record_limit(text);
    if (!value) ask("input.max_bytes", "The record byte limit is outside the supported integer range.");
    else if (max_bytes && *max_bytes != *value) conflicting_limit = true;
    else {
      max_bytes = value;
      limit_id = id;
    }
  };
  for (const auto &[id, clause, citation] : record_source_clauses(request)) {
    obligations.push(Json::string(id));
    citations.set(id, citation);
    if (partial_review) {
      const auto evidence=partial_review(RecordSourceClause{id,clause,citation});
      if (!evidence.null()) {
        verify_partial_clause_review(evidence,RecordSourceClause{id,clause,citation});
        const auto fact=evidence["fact"],measure=fact["measure"];
        if (reviewed_partial_target(fact,"maximum_measure","each","record",Json::array()) &&
            measure["unit"].text()=="byte" && measure["inclusive"].is_boolean() &&
            measure["inclusive"].flag() && measure["maximum"].is_integer() &&
            measure["maximum"].integer()>=0) {
          register_limit(std::to_string(measure["maximum"].integer()),id);
          partial_evidence.set(id,evidence);
        } else ask(id+".source","The partial requirement does not constrain each input byte record.");
        continue;
      }
    }
    std::smatch match;
    if (std::regex_match(clause, match, source) && input_id.empty()) {
      input_id = id;
      if (match[1].matched) register_limit(match[1].str(), id);
      if (match[2].matched) register_limit(match[2].str(), id);
    } else if (std::regex_match(clause, match, limit_clause)) {
      register_limit(match[1].matched ? match[1].str() : match[2].str(), id);
    } else if (std::regex_match(clause, match, map) && map_id.empty()) {
      map_id = id;
      operation = match[1].matched ? match[1].str() : match[2].str();
      excludes_lf = match[3].matched && !std::regex_match(match[3].str(), include_separator);
      if (excludes_lf) separator_id = id;
    } else if (std::regex_match(clause, match, sink) && output_id.empty()) {
      output_id = id;
      output_order = match[1].matched;
      if (output_order) order_id = id;
    } else {
      ask(id + ".source", "This clause has no single supported interpretation: " + clause);
    }
  }
  if (!answer.empty()) {
    static const std::regex byte_answer(R"(max-bytes=([0-9]+))");
    std::smatch choice;
    auto affected = Json::array();
    std::string amended_field;
    if (std::regex_match(answer, choice, byte_answer) && (!max_bytes || conflicting_limit) &&
        record_limit(choice[1].str())) {
      max_bytes = record_limit(choice[1].str());
      limit_id = "A1";
      conflicting_limit = false;
      affected = limit_citations;
      amended_field = "input.max_bytes";
    } else if (answer == "separator=exclude" && !map_id.empty() && !excludes_lf) {
      excludes_lf = true;
      separator_id = "A1";
      affected.push(Json::string(map_id));
      amended_field = "input.separator_policy";
    } else if (answer == "order=input" && !output_id.empty() && !output_order) {
      output_order = true;
      order_id = "A1";
      affected.push(Json::string(output_id));
      amended_field = "output.order";
    } else {
      ask("answer", "The answer must resolve an open or conflicting field in this request.");
    }
    if (!amended_field.empty()) {
      obligations.push(Json::string("A1"));
      result.review.set("explicit_answer", binding_admission::object({
          {"id", Json::string("A1")}, {"field", Json::string(amended_field)},
          {"value", Json::string(answer)}, {"source_clauses", affected}}));
    }
  }
  result.review.set("citations", citations);
  if (partial_review) result.review.set("partial_requirement_evidence",partial_evidence);
  result.review.set("field_sources", binding_admission::object({
      {"input.record_framing", Json::string(input_id)}, {"input.max_bytes", Json::string(limit_id)},
      {"input.separator_policy", Json::string(separator_id)}, {"operation", Json::string(map_id)},
      {"output.encoding", Json::string(output_id)}, {"output.order", Json::string(order_id)}}));
  if (input_id.empty()) ask("input.record_framing", "Which file format supplies the LF-delimited byte records?");
  if (!max_bytes || conflicting_limit)
    ask("input.max_bytes", "Confirm one maximum number of bytes per record with --file-answer max-bytes=NUMBER.");
  if (map_id.empty()) ask("operation", "Which reviewed digest algorithm applies to each record's bytes?");
  else if (!excludes_lf) ask("input.separator_policy", "If the LF separator is excluded, confirm with --file-answer separator=exclude.");
  if (output_id.empty()) ask("output.encoding", "Confirm the JSON array of lowercase hexadecimal strings.");
  else if (!output_order) ask("output.order", "If output preserves input order, confirm with --file-answer order=input.");
  if (result.questions.size()) return result;
  const auto role = reviewed_digest_role(catalog, operation);
  if (role.empty()) {
    ask("output.role", "The active reviewed catalog has no unique bounded lowercase-hex record digest for " + operation + ".");
    return result;
  }
  auto task = Json::parse(R"({
    "version":"unllm.semantic-task/1","input_type":"text/plain","output_type":"application/json",
    "input":{"port":"strings","role":"ordered_text_records","cardinality":"sequence",
             "record_framing":"lf_delimited_bytes","separator_policy":"exclude_from_record"},
    "output":{"port":"strings","cardinality":"per_input_item","order":"input"},"parameters":{}
  })");
  task["input"].set("domain", Json::string("lf_records_max_" + std::to_string(*max_bytes) + "_bytes"));
  task["output"].set("role", Json::string(role));
  auto one = [](const std::string &id) { auto list = Json::array(); list.push(Json::string(id)); return list; };
  task.set("admission", binding_admission::object({
      {"kind", Json::string("confirmed-typed-input")}, {"goal_id", Json::string("file." + sha256(request))},
      {"obligation_ids", obligations}, {"input_domain_obligations", one(limit_id)},
      {"input_record_framing_obligations", one(input_id)}, {"input_separator_policy_obligations", one(separator_id)},
      {"output_order_obligations", one(order_id)}}));
  result.task = task;
  return result;
}
} // namespace v5

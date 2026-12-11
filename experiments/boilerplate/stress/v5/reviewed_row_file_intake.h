#pragma once

#include "reviewed_record_intake.h"
#include "standard_program_sql.h"
#include "unllm/reviewed_row_file.h"
#include <map>

namespace v5 {
// Shared identified-row review from the manifest and point intake. Facts carry
// source spans. The wire answer can resolve representation after semantic review.
class RowFileReview {
  struct Fact { Json value; Json sources = Json::array(); };
  RecordIntake &intake;
  std::map<std::string, Fact> facts;
  Json citations = Json::object();

public:
  explicit RowFileReview(RecordIntake &result) : intake(result) {}

  void ask(const std::string &field, const std::string &message) {
    intake.questions.push(binding_admission::object({
        {"field", Json::string(field)}, {"question", Json::string(message)}}));
  }

  void cite(const RecordSourceClause &clause) { citations.set(clause.id, clause.citation); }

  void claim(const std::string &field, const Json &value, const std::string &source) {
    auto [at, fresh] = facts.try_emplace(field, Fact{value});
    if (!fresh && canonical(at->second.value) != canonical(value))
      ask(field, "Conflicting requirements for " + field + ". Review " + source + " against the earlier source.");
    at->second.sources.push(Json::string(source));
  }

  void require(const std::string &field, const std::string &message) {
    if (!facts.contains(field)) ask(field, message);
  }

  Json value(const std::string &field) const {
    const auto at = facts.find(field);
    return at == facts.end() ? Json{} : at->second.value;
  }

  void record_citations() { intake.review.set("citations", citations); }

  void record() {
    auto claims = Json::object();
    for (const auto &[field, fact] : facts)
      claims.set(field, binding_admission::object({{"value", fact.value}, {"sources", fact.sources}}));
    record_citations();
    intake.review.set("field_claims", claims);
  }

  bool confirm_wire(std::string_view answer, const std::string &shape) {
    namespace sql = unllm::standard_program::sql;
    record();
    if (intake.questions.size()) return false;
    const auto expected = std::string("row-wire=") + unllm::row_file::wire;
    if (answer != expected) {
      ask("row-wire", "Use unllm.standard-arguments/1 with unique string row IDs and arguments " + shape +
          ", and unllm.standard-results/1 with one value per row? Maximum " + std::to_string(sql::max_rows) +
          " rows, " + std::to_string(sql::max_file_bytes) + " input bytes and " +
          std::to_string(sql::max_id_bytes) + " ID bytes. Confirm with --file-answer " + expected + ".");
      return false;
    }
    intake.review.set("user_answers", binding_admission::object({{"row-wire", Json::string(unllm::row_file::wire)}}));
    return true;
  }
};
} // namespace v5

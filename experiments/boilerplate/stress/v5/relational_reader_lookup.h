#pragma once
#include "qualified_binding_view.h"
#include "qualified_typed_reader.h"
#include "relational_report.h"

namespace v5 {
inline Json lookup_relational_reader(const binding_admission::Package &package,
                                     const Json &task, Json &decision) {
  using namespace binding_admission;
  const auto input = "in:" + required_text(task, "input_type");
  const auto output = required_text(task["input"], "port");
  const auto projection_pin = package.pin("contracts.sqlite");
  const auto raw_path = "bundle/providers/contracts.json";
  const auto rows = package.json(raw_path)["providers"];
  check(rows.is_array(), "Invalid compatibility provider view");

  PinnedDatabase db(package.root / "contracts.sqlite", projection_pin);
  const QualifiedBindingView qualified(package);
  const auto hits = qualified.edge(db.get(), input, output);

  auto raw_matches = Json::array();
  for (const auto &row : rows.items()) {
    if (row["from"].text() != input || row["to"].text() != output) continue;
    const bool projected = std::ranges::any_of(hits.items(), [&](const Json &hit) {
      return hit["binding_id"].text() == row["id"].text();
    });
    raw_matches.push(object({{"binding", row}, {"binding_sha256", Json::string(digest(row))},
                             {"qualified", Json::boolean(projected)}}));
  }
  auto lookup = object({
      {"from", Json::string(input)}, {"to", Json::string(output)},
      {"access", task["input"]["access"]}, {"source", task["operation"]["source"]},
      {"catalog_projection_sha256", Json::string(projection_pin)},
      {"qualification_records_sha256", Json::string(package.pin("qualified-bindings.json"))},
      {"compatibility_view_sha256", Json::string(package.pin(raw_path))},
      {"compatibility_matches", raw_matches}, {"qualified_matches", hits},
      {"downstream_status", Json::string("not_reached")}
  });
  const auto typed = lookup_qualified_typed_reader(package, task);
  if (!typed.null()) lookup.set("qualified_typed_reader", typed);
  if (typed["selected"].is_object()) {
    lookup.set("downstream_status", Json::string("native_row_pipeline"));
    decision.set("relation_reader_lookup", lookup);
    decision["eligible"].push(typed["selected"]["record"]["binding"]);
    decision.set("search_complete", Json::boolean(true));
    decision.set("status", Json::string("selected"));
    return decision;
  }
  decision.set("relation_reader_lookup", lookup);
  if (hits.size() > 64) {
    decision.set("status", Json::string("candidate_budget"));
    return decision;
  }
  for (const auto &hit : hits.items()) {
    const auto selected = qualified.select(db.get(), rows, required_text(hit, "binding_id"),
                                           input, output, {});
    check(!selected.null() && selected["record"]["logical_id"].text() == hit["logical_id"].text() &&
              selected["raw"]["brick"].text() == hit["component_id"].text(),
          "Relational reader row differs from pinned qualification");
    auto candidate = selected.clone();
    candidate.set("unknown", Json::parse(R"(["relational_reader_contract"])"));
    auto considered = decision["considered"];
    considered.push(candidate);
  }
  decision.set("search_complete", Json::boolean(true));
  decision.set("status", Json::string(hits.size() ? "missing_evidence" : "no_qualified_provider"));
  return decision;
}
} // namespace v5

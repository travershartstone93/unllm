#pragma once
#include "qualified_binding_view.h"
namespace v5 {
inline Json reviewed_record_order(const Json &contract, const Json &binding,
                           PinnedEvidence &evidence) {
  const auto postcondition = contract["claims"]["postconditions"];
  // The inherited measure view expresses this scoped guarantee as a textual
  // postcondition. Require the complete reviewed assertion and its witnesses.
  if (postcondition["status"].text() != "observed" ||
      postcondition["detail"].text() !=
          "Returned the stored byte count for each string, in order, on the specified probes.")
    return {};
  auto witnesses = Json::object();
  for (const auto &source : postcondition["evidence"].items()) {
    const auto ref = source.text();
    if (!ref.ends_with("#" + required_text(binding, "effect"))) return {};
    witnesses.set(ref, Json::string(evidence.check_reference(ref)));
  }
  if (witnesses.size() < 2) return {};
  auto proof = Json::object();
  proof.set("binding", binding["id"]);
  proof.set("contract_sha256", Json::string(record_hash(contract)));
  proof.set("order", Json::string("input"));
  proof.set("evidence", witnesses);
  return proof;
}

inline Json reviewed_bounded_record_map(const binding_admission::Package &package, sqlite3 *db,
                                 const Json &available, const Json &member,
                                 const Json &binding, const Json &contract, const Json &guard) {
  const auto facts = member["facts"];
  const auto relation = facts["relation"], restriction = facts["input_restriction"];
  if (member["disposition"].text() != "selectable" ||
      canonical(member["binding"]) != canonical(binding) ||
      member["contract_sha256"].text() != record_hash(contract) ||
      facts["schema"].text() != "unllm.family-semantic-observations/1" ||
      relation["kind"].text() != "map_each_record" || relation["order"].text() != "input" ||
      restriction["status"].text() != "declared_by_adapter" ||
      !restriction["discharge_required"].flag() ||
      !restriction["argument_index"].is_integer() || restriction["argument_index"].integer() != 0 ||
      !restriction["domain"].is_object())
    return {};
  fields_only(relation, {"kind", "order"});
  fields_only(restriction, {"status", "discharge_required", "argument_index", "domain"});
  const auto expected = unllm::native::record_guard_facts(restriction["domain"]);
  if (!expected.upper || !unllm::native::record_domain_implies(unllm::native::record_guard_facts(guard), expected))
    return {};

  const auto qualified = binding_admission::QualifiedBindingView(package).select(
      db, available, required_text(binding, "id"), required_text(binding, "from"),
      required_text(binding, "to"), {"postconditions"});
  if (qualified.null() ||
      qualified["record"]["contract_sha256"].text() != member["contract_sha256"].text())
    return {};
  return binding_admission::object({{"binding", qualified}, {"relation", relation},
                                    {"restriction", restriction}, {"checked_domain", guard}});
}

} // namespace v5

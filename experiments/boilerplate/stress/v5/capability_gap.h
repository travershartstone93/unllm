#pragma once
#include "transfer_support.h"
#include "record_file_goal.h"
#include <algorithm>
#include <set>

namespace v5 {
struct FileObligationField {
  const char *port;
  const char *field;
  const char *obligations;
};
inline constexpr FileObligationField file_obligation_fields[] = {
    {"input", "domain", "input_domain_obligations"},
    {"input", "record_guard", "input_record_guard_obligations"},
    {"input", "record_framing", "input_record_framing_obligations"},
    {"input", "separator_policy", "input_separator_policy_obligations"},
    {"input", "access", "input_access_obligations"},
    {"input", "member_selection", "input_member_selection_obligations"},
    {"output", "order", "output_order_obligations"},
    {"output", "publication", "output_publication_obligations"},
    {"composition", "map", "record_map_obligations"},
    {"composition", "reduction", "record_reduction_obligations"}};
// The caller supplies only an admitted task. The scorer's examples, expected
// outputs, and the identities of reference providers have no field here.
inline Json admitted_identity(const Json &task) {
  if (!task.contains("admission"))
    return {};
  const auto admission = task["admission"];
  fields_only(admission, {"kind", "goal_id", "obligation_ids", "input_domain_obligations",
                          "input_record_guard_obligations", "input_record_framing_obligations",
                          "input_separator_policy_obligations", "input_access_obligations",
                          "output_order_obligations", "input_member_selection_obligations",
                          "output_publication_obligations", "record_map_obligations",
                          "record_reduction_obligations"});
  check(required_text(admission, "kind") == "confirmed-typed-input",
        "Only explicit typed obligations can be exported");
  auto id = [](const Json &v) {
    const std::string s = v.text();
    check(v.is_string() && !s.empty() && s.size() <= 128 &&
              s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqr"
                                  "stuvwxyz0123456789-_.") == std::string::npos,
          "Invalid obligation or goal identifier");
    return s;
  };
  const auto obligations = admission["obligation_ids"];
  check(obligations.is_array() && obligations.size() > 0 &&
            obligations.size() <= 64,
        "Expected 1 to 64 obligation identities");
  std::set<std::string> ids;
  for (auto value : obligations.items())
    check(ids.insert(id(value)).second, "Duplicate obligation identity");
  auto normalized = Json::array(), identity = Json::object(),
       typed = Json::object();
  for (const auto &name : ids)
    normalized.push(Json::string(name));
  for (auto &[k, v] : task.members())
    if (k != "admission")
      typed.set(k, v);
  identity.set("goal_id", Json::string(id(admission["goal_id"])));
  identity.set("obligation_ids", normalized);
  for (const auto &field : file_obligation_fields) {
    const auto present = task[field.port].contains(field.field);
    const auto listed = admission[field.obligations];
    if (!present && !admission.contains(field.obligations)) continue;
    check(present && listed.is_array() && listed.size(), "Missing confirmed field or citation");
    std::set<std::string> cited;
    for (const auto &value : listed.items())
      check(ids.contains(id(value)) && cited.insert(id(value)).second, "Invalid file field citation");
    auto sorted = Json::array();
    for (const auto &value : cited) sorted.push(Json::string(value));
    identity.set(field.obligations, sorted);
  }
  identity.set("typed_task", typed);
  return identity;
}

inline Json replay_admission(const Json &identity) {
  auto t = identity["typed_task"].clone(), a = Json::object();
  a.set("kind", Json::string("confirmed-typed-input"));
  a.set("goal_id", identity["goal_id"]);
  a.set("obligation_ids", identity["obligation_ids"]);
  for (const auto &field : file_obligation_fields)
    if (identity.contains(field.obligations)) a.set(field.obligations, identity[field.obligations]);
  t.set("admission", a);
  return t;
}

inline void write_gap(const fs::path &dir, const Json &identity,
                      const Json &decision, const std::string &status) {
  if (identity.null())
    return;
  const bool searched = decision["search_complete"].flag();
  std::string route;
  if (status == "missing_evidence" || status == "view_unavailable")
    route = "qualification";
  else if (status == "clarify" || status == "ambiguous" ||
           status == "unsupported_semantics" || decision["unrecognized"].size())
    route = "intake";
  else if (searched &&
           (status == "no_qualified_provider" || status == "incompatible"))
    route = "catalog_review";
  else
    route = "construction";
  auto receipt = Json::object();
  for (auto &[k, v] : identity.members())
    receipt.set(k, v);
  receipt.set("schema", Json::string("unllm.capability-gap/1"));
  receipt.set("gap_id", Json::string(digest(identity)));
  receipt.set("catalog_sha256", decision["package"]);
  receipt.set(
      "environment",
      Json::parse(
          R"({"artifact":"file-to-file-cli","language":"C++17","os":"linux"})"));
  auto diagnosis = Json::object();
  diagnosis.set("kind", Json::string(status));
  diagnosis.set("route", Json::string(route));
  diagnosis.set("scope", Json::string(identity["typed_task"].contains("composition")
                                        ? "qualified_record_composition" : "qualified_direct_bindings"));
  diagnosis.set("complete_within_scope", Json::boolean(searched));
  diagnosis.set("candidates", decision["considered"]);
  diagnosis.set("unrecognized", decision["unrecognized"]);
  receipt.set("diagnosis", diagnosis);
  receipt.set("mining_authorized", Json::boolean(false));
  save(dir / "gap.json", canonical(receipt));
}
} // namespace v5

#pragma once

#include "unllm/symbolic/common.h"

#include <set>

namespace v5 {
using unllm::native::Json;
using unllm::native::Unsupported;
using unllm::native::fields_only;
using unllm::native::required_text;

inline constexpr char semantic_task_schema[] = "unllm.semantic-task/1";
inline constexpr char strict_int64_array_domain[] = "strict_json_int64_array";

inline void validate_semantic_envelope(const Json &task) {
  fields_only(task, {"version", "input", "output", "input_type", "output_type",
                     "parameters", "admission"});
  if (task["version"].text() != semantic_task_schema)
    throw Unsupported("Unsupported task version");
  required_text(task, "input_type");
  required_text(task, "output_type");
  // This pilot admits only nullary transforms.
  fields_only(task["parameters"], {});
}

// Validate both ports even if one contains an explicitly unresolved unit.
inline bool semantic_ports_resolved(const Json &task) {
  bool resolved = true;
  for (const auto *direction : {"input", "output"}) {
    const auto port = task[direction];
    fields_only(port, {"port", "role", "unit", "unit_status", "cardinality", "domain"});
    required_text(port, "port");
    if (port.contains("domain") &&
        (std::string_view(direction) != "input" ||
         required_text(port, "domain") != strict_int64_array_domain ||
         task["input_type"].text() != "application/json" || port["port"].text() != "integers"))
      throw Unsupported("Strict JSON int64 input domain requires a JSON integer input");
    for (const auto *key : {"role", "unit", "cardinality"})
      if (port.contains(key))
        required_text(port, key);
    if (port.contains("unit_status")) {
      const auto status = required_text(port, "unit_status");
      if (port.contains("unit") ||
          (status != "not-applicable" && status != "unknown"))
        throw Unsupported(
            "Use a named unit, not-applicable, or an unresolved unit");
      if (status == "unknown")
        resolved = false;
    }
  }
  return resolved;
}

// The caller supplies only an admitted task. The scorer's examples, expected
// outputs, and the identities of reference providers have no field here.
inline Json admitted_identity(const Json &task) {
  const bool strict_domain = task["input"].contains("domain");
  if (!task.contains("admission")) {
    if (strict_domain) throw Unsupported("Strict input domain requires confirmed obligations");
    return {};
  }
  const auto admission = task["admission"];
  fields_only(admission, {"kind", "goal_id", "obligation_ids", "input_domain_obligations"});
  if (required_text(admission, "kind") != "confirmed-typed-input")
    throw Unsupported("Only explicit typed obligations can be exported");
  auto id = [](const Json &value) {
    const auto name = value.text();
    if (!value.is_string() || name.empty() || name.size() > 128 ||
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                              "0123456789-_.") != std::string::npos)
      throw Unsupported("Invalid obligation or goal identifier");
    return name;
  };
  const auto obligations = admission["obligation_ids"];
  if (!obligations.is_array() || !obligations.size() || obligations.size() > 64)
    throw Unsupported("Expected 1 to 64 obligation identities");
  std::set<std::string> ids;
  for (const auto &value : obligations.items())
    if (!ids.insert(id(value)).second)
      throw Unsupported("Duplicate obligation identity");
  auto normalized = Json::array(), identity = Json::object(),
       typed = Json::object();
  for (const auto &name : ids)
    normalized.push(Json::string(name));
  for (const auto &[key, value] : task.members())
    if (key != "admission")
      typed.set(key, value);
  identity.set("goal_id", Json::string(id(admission["goal_id"])));
  identity.set("obligation_ids", normalized);
  if (strict_domain || admission.contains("input_domain_obligations")) {
    const auto requirements = admission["input_domain_obligations"];
    if (!strict_domain || !requirements.is_array() || !requirements.size() ||
        requirements.size() > ids.size())
      throw Unsupported("Confirmed input domain and its obligations must travel together");
    std::set<std::string> domain_ids;
    for (const auto &value : requirements.items()) {
      const auto name = id(value);
      if (!ids.contains(name) || !domain_ids.insert(name).second)
        throw Unsupported("Invalid input domain obligation identity");
    }
    auto domain = Json::array();
    for (const auto &name : domain_ids) domain.push(Json::string(name));
    identity.set("input_domain_obligations", domain);
  }
  identity.set("typed_task", typed);
  return identity;
}
} // namespace v5

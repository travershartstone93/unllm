#pragma once

#include "qualified_binding_view.h"
#include "semantic_task.h"

namespace v5 {
inline Json verify_run_observations(const Json &observations, const Json &binding) {
  fields_only(observations, {"schema", "binding_sha256", "cases"});
  check(observations["schema"].text() == "unllm.ordered-run-observations/1" &&
            observations["binding_sha256"].text() == binding["binding_sha256"].text(),
        "Run observations differ from the exact binding");
  const auto cases = observations["cases"];
  check(cases.is_array() && cases.size() <= 256, "Invalid run observation set");
  bool empty = false, nonempty = false, repeated = false, returned = false;
  bool descending_pair = false, byte_prefix_pair = false;
  std::set<std::string> inputs;
  for (const auto &probe : cases.items()) {
    fields_only(probe, {"input", "standalone", "ordinary_sha256"});
    const auto input = probe["input"];
    check(input.is_array() && input.size() <= 256 && inputs.insert(digest(input)).second,
          "Invalid or duplicate run observation input");
    auto expected = Json::array();
    std::set<std::string> emitted;
    std::string last;
    bool first = true;
    for (const auto &item : input.items()) {
      check(item.is_string() && item.text().size() <= 4096, "Run observation needs bounded byte records");
      const auto value = item.text();
      if (!first && value == last) {
        repeated = true;
        continue;
      }
      if (!first) {
        descending_pair |= last > value;
        byte_prefix_pair |= !value.empty() && !last.empty() &&
                            (last.starts_with(value) || value.starts_with(last));
      }
      returned |= !emitted.insert(value).second;
      expected.push(item);
      last = value;
      first = false;
    }
    check(canonical(probe["standalone"]) == canonical(expected) &&
              probe["ordinary_sha256"].text() == digest(expected),
          "Observed output differs from the full adjacent-run relation");
    empty |= !input.size();
    nonempty |= input.size() != 0;
  }
  check(empty && nonempty && repeated && returned && descending_pair && byte_prefix_pair,
        "Run witnesses must cover empty input, repeats, separated returns, order and byte-prefix inequality");
  return Json::number(cases.size());
}

inline Json reviewed_run_relation(const binding_admission::Package &package, const Json &task,
                                  const Json &qualified, const Json &semantics, const Json &member) {
  if (member["disposition"].text() != "selectable" ||
      member["facts"]["operator"].text() != stable_run_representatives)
    return {};
  const auto record = qualified["record"], facts = member["facts"];
  check(canonical(member["binding"]) == canonical(qualified["raw"]) &&
            member["contract_sha256"].text() == record["contract_sha256"].text(),
        "Run review differs from its current qualified binding or contract");
  if (canonical(facts["relation"]) != canonical(task["operation"])) return {};
  check(facts["observation_scope"].text() == "bounded_observations" &&
            facts["input_restriction"]["status"].text() == "declared" &&
            facts["input_restriction"]["domain"].text() == "finite_ordered_byte_records" &&
            facts["input_restriction"]["discharge_required"].is_boolean() &&
            !facts["input_restriction"]["discharge_required"].flag(),
        "Run review needs bounded observations and a declared unrestricted byte-record interface");
  for (const auto *direction : {"input", "output"}) {
    const auto port = semantics[direction], reviewed = facts[direction];
    check(port["contract_hash"].text() == record["contract_sha256"].text(),
          "Run review and port projection use different contracts");
    for (const auto *field : {"role", "role_status", "unit", "unit_status", "cardinality", "cardinality_status"})
      check(reviewed.contains(field) && canonical(reviewed[field]) == canonical(port[field]),
            "Run review differs from the indexed semantic port");
  }
  const auto prefix = "evidence/retained-bindings/" + required_text(record, "logical_id") + "/";
  const auto file = required_text(facts["witness"], "file");
  const fs::path relative(file);
  fields_only(facts["witness"], {"file", "sha256"});
  check(!relative.empty() && relative == relative.filename() && relative != "." && relative != "..",
        "Run witness must be a file in the selected binding archive");
  const auto stage = package.json(prefix + "manifest.json");
  const auto pin = required_text(facts["witness"], "sha256");
  check(stage["files"][file].text() == pin && package.pin(prefix + file) == pin,
        "Run witness is outside the exact archived qualification");
  const auto contract = package.json(prefix + "contract.json");
  const auto references = contract["claims"]["postconditions"]["evidence"].items();
  check(std::ranges::any_of(references, [&](const Json &reference) { return reference.text() == file; }),
        "Run witness does not support the qualified postcondition");
  const auto count = verify_run_observations(package.json(prefix + file), record);
  return binding_admission::object({{"facts", facts}, {"witness_cases", count},
                                    {"binding", record}, {"witness_sha256", facts["witness"]["sha256"]}});
}
} // namespace v5

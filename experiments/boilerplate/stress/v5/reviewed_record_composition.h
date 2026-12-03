#pragma once

#include "reviewed_archive_records.h"
#include "reviewed_record_intake.h"

namespace v5 {
inline bool matches_position(const Json &facts, const Json &demand) {
  const auto boundary = facts["boundary"];
  if (facts["operator"].text() != demand["operator"].text() ||
      facts["input_restriction"]["domain"].text() != "finite_ordered_byte_records" ||
      !facts["input_restriction"]["discharge_required"].is_boolean() ||
      facts["input_restriction"]["discharge_required"].flag()) return false;
  for (const auto *field : {"comparison", "position_origin", "multiple_matches", "empty_result"})
    if (canonical(boundary[field]) != canonical(demand[field])) return false;
  return true;
}

inline Json reviewed_position_semantics(const binding_admission::Package &package,
                                        const Json &demand) {
  const auto families = reviewed_record_families(package);
  if (families.null()) return {};
  Json output;
  for (const auto &[id, item] : families.members()) {
    const auto facts = item["facts"], binding = item["binding"];
    if (item["disposition"].text() != "selectable" || binding["id"].text() != id ||
        binding["from"].text() != "strings" || binding["to"].text() != "integers" ||
        facts["output"]["role_status"].text() != "observed" ||
        facts["output"]["cardinality"].text() != "singleton" || !matches_position(facts, demand)) continue;
    const auto port = binding_admission::object({{"port", binding["to"]}, {"role", facts["output"]["role"]},
                                                {"unit", facts["output"]["unit"]},
                                                {"cardinality", facts["output"]["cardinality"]}});
    check(output.null() || canonical(output) == canonical(port), "Ambiguous positional semantics");
    output = port;
  }
  return output;
}

inline Json verify_position(const binding_admission::Package &package, sqlite3 *db,
                            const Json &rows, const Json &binding, const Json &demand) {
  const auto id = required_text(binding, "id");
  const auto member = reviewed_record_families(package)[id];
  if (member["disposition"].text() != "selectable" ||
      canonical(member["binding"]) != canonical(binding) ||
      !matches_position(member["facts"], demand)) return {};
  const auto qualified = binding_admission::QualifiedBindingView(package).select(
      db, rows, id, required_text(binding, "from"), required_text(binding, "to"), {"postconditions"});
  if (qualified.null() ||
      qualified["record"]["contract_sha256"].text() != member["contract_sha256"].text()) return {};
  check(fs::path(id).filename() == id && id != "." && id != "..", "Invalid positional operation identity");
  auto pins = Json::object();
  for (const auto *name : {"cases.json", "standalone.json", "integration.json"}) {
    const auto file = "evidence/family-batch/" + id + "/" + name;
    const auto &pin = package.pin(file);
    check(member["facts"]["witness_sha256"][name].text() == pin &&
              binding_admission::file_pin(package.root / file) == pin,
          "Positional operation witness differs");
    pins.set(file, Json::string(pin));
  }
  return binding_admission::object({{"binding", qualified}, {"boundary", demand}, {"witnesses", pins}});
}
} // namespace v5

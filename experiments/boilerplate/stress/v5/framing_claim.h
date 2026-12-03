#pragma once

#include "binding_qualification.h"
#include "record_file_goal.h"

#include <algorithm>

namespace v5::input_record_claim {
using binding_admission::Package;
using binding_admission::exact_row;
using binding_admission::object;

inline std::string bytes_from_hex(const std::string &hex) {
  constexpr std::string_view digits = "0123456789abcdef";
  check(hex.size() % 2 == 0, "Expected complete hexadecimal input bytes");
  std::string bytes;
  bytes.reserve(hex.size() / 2);
  for (std::size_t i = 0; i < hex.size(); i += 2) {
    const auto high = digits.find(hex[i]), low = digits.find(hex[i + 1]);
    check(high != digits.npos && low != digits.npos, "Invalid hexadecimal input byte");
    bytes.push_back(static_cast<char>(16 * high + low));
  }
  return bytes;
}

struct FramingWitnesses {
  bool separator = false;
  bool retains_cr = false;
  bool nonempty_tail = false;
  bool terminating_separator = false;
  bool empty_record = false;
  bool empty_input = false;
};

inline FramingWitnesses verify_witnesses(const Json &cases, const Json &spec,
                                        const Json &observations, const Json &ordinary) {
  check(cases.is_array() && cases.size() > 0 && cases.size() <= 64,
        "Expected named framing witnesses");
  FramingWitnesses witnesses;
  std::set<std::string> seen;
  for (const auto &name : cases.items()) {
    check(name.is_string() && !name.text().empty() && seen.insert(name.text()).second,
          "Invalid or repeated framing witness");
    const auto example = exact_row(spec["cases"], "name", name.text());
    const auto actual = exact_row(observations["cases"], "case", name.text());
    const auto input_hex = example["input_hex"];
    const auto hex = input_hex.text();
    const auto bytes = bytes_from_hex(hex);
    check(input_hex.is_string() && example["records_hex"].is_array() &&
              actual["exit"].is_integer() && actual["exit"].integer() == 0 &&
              actual["files_sha256"]["in"].text() == sha256(bytes),
          "Framing witness lacks a successful observation of the exact input: " + name.text());

    auto records = Json::array();
    witnesses.empty_input |= bytes.empty();
    witnesses.terminating_separator |= bytes.size() > 1 && bytes.back() == '\n' &&
                                      bytes[bytes.size() - 2] != '\n';
    std::size_t start = 0;
    for (auto end = bytes.find('\n'); end != bytes.npos; end = bytes.find('\n', start)) {
      records.push(Json::string(hex.substr(2 * start, 2 * (end - start))));
      witnesses.separator |= end > start;
      witnesses.empty_record |= end == start;
      witnesses.retains_cr |= end > start && bytes[end - 1] == '\r';
      start = end + 1;
    }
    if (start < bytes.size()) {
      records.push(Json::string(hex.substr(2 * start)));
      witnesses.nonempty_tail = true;
    }
    check(canonical(records) == canonical(example["records_hex"]) &&
              canonical(records) == canonical(actual["observed"]["records_hex"]),
          "Framing witness differs from the byte oracle: " + name.text());

    std::vector<std::string> sorted;
    for (const auto &record : records.items()) sorted.push_back(record.text());
    std::ranges::sort(sorted);
    std::string output;
    for (const auto &record : sorted) {
      output += bytes_from_hex(record);
      output += '\n';
    }
    for (const auto &test : {name.text(), name.text() + "-existing"}) {
      const auto result = exact_row(ordinary, "case", test);
      check(result["passed"].flag() && result["exit"].is_integer() && result["exit"].integer() == 0 &&
                result["files_sha256"]["in"].text() == sha256(bytes) &&
                result["files_sha256"]["out"].text() == sha256(output),
            "Ordinary framing witness differs from the byte oracle: " + test);
    }
  }
  return witnesses;
}

// The caller supplies an already pinned, exact detached qualification and an
// explicit fixture for its typed claims. Neither is a catalog admission.
inline Json verify_fixture(const Json &task, const Package &stage,
                           const std::string &manifest_pin, const Json &record,
                           const Json &fixture) {
  fields_only(fixture, {"schema", "binding", "qualification_manifest_sha256", "claims", "evidence"});
  check(fixture["schema"].text() == "unllm.reviewed-input-record-claims-fixture/1",
        "Expected the offline framing claim fixture");
  const auto binding = fixture["binding"];
  fields_only(binding, {"logical_id", "binding_sha256", "contract_sha256"});
  for (const auto *pin : {"logical_id", "binding_sha256", "contract_sha256"})
    check(required_text(binding, pin) == required_text(record, pin),
          "Framing claim exact binding identity differs: " + std::string(pin));
  check(fixture["qualification_manifest_sha256"].text() == manifest_pin,
        "Framing qualification manifest differs");
  const auto key = record["key"], input = task["input"];
  check(record["effect"].null() && key["from"].text() == "in:" + task["input_type"].text() &&
            key["to"].text() == input["port"].text(),
        "Framing claim does not apply to this reader port");

  const auto evidence = fixture["evidence"];
  fields_only(evidence, {"spec.json", "standalone.json", "integration.json"});
  for (const auto *member : {"spec.json", "standalone.json", "integration.json"})
    check(required_text(evidence, member) == stage.pin(member),
          "Framing evidence pin differs: " + std::string(member));
  const auto contract = stage.json("contract.json");
  const auto fingerprint = contract["fingerprint"];
  check(contract["claims"]["postconditions"]["status"].text() == "observed" &&
            fingerprint["suite_sha256"].text() == stage.pin("spec.json") &&
            fingerprint["observations_sha256"].text() == stage.pin("standalone.json"),
        "Reader contract lacks exact observed framing evidence");
  const auto spec = stage.json("spec.json"), observations = stage.json("standalone.json");
  const auto integration = stage.json("integration.json"), chain = integration["chain"];
  check(canonical(spec["binding"]) == canonical(key) &&
            observations["processes_per_case"].is_integer() &&
            observations["processes_per_case"].integer() >= 2 &&
            chain.size() == 3 && chain.at(0).text() == key["binding_id"].text() &&
            chain.at(1).text() == "sort_lines" && chain.at(2).text() == "write_lines",
        "Reader witness provenance differs from the binding");
  const auto ordinary = integration["staged"]["cases"];

  const auto claims = fixture["claims"];
  fields_only(claims, {"record_framing", "separator_policy"});
  const auto framing = claims["record_framing"], separator = claims["separator_policy"];
  for (const auto *name : {"record_framing", "separator_policy"}) {
    const auto claim = claims[name];
    check(claim.is_object(), "Missing framing claim: " + std::string(name));
    fields_only(claim, {"value", "cases"});
    check(required_text(claim, "value") == required_text(input, name),
          "Framing claim value differs: " + std::string(name));
  }
  const auto boundaries = verify_witnesses(framing["cases"], spec, observations, ordinary);
  check(boundaries.separator && boundaries.retains_cr && boundaries.nonempty_tail &&
            boundaries.empty_record && boundaries.empty_input,
        "Record framing lacks LF, CR, empty record or unterminated-tail evidence");
  const auto exclusion = verify_witnesses(separator["cases"], spec, observations, ordinary);
  check(exclusion.separator && exclusion.retains_cr && exclusion.empty_record,
        "Separator exclusion lacks terminated-record, CR or empty-record evidence");

  std::set<std::string> distinct;
  for (const auto &claim : {framing, separator})
    for (const auto &name : claim["cases"].items()) distinct.insert(name.text());
  auto verified = object({{"status", Json::string("fixture_verified")}, {"binding", binding},
                 {"record_framing", framing}, {"separator_policy", separator},
                 {"evidence", evidence}, {"distinct_witnesses", Json::number(distinct.size())},
                 {"witness_observations", Json::number(distinct.size() * 3)}});
  auto boundary_requirements = Json::object();
  for (const auto *field : {"blank_records", "unterminated_record", "trailing_separator", "empty_input"})
    if (input.contains(field)) {
      check(required_text(input, field) == lf_boundary_field(field),
            "Framing boundary differs from the reviewed LF semantics");
      if (std::string_view(field) == "trailing_separator")
        check(exclusion.terminating_separator, "No qualified final LF exclusion witness");
      boundary_requirements.set(field, input[field]);
    }
  if (boundary_requirements.size()) verified.set("boundary_requirements", boundary_requirements);
  return verified;
}
} // namespace v5::input_record_claim

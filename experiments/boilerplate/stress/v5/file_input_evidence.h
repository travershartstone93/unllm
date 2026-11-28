#pragma once

#include "package_record.h"
#include "transfer_support.h"

#include <QByteArray>
#include <map>
#include <set>

namespace v5 {
struct ReaderApprovalRegistry {
  Json document;
  std::string pin;
};

struct StrictReaderEvidence {
  Json proof;
  Json named;
  std::map<std::string, std::string> evidence;
  std::map<std::string, Json> trials;
};

inline Json input_connector(const Json &rows, const Json &task) {
  Json connector;
  for (const auto &row : rows.items()) {
    if (!row["effect"].null() || row["from"].text() != "in:" + task["input_type"].text() ||
        row["to"].text() != task["input"]["port"].text())
      continue;
    check(connector.null(), "Input has ambiguous reader connectors");
    connector = row;
  }
  check(!connector.null(), "Input has no reader connector");
  return connector;
}

inline Json exact_reader_contract(const Json &contracts, const Json &connector) {
  Json contract;
  for (const auto &candidate : contracts.items()) {
    if (candidate["provider_id"].text() != connector["brick"].text()) continue;
    check(contract.null(), "Reader contract is ambiguous");
    contract = candidate;
  }
  const auto interface = contract["interface"];
  check(contract["qualification"]["level"].text() == "ordinary-emission-tested" &&
            interface["callable"].text() == connector["call"].text() &&
            interface["structural_input"].text() == connector["from"].text() &&
            interface["structural_output"].text() == connector["to"].text() &&
            contract["claims"]["postconditions"]["status"].text() == "observed",
        "Reader lacks an exact qualified contract: " + required_text(connector, "brick") +
            "/" + required_text(connector, "id"));
  return contract;
}

// Evidence is read from the pinned, reviewed row. The goal carries only the
// requested domain and its obligations.
inline StrictReaderEvidence verify_strict_int64_reader(
    const fs::path &package, const Json &manifest, const Json &task,
    const ReaderApprovalRegistry *external = nullptr) {
  const auto files = manifest["files"];
  const auto member = [&](const std::string &name) {
    return pinned_json(package / name, required_text(files, name));
  };
  const auto rows = member("bundle/providers/contracts.json")["providers"];
  const auto connector = input_connector(rows, task);
  const auto connector_id = required_text(connector, "id");
  const auto contract = exact_reader_contract(member("contracts.json"), connector);
  const auto capability = required_text(contract, "capability_id");
  check(contract["claims"]["effects"]["status"].text() == "observed",
        "Reader lacks reviewed refusal claims");
  const auto selection = member("evidence/reviewed-local-selection.json");
  const auto batch = member("evidence/reviewed-local-approval.json");
  const auto view = manifest["interfaces"]["reviewed_local_batch"];
  if (external) {
    const auto registry = external->document;
    const auto reviewed = registry["batches"][required_text(selection, "batch")];
    check(view["approval_registry_sha256"].text() == external->pin &&
              view["selection_sha256"].text() == files["evidence/reviewed-local-selection.json"].text() &&
              registry["schema"].text() == "unllm.reviewed-local-batches/1" &&
              selection["schema"].text() == "unllm.reviewed-local-selection/1" &&
              reviewed.is_object() &&
              reviewed["parent_sha256"].text() == view["parent_sha256"].text() &&
              reviewed["qualification_sha256"].text() == view["qualification_sha256"].text() &&
              canonical(reviewed) == canonical(batch),
          "Reader approval differs from the pinned batch");
  }
  const auto approval = batch["members"][capability];
  const auto contract_pin = required_text(approval, "contract_sha256");
  check(view["version"].text() == "unllm.reviewed-local-batch/1" &&
            selection["members"][capability].text() == contract_pin &&
            record_hash(contract) == contract_pin,
        "Reader domain is outside the reviewed connector selection");
  check(approval["connectors"][connector_id].text() == digest(connector),
        "Unapproved reader connector identity");
  Json named;
  for (const auto &row : rows.items())
    if (row["id"].text() == capability) {
      check(named.null(), "Strict named reader is ambiguous");
      named = row.clone();
    }
  check(named["effect"].text() == capability &&
            digest(named) == approval["binding_sha256"].text(),
        "Strict named reader differs from its reviewed binding");
  auto alias = named.clone();
  alias.set("id", connector["id"]);
  alias.erase("effect");
  check(canonical(alias) == canonical(connector), "Strict connector differs from its named reader");
  const auto header = required_text(connector, "header");
  const auto implementation = required_text(contract["source"], "implementation_sha256");
  check(fs::path(header).filename() == header &&
            files["bundle/headers/" + header].text() == implementation &&
            sha256(read_file(package / "bundle/headers" / header)) == implementation,
        "Strict reader header differs");

  std::map<std::string, std::string> evidence;
  for (const auto &ref : approval["evidence"].items()) {
    const auto name = ref.text();
    const fs::path path(name);
    const auto leaf = path.filename().string();
    if (leaf != "spec.json" && leaf != "standalone.json" && leaf != "integration.json") continue;
    check(path.lexically_normal() == path && name.starts_with("evidence/") &&
              evidence.emplace(leaf, name).second,
          "Invalid reviewed domain evidence path");
  }
  check(evidence.size() == 3, "Strict input domain lacks reviewed spec, standalone or integration evidence");
  for (const auto &[name, path] : evidence)
    check(files.contains(path), "Missing strict input evidence: " + name);
  const auto fingerprint = contract["fingerprint"];
  check(files[evidence.at("spec.json")].text() == fingerprint["suite_sha256"].text() &&
            files[evidence.at("standalone.json")].text() == fingerprint["observations_sha256"].text(),
        "Strict reader witness fingerprint differs");
  const auto spec = member(evidence.at("spec.json"));
  const auto standalone = member(evidence.at("standalone.json"));
  const auto integration = member(evidence.at("integration.json"));
  check(spec.is_array() && standalone["fresh_processes_per_case"].integer() >= 2 &&
            standalone["binding"]["binding_sha256"].text() == approval["binding_sha256"].text() &&
            standalone["binding"]["header_sha256"].text() == implementation &&
            integration["count_consumer"]["chain"].at(0).text() == connector_id,
        "Domain witnesses differ from the verified reader");

  std::map<std::string, Json> trials, direct;
  for (const auto &row : spec.items())
    check(trials.emplace(required_text(row, "name"), row).second, "Duplicate domain trial");
  for (const auto &row : standalone["cases"].items())
    check(direct.emplace(required_text(row, "case"), row).second, "Duplicate direct observation");
  for (const auto *name : {"empty", "order-and-duplicates", "signed-boundaries", "truncated",
                           "leading-zero", "numeric-string", "real", "exponent", "nested",
                           "scalar", "trailing-comma", "above-range", "below-range",
                           "second-document", "null-tail"})
    check(trials.contains(name), "Strict input trial omitted: " + std::string(name));
  check(trials.at("signed-boundaries")["input"].text() ==
            "[-9223372036854775808,9007199254740993,9223372036854775807]" &&
            trials.at("above-range")["input"].text() == "[9223372036854775808]" &&
            trials.at("below-range")["input"].text() == "[-9223372036854775809]" &&
            !trials.at("signed-boundaries").contains("error") &&
            trials.at("above-range").contains("error") && trials.at("below-range").contains("error"),
        "Missing signed int64 acceptance and rejection boundaries");
  const auto ordinary = integration["count_consumer"]["cases"];
  check(direct.size() == trials.size() && ordinary.size() == trials.size() * 2,
        "Incomplete strict input observations");
  for (const auto &[name, trial] : trials) {
    check(direct.contains(name), "Missing direct input observation");
    const auto observation = direct.at(name);
    const bool failed = trial.contains("error");
    const auto expected_exit = failed ? 1 : 0;
    if (trial.contains("input"))
      check(observation["input_sha256"].text() == sha256(trial["input"].text()),
            "Input bytes differ from the direct observation");
    else if (trial.contains("input_hex")) {
      const auto hex = QByteArray::fromStdString(required_text(trial, "input_hex"));
      const auto bytes = QByteArray::fromHex(hex);
      check(bytes.toHex() == hex && observation["input_sha256"].text() == sha256(bytes.toStdString()),
            "Hex input bytes differ from the direct observation");
    } else {
      check(observation["input_sha256"].null(), "Missing-input observation has a file digest");
    }
    check(observation["exit"].is_integer() && observation["exit"].integer() == expected_exit &&
              (failed ? observation["direct_exception"]["type"].text() == required_text(trial, "error")
                      : canonical(observation["value"]) == canonical(trial["expected"])),
          "Direct domain observation differs: " + name);
    std::set<std::string> states;
    for (const auto &result : ordinary.items()) {
      if (result["case"].text() != name) continue;
      check(states.insert(required_text(result, "destination_before")).second &&
                canonical(result["input_sha256"]) == canonical(observation["input_sha256"]) &&
                result["exit"].is_integer() && result["exit"].integer() == expected_exit &&
                (failed || (trial["count"].is_array() && trial["count"].size() == 1 &&
                            canonical(result["value"]) == canonical(trial["count"]))),
            "Ordinary domain observation differs: " + name);
    }
    check(states == std::set<std::string>{"absent", "existing"},
          "Missing ordinary destination state for " + name);
  }
  auto proof = Json::object(), pins = Json::object();
  for (const auto &[name, path] : evidence) pins.set(name, files[path]);
  proof.set("domain", task["input"]["domain"]);
  proof.set("connector", connector["id"]);
  proof.set("contract_sha256", Json::string(contract_pin));
  proof.set("evidence", pins);
  proof.set("direct_cases", Json::number(direct.size()));
  proof.set("ordinary_cases", Json::number(ordinary.size()));
  return {proof, named, std::move(evidence), std::move(trials)};
}
} // namespace v5

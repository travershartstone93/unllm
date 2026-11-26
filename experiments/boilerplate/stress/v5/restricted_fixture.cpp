// Detached H1a review experiment. This command cannot publish or emit a brick.
#include "package_record.h"
#include "transfer_support.h"
#include <iostream>
using namespace v5;

int main(int argc, char **argv) try {
  check(argc == 7,
        "Usage: v5-restricted-fixture FIXTURE_DIR MANIFEST_SHA "
        "DOMAIN_FIXTURE HISTORICAL_BUNDLE CONTROL_PACKAGE CONTROL_SHA");
  const fs::path dir = argv[1], history = argv[4], control = argv[5];
  const auto manifest = pinned_json(dir / "manifest.json", argv[2]);
  check(manifest["schema"].text() == "unllm.restricted-fixture-manifest/1" &&
            canonical(manifest["interface"]) ==
                R"({"id":"unllm.restricted-binding-fixture","major":1})" &&
            manifest["predicate_vocabulary"].text() ==
                "unllm.record-input-facts-fixture/1" &&
            manifest["payload"].text() == "payload.json" &&
            manifest["unrestricted_control_sha256"].text() == argv[6],
        "Unsupported opt-in fixture or control generation");
  const auto pins = manifest["files"];
  fields_only(pins, {"evidence.json", "payload.json", "abi-check.cpp"});
  const auto payload =
      pinned_json(dir / "payload.json", required_text(pins, "payload.json"));
  const auto evidence_pin = required_text(pins, "evidence.json");
  // This is the independently reviewed scope of the pilot. A new evidence
  // receipt requires another review before using it as the reference.
  check(evidence_pin ==
            "a342dee546ab34e3e1a5456b239ccefdc57e392abf4c137c569dbe1eaa83a462",
        "Unreviewed domain evidence");
  const auto evidence = pinned_json(dir / "evidence.json", evidence_pin);
  const auto domain_pin = required_text(evidence, "fixture_sha256");
  const auto domain = pinned_json(argv[3], domain_pin);
  const auto provenance = payload["mining_evidence"];
  check(payload["schema"].text() == "unllm.restricted-binding-fixture/1" &&
            payload["predicate_vocabulary"].text() ==
                manifest["predicate_vocabulary"].text() &&
            provenance["receipt_sha256"].text() == evidence_pin &&
            provenance["fixture_sha256"].text() == domain_pin &&
            canonical(provenance["cli_observations"]) ==
                canonical(evidence["cli_observations"]) &&
            canonical(provenance["unknown"]) ==
                canonical(evidence["unassessed"]) &&
            provenance["compiler_sha256"].text() ==
                evidence["compiler_sha256"].text() &&
            required_text(pins, "abi-check.cpp") ==
                "ebaf9ac33e834338b3f15953b935b93da0ee5f2996c5b685275ded12eb0650"
                "b8" &&
            sha256(read_file(dir / "abi-check.cpp")) ==
                required_text(pins, "abi-check.cpp") &&
            provenance["abi_witness_sha256"].text() ==
                pins["abi-check.cpp"].text(),
        "Mismatched schema or evidence identity");

  const auto implementation = payload["implementation"],
             row = payload["binding"];
  const auto history_pin = required_text(evidence, "historical_bundle_sha256");
  verify_bundle_files(history, history_pin);
  const auto reference =
      Json::parse(read_file(history / "providers/contracts.json"));
  size_t matches = 0;
  for (const auto &candidate : reference["providers"].items())
    if (candidate["id"].text() == domain["capability"].text()) {
      check(canonical(candidate) == canonical(row),
            "Historical binding differs");
      ++matches;
    }
  check(matches == 1 &&
            digest(row) == required_text(payload, "binding_sha256") &&
            required_text(payload, "provider_id") ==
                required_text(row, "brick") &&
            required_text(implementation, "historical_bundle_sha256") ==
                history_pin &&
            required_text(implementation, "header") ==
                "headers/" + required_text(row, "header") &&
            sha256(read_file(history / implementation["header"].text())) ==
                required_text(evidence, "adapter_sha256") &&
            implementation["sha256"].text() ==
                evidence["adapter_sha256"].text() &&
            implementation["source_archive_sha256"].text() ==
                evidence["source"]["archive_sha256"].text(),
        "Unverified implementation or binding");

  auto abi = Json::parse(
      R"({"language":"C++17","target":"x86_64-pc-linux-gnu","library":"libstdc++","_GLIBCXX_USE_CXX11_ABI":1,"int_bits":32,"char_bits":8,"arguments":["const std::vector<std::string>&"],"result":"std::vector<std::string>"})");
  abi.set("symbol", row["call"]);
  check(canonical(payload["abi"]) == canonical(abi),
        "Unsupported callable ABI");
  const auto requires_input = payload["requires"];
  fields_only(requires_input,
              {"direction", "argument_index", "quantifier", "all_of"});
  check(requires_input["direction"].text() == "input" &&
            canonical(requires_input["argument_index"]) == "0" &&
            requires_input["quantifier"].text() == "each_record" &&
            requires_input["all_of"].is_array(),
        "Unsupported predicate scope");
  auto facts = Json::parse(R"({"quantifier":"each record"})");
  for (const auto &p : requires_input["all_of"].items()) {
    fields_only(p, {"id", "value"});
    auto id = required_text(p, "id");
    check(!facts.contains(id) && p.contains("value"),
          "Duplicate or missing predicate value");
    facts.set(id, p["value"]);
  }
  check(canonical(facts) == canonical(evidence["required_input_facts"]) &&
            canonical(facts) == canonical(domain["required_input_facts"]),
        "Input predicates differ from source evidence");

  const auto base = pinned_json(control / "manifest.json", argv[6]);
  const std::string bindings_path = "bundle/providers/contracts.json";
  const auto legacy = pinned_json(control / bindings_path,
                                  required_text(base["files"], bindings_path));
  for (const auto &candidate : legacy["providers"].items())
    check(candidate["brick"].text() != payload["provider_id"].text(),
          "Restricted provider leaked into default executable bindings");
  auto bin = fs::canonical("/proc/self/exe").parent_path();
  auto result =
      Json::parse(run({bin / "v5-record-refinement", argv[3], domain_pin}));
  result.set("detached_manifest", Json::string(argv[2]));
  result.set("control_manifest", Json::string(argv[6]));
  result.set("binding", row["id"]);
  std::cout << canonical(result) << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

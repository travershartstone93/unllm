#include "reviewed_run_relation.h"

#include <algorithm>
#include <set>

namespace v5 {
namespace {
using binding_admission::Package;
using binding_admission::file_pin;
using binding_admission::object;

struct RunCoverage {
  bool empty = false, nonempty = false, repeated = false, returned = false;
  bool descending_pair = false, byte_prefix_pair = false;

  Json expected(const Json &input) {
    check(input.is_array() && input.size() <= 256, "Invalid run observation input");
    auto result = Json::array();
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
      result.push(item);
      last = value;
      first = false;
    }
    empty |= first;
    nonempty |= !first;
    return result;
  }

  void verify() const {
    check(empty && nonempty && repeated && returned && descending_pair && byte_prefix_pair,
          "Run witnesses must cover empty input, repeats, separated returns, order and byte-prefix inequality");
  }
};

Json verify_run_observations(const Json &observations, const Json &binding) {
  fields_only(observations, {"schema", "binding_sha256", "cases"});
  check(observations["schema"].text() == "unllm.ordered-run-observations/1" &&
            observations["binding_sha256"].text() == binding["binding_sha256"].text(),
        "Run observations differ from the exact binding");
  const auto cases = observations["cases"];
  check(cases.is_array() && cases.size() <= 256, "Invalid run observation set");
  RunCoverage coverage;
  std::set<std::string> inputs;
  for (const auto &probe : cases.items()) {
    fields_only(probe, {"input", "standalone", "ordinary_sha256"});
    const auto input = probe["input"];
    check(inputs.insert(digest(input)).second, "Duplicate run observation input");
    const auto expected = coverage.expected(input);
    check(canonical(probe["standalone"]) == canonical(expected) &&
              probe["ordinary_sha256"].text() == digest(expected),
          "Observed output differs from the full adjacent-run relation");
  }
  coverage.verify();
  return Json::number(cases.size());
}

struct RunReference {
  std::string member, fragment;
};

RunReference run_reference(const Json &reference, const std::string &binding) {
  check(reference.is_string(), "Missing exact run evidence reference");
  const auto text = reference.text();
  const auto separator = text.find('#');
  check(separator != text.npos, "Run evidence needs an exact member and fragment");
  RunReference result{text.substr(0, separator), text.substr(separator + 1)};
  const fs::path path(result.member);
  check(path.parent_path() == "evidence" && path.extension() == ".json" &&
            result.fragment == binding && !binding.empty(),
        "Run evidence reference crosses the selected binding");
  return result;
}

std::string exact_evidence_member(const Package &package, const std::string &pin,
                                  const std::string &extension) {
  std::string found;
  for (const auto &[member, hash] : package.manifest["files"].members()) {
    const fs::path path(member);
    if (hash.text() != pin || path.parent_path() != "evidence" || path.extension() != extension) continue;
    check(found.empty(), "Ambiguous retained run evidence member");
    found = member;
  }
  check(!found.empty() && file_pin(package.root / found) == pin,
        "Retained run evidence member is missing or differs");
  return found;
}

std::string archived_member(const fs::path &archive, const std::string &member) {
  const fs::path path(member);
  check(!path.empty() && !path.is_absolute() && path.lexically_normal() == path &&
            *path.begin() != "..",
        "Invalid retained source archive member");
  auto result = Process({"tar", "-xOf", archive.string(), "--", member}, "", 4 * 1024 * 1024)
                    .finish(after_ms(5000));
  check(result.exit_code == 0, "Retained archive member is missing: " + member);
  return result.out;
}

Json original_source_proof(const Package &catalog, const Package &evidence,
                           const Json &contract, const Json &raw) {
  const auto source = contract["source"];
  const auto source_claim = contract["claims"]["upstream_usage"]["evidence"];
  check(source_claim.is_array() && source_claim.size() == 1 && source_claim.at(0).is_string(),
        "Missing retained run source evidence");
  const auto name = source_claim.at(0).text();
  const fs::path source_path(name);
  check(source_path.parent_path() == "evidence" && source_path.extension() == ".json",
        "Invalid retained source evidence reference");
  const auto observed = evidence.json(name);
  const auto source_id = required_text(source, "id");
  constexpr auto registry = "sources.json";
  const auto entry = binding_admission::exact_row(evidence.json(registry)["sources"], "id", source_id);
  const fs::path archive(required_text(entry, "archive"));
  const auto archive_pin = required_text(entry, "sha256");
  check(archive.is_absolute() && fs::canonical(archive) == archive && fs::is_regular_file(archive) &&
            entry["method"].text() == "reviewed-local-git-archive" &&
            source["source_registry_sha256"].text() == evidence.pin(registry) &&
            file_pin(archive) == archive_pin && source["archive_sha256"].text() == archive_pin &&
            observed["archive_sha256"].text() == archive_pin &&
            observed["source_id"].text() == source_id &&
            observed["revision"].text() == entry["revision"].text() &&
            source["revision"].text() == entry["revision"].text() &&
            canonical(observed["unchanged_members"]) == canonical(entry["members"]),
        "Retained run archive or source registry differs");
  const auto operation = observed["operations"][required_text(raw, "id")];
  check(canonical(operation["binding"]) == canonical(raw), "Retained source evidence names a different callable");
  auto pins = Json::object();
  for (const auto &[member, ref] : entry["members"].members()) {
    const auto installed = "bundle/" + member;
    check(ref.is_array() && ref.size() == 2 && catalog.pin(installed) == ref.at(1).text() &&
              file_pin(catalog.root / installed) == ref.at(1).text() &&
              sha256(archived_member(archive, ref.at(0).text())) == ref.at(1).text(),
          "Retained run implementation or dependency differs: " + member);
    pins.set(installed, ref.at(1));
  }
  const auto header = "bundle/" + required_text(source, "header");
  const auto notice = required_text(entry["rights"], "notice_sha256");
  check(pins[header].text() == required_text(source, "implementation_sha256") &&
            sha256(archived_member(archive, "LICENSE")) == notice,
        "Retained run header or notice differs");
  const auto documentation = archived_member(archive, required_text(entry, "documentation"));
  const auto doc_pin = required_text(entry, "documentation_sha256");
  check(sha256(documentation) == doc_pin && observed["documentation_sha256"].text() == doc_pin &&
            ("\n" + documentation + "\n").find("\n" + required_text(operation, "documentation_line") + "\n") !=
                std::string::npos,
        "Retained operation documentation differs");
  return object({{"id", Json::string(source_id)}, {"revision", entry["revision"]},
                 {"archive", object({{"path", entry["archive"]}, {"sha256", entry["sha256"]}})},
                 {"registry_sha256", source["source_registry_sha256"]},
                 {"member_pins", pins}, {"notice_sha256", entry["rights"]["notice_sha256"]}});
}

Json verify_original_run_relation(const Package &catalog, const Package &evidence,
                                  const Json &contract, const Json &raw, const Json &binding) {
  const auto name = required_text(raw, "id");
  const auto claim = contract["claims"]["postconditions"];
  const auto refs = claim["evidence"];
  const auto qualification = contract["qualification"];
  const auto standalone_ref = run_reference(qualification["independent"], name);
  const auto ordinary_ref = run_reference(qualification["integration"], name);
  check(claim["status"].text() == "observed" && refs.is_array() && refs.size() == 2 &&
            standalone_ref.member != ordinary_ref.member, "Run contract lacks independent and ordinary evidence");
  for (const auto *field : {"independent", "integration"})
    check(std::ranges::any_of(refs.items(), [&](const Json &reference) {
              return canonical(reference) == canonical(qualification[field]);
            }), "Run qualification is absent from the postcondition references");

  const auto direct = evidence.json(standalone_ref.member)[standalone_ref.fragment];
  const auto ordinary = evidence.json(ordinary_ref.member)[ordinary_ref.fragment];
  check(direct["binding_digest"].text() == binding["binding_sha256"].text(),
        "Standalone fragment names a different exact binding");
  const auto oracle_pin = required_text(direct, "oracle_sha256");
  check(oracle_pin == contract["fingerprint"]["suite_sha256"].text(),
        "Standalone probe mapping differs from the contract fingerprint");
  const auto oracle_file = exact_evidence_member(evidence, oracle_pin, ".json");
  const auto oracle = evidence.json(oracle_file);
  const auto client_file = exact_evidence_member(evidence, required_text(direct, "client_sha256"), ".cpp");
  const auto fixed = direct["fixed"], bounded = direct["bounded_outputs"];
  const auto staged = ordinary["staged"], probes = staged["probes"];
  check(oracle.is_array() && oracle.size() <= 256 && fixed.is_array() && oracle.size() == fixed.size() &&
            probes.is_array() && probes.size() == fixed.size() + 2 && staged["result"].text() == "passed" &&
            canonical(ordinary["baseline"]) == canonical(staged),
        "Archived standalone and ordinary run probe mapping differs");
  RunCoverage coverage;
  std::set<std::string> inputs;
  for (std::size_t i = 0; i < oracle.size(); ++i) {
    const auto input = oracle.at(i)["records"];
    check(inputs.insert(digest(input)).second, "Duplicate archived fixed run input");
    const auto expected = coverage.expected(input);
    check(canonical(expected) == canonical(fixed.at(i)), "Archived standalone run output differs");
    check(probes.at(i).text() == digest(expected), "Archived ordinary run output differs");
  }
  coverage.verify();

  // This is the enumeration declared by the retained sequence-client dialect.
  const auto domain = required_text(direct, "domain");
  check(domain == "Depth-first, prefix before children; maximum length four over the ordered alphabet empty string, a, z." &&
            bounded.is_array(), "Unsupported archived bounded sequence domain");
  RunCoverage bounded_coverage;
  std::size_t index = 0;
  const auto visit = [&](const auto &self, const Json &input) -> void {
    check(index < bounded.size() &&
              canonical(bounded_coverage.expected(input)) == canonical(bounded.at(index)),
          "Archived bounded run output differs at index " + std::to_string(index));
    ++index;
    if (input.size() == 4) return;
    for (const auto *value : {"", "a", "z"}) {
      auto next = input.clone();
      next.push(Json::string(value));
      self(self, next);
    }
  };
  visit(visit, Json::array());
  check(index == bounded.size(), "Archived bounded run output count differs");
  check(probes.at(fixed.size()).text() == "missing-input" &&
            probes.at(fixed.size() + 1).text() == "destination-directory" &&
            record_hash(probes) == contract["fingerprint"]["observations_sha256"].text(),
        "Ordinary run probe fingerprint or refusal controls differ");
  constexpr std::string_view gap_prefix = "No provider chain for requested outcomes: ";
  const auto removed = ordinary["removed"];
  const auto gap = removed["gaps"]["r"].text();
  check(removed["result"].text() == "no complete program" && gap.starts_with(gap_prefix),
        "Archived run removal did not refuse");
  const auto request = Json::parse(gap.substr(gap_prefix.size()));
  check(request.is_array() && request.size() == 1 &&
            request.at(0)["outcome"].text() == required_text(raw, "effect") &&
            canonical(request.at(0)["parameters"]) == "{}",
        "Archived removal names a different effect");
  const auto provenance = original_source_proof(catalog, evidence, contract, raw);
  return object({{"witness_cases", Json::number(fixed.size())}, {"bounded_cases", Json::number(index)},
                 {"ordinary_cases", Json::number(fixed.size())},
                 {"archived_ordinary_binary_sha256", Json::string(required_text(staged, "binary_sha256"))},
                 {"archived_ordinary_emitted_sha256", Json::string(required_text(staged, "emitted_sha256"))},
                 {"probe_mapping", object({{"member", Json::string(oracle_file)},
                                           {"sha256", Json::string(oracle_pin)}})},
                 {"client", object({{"member", Json::string(client_file)}, {"sha256", direct["client_sha256"]}})},
                 {"references", object({{qualification["independent"].text(), Json::string(evidence.pin(standalone_ref.member))},
                                        {qualification["integration"].text(), Json::string(evidence.pin(ordinary_ref.member))}})},
                 {"source_provenance", provenance},
                 {"scope", Json::string("stored_finite_observations")}});
}
} // namespace

Json reviewed_run_relation(const Package &package, const Json &task, const Json &qualified,
                           const Json &semantics, const Json &member) {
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
  const Package stage{package.root / prefix, package.json(prefix + "manifest.json")};
  const auto contract = package.json(prefix + "contract.json");
  const auto references = contract["claims"]["postconditions"]["evidence"].items();
  if (std::ranges::any_of(references, [](const Json &reference) {
        return reference.text().find('#') != std::string::npos;
      })) {
    auto result = verify_original_run_relation(package, stage, contract, qualified["raw"], record);
    result.set("facts", facts);
    result.set("binding", record);
    return result;
  }

  const auto file = required_text(facts["witness"], "file");
  const fs::path relative(file);
  fields_only(facts["witness"], {"file", "sha256"});
  check(!relative.empty() && relative == relative.filename() && relative != "." && relative != "..",
        "Run witness must be a file in the selected binding archive");
  const auto pin = required_text(facts["witness"], "sha256");
  check(stage.pin(file) == pin && package.pin(prefix + file) == pin,
        "Run witness is outside the exact archived qualification");
  check(std::ranges::any_of(references, [&](const Json &reference) { return reference.text() == file; }),
        "Run witness does not support the qualified postcondition");
  const auto count = verify_run_observations(package.json(prefix + file), record);
  return object({{"facts", facts}, {"witness_cases", count},
                 {"binding", record}, {"witness_sha256", facts["witness"]["sha256"]}});
}

Json verify_pending_run_review(const Package &package, const std::string &catalog_pin,
                               const Json &task, const std::string &task_pin, const Json &review) {
  const auto scope = review["admission"];
  check(stable_run_representatives_task(task) && admitted_identity(task).is_object() &&
            review["schema"].text() == "unllm.current-run-relation-review/1" &&
            review["status"].text() == "verified_observations_pending_admission" &&
            scope["disposition"].text() == "pending_exact_import_review" &&
            scope["runtime_transfer_authorized"].is_boolean() && !scope["runtime_transfer_authorized"].flag() &&
            review["catalog"]["path"].text() == package.root.string() &&
            review["catalog"]["sha256"].text() == catalog_pin &&
            review["goal"]["sha256"].text() == task_pin &&
            canonical(review["observation"]["relation"]) == canonical(task["operation"]),
        "Run review differs from the pinned pending catalog, task or scope");
  validate_semantic_envelope(task);
  check(semantic_ports_resolved(task), "Run review needs both requested semantic ports");

  const auto selection = review["selection"];
  const auto key = selection["identity"]["key"];
  const auto raw = binding_admission::exact_row(package.json("bundle/providers/contracts.json")["providers"],
                                                 "id", required_text(key, "binding_id"));
  const auto contract = binding_admission::exact_row(package.json("contracts.json"), "provider_id",
                                                      required_text(raw, "brick"));
  const auto identity = binding_admission::binding_record(package, raw, contract);
  check(canonical(identity) == canonical(selection["identity"]) &&
            canonical(raw) == canonical(selection["raw"]) && canonical(contract) == canonical(review["contract"]) &&
            key["from"].text() == task["input"]["port"].text() && key["to"].text() == task["output"]["port"].text(),
        "Run review substitutes the exact binding, contract or ports");

  const auto proposed = review["proposed_ports"], current = review["current_ports"];
  check(proposed.is_array() && proposed.size() == 2 && current.is_array() && current.size() == 2,
        "Run review needs both current and proposed ports");
  const auto indexed_ports = package.json("semantic-ports.json");
  for (const auto *direction : {"input", "output"}) {
    const auto port = binding_admission::exact_row(proposed, "direction", direction);
    const auto original = binding_admission::exact_row(current, "direction", direction);
    check(port["provider"].text() == key["component_id"].text() &&
              port["binding"].text() == key["binding_id"].text() &&
              port["contract_hash"].text() == identity["contract_sha256"].text() &&
              port["role"].text() == task[direction]["role"].text() && port["role_status"].text() == "observed" &&
              port["cardinality"].text() == task[direction]["cardinality"].text() &&
              port["cardinality_status"].text() == "observed" && port["unit_status"].text() == "not-applicable" &&
              port["unit"].null() && original["provider"].text() == key["component_id"].text() &&
              original["binding"].text() == key["binding_id"].text() &&
              original["contract_hash"].text() == identity["contract_sha256"].text() &&
              std::ranges::any_of(indexed_ports.items(), [&](const Json &entry) {
                return canonical(entry) == canonical(original);
              }), "Proposed run ports differ from the exact task or sealed current ports");
  }
  const auto artifacts = review["artifact_sha256"];
  check(artifacts.is_object() && artifacts.size() > 0 && artifacts.size() <= 64,
        "Pending run review lacks pinned artifacts");
  for (const auto &[member, pin] : artifacts.members()) {
    const fs::path relative(member);
    check(!relative.empty() && !relative.is_absolute() && relative.lexically_normal() == relative &&
              *relative.begin() != ".." && package.pin(member) == pin.text() &&
              file_pin(package.root / member) == pin.text(),
          "Run review artifact differs from the sealed catalog: " + member);
  }
  const PinnedDatabase db(package.root / "contracts.sqlite", package.pin("contracts.sqlite"));
  const auto hits = binding_admission::QualifiedBindingView(package).edge(
      db.get(), required_text(key, "from"), required_text(key, "to"));
  check(hits.size() <= 64 && std::ranges::none_of(hits.items(), [&](const Json &hit) {
    return hit["logical_id"].text() == identity["logical_id"].text();
  }), "Pending run review no longer matches exact qualified lookup");

  auto proof = verify_original_run_relation(package, package, contract, raw, identity);
  const auto observation = review["observation"], provenance = proof["source_provenance"];
  check(observation["status"].text() == "observed" && observation["formal_proof"].text() == "unknown" &&
            canonical(observation["fixed_cases"]) == canonical(proof["witness_cases"]) &&
            canonical(observation["bounded_cases"]) == canonical(proof["bounded_cases"]) &&
            canonical(observation["archived_ordinary"]["fixed_value_matches"]) == canonical(proof["ordinary_cases"]) &&
            observation["archived_ordinary"]["binary_sha256"].text() == proof["archived_ordinary_binary_sha256"].text() &&
            observation["archived_ordinary"]["emitted_sha256"].text() == proof["archived_ordinary_emitted_sha256"].text() &&
            canonical(review["implementation"]["archive"]) == canonical(provenance["archive"]) &&
            canonical(review["implementation"]["member_pins"]) == canonical(provenance["member_pins"]),
        "Pending run review does not reproduce the original archived observations or source");
  proof.set("schema", Json::string("unllm.pending-run-evidence-readback/1"));
  proof.set("origin_catalog_sha256", Json::string(catalog_pin));
  proof.set("task_sha256", Json::string(task_pin));
  proof.set("binding", identity);
  proof.set("exact_qualified_hits", Json::number(0));
  proof.set("qualified_port_hits", hits);
  proof.set("proposed_ports", proposed);
  proof.set("status", Json::string("verified_observations_pending_admission"));
  proof.set("selection_authorized", Json::boolean(false));
  return proof;
}
} // namespace v5

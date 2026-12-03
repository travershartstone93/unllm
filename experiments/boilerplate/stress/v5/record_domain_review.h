#pragma once

#include "binding_qualification.h"
#include "semantic_task.h"
#include "../../integrated/record_guard_emit.h"
#include <algorithm>

namespace v5 {
namespace record_review {
using binding_admission::object;
using binding_admission::Package;

inline bool single_member(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") == name.npos;
}

inline Json verified_guard(const Json &task, const Json &answer, const Json &emitted) {
  const auto requested = requested_record_guard(task), plan = emitted["plan"];
  const auto kind = plan["kind"].text();
  const auto shared = kind == "ordered_results" || kind == "per_record_result" ||
                      kind == aligned_group_sum;
  const auto expected = unllm::native::record_guard_flow(requested, plan["steps"],
                                                        shared && !plan.contains("preprocess"),
                                                        shared ? "input" : "value_1");
  check(canonical(expected) == canonical(plan["record_guard"]),
        "The emitted guard differs from the requested record flow");
  if (expected.null()) return {};

  if (reported_zip_records(task)) {
    const auto review = answer["archive_reader_review"], reader = review["selected"]["raw"];
    const auto id = required_text(reader, "id");
    const auto witness = binding_admission::exact_row(review["considered"], "binding", id);
    check(review["status"].text() == "verified" &&
              witness["status"].text() == "verified" &&
              witness["pathname_representation"].text() == "reported" &&
              canonical(witness["qualified_binding"]) == canonical(review["selected"]["record"]) &&
              canonical(review["member_selection"]) == canonical(task["input"][archive_member_selection]) &&
              expected["reader"]["provider"].text() == id &&
              expected["reader"]["from"].text() == required_text(reader, "from"),
          "The guard must check the output of the reviewed regular-file ZIP reader");
  } else {
    const auto reader = answer["input_record_claim_evidence"];
    check(expected["reader"]["provider"].text() == required_text(reader, "connector") &&
              required_text(reader["record_framing"], "value") == lf_delimited_bytes &&
              required_text(reader["separator_policy"], "value") == exclude_record_separator,
          "The guard must check the output of the reviewed LF reader");
  }
  const auto source = required_text(emitted, "source");
  const auto value = required_text(expected, "checked_value");
  const auto guard_at = source.find(unllm::native::record_guard_call(value, requested));
  const auto declaration = source.find("const auto " + value + " = ");
  check(source.find(unllm::native::record_guard_definition(requested)) != source.npos &&
            guard_at != source.npos && declaration != source.npos && declaration < guard_at,
        "The emitted guard is not present on the immutable reader value");
  return expected;
}

inline Json pending_argument(const Json &key, const Json &facts,
                             const Json &guard, const Json &reader) {
  const auto restriction = facts["input_restriction"];
  auto status = "unresolved";
  auto reason = "No enforced record domain proof reaches this argument";
  if (!guard.null()) {
    const auto port = required_text(key, "from");
    const auto proof_value = required_text(guard, "checked_value");
    auto uses_value = false;
    for (const auto &edge : guard["consumers"].items())
      if (edge["argument_index"].is_integer() && edge["argument_index"].integer() == 0 &&
          edge["input_port"].text() == port && edge["value"].text() == proof_value)
        uses_value = true;
    if (!uses_value || guard["reader"]["to"].text() != port ||
        guard["reader"]["provider"].text() != reader["connector"].text() ||
        facts["input"]["role"].text() != "ordered_text_records" ||
        facts["input"]["cardinality"].text() != "sequence" ||
        facts["input"]["role_status"].text() != "observed" ||
        facts["input"]["cardinality_status"].text() != "observed") {
      status = "mismatched";
      reason = "The requirement is not for the checked reader value on argument zero";
    } else {
      const auto terms = restriction.members();
      const bool supported_scope = std::ranges::all_of(terms, [](const auto &term) {
        return term.first == "domain" || term.first == "status" ||
               term.first == "discharge_required" || term.first == "invalid_input_behavior";
      });
      if (!supported_scope || restriction["domain"].text() != unllm::native::ascii_byte_records) {
        reason = "The checked ASCII value does not establish additional or unrelated domain requirements";
      } else {
        const auto given = unllm::native::record_guard_facts(guard["predicate"]);
        const auto required = unllm::native::record_guard_facts(restriction["domain"]);
        if (unllm::native::record_domain_implies(given, required)) {
          status = "satisfied";
          reason = "The existing checked reader value can satisfy this prospective argument-zero requirement";
        }
      }
    }
  }
  auto decision = object({{"status", Json::string(status)}, {"reason", Json::string(reason)},
                          {"scope", Json::string("prospective_reader_to_argument_zero")},
                          {"argument_index", Json::number(0)}, {"input_port", key["from"]}});
  if (std::string_view(status) == "satisfied")
    decision.set("checked_input", object({{"value", guard["checked_value"]},
                                          {"reader_binding_sha256", reader["binding"]["binding_sha256"]},
                                          {"reader_logical_id", reader["binding"]["logical_id"]}}));
  return decision;
}

inline Json pending_domains(const Package &catalog, const Json &receipt,
                            const std::string &receipt_pin, const Json &answer,
                            const Json &emitted, const Json &guard,
                            const std::string &endpoint_profile_pin) {
  const auto manifest = catalog.manifest;
  const auto batch = manifest["interfaces"]["reviewed_local_batch"];
  check(receipt["schema"].text() == "unllm.reviewed-local-batch/1" &&
            batch["version"].text() == "unllm.reviewed-local-batch/1" &&
            receipt["manifest_sha256"].text() == answer["package"].text() &&
            receipt["production_activation"].is_boolean() && !receipt["production_activation"].flag(),
        "Expected the reviewed producer receipt for this exact local package");
  for (auto field : {"parent_sha256", "qualification_sha256", "selection_sha256"})
    check(required_text(receipt, field) == required_text(batch, field),
          "Producer receipt differs from the reviewed package lineage");

  const auto view = manifest["interfaces"]["family_semantic_observations"];
  const auto family_path = required_text(view, "evidence");
  check(family_path == "evidence/reviewed-family-semantics.json" &&
            view["version"].text() == "unllm.family-semantic-observations/1" &&
            view["ports"].text() == manifest["interfaces"]["semantic_ports"]["contracts"].text() &&
            catalog.pin(family_path) == required_text(receipt, "semantic_evidence_sha256"),
        "Producer receipt differs from the semantic observation view");
  const auto families = catalog.json(family_path), pending = receipt["pending"];
  check(families["schema"].text() == view["version"].text() &&
            pending.is_object() && pending.size() && pending.size() <= 64,
        "Expected a bounded set of pending reviewed observations");

  const auto executable = catalog.json("bundle/providers/contracts.json")["providers"];
  const auto reader = answer["input_record_claim_evidence"];
  const auto bound_reader =
      binding_admission::exact_row(executable, "id", required_text(reader, "connector"));
  const auto plan_steps = emitted["plan"]["steps"];
  check(plan_steps.size() > 1 && bound_reader["id"].text() == plan_steps.at(0)["provider"].text() &&
            bound_reader["from"].text() == plan_steps.at(0)["from"].text() &&
            bound_reader["to"].text() == plan_steps.at(0)["to"].text() &&
            digest(bound_reader) == required_text(reader["binding"], "binding_sha256"),
        "The ordinary plan crosses the reviewed reader identity");
  PinnedDatabase database(catalog.root / "contracts.sqlite", catalog.pin("contracts.sqlite"));

  auto rows = Json::array();
  for (const auto &[id, member] : families.members()) {
    if (member["disposition"].text() != "pending_input_refinement") continue;
    const auto retained = pending[id], key = member["key"], facts = member["facts"];
    const auto restriction = facts["input_restriction"];
    check(single_member(id) && required_text(key, "binding_id") == id &&
              required_text(retained, "status") == "unsupported_exact_input_domain" &&
              canonical(retained["binding"]) == canonical(key) &&
              required_text(retained, "contract_sha256") == required_text(member, "producer_contract_sha256") &&
              facts["schema"].text() == view["version"].text() &&
              restriction["discharge_required"].is_boolean() && restriction["discharge_required"].flag() &&
              required_text(restriction, "status") == "declared_by_adapter",
          "The pending requirement differs from its producer identity: " + id);

    const auto prefix = "evidence/family-batch/" + id + "/";
    const auto witnesses = facts["witness_sha256"];
    fields_only(witnesses, {"adapter.hpp", "cases.json", "inference.json", "integration.json",
                              "result.json", "standalone.json"});
    auto references = Json::object();
    for (const auto *file : {"adapter.hpp", "cases.json", "inference.json", "integration.json",
                             "result.json", "standalone.json"}) {
      const auto path = prefix + file;
      const auto pin = required_text(witnesses, file);
      check(catalog.pin(path) == pin && fs::canonical(catalog.root / path) == catalog.root / path &&
                binding_admission::file_pin(catalog.root / path) == pin,
            "Pending witness differs from the sealed package: " + path);
      references.set(path, Json::string(pin));
    }
    const auto raw = catalog.json(prefix + "integration.json")["row"];
    fields_only(raw, {"id", "brick", "call", "effect", "from", "to", "header", "args"});
    check(required_text(raw, "id") == id && required_text(raw, "brick") == required_text(key, "component_id") &&
              required_text(raw, "from") == required_text(key, "from") &&
              required_text(raw, "to") == required_text(key, "to") && raw["args"].is_array() &&
              !raw["args"].size() && required_text(raw, "effect") == id &&
              single_member(required_text(raw, "header")),
          "The pending witness crosses its exact callable key");
    (void)required_text(raw, "call");
    for (const auto &provider : executable.items())
      check(provider["id"].text() != id, "A pending row entered the executable catalog: " + id);
    const auto logical = digest(key);
    auto check_absent = prepare(database.get(), "SELECT 1 FROM binding WHERE logical_id=? OR binding_id=?");
    bind_text(check_absent, 1, logical);
    bind_text(check_absent, 2, id);
    check(sqlite3_step(check_absent.get()) == SQLITE_DONE, "A pending row entered the binding lookup: " + id);
    rows.push(object({{"key", key}, {"logical_id", Json::string(logical)}, {"binding", raw},
                      {"binding_sha256", Json::string(digest(raw))},
                      {"producer_contract_sha256", member["producer_contract_sha256"]},
                      {"witnesses", references}, {"restriction", restriction},
                      {"argument_domain", pending_argument(key, facts, guard, reader)},
                      {"binding_admission", object({{"status", member["disposition"]},
                      {"admitted", Json::boolean(false)}, {"executed", Json::boolean(false)}})}}));
  }
  check(rows.size() == pending.size(), "Pending receipt and semantic observation coverage differ");
  auto proof = object({{"schema", Json::string("unllm.record-domain-edge-review/1")},
                       {"catalog_sha256", answer["package"]},
                       {"producer_receipt_sha256", Json::string(receipt_pin)},
                       {"endpoints_sha256", Json::string(endpoint_profile_pin)},
                       {"task_sha256", answer["task_sha256"]},
                       {"decision_sha256", Json::string(digest(answer))},
                       {"emitted_plan_sha256", Json::string(digest(emitted["plan"]))},
                       {"component_source_sha256", Json::string(sha256(required_text(emitted, "source")))},
                       {"reviewed_reader", reader}, {"guard", guard}, {"pending", rows}});
  auto proven = Json::object();
  if (!guard.null()) proven.set(unllm::native::ascii_byte_records, Json::boolean(true));
  proof.set("proven_facts", proven);
  return proof;
}
} // namespace record_review
} // namespace v5

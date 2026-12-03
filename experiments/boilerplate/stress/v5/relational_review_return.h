#pragma once

#include "file_gap_referral.h"
#include "file_lookup.h"

namespace v5 {
inline Json checked_relational_return(const fs::path &gap_path, const binding_admission::Package &package,
                                      const std::string &pin, const Json &task, const Json &gap,
                                      const Json &receipt) {
  fields_only(receipt, {"schema", "gap_id", "gap_sha256", "goal_id", "obligation_ids", "catalog_sha256",
                        "reviewed_catalog_sha256", "typed_task_sha256", "environment", "diagnosis",
                        "disposition", "review_scope", "reviewed_edge", "confirmed_admission",
                        "lookup_task_sha256", "producer_evidence", "proposed_catalog_sha256",
                        "proposed_providers", "mining_authorized", "scheduled_jobs", "activated"});
  const bool update = relational_update_task(task);
  const auto edge_field = update ? "destination_update_lookup" : "relation_reader_lookup";
  const auto expected_scope = update ? "existing_database_transaction" : "read_only_relation_projection";
  check(receipt["disposition"].text() == "pending_catalog_review" &&
            receipt["review_scope"].text() == expected_scope &&
            gap["catalog_sha256"].text() == pin &&
            receipt["proposed_providers"].is_array() && receipt["proposed_providers"].size() == 0 &&
            receipt.contains("proposed_catalog_sha256") && receipt["proposed_catalog_sha256"].null(),
        "Expected an open relational review at its original catalog");
  check(gap["diagnosis"][edge_field].is_object() &&
            canonical(receipt["reviewed_edge"]) == canonical(gap["diagnosis"][edge_field]) &&
            canonical(receipt["confirmed_admission"]) == canonical(task["admission"]) &&
            receipt["lookup_task_sha256"].text() == digest(task),
        "Return changed the reviewed edge or confirmed obligations");

  const auto job = gap_path.parent_path();
  const auto directory = job / verified_file_batch;
  check(gap_path.filename() == "gap.json" && fs::canonical(gap_path) == gap_path &&
            fs::is_directory(fs::symlink_status(directory)) && fs::canonical(directory) == directory,
        "Expected the original verified file job");
  const auto evidence = receipt["producer_evidence"];
  const auto referral_bytes = file_gap_read(directory / "referral.json");
  check(sha256(referral_bytes) == required_text(evidence, "referral_sha256"),
        "Return does not bind the original file referral");
  const auto referral = Json::parse(referral_bytes);
  const auto task_file = directory / "task.json";
  const auto task_bytes = file_gap_read(task_file, 64 * 1024);
  const fs::path relative = required_text(referral["task"], "path");
  check(!relative.is_absolute() && relative == relative.lexically_normal() && *relative.begin() != "..",
        "Invalid producer task path");
  auto root = task_file;
  for (const auto &part : relative) {
    (void)part;
    root = root.parent_path();
  }
  check(root.is_absolute() && root / relative == task_file, "Return refers to a different producer job");
  check(sha256(task_bytes) == required_text(referral["task"], "sha256"), "Producer task pin mismatch");
  const auto saved_task = Json::parse(task_bytes);
  validate_semantic_envelope(saved_task);
  const auto identity = admitted_identity(saved_task);
  check(canonical(replay_admission(identity)) == canonical(task) && semantic_ports_resolved(saved_task),
        "Original file task differs from the admitted review");

  const auto batch_bytes = file_gap_read(directory / "batch.json");
  check(sha256(batch_bytes) == required_text(referral["batch"], "sha256"), "Producer batch pin mismatch");
  const auto batch = Json::parse(batch_bytes);
  const auto profile_ref = referral["endpoint_profile"];
  const auto profile_path = profile_ref.null() ? fs::path{} : directory / "endpoint-profile.json";
  const auto profile_pin = profile_ref.null() ? std::string{} : required_text(profile_ref, "sha256");
  const auto profile_bytes = profile_ref.null() ? std::string{} : file_gap_read(profile_path);
  check(profile_ref.null() || sha256(profile_bytes) == profile_pin, "Producer endpoint profile pin mismatch");
  const auto profile = profile_ref.null() ? Json{} : Json::parse(profile_bytes);

  check(package.manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            package.manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Unsupported relational origin package");
  auto replay = lookup_relational_file(package, saved_task, profile,
                                       file_lookup_decision(pin, required_file_operation(saved_task)));
  replay.set("task_sha256", Json::string(digest(task)));
  classify_file_build_decision(saved_task, replay);
  check(replay["status"].text() == "no_qualified_provider" && replay["search_complete"].flag() &&
            canonical(replay[edge_field]) == canonical(receipt["reviewed_edge"]),
        "Pinned relational lookup differs from the reviewed missing edge");
  const auto checked = checked_file_refusal(job, pin, saved_task, identity, replay);
  verify_file_gap(root, job, package.root, pin, required_text(batch, "module"),
                  task_bytes, checked, profile_path, profile_pin);

  using binding_admission::object;
  const auto expected_evidence = object({
      {"task", referral["task"]}, {"origin", referral["origin"]}, {"endpoint_profile", profile_ref},
      {"referral_sha256", Json::string(sha256(referral_bytes))},
      {"decision_sha256", checked["artifacts"]["decision.json"]},
      {"checked_sha256", Json::string(sha256(canonical(checked) + '\n'))}});
  check(canonical(evidence) == canonical(expected_evidence) &&
            canonical(receipt["gap_sha256"]) == canonical(checked["artifacts"]["gap.json"]),
        "Return changed the checked producer evidence");
  return object({
      {"producer_job", Json::string(job.lexically_relative(root).generic_string())},
      {"producer_evidence_sha256", referral["evidence_sha256"]}, {"producer_evidence", expected_evidence},
      {"review_scope", receipt["review_scope"]}, {"reviewed_edge", receipt["reviewed_edge"]},
      {"lookup_task_sha256", receipt["lookup_task_sha256"]}, {"application_delivered", Json::boolean(false)},
      {"mining_authorized", Json::boolean(false)}});
}
} // namespace v5

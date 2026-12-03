#pragma once

#include "lf_input_record_claims.h"

namespace v5 {

inline binding_admission::Package endpoint_package(const Json &reference) {
  fields_only(reference, {"path", "sha256"});
  const auto root = fs::canonical(required_text(reference, "path"));
  return {root, pinned_json(root / "manifest.json", required_text(reference, "sha256"))};
}

inline Json verify_endpoint_members(const binding_admission::Package &current,
                                   const binding_admission::Package &archived) {
  auto matched = Json::object();
  for (const auto &[member, pin] : archived.manifest["files"].members()) {
    if (!member.starts_with("original/")) continue;
    const auto compiled = "bundle/" + member.substr(std::string_view("original/").size());
    check(current.pin(compiled) == pin.text() &&
              binding_admission::file_pin(current.root / compiled) == pin.text(),
          "Reviewed endpoint member differs: " + compiled);
    // A provider-local header would shadow an inherited shared header.
    if (compiled.starts_with("bundle/headers/"))
      check(!fs::exists(current.root / "bundle/providers" / fs::path(compiled).filename()),
            "A provider header shadows the reviewed shared endpoint");
    matched.set(compiled, pin);
  }
  check(matched.size() > 0, "Expected the archived endpoint implementation members");
  return matched;
}

inline InputClaimReview endpoint_review(const Json &profile) {
  fields_only(profile, {"schema", "reader_package", "reader_authority", "writer_stage", "writer_runtime"});
  check(profile["schema"].text() == "unllm.reviewed-file-endpoints/1", "Unsupported endpoint profile");
  const auto authority = profile["reader_authority"];
  fields_only(authority, {"path", "sha256"});
  return input_claim_review(required_text(authority, "path"), required_text(authority, "sha256"));
}

inline Json reviewed_file_writer(const binding_admission::Package &current, const Json &rows,
                                 const Json &task, const Json &profile,
                                 const std::string &qualification_parent) {
  Json writer_row;
  const auto from = required_text(task["output"], "port");
  const auto to = "out:" + required_text(task, "output_type");
  for (const auto &row : rows.items()) {
    if (!row["effect"].null() || row["from"].text() != from || row["to"].text() != to)
      continue;
    check(writer_row.null(), "Ambiguous reviewed output endpoint");
    writer_row = row;
  }
  check(writer_row["destination_first"].flag(), "Expected a destination-first output endpoint");
  const auto writer_stage = endpoint_package(profile["writer_stage"]);
  // Both archived endpoints came from the same reviewed scoped qualification
  // parent, as established by the existing line-reader authority.
  const auto record = binding_admission::qualified_binding(
      current, writer_stage, writer_row, qualification_parent,
      required_text(current.manifest, "baseline_sha256"));
  const auto runtime = profile["writer_runtime"];
  fields_only(runtime, {"path", "sha256"});
  check(binding_admission::file_pin(required_text(runtime, "path")) ==
            required_text(runtime, "sha256"),
        "Reviewed writer runtime differs");
  return binding_admission::object({
      {"connector", writer_row["id"]}, {"binding", record},
      {"qualification_manifest_sha256", profile["writer_stage"]["sha256"]},
      {"implementation_members", verify_endpoint_members(current, writer_stage)},
      {"runtime", runtime}});
}

inline Json reviewed_lf_file_reader(const binding_admission::Package &current,
                                    const Json &rows, const Json &task, const Json &profile) {
  const auto reader_review = endpoint_review(profile);
  check(current.manifest["status"].text() == "local additive staged review" &&
            task["input"]["access"].text() == "read_only",
        "Reviewed endpoint transfer requires an isolated stage and read-only input");
  const auto proof_package = endpoint_package(profile["reader_package"]);
  check(reader_review.build_catalog_pin == required_text(profile["reader_package"], "sha256"),
        "Reader endpoint package does not match its archived authority");

  const auto connector = input_connector(rows, task);
  const auto original_rows = proof_package.json("bundle/providers/contracts.json")["providers"];
  const auto original = input_connector(original_rows, task);
  check(canonical(original) == canonical(connector),
        "Current reader row differs from its reviewed endpoint");
  auto reader = reviewed_lf_input_claim(proof_package.root, proof_package.manifest, task,
                                        original, reader_review);
  const auto logical = required_text(reader["binding"], "logical_id");
  const auto path = proof_package.root / "evidence/retained-bindings" / logical;
  const binding_admission::Package detached_reader{
      path, pinned_json(path / "manifest.json", required_text(reader, "qualification_manifest_sha256"))};
  reader.set("implementation_members", verify_endpoint_members(current, detached_reader));
  reader.set("origin_catalog_sha256", profile["reader_package"]["sha256"]);
  return reader;
}

inline Json reviewed_file_endpoints(const binding_admission::Package &current,
                                    const Json &rows, const Json &task, const Json &profile) {
  const auto reader = reviewed_lf_file_reader(current, rows, task, profile);
  const auto authority = endpoint_review(profile);
  const auto writer = reviewed_file_writer(current, rows, task, profile, authority.qualification_parent_pin);
  return binding_admission::object({{"reader", reader}, {"writer", writer}});
}
} // namespace v5

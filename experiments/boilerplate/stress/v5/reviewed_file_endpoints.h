#pragma once

#include "framing_claim.h"
#include "lf_input_record_claims.h"

namespace v5 {
inline fs::path profile_member(const fs::path &root, const Json &reference) {
  fields_only(reference, {"path", "sha256"});
  const fs::path member(required_text(reference, "path"));
  check(member.is_relative() && member == member.lexically_normal() &&
            member != "." && *member.begin() != "..",
        "Invalid installed file-build evidence path");
  const auto path = root / member;
  check(fs::canonical(path) == path, "File-build evidence crosses a symlink");
  return path;
}

inline Json profile_json(const fs::path &root, const Json &reference) {
  return pinned_json(profile_member(root, reference), required_text(reference, "sha256"));
}

inline binding_admission::Package endpoint_package(const fs::path &root, const Json &reference) {
  const auto directory = profile_member(root, reference);
  return {directory, pinned_json(directory / "manifest.json", required_text(reference, "sha256"))};
}

inline Json endpoint_connector(const Json &rows, const std::string &from, const std::string &to) {
  Json result;
  for (const auto &row : rows.items()) {
    if (!row["effect"].null() || row["from"].text() != from || row["to"].text() != to) continue;
    check(result.null(), "Ambiguous file connector");
    result = row;
  }
  check(!result.null(), "Missing file connector from " + from + " to " + to);
  return result;
}

inline Json verify_endpoint_members(const binding_admission::Package &current,
                                   const binding_admission::Package &archived) {
  auto matched = Json::object();
  for (const auto &[member, pin] : archived.manifest["files"].members()) {
    if (!member.starts_with("original/")) continue;
    const auto compiled = "bundle/" + member.substr(std::string_view("original/").size());
    check(current.pin(compiled) == pin.text() &&
              binding_admission::file_pin(current.root / compiled) == pin.text(),
          "Reviewed endpoint implementation differs: " + compiled);
    if (compiled.starts_with("bundle/headers/"))
      check(!fs::exists(current.root / "bundle/providers" / fs::path(compiled).filename()),
            "A provider header shadows the reviewed shared endpoint");
    matched.set(compiled, pin);
  }
  check(matched.size(), "Missing reviewed endpoint implementation members");
  return matched;
}

inline Json reviewed_file_reader(const binding_admission::Package &current, const Json &task,
                                 const Json &connector, const Json &profile, const fs::path &root) {
  const auto ref = profile["reader_stage"];
  const auto stage = endpoint_package(root, ref);
  const auto record = binding_admission::qualified_binding(
      current, stage, connector, required_text(profile, "qualification_parent_sha256"),
      required_text(current.manifest, "baseline_sha256"));
  auto proof = input_record_claim::verify_fixture(
      task, stage, required_text(ref, "sha256"), record, profile_json(root, profile["reader_claim"]));
  proof.set("raw", connector);
  proof.set("implementation_members", verify_endpoint_members(current, stage));
  return proof;
}
inline Json reviewed_writer_replay(const fs::path &root, const Json &writer, const Json &replay,
                                   const binding_admission::Package &stage) {
  fields_only(replay, {"decision", "emission", "contracts"});
  auto member = [&](const char *key) {
    return profile_json(root, replay[key]);
  };
  const auto decision = member("decision"), emission = member("emission")["providers"];
  const auto rows = member("contracts")["providers"];
  const auto id = required_text(writer, "id");
  const auto face = stage.json("contract.json")["interface"];
  check(writer["from"].text() == "strings" && writer["to"].text() == "out:application/json" &&
            writer["call"].text() == face["callable"].text() &&
            writer["to"].text() == face["structural_output"].text(),
        "Writer replay must use the retained JSON text overload");
  check(canonical(binding_admission::exact_row(rows, "id", id)) == canonical(writer) &&
            emission.is_array() && emission.size() == 1 && emission.at(0)["status"].text() == "complete",
        "Missing or crossed ordinary writer replay binding");
  const auto steps = emission.at(0)["plan"]["steps"];
  check(steps.is_array() && steps.size(), "Writer replay has no emitted steps");
  const auto sink = steps.at(steps.size() - 1), attempts = decision["writer_attempts"];
  check(sink["provider"].text() == id && sink["from"].text() == writer["from"].text() &&
            sink["to"].text() == writer["to"].text() && attempts.is_array() && attempts.size() == 1 &&
            canonical(attempts.at(0)["steps"]) == canonical(steps) &&
            attempts.at(0)["status"].text() == "complete" && decision["status"].text() == "built" &&
            sha256(required_text(emission.at(0), "source")) == decision["source_sha256"].text() &&
            decision["public_output_digests"].is_array() && decision["public_output_digests"].size(),
        "Writer replay does not prove a successful ordinary text sink");
  (void)stage.pin("original/headers/" + required_text(writer, "header"));
  return binding_admission::object({
      {"kind", Json::string("ordinary_writer_replay")}, {"raw", writer},
      {"binding_sha256", Json::string(digest(writer))},
      {"binary_sha256", Json::string(required_text(decision, "executable_sha256"))},
      {"public_observations", Json::number(decision["public_output_digests"].size())},
      {"evidence", replay}});
}

inline Json reviewed_file_writer(const binding_admission::Package &current, const Json &rows,
                                 const Json &task, const Json &profile,
                                 const fs::path &root) {
  const auto from = required_text(task["output"], "port");
  const auto to = "out:" + required_text(task, "output_type");
  const auto writer_row = endpoint_connector(rows, from, to);
  check(writer_row["destination_first"].flag(), "Expected a destination-first output endpoint");
  const auto writer_stage = endpoint_package(root, profile["writer_stage"]);
  // Both archived endpoints came from the same reviewed scoped qualification
  // parent, as established by the existing line-reader authority.
  auto qualification_row = writer_row;
  const auto has_replay = from == "strings" && profile.contains("writer_replay");
  if (has_replay) {
    const auto original = writer_stage.json("contract.json")["interface"];
    qualification_row = {};
    for (const auto &row : rows.items()) {
      if (row["from"].text() != original["structural_input"].text() ||
          row["to"].text() != writer_row["to"].text() ||
          row["header"].text() != writer_row["header"].text() ||
          row["call"].text() != writer_row["call"].text() || !row["destination_first"].flag())
        continue;
      check(qualification_row.null(), "Ambiguous reviewed serializer implementation");
      qualification_row = row;
    }
    check(!qualification_row.null(), "Missing retained serializer implementation");
  }
  auto record = binding_admission::qualified_binding(current, writer_stage, qualification_row,
                                                     required_text(profile, "qualification_parent_sha256"),
                                                     required_text(current.manifest, "baseline_sha256"));
  if (has_replay) {
    const auto implementation = record;
    record = reviewed_writer_replay(root, writer_row, profile["writer_replay"], writer_stage);
    record.set("shared_serializer_implementation", implementation);
  }
  const auto runtime = profile["writer_runtime"];
  fields_only(runtime, {"path", "sha256"});
  check(binding_admission::file_pin(required_text(runtime, "path")) ==
            required_text(runtime, "sha256"),
        "Reviewed writer runtime differs");
  return binding_admission::object({
      {"connector", writer_row["id"]}, {"binding", record}, {"raw", writer_row},
      {"qualification_manifest_sha256", profile["writer_stage"]["sha256"]},
      {"implementation_members", verify_endpoint_members(current, writer_stage)},
      {"runtime", runtime}});
}

inline binding_admission::Package endpoint_package(const Json &reference) {
  fields_only(reference, {"path", "sha256"});
  const auto root = fs::canonical(required_text(reference, "path"));
  return {root, pinned_json(root / "manifest.json", required_text(reference, "sha256"))};
}

inline InputClaimReview endpoint_review(const Json &profile) {
  fields_only(profile, {"schema", "reader_package", "reader_authority", "writer_stage", "writer_runtime",
                        "writer_replay"});
  check(profile["schema"].text() == "unllm.reviewed-file-endpoints/1", "Unsupported endpoint profile");
  const auto authority = profile["reader_authority"];
  fields_only(authority, {"path", "sha256"});
  return input_claim_review(required_text(authority, "path"), required_text(authority, "sha256"));
}

// A historical ordinary replay can establish the text overload of the same
// retained destination-first serializer. Keep its row, source and last step joined.
inline Json reviewed_writer_replay(const Json &writer, const Json &replay,
                                   const binding_admission::Package &stage) {
  fields_only(replay, {"decision", "emission", "contracts"});
  auto member = [&](const char *key) {
    const auto ref = replay[key];
    fields_only(ref, {"path", "sha256"});
    return pinned_json(required_text(ref, "path"), required_text(ref, "sha256"));
  };
  const auto decision = member("decision"), emission = member("emission")["providers"];
  const auto rows = member("contracts")["providers"];
  const auto id = required_text(writer, "id");
  const auto face = stage.json("contract.json")["interface"];
  check(writer["from"].text() == "strings" && writer["to"].text() == "out:application/json" &&
            writer["call"].text() == face["callable"].text() &&
            writer["to"].text() == face["structural_output"].text(),
        "Writer replay must use the retained JSON text overload");
  check(canonical(binding_admission::exact_row(rows, "id", id)) == canonical(writer) &&
            emission.is_array() && emission.size() == 1 && emission.at(0)["status"].text() == "complete",
        "Missing or crossed ordinary writer replay binding");
  const auto steps = emission.at(0)["plan"]["steps"];
  check(steps.is_array() && steps.size(), "Writer replay has no emitted steps");
  const auto sink = steps.at(steps.size() - 1), attempts = decision["writer_attempts"];
  check(sink["provider"].text() == id && sink["from"].text() == writer["from"].text() &&
            sink["to"].text() == writer["to"].text() && attempts.is_array() && attempts.size() == 1 &&
            canonical(attempts.at(0)["steps"]) == canonical(steps) &&
            attempts.at(0)["status"].text() == "complete" && decision["status"].text() == "built" &&
            sha256(required_text(emission.at(0), "source")) == decision["source_sha256"].text() &&
            decision["public_output_digests"].is_array() && decision["public_output_digests"].size(),
        "Writer replay does not prove a successful ordinary text sink");
  (void)stage.pin("original/headers/" + required_text(writer, "header"));
  return binding_admission::object({
      {"kind", Json::string("ordinary_writer_replay")}, {"raw", writer},
      {"binding_sha256", Json::string(digest(writer))},
      {"binary_sha256", Json::string(required_text(decision, "executable_sha256"))},
      {"public_observations", Json::number(decision["public_output_digests"].size())},
      {"evidence", replay}});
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
  auto qualification_row = writer_row;
  const auto has_replay = from == "strings" && profile.contains("writer_replay");
  if (has_replay) {
    const auto original = writer_stage.json("contract.json")["interface"];
    qualification_row = {};
    for (const auto &row : rows.items()) {
      if (row["from"].text() != original["structural_input"].text() ||
          row["to"].text() != writer_row["to"].text() ||
          row["header"].text() != writer_row["header"].text() ||
          row["call"].text() != writer_row["call"].text() || !row["destination_first"].flag())
        continue;
      check(qualification_row.null(), "Ambiguous reviewed serializer implementation");
      qualification_row = row;
    }
    check(!qualification_row.null(), "Missing retained serializer implementation");
  }
  auto record = binding_admission::qualified_binding(current, writer_stage, qualification_row, qualification_parent,
                                                     required_text(current.manifest, "baseline_sha256"));
  if (has_replay) {
    const auto implementation = record;
    record = reviewed_writer_replay(writer_row, profile["writer_replay"], writer_stage);
    record.set("shared_serializer_implementation", implementation);
  }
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

inline bool reviewed_endpoint_generation(const binding_admission::Package &current) {
  const auto layout = current.manifest["status"].text();
  if (layout == "local additive staged review") return true;
  const auto view = current.manifest["interfaces"]["regular_release_candidate"];
  if (layout != "local staged review" ||
      view["version"].text() != "unllm.regular-release-origin/1" ||
      view["origin"].text() != "evidence/regular-release/origin.json" ||
      view["decision"].text() != "evidence/regular-release/decision.json") return false;

  const auto origin = current.json(view["origin"].text());
  const auto decision_pin = current.pin(view["decision"].text());
  const auto decision = current.json(view["decision"].text());
  const auto source_pin = current.pin("evidence/regular-release/source-manifest.json");
  const auto source = current.json("evidence/regular-release/source-manifest.json");
  if (origin["schema"].text() != view["version"].text() ||
      origin["decision_sha256"].text() != decision_pin ||
      view["decision_sha256"].text() != decision_pin ||
      decision["schema"].text() != "unllm.evaluator-regular-release-candidate-decision/1" ||
      decision["decision"].text() != "approved" || canonical(decision["production_activation"]) != "false" ||
      canonical(origin["production_activation"]) != "false" ||
      canonical(decision["scope_extensions"]) != "[]" || canonical(origin["scope_extensions"]) != "[]" ||
      canonical(decision["source_catalog"]) != canonical(origin["source"]) ||
      origin["source"]["sha256"].text() != source_pin || source["status"].text() != "local additive staged review" ||
      canonical(source["baseline_sha256"]) != canonical(current.manifest["baseline_sha256"]) ||
      canonical(source["bundle_sha256"]) != canonical(current.manifest["bundle_sha256"])) return false;
  for (const auto &[file, pin] : source["files"].members())
    if (current.pin(file) != pin.text()) return false;
  return true;
}

inline Json reviewed_lf_file_reader(const binding_admission::Package &current,
                                    const Json &rows, const Json &task, const Json &profile) {
  const auto reader_review = endpoint_review(profile);
  check(reviewed_endpoint_generation(current) &&
            (task["input"]["access"].text() == "read_only" ||
             (!task["input"].contains("access") && !lf_record_size_guard(task["input"]).null())),
        "Reviewed endpoint transfer requires an authenticated stage and read-only input");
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

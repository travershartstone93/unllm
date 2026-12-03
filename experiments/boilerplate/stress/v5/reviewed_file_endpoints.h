#pragma once

#include "framing_claim.h"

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

} // namespace v5

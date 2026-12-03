#pragma once

#include "binding_qualification.h"
#include "capability_gap.h"
#include "harness_diagnostics.h"
#include "unllm/symbolic/gui_target.h"

#include <cstdlib>

namespace v5 {
inline constexpr char verified_file_batch[] = "verified-gap-batch";

inline Json checked_file_refusal(const fs::path &job, const std::string &pin, const Json &task,
                                 const Json &identity, const Json &answer) {
  auto artifacts = Json::object();
  const auto saved_decision = Json::parse(diagnostic_artifact(job, "decision.json", artifacts));
  const auto gap = Json::parse(diagnostic_artifact(job, "gap.json", artifacts));
  check(canonical(answer) == canonical(saved_decision) &&
            canonical(gap) == canonical(capability_gap(identity, answer, required_text(answer, "status"))),
        relational_row_task(task) ? "Saved relational gap differs from pinned lookup replay" :
                                    "Saved file gap differs from pinned lookup replay");
  auto checked = check_semantic_refusal(task, pin, 2, saved_decision, gap, {});
  checked.set("artifacts", artifacts);
  return checked;
}

inline bool file_gap_export_requested() {
  const auto *module = std::getenv("UNLLM_BEHAVIOUR_DISCOVERY_MODULE");
  return module && *module;
}

inline fs::path file_gap_experiments() {
  const auto *root = std::getenv("UNLLM_BEHAVIOUR_DISCOVERY_EXPERIMENTS");
  check(root && *root, "Set UNLLM_BEHAVIOUR_DISCOVERY_EXPERIMENTS for file gap export or readback");
  return fs::canonical(root);
}

inline Json file_gap_reference(const fs::path &root, const fs::path &file, const std::string &pin) {
  auto relative = file.lexically_relative(root);
  check(!relative.empty() && relative != "." && !relative.is_absolute() && *relative.begin() != "..",
        "File gap evidence is outside the configured experiments root");
  return binding_admission::object({{"path", Json::string(relative.generic_string())},
                                     {"sha256", Json::string(pin)}});
}

inline std::string file_gap_read(const fs::path &file, std::size_t limit = 1024 * 1024) {
  check(fs::is_regular_file(fs::symlink_status(file)) && fs::canonical(file) == file,
        "Missing or redirected file gap evidence: " + file.filename().string());
  return read_file(file, limit);
}

inline Json file_gap_pinned_reference(const fs::path &root, const fs::path &file, const std::string &pin) {
  check(sha256(file_gap_read(file)) == pin, "File gap evidence pin mismatch: " + file.filename().string());
  return file_gap_reference(root, file, pin);
}

struct FileGapExport {
  std::string checked, batch, referral, endpoint_profile;
};

inline FileGapExport file_gap_manifest(const fs::path &job, const fs::path &catalog, const std::string &pin,
                                       const std::string &module, const std::string &task_bytes,
                                       const Json &checked, const fs::path &endpoint_profile,
                                       const std::string &endpoint_pin) {
  using namespace binding_admission;
  check(!module.empty() && module.size() <= 64 &&
            module.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.") == module.npos,
        "Invalid configured gap discovery module");
  const auto root = file_gap_experiments();
  const auto destination = job / verified_file_batch;
  const auto manifest_file = catalog / "manifest.json";
  const auto manifest_bytes = file_gap_read(manifest_file);
  check(sha256(manifest_bytes) == pin, "File gap origin manifest digest mismatch");
  const auto manifest = Json::parse(manifest_bytes);
  const auto view = manifest["interfaces"]["semantic_ports"];
  const auto status = manifest["status"].text();
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            (status == "local staged review" || status == "local additive staged review") &&
            view["version"].text() == "unllm.semantic-ports/1" &&
            view["vocabulary"].text() == "semantic-vocabulary.json",
        "File gap origin lacks its reviewed semantic vocabulary");
  const auto vocabulary_path = catalog / "semantic-vocabulary.json";
  const auto vocabulary_bytes = file_gap_read(vocabulary_path);
  const auto vocabulary_pin = sha256(vocabulary_bytes);
  const auto vocabulary = Json::parse(vocabulary_bytes);
  check(manifest["files"]["semantic-vocabulary.json"].text() == vocabulary_pin &&
            vocabulary["id"].text() == view["version"].text() && vocabulary["roles"].is_object(),
        "File gap origin vocabulary differs from its manifest");
  const auto origin = object({{"manifest", file_gap_reference(root, manifest_file, pin)},
                              {"vocabulary", file_gap_reference(root, vocabulary_path, vocabulary_pin)}});
  const auto artifacts = checked["artifacts"];
  const auto gap = file_gap_pinned_reference(root, job / "gap.json", required_text(artifacts, "gap.json"));
  const auto decision = file_gap_pinned_reference(root, job / "decision.json", required_text(artifacts, "decision.json"));
  const auto task = file_gap_reference(root, destination / "task.json", sha256(task_bytes));
  const auto checked_bytes = canonical(checked) + '\n';
  const auto proof = file_gap_reference(root, destination / "checked.json", sha256(checked_bytes));
  auto exports = Json::array();
  exports.push(object({{"gap", gap}, {"decision", decision}, {"checked", proof}, {"origin", origin}}));
  const auto batch = canonical(object({{"schema", Json::string("unllm.verified-gap-batch/1")},
                                       {"module", Json::string(module)}, {"exports", exports}})) + '\n';
  const auto batch_ref = file_gap_reference(root, destination / "batch.json", sha256(batch));
  const auto profile_bytes = endpoint_profile.empty() ? std::string{} : file_gap_read(endpoint_profile);
  if (!endpoint_profile.empty())
    check(sha256(profile_bytes) == endpoint_pin, "File gap endpoint profile digest mismatch");
  const auto profile = endpoint_profile.empty() ? Json{} :
                       file_gap_reference(root, destination / "endpoint-profile.json", endpoint_pin);
  auto evidence = Json::array();
  for (const auto &reference : {gap, decision, proof, origin["manifest"], origin["vocabulary"], task, profile})
    evidence.push(reference["sha256"]);
  const auto referral = object({
      {"schema", Json::string("unllm.file-gap-referral/1")}, {"status", Json::string("pending_consumer_review")},
      {"evidence_sha256", Json::string(digest(evidence))}, {"batch", batch_ref}, {"task", task},
      {"endpoint_profile", profile}, {"origin", origin}, {"route", checked["diagnosis"]["route"]},
      {"gap_id", checked["gap_id"]}, {"mining_authorized", Json::boolean(false)}});
  return {checked_bytes, batch, canonical(referral) + '\n', profile_bytes};
}

inline void publish_file_gap(const fs::path &job, const std::string &task_bytes, const FileGapExport &files) {
  const auto destination = job / verified_file_batch;
  check(!fs::exists(destination), "File gap batch is already published");
  const auto staging = fresh_gui_directory(job, ".gap-batch");
  try {
    save(staging / "task.json", task_bytes);
    save(staging / "checked.json", files.checked);
    save(staging / "batch.json", files.batch);
    save(staging / "referral.json", files.referral);
    if (!files.endpoint_profile.empty())
      save(staging / "endpoint-profile.json", files.endpoint_profile);
    fs::rename(staging, destination);
  } catch (...) {
    std::error_code ignored;
    fs::remove_all(staging, ignored);
    throw;
  }
}

inline void verify_file_gap(const fs::path &job, const fs::path &catalog, const std::string &pin,
                            const std::string &task_bytes, const Json &checked,
                            const fs::path &endpoint_profile, const std::string &endpoint_pin) {
  const auto directory = job / verified_file_batch;
  check(fs::is_directory(fs::symlink_status(directory)) &&
            fs::canonical(directory) == directory, "Redirected file gap batch directory");
  check(file_gap_export_requested(), "Set UNLLM_BEHAVIOUR_DISCOVERY_MODULE for file gap readback");
  const auto batch = file_gap_read(directory / "batch.json");
  const auto expected = file_gap_manifest(job, catalog, pin, std::getenv("UNLLM_BEHAVIOUR_DISCOVERY_MODULE"),
                                          task_bytes, checked, endpoint_profile, endpoint_pin);
  check(batch == expected.batch && file_gap_read(directory / "checked.json") == expected.checked &&
            file_gap_read(directory / "referral.json") == expected.referral &&
            file_gap_read(directory / "task.json", 64 * 1024) == task_bytes &&
            (expected.endpoint_profile.empty()
                 ? fs::symlink_status(directory / "endpoint-profile.json").type() == fs::file_type::not_found
                 : file_gap_read(directory / "endpoint-profile.json") == expected.endpoint_profile),
        "File gap batch differs from the checked original job");
}
} // namespace v5

#include "dashboard_nvidia_checks.h"
#include "harness_comparison.h"
#include "harness_diagnostics.h"
#include "harness_miner_handoff.h"
#include "harness_rsi.h"
#include "harness_sandbox.h"
#include "harness_status.h"
#include "miner_recovery_inputs.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <sys/utsname.h>

namespace {
using namespace v5;
using Clock = std::chrono::steady_clock;
const fs::path source = fs::canonical(UNLLM_SOURCE_DIR);
const fs::path fixtures = source / "experiments/boilerplate/stress/v5";

struct InputError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct DeviceUnavailable : std::runtime_error {
  using std::runtime_error::runtime_error;
};

enum class Runner { citations, prefix, history, dashboard, linux_dashboard, nvidia_dashboard, nvidia_live, language, generated_sequence,
                    semantic_refusal, typed_wire_refusal, rsi_evidence, rsi_replay, miner_measurement, miner_recovery,
                    miner_projection_delta, miner_batch, h1b_membership, h1b_source_review, h1b_legacy_coverage,
                    h1b_category };

struct Test {
  Json spec;
  std::string id;
  Runner runner;
  int wall_ms, output_bytes;
};

std::string file_sha(const fs::path &path) {
  check(fs::is_regular_file(path), "Expected a readable file: " + path.string());
  return sha256(read_file(path, 64 * 1024 * 1024));
}

std::string pin(const Json &object, const std::string &field) {
  const auto value = required_text(object, field);
  check(value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos,
        "Invalid SHA-256: " + field);
  return value;
}

int positive(const Json &object, const std::string &field, int limit) {
  const auto number = object[field];
  check(number.is_integer() && number.integer() > 0 && number.integer() <= limit,
        "Invalid bounded integer: " + field);
  return static_cast<int>(number.integer());
}

void string_array(const Json &value) {
  check(value.is_array(), "Expected a string array");
  for (const auto &entry : value.items())
    check(entry.is_string() && !entry.text().empty(), "Invalid string array entry");
}

fs::path citation_fixture(const Json &inputs) {
  const auto name = required_text(inputs, "fixture");
  if (name == "goal_citations") return fixtures / "goal_citations.json";
  if (name == "citation_wrong_offset") return fixtures / "harness_citation_failure.json";
  throw Unsupported("Unknown goal citation fixture: " + name);
}

fs::path category_stage(const fs::path &capture, const Json &pins) {
  const auto run = required_text(pins, "run");
  const auto prefix = run.starts_with("v5-qualified-category-stage-") ? "v5-qualified-category-stage-" : "v5-queue-";
  return miner_run(capture, pins, prefix) / "stage/package";
}

fs::path sequence_fixture(const Json &entry) {
  const auto oracle = required_text(entry["oracle"], "id");
  const auto inputs = entry["inputs"];
  if (oracle == "first-occurrence/1" && !inputs.contains("fixture"))
    return fixtures / "harness_sequence_cases.json";
  if (oracle == "ascending-bytewise-multiset/1") {
    const auto name = required_text(inputs, "fixture");
    if (name == "sort_order") return fixtures / "harness_sort_order_cases.json";
    if (name == "sort_multiplicity") return fixtures / "harness_sort_multiplicity_cases.json";
  }
  throw Unsupported("Unsupported sequence fixture and oracle combination");
}

Runner parse_runner(const Json &entry) {
  const auto name = required_text(entry, "runner");
  const auto inputs = entry["inputs"], oracle = entry["oracle"];
  auto expect_oracle = [&](std::string_view id) {
    check(required_text(oracle, "id") == id, "Unsupported oracle for " + name);
  };
  if (name == "main.h1b_membership") {
    expect_oracle("h1b_membership_readback/1");
    fields_only(inputs, {"run", "catalog_sha256", "review_sha256", "active_manifest_sha256"});
    (void)miner_run({}, inputs, "v5-queue-");
    for (const auto *key : {"catalog_sha256", "review_sha256", "active_manifest_sha256"})
      (void)pin(inputs, key);
    return Runner::h1b_membership;
  }
  if (name == "main.h1b_source_review") {
    expect_oracle("h1b_source_review_readback/1");
    fields_only(inputs, {"run", "review_sha256", "discovery_sha256", "git_leads_sha256", "registry"});
    (void)miner_run({}, inputs, "v5-h1b-pending-review-");
    fields_only(inputs["registry"], {"run", "sha256"});
    (void)miner_run({}, inputs["registry"], "v5-h1b-full-inventory-baseline-");
    for (const auto *key : {"review_sha256", "discovery_sha256", "git_leads_sha256"}) (void)pin(inputs, key);
    (void)pin(inputs["registry"], "sha256");
    return Runner::h1b_source_review;
  }
  if (name == "main.h1b_legacy_coverage") {
    expect_oracle("h1b_legacy_coverage/1");
    fields_only(inputs, {"run", "catalog_sha256", "snapshot", "profile_sha256", "ledger_sha256", "summary_sha256",
                         "exact_reviewed_stage"});
    if (inputs.contains("exact_reviewed_stage"))
      check(inputs["exact_reviewed_stage"].is_boolean() && inputs["exact_reviewed_stage"].flag(),
            "Expected an enabled reviewed-stage join");
    (void)category_stage({}, inputs);
    fields_only(inputs["snapshot"], {"run"});
    (void)miner_run({}, inputs["snapshot"], "v5-migration-");
    for (const auto *key : {"catalog_sha256", "profile_sha256", "ledger_sha256", "summary_sha256"}) (void)pin(inputs, key);
    return Runner::h1b_legacy_coverage;
  }
  if (name == "main.h1b_category") {
    expect_oracle("h1b_category_readback/1");
    fields_only(inputs, {"run", "catalog_sha256", "rebuilds"});
    (void)category_stage({}, inputs);
    (void)pin(inputs, "catalog_sha256");
    if (inputs.contains("rebuilds")) {
      fields_only(inputs["rebuilds"], {"clean", "incremental"});
      for (const auto *name : {"clean", "incremental"}) {
        const auto arm = inputs["rebuilds"][name];
        fields_only(arm, {"run", "catalog_sha256"});
        (void)category_stage({}, arm);
        (void)pin(arm, "catalog_sha256");
      }
    }
    return Runner::h1b_category;
  }
  if (name == "main.miner_measurement") {
    expect_oracle("miner_measurement_handoff/1");
    fields_only(inputs, {"catalog_sha256", "fixture_sha256", "source_id", "source_evidence", "provider_id", "binding_id"});
    (void)pin(inputs, "catalog_sha256");
    (void)pin(inputs, "fixture_sha256");
    for (const auto *key : {"source_id", "source_evidence", "provider_id", "binding_id"})
      (void)required_text(inputs, key);
    return Runner::miner_measurement;
  }
  if (name == "main.miner_recovery" || name == "main.miner_batch") {
    const bool batch = name == "main.miner_batch";
    expect_oracle(batch ? "miner_batch_projection_audit/1" : "miner_queue_projection_parity/1");
    if (batch) {
      fields_only(inputs, {"batch", "deduction_tools"});
    } else {
      fields_only(inputs, {"recovery", "recovered", "clean", "fixture_sha256", "deduction_tools"});
      (void)pin(inputs, "fixture_sha256");
      fields_only(inputs["recovery"], {"run", "sha256"});
      (void)miner_run({}, inputs["recovery"], "v5-recovery-");
      (void)pin(inputs["recovery"], "sha256");
    }
    for (const auto &arm : batch ? Args{"batch"} : Args{"recovered", "clean"}) {
      fields_only(inputs[arm], {"run", "queue_sha256", "catalog_sha256"});
      (void)miner_run({}, inputs[arm], "v5-queue-");
      (void)pin(inputs[arm], "queue_sha256");
      (void)pin(inputs[arm], "catalog_sha256");
    }
    const auto tools = inputs["deduction_tools"];
    fields_only(tools, {".deps/bin/souffle", ".deps/native/usr/bin/souffle"});
    (void)pin(tools, ".deps/bin/souffle");
    (void)pin(tools, ".deps/native/usr/bin/souffle");
    return batch ? Runner::miner_batch : Runner::miner_recovery;
  }
  if (name == "main.miner_projection_delta") {
    expect_oracle("miner_projection_delta_parity/1");
    fields_only(inputs, {"parent", "target", "enriched_provider", "enriched_providers", "order", "tools", "mode"});
    for (const auto *arm : {"parent", "target"}) {
      fields_only(inputs[arm], {"run", "catalog_sha256"});
      (void)miner_run({}, inputs[arm], "v5-queue-");
      (void)pin(inputs[arm], "catalog_sha256");
    }
    if (!projection_derives_additions(inputs)) (void)projection_additions(inputs);
    check(inputs["order"].text() == "incremental_first" || inputs["order"].text() == "clean_first", "Invalid projection comparison order");
    const auto tools = inputs["tools"];
    fields_only(tools, {"sqldiff", "tantivy_index", "souffle_launcher", "souffle"});
    for (const auto *tool : {"sqldiff", "tantivy_index", "souffle_launcher", "souffle"}) (void)pin(tools, tool);
    return Runner::miner_projection_delta;
  }
  if (name == "main.rsi_evidence") {
    expect_oracle("causal_rsi_public_receipts/1");
    fields_only(inputs, {"baseline_sha256"});
    (void)pin(inputs, "baseline_sha256");
    check(entry["evidence"]["baseline"].text() == rsi_baseline, "Unsupported RSI evidence baseline");
    return Runner::rsi_evidence;
  }
  if (name == "main.rsi_replay") {
    expect_oracle("causal_rsi_public_replay/1");
    fields_only(inputs, {"baseline_sha256", "libraries", "isolation"});
    (void)pin(inputs, "baseline_sha256");
    const auto libraries = inputs["libraries"], isolation = inputs["isolation"];
    fields_only(libraries, {"libonnxruntime.so.1", "libcvc5.so.1", "libpoly.so.0", "libpolyxx.so.0"});
    for (const auto *file : {"libonnxruntime.so.1", "libcvc5.so.1", "libpoly.so.0", "libpolyxx.so.0"})
      (void)pin(libraries, file);
    fields_only(isolation, {"/usr/bin/bwrap", "/usr/bin/prlimit"});
    (void)pin(isolation, "/usr/bin/bwrap");
    (void)pin(isolation, "/usr/bin/prlimit");
    check(entry["evidence"]["baseline"].text() == rsi_baseline, "Unsupported RSI replay baseline");
    return Runner::rsi_replay;
  }
  if (name == "main.goal_citations") {
    expect_oracle("goal_citation_checks");
    fields_only(inputs, {"fixture", "fixture_sha256"});
    (void)citation_fixture(inputs);
    (void)pin(inputs, "fixture_sha256");
    return Runner::citations;
  }
  if (name == "main.typed_prefix") {
    expect_oracle("h3_configuration_checks");
    fields_only(inputs, {"fixture_sha256", "catalog_sha256"});
    (void)pin(inputs, "fixture_sha256");
    (void)pin(inputs, "catalog_sha256");
    return Runner::prefix;
  }
  if (name == "main.generated_sequence") {
    fields_only(inputs, {"fixture", "fixture_sha256", "catalog_sha256"});
    (void)sequence_fixture(entry);
    (void)pin(inputs, "fixture_sha256");
    (void)pin(inputs, "catalog_sha256");
    return Runner::generated_sequence;
  }
  if (name == "main.sampled_history") {
    expect_oracle("sampled_history_transcripts");
    fields_only(inputs, {"goals_sha256", "oracle_sha256"});
    (void)pin(inputs, "goals_sha256");
    (void)pin(inputs, "oracle_sha256");
    return Runner::history;
  }
  if (name == "main.offscreen_dashboard") {
    expect_oracle("simulated_dashboard_traces");
    fields_only(inputs, {"goal_sha256", "oracle_sha256", "fontconfig_sha256"});
    (void)pin(inputs, "goal_sha256");
    (void)pin(inputs, "oracle_sha256");
    (void)pin(inputs, "fontconfig_sha256");
    return Runner::dashboard;
  }
  if (name == "main.linux_dashboard") {
    expect_oracle("linux_procfs_dashboard_traces");
    fields_only(inputs, {"goal_sha256", "capture_sha256", "fontconfig_sha256"});
    for (const auto *key : {"goal_sha256", "capture_sha256", "fontconfig_sha256"}) (void)pin(inputs, key);
    return Runner::linux_dashboard;
  }
  if (name == "main.nvidia_dashboard" || name == "main.nvidia_live") {
    const bool live = name == "main.nvidia_live";
    expect_oracle(live ? "live_nvidia_dashboard_traces" : "frozen_nvidia_dashboard_traces");
    if (live)
      fields_only(inputs, {"goal_sha256", "oracle_sha256", "capture_sha256", "fontconfig_sha256"});
    else {
      fields_only(inputs, {"goal_sha256", "oracle_sha256", "capture_sha256", "fontconfig_sha256", "query_sha256"});
      (void)pin(inputs, "query_sha256");
    }
    for (const auto *key : {"goal_sha256", "oracle_sha256", "capture_sha256", "fontconfig_sha256"}) (void)pin(inputs, key);
    return live ? Runner::nvidia_live : Runner::nvidia_dashboard;
  }
  if (name == "main.language") {
    expect_oracle("python_host_source_gate");
    fields_only(inputs, {});
    return Runner::language;
  }
  if (name == "main.semantic_refusal") {
    expect_oracle("semantic_gap_checks");
    fields_only(inputs, {"case", "catalog_sha256", "fixture_sha256"});
    (void)required_text(inputs, "case");
    (void)pin(inputs, "catalog_sha256");
    (void)pin(inputs, "fixture_sha256");
    const auto kind = required_text(oracle, "kind");
    check(kind == "no_qualified_provider" || kind == "planning_failed" ||
              kind == "unsupported_semantics" || kind == "clarify", "Unsupported expected diagnostic kind");
    return Runner::semantic_refusal;
  }
  if (name == "main.typed_wire_refusal") {
    expect_oracle("typed_measurement_checks");
    fields_only(inputs, {"catalog_sha256", "goal_sha256", "byte_fixture_sha256",
                         "checksum_fixture_sha256", "runtime_header_sha256"});
    for (const auto *field : {"catalog_sha256", "goal_sha256", "byte_fixture_sha256",
                              "checksum_fixture_sha256", "runtime_header_sha256"})
      (void)pin(inputs, field);
    (void)positive(oracle, "source_line", 1000000);
    return Runner::typed_wire_refusal;
  }
  throw Unsupported("Unknown native runner: " + name);
}

std::vector<Test> registry(const std::string &bytes) {
  const auto document = Json::parse(bytes);
  fields_only(document, {"schema", "tests"});
  check(document["schema"].text() == "unllm.test-registry/1", "Unknown test registry schema");
  const auto entries = document["tests"];
  check(entries.is_array() && entries.size() > 0 && entries.size() <= 16, "Invalid test inventory size");
  std::set<std::string> ids;
  std::vector<Test> tests;
  for (const auto &entry : entries.items()) {
    fields_only(entry, {"id", "revision", "owner", "runner", "suite", "milestones", "obligations",
                        "inputs", "oracle", "budget", "expected", "environment", "evidence"});
    const auto id = required_text(entry, "id");
    check(id.starts_with("main.") && id.size() <= 80 &&
              id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-") == id.npos &&
              ids.insert(id).second, "Invalid or duplicate test identifier");
    (void)positive(entry, "revision", 1000000);
    const auto suite = required_text(entry, "suite");
    const auto runner = parse_runner(entry);
    const bool refusal = runner == Runner::semantic_refusal || runner == Runner::typed_wire_refusal;
    const bool rsi = runner == Runner::rsi_evidence;
    check(entry["owner"].text() == "unllm-upgrade" &&
              entry["environment"].text() == (rsi ? "local_artifact_audit" : "linux_bwrap") &&
              entry["expected"].text() == (refusal ? "expected_refusal" : "pass_verified") &&
              (rsi ? suite == "independent_evidence" : (suite == "development" || suite == "negative_control")),
          "Unsupported test owner, environment, expected outcome or suite");
    string_array(entry["milestones"]);
    string_array(entry["obligations"]);
    if (runner == Runner::semantic_refusal) fields_only(entry["oracle"], {"id", "scope", "kind"});
    else if (runner == Runner::typed_wire_refusal) fields_only(entry["oracle"], {"id", "scope", "source_line"});
    else fields_only(entry["oracle"], {"id", "scope"});
    check(entry["oracle"]["scope"].text() == (rsi ? "independent_public_receipts" : "public_development"),
          "Unsupported oracle scope");
    fields_only(entry["evidence"], {"baseline"});
    (void)required_text(entry["evidence"], "baseline");
    const auto budget = entry["budget"];
    fields_only(budget, {"wall_ms", "max_output_bytes"});
    tests.push_back({entry, id, runner, positive(budget, "wall_ms", runner == Runner::rsi_replay ? 650000 : 180000),
                     positive(budget, "max_output_bytes", 2 * 1024 * 1024)});
  }
  return tests;
}

void verify_file(Json &resolved, const std::string &key, const fs::path &path,
                 const Json &inputs) {
  if (!fs::is_regular_file(path)) throw InputError("Missing pinned input: " + path.string());
  auto actual = file_sha(path);
  resolved.set(key, Json::string(actual));
  if (actual != pin(inputs, key)) throw InputError("Input digest mismatch: " + path.string());
}

void artifact(Json &artifacts, const fs::path &work, const fs::path &relative,
              const Json &expected = {}) {
  const auto actual = file_sha(work / relative);
  if (!expected.null()) check(expected.text() == actual, "Artifact digest mismatch: " + relative.string());
  artifacts.set(relative.string(), Json::string(actual));
}

std::vector<fs::path> verify_capture(const fs::path &capture, const Json &pins, Json &inputs,
                                    const std::string &kind, std::set<std::string> pending) {
  const auto manifest = capture / "SHA256SUMS";
  if (!fs::is_regular_file(fs::symlink_status(manifest))) throw InputError("Invalid " + kind + " capture manifest");
  const auto bytes = read_file(manifest, 4096);
  const auto digest = sha256(bytes);
  inputs.set("capture_sha256", Json::string(digest));
  if (digest != pin(pins, "capture_sha256")) throw InputError(kind + " capture manifest digest mismatch");
  auto members = Json::object();
  std::vector<fs::path> mounts{manifest};
  std::istringstream lines(bytes);
  for (std::string line; std::getline(lines, line);) {
    if (line.size() <= 66 || line.substr(64, 2) != "  " || !pending.erase(line.substr(66)))
      throw InputError(kind + " capture has an unexpected member");
    const auto name = line.substr(66);
    const auto path = capture / name;
    if (!fs::is_regular_file(fs::symlink_status(path)) || sha256(read_file(path, 65536)) != line.substr(0, 64))
      throw InputError(kind + " capture member digest mismatch: " + name);
    mounts.push_back(path);
    members.set(name, Json::string(line.substr(0, 64)));
  }
  if (!pending.empty()) throw InputError("Incomplete " + kind + " capture inventory");
  inputs.set("capture_members", members);
  return mounts;
}

std::vector<fs::path> verify_procfs_capture(const fs::path &capture, const Json &pins, Json &inputs) {
  if (capture.empty()) throw InputError("Linux dashboard requires --fixtures CAPTURE_DIR");
  auto mounts = verify_capture(capture, pins, inputs, "Procfs",
                               {"stat-0", "stat-1", "meminfo", "kernel", "expected-cpu", "expected-memory"});
  const auto memory = Json::parse(read_file(capture / "expected-memory", 65536));
  if (!memory.is_integer() || memory.integer() <= 0) throw InputError("Invalid frozen memory reference");
  inputs.set("frozen_memory_bytes", memory);
  return mounts;
}

std::vector<fs::path> nvidia_devices(const fs::path &capture, Json &inputs) {
  const auto uuid = read_file(capture / "uuid", 128);
  if (uuid.size() != 41 || !uuid.starts_with("GPU-") || uuid.back() != '\n' ||
      !read_file(capture / "raw.csv", 4096).starts_with(uuid.substr(0, 40) + ","))
    throw InputError("Inconsistent NVIDIA capture device identity");
  const auto tool_pin = read_file(capture / "program-sha256", 128);
  if (!fs::is_regular_file("/usr/bin/nvidia-smi")) throw DeviceUnavailable("NVIDIA query tool is unavailable");
  const auto actual = file_sha("/usr/bin/nvidia-smi");
  inputs.set("nvidia_tool_sha256", Json::string(actual));
  if (tool_pin != actual + "\n") throw InputError("Installed NVIDIA tool differs from the capture");
  const fs::path inventory = "/proc/driver/nvidia/gpus";
  const fs::path control = "/dev/nvidiactl";
  if (!fs::is_directory(inventory) || !fs::is_character_file(fs::symlink_status(control)))
    throw DeviceUnavailable("NVIDIA kernel inventory or control node is unavailable");
  fs::path selected;
  // NVML indices may differ from the kernel's device minors. Resolve the
  // operator-selected UUID against the corresponding kernel information.
  for (const auto &entry : fs::directory_iterator(inventory)) {
    const auto info = entry.path() / "information";
    if (!fs::is_regular_file(info)) continue;
    std::istringstream lines(read_file(info, 4096));
    std::string found;
    int minor = -1;
    for (std::string line; std::getline(lines, line);) {
      if (line.starts_with("GPU UUID:")) std::istringstream(line.substr(9)) >> found;
      if (line.starts_with("Device Minor:")) {
        std::istringstream value(line.substr(13));
        std::string extra;
        if (!(value >> minor) || value >> extra) minor = -1;
      }
    }
    if (found + "\n" != uuid || minor < 0) continue;
    if (!selected.empty()) throw DeviceUnavailable("NVIDIA kernel inventory has an ambiguous device identity");
    selected = "/dev/nvidia" + std::to_string(minor);
  }
  if (selected.empty() || !fs::is_character_file(fs::symlink_status(selected)))
    throw DeviceUnavailable("The captured NVIDIA device is unavailable");
  inputs.set("nvidia_device_node", Json::string(selected.string()));
  inputs.set("nvidia_device_uuid_sha256", Json::string(sha256(uuid.substr(0, 40))));
  return {control, selected};
}

Args prepare(const Test &test, const fs::path &bin, const fs::path &work,
             const fs::path &package, Json &inputs, const fs::path &capture = {}) {
  const auto pins = test.spec["inputs"];
  switch (test.runner) {
  case Runner::h1b_membership: {
    const auto root = miner_run(capture, pins, "v5-queue-");
    return {bin / "v5-h1b-membership-check", root / "stage/package", pin(pins, "catalog_sha256"),
            root / "qualified-review.json", pin(pins, "review_sha256"),
            required_text(inputs, "active_bundle_path"), pin(pins, "active_manifest_sha256"), work / "trial"};
  }
  case Runner::h1b_source_review: {
    const auto review = miner_run(capture, pins, "v5-h1b-pending-review-") / "review";
    const auto registry = miner_run(capture, pins["registry"], "v5-h1b-full-inventory-baseline-") / "registry.json";
    return {bin / "v5-h1b-source-review-check", review, pin(pins, "review_sha256"), pin(pins, "discovery_sha256"),
            pin(pins, "git_leads_sha256"), registry, pin(pins["registry"], "sha256"), work / "trial"};
  }
  case Runner::h1b_legacy_coverage: {
    const auto stage = category_stage(capture, pins);
    const auto snapshot = miner_run(capture, pins["snapshot"], "v5-migration-") / "snapshot";
    Args command{bin / "v5-h1b-legacy-coverage", capture / "unllm", fixtures / "h1b_legacy_sources.json",
                 pin(pins, "profile_sha256"), stage / "manifest.json", pin(pins, "catalog_sha256"),
                 snapshot / "ledger.sqlite", pin(pins, "ledger_sha256"), snapshot / "summary.json", pin(pins, "summary_sha256")};
    if (pins["exact_reviewed_stage"].flag()) command.push_back("--reviewed-stage");
    return command;
  }
  case Runner::h1b_category: {
    const auto stage = category_stage(capture, pins);
    Args command{bin / "v5-h1b-category-check", stage, pin(pins, "catalog_sha256"), work / "trial"};
    if (pins.contains("rebuilds")) {
      for (const auto *name : {"clean", "incremental"}) {
        const auto arm = pins["rebuilds"][name];
        command.insert(command.end(), {category_stage(capture, arm), pin(arm, "catalog_sha256")});
      }
    }
    return command;
  }
  case Runner::miner_batch:
    save(work / "batch-inputs.json", canonical(pins));
    return {bin / "v5-miner-recovery-check", capture, work / "batch-inputs.json", "--batch", work / "trial"};
  case Runner::miner_projection_delta:
    save(work / "projection-inputs.json", canonical(pins));
    return {bin / "v5-miner-projection-delta", capture, work / "projection-inputs.json", work / "trial"};
  case Runner::miner_recovery: {
    const auto path = fixtures / "hash_transfer.json";
    verify_file(inputs, "fixture_sha256", path, pins);
    save(work / "recovery-inputs.json", canonical(pins));
    return {bin / "v5-miner-recovery-check", capture, work / "recovery-inputs.json", path, work / "trial"};
  }
  case Runner::miner_measurement: {
    if (package.empty()) throw InputError(test.id + " requires --package");
    const auto path = fixtures / "hash_transfer.json";
    verify_file(inputs, "fixture_sha256", path, pins);
    try {
      inputs.set("miner_handoff", check_miner_handoff(package, pins, Json::parse(read_file(path))));
    } catch (const ResourceLimit &) {
      throw;
    } catch (const std::exception &error) {
      throw InputError(error.what());
    }
    return {bin / "v5-measurement-transfer", package, pin(pins, "catalog_sha256"), path, work / "trial", "projected"};
  }
  case Runner::citations: {
    const auto path = citation_fixture(pins);
    verify_file(inputs, "fixture_sha256", path, pins);
    inputs.set("citation_binary_sha256", Json::string(file_sha(bin / "v5-goal-citations")));
    return {bin / "v5-goal-citation-checks", bin / "v5-goal-citations", path};
  }
  case Runner::prefix:
  case Runner::generated_sequence:
  case Runner::typed_wire_refusal:
  case Runner::semantic_refusal: {
    if (package.empty()) throw InputError(test.id + " requires --package");
    verify_file(inputs, "catalog_sha256", package / "manifest.json", pins);
    inputs.set("provider_planner_sha256", Json::string(file_sha(bin / "brick-provider-plan")));
    inputs.set("logic_worker_sha256", Json::string(file_sha(bin / "unllm_logic_worker")));
    const auto catalog = required_text(inputs, "catalog_sha256");
    if (test.runner == Runner::generated_sequence) {
      const auto fixture = sequence_fixture(test.spec);
      verify_file(inputs, "fixture_sha256", fixture, pins);
      return {bin / "v5-sequence-verify", "--generated", package, catalog, fixture,
              pin(pins, "fixture_sha256"), work / "trial"};
    }
    if (test.runner == Runner::prefix) {
      verify_file(inputs, "fixture_sha256", fixtures / "h3_configuration_cases.json", pins);
      return {bin / "v5-assembly-trial", "--configuration-trial", package, catalog, work / "trial"};
    }
    if (test.runner == Runner::typed_wire_refusal) {
      verify_file(inputs, "goal_sha256", fixtures / "h3_assembly_goal.json", pins);
      verify_file(inputs, "byte_fixture_sha256", fixtures / "measurement_cases.json", pins);
      verify_file(inputs, "checksum_fixture_sha256", fixtures / "hash_transfer.json", pins);
      verify_file(inputs, "runtime_header_sha256", fixtures / "measurement_values.hpp", pins);
      return {bin / "v5-assembly-trial", "--typed-trial", package, catalog, work / "trial"};
    }
    const auto path = fixtures / "harness_semantic_cases.json";
    verify_file(inputs, "fixture_sha256", path, pins);
    const auto document = Json::parse(read_file(path));
    const auto task = document["tasks"][required_text(pins, "case")];
    if (document["protocol"].text() != "unllm.semantic-diagnostic-development/1" ||
        !task.is_object() || test.spec["obligations"].dump() != task["admission"]["obligation_ids"].dump())
      throw InputError("Unknown semantic diagnostic case or obligation mismatch");
    const auto bytes = canonical(task);
    save(work / "task.json", bytes);
    inputs.set("task_sha256", Json::string(sha256(bytes)));
    return {bin / "v5-semantic-build", "build", package, catalog, work / "task.json", work / "trial"};
  }
  case Runner::history:
    verify_file(inputs, "oracle_sha256", fixtures / "monitor/oracle.json", pins);
    verify_file(inputs, "goals_sha256", fixtures / "monitor/goals.json", pins);
    return {bin / "v5-monitor-trial", pin(pins, "oracle_sha256"), work / "trial"};
  case Runner::dashboard:
    verify_file(inputs, "goal_sha256", fixtures / "monitor/dashboard-goal.json", pins);
    verify_file(inputs, "oracle_sha256", fixtures / "monitor/dashboard-oracle.json", pins);
    verify_file(inputs, "fontconfig_sha256", fixtures / "monitor/offscreen-fonts.conf", pins);
    return {bin / "v5-dashboard-trial", pin(pins, "oracle_sha256"), work / "trial"};
  case Runner::linux_dashboard:
    verify_file(inputs, "goal_sha256", fixtures / "monitor/linux-dashboard-goal.json", pins);
    verify_file(inputs, "fontconfig_sha256", fixtures / "monitor/offscreen-fonts.conf", pins);
    return {bin / "v5-dashboard-trial", "--linux-trial", pin(pins, "goal_sha256"), capture,
            pin(pins, "capture_sha256"), work / "trial"};
  case Runner::nvidia_dashboard:
  case Runner::nvidia_live: {
    const bool live = test.runner == Runner::nvidia_live;
    verify_file(inputs, "goal_sha256", fixtures / "monitor/nvidia-dashboard-goal.json", pins);
    verify_file(inputs, "oracle_sha256", fixtures / "monitor/nvidia-dashboard-oracle.json", pins);
    verify_file(inputs, "fontconfig_sha256", fixtures / "monitor/offscreen-fonts.conf", pins);
    if (!live) verify_file(inputs, "query_sha256", fixtures / "monitor/nvidia-dashboard-query-double.cpp", pins);
    return {bin / "v5-dashboard-trial", live ? "--nvidia-live" : "--nvidia-trial", pin(pins, "goal_sha256"),
            pin(pins, "oracle_sha256"), capture, pin(pins, "capture_sha256"), work / "trial"};
  }
  case Runner::language:
    return {bin / "unllm-language-check", "source", source};
  case Runner::rsi_evidence:
  case Runner::rsi_replay:
    throw Unsupported("RSI has its own archive preflight and sandbox");
  }
  throw Unsupported("Unavailable runner");
}

std::string git_read(const Args &args) {
  Args command{"/usr/bin/env", "-i", "PATH=/usr/bin", "LC_ALL=C", "/usr/bin/git", "-C", source};
  command.insert(command.end(), args.begin(), args.end());
  const auto result = Process(command, {}, 2 * 1024 * 1024).finish(after_ms(10000));
  check(result.exit_code == 0, "Cannot read selection base or checkout changes: " + result.err);
  return result.out;
}

std::set<fs::path> changed_paths(const std::string &base) {
  std::set<fs::path> paths;
  auto insert = [&](const std::string &output) {
    for (std::size_t start = 0; start < output.size();) {
      const auto end = output.find('\0', start);
      check(end != output.npos && end > start, "Invalid Git change record");
      paths.insert(source / output.substr(start, end - start));
      start = end + 1;
    }
  };
  insert(git_read({"diff", "--no-ext-diff", "--no-textconv", "--no-renames", "--ignore-submodules=none",
                   "--name-only", "-z", base, "--"}));
  insert(git_read({"ls-files", "--others", "--exclude-standard", "-z"}));
  return paths;
}

Json select_changes(const std::string &base, const std::vector<Test> &tests,
                    const fs::path &bin, const fs::path &package, std::set<std::string> &selected) {
  check(base.size() == 40 && base.find_first_not_of("0123456789abcdef") == base.npos &&
            git_read({"rev-parse", "--verify", base + "^{commit}"}) == base + "\n",
        "Selection requires a full Git commit ID");
  const auto registry_path = fixtures / "harness_registry.json";
  const auto baseline = git_read({"show", base + ":" + registry_path.lexically_relative(source).string()});
  const auto prior = registry(baseline);
  const auto changed = changed_paths(base);
  auto changes = Json::array(), unknown = Json::array();
  // Every run scans the current source policy. Registry rows are compared separately below.
  const std::set<fs::path> mapped{source / "AGENTS.md", registry_path, fixtures / "goal_citations.json",
      fixtures / "harness_citation_failure.json", fixtures / "h3_configuration_cases.json",
      fixtures / "monitor/goals.json", fixtures / "monitor/oracle.json"};
  for (const auto &path : changed) {
    const auto relative = Json::string(path.lexically_relative(source).string());
    changes.push(relative);
    if (!mapped.contains(path)) unknown.push(relative);
  }

  bool roster_changed = prior.size() != tests.size();
  std::map<std::string, std::string> reasons;
  for (const auto &test : tests) {
    const auto before = std::find_if(prior.begin(), prior.end(), [&](const Test &row) { return row.id == test.id; });
    if (before == prior.end() || before->runner != test.runner) roster_changed = true;
    if (test.runner == Runner::language || test.spec["suite"].text() == "negative_control") {
      reasons[test.id] = "always_run";
    } else if (before == prior.end() || canonical(test.spec) != canonical(before->spec)) {
      reasons[test.id] = "registry_entry_changed";
    } else if ((test.runner == Runner::citations && changed.contains(citation_fixture(test.spec["inputs"]))) ||
               (test.runner == Runner::prefix && changed.contains(fixtures / "h3_configuration_cases.json")) ||
               (test.runner == Runner::history && (changed.contains(fixtures / "monitor/goals.json") ||
                                                   changed.contains(fixtures / "monitor/oracle.json")))) {
      reasons[test.id] = "direct_fixture_changed";
    } else if (test.runner == Runner::citations || test.runner == Runner::prefix || test.runner == Runner::history) {
      try {
        auto inputs = Json::object();
        const auto command = prepare(test, bin, {}, package, inputs);
        check(fs::is_regular_file(command.front()), "Missing native runner");
      } catch (const std::exception &) {
        reasons[test.id] = "input_preflight_failed";
      }
    } else {
      roster_changed = true;
    }
  }

  const bool full = roster_changed || unknown.size() != 0;
  auto cases = Json::object();
  for (const auto &test : tests) {
    if (full) reasons[test.id] = "full_suite_fallback";
    const auto reason = reasons.find(test.id);
    if (reason != reasons.end()) selected.insert(test.id);
    cases.set(test.id, Json::string(reason == reasons.end() ? "not_selected" : reason->second));
  }
  check(!selected.empty(), "Change selection requires a registered smoke test");
  auto report = Json::object();
  report.set("scope", Json::string("development_checkout_changes"));
  report.set("base_commit", Json::string(base));
  report.set("base_registry_sha256", Json::string(sha256(baseline)));
  report.set("changed_paths", changes);
  report.set("unmapped_paths", unknown);
  report.set("roster_changed", Json::boolean(roster_changed));
  report.set("full_suite_fallback", Json::boolean(full));
  report.set("cases", cases);
  return report;
}

Json read_dashboard_build(const fs::path &work, const fs::path &dir, const Json &goal, Json &artifacts) {
  const auto manifest = Json::parse(diagnostic_artifact(work, dir / "manifest.json", artifacts));
  const auto construction = Json::parse(diagnostic_artifact(work, dir / "construction.json", artifacts));
  const auto sources = manifest["sources"];
  check(manifest["goal_sha256"].text() == digest(goal) &&
            manifest["construction_sha256"].text() == digest(construction) &&
            canonical(construction["goal"]) == canonical(goal) && sources.is_object(),
        "Unbound dashboard build manifest");
  (void)pin(manifest, "program_sha256");
  artifact(artifacts, work, dir / "program", manifest["program_sha256"]);
  Args expected{"core.cpp", "core.h", "dashboard.cpp", "dashboard.h", "main.cpp"};
  if (goal["schema"].text() == "unllm.nvidia-dashboard-goal/1")
    expected.insert(expected.end(), {"linux_metrics.cpp", "linux_metrics.h", "nvidia_dashboard.cpp",
                                     "nvidia_dashboard.h", "nvidia_temperature.cpp", "nvidia_temperature.h"});
  else if (goal["schema"].text() == "unllm.linux-dashboard-goal/1")
    expected.insert(expected.end(), {"linux_dashboard.cpp", "linux_dashboard.h", "linux_metrics.cpp", "linux_metrics.h"});
  else
    expected.push_back("dashboard_simulation.cpp");
  check(sources.size() == expected.size(), "Unexpected dashboard build source inventory");
  for (const auto &name : expected) {
    (void)pin(sources, name);
    artifact(artifacts, work, dir / name, sources[name]);
  }
  return manifest;
}

Json verify_dashboard(const fs::path &work, const Json &inputs, const Json &result, Json &artifacts) {
  check(result["schema"].text() == "unllm.simulated-dashboard-trial/1" &&
            result["goal_sha256"].text() == inputs["goal_sha256"].text() &&
            result["oracle_sha256"].text() == inputs["oracle_sha256"].text(),
        "Incomplete or stale dashboard receipt");
  const auto goal = Json::parse(read_file(fixtures / "monitor/dashboard-goal.json"));
  const auto oracle = Json::parse(read_file(fixtures / "monitor/dashboard-oracle.json"));
  const auto cases = oracle["cases"], checks = result["checks"], mutants = result["mutants"];
  check(cases.is_array() && cases.size() == 2 && checks.is_object() && checks.size() == cases.size() &&
            mutants.is_object() && mutants.size() == 5, "Incomplete dashboard traces or mutant inventory");

  auto read_json = [&](const fs::path &path) { return Json::parse(diagnostic_artifact(work, path, artifacts)); };
  auto traces = Json::object();
  auto verify_arm = [&](const fs::path &dir, std::string_view defect, const Json &program_pin) {
    const auto manifest = read_dashboard_build(work, dir, goal, artifacts);
    check(manifest["schema"].text() == "unllm.simulated-dashboard-build/1" &&
              manifest["defect"].text() == defect &&
              manifest["program_sha256"].text() == program_pin.text(), "Unbound simulated dashboard build");
    if (defect.empty())
      check(canonical(manifest) == canonical(result["build"]), "Dashboard build differs from trial receipt");
    auto witnesses = Json::array();
    for (const auto &row : cases.items()) {
      const auto name = required_text(row, "name");
      check(name == "separate-series-and-close" || name == "close-before-first-tick", "Unknown offscreen trace");
      const auto case_dir = dir / "checks" / name;
      check(canonical(read_json(case_dir / "input.json")) == canonical(row["input"]),
            "Dashboard input differs from the pinned trace: " + name);
      const auto actual = read_json(case_dir / "output/observed.json");
      const bool matched = canonical(actual) == canonical(row["expected"]);
      if (!matched) witnesses.push(Json::string(name));
      if (defect.empty()) {
        check(matched && checks[name].is_boolean() && checks[name].flag(), "Failed offscreen dashboard trace: " + name);
        auto observation = Json::object();
        observation.set("timer_callbacks", Json::number(actual["ticks"].size()));
        observation.set("units", actual["units"]);
        observation.set("graph_ink", actual["graph_ink"]);
        observation.set("closed", actual["closed"]);
        traces.set(name, observation);
      }
    }
    return witnesses;
  };

  (void)verify_arm("trial/dashboard", "", result["build"]["program_sha256"]);
  check(traces.size() == cases.size(), "Duplicate offscreen dashboard trace");
  auto detected = Json::object();
  for (const auto *name : {"wrong-series", "wrong-memory-unit", "drop-memory-display-update",
                           "admit-invalid-memory", "leave-timer-running"}) {
    const auto mutant = mutants[name];
    const auto witnesses = verify_arm(fs::path("trial/mutants") / name, name, mutant["program_sha256"]);
    check(witnesses.size() > 0 && canonical(witnesses) == canonical(mutant["witnesses"]),
          "Dashboard mutant witness differs from the trial receipt: " + std::string(name));
    detected.set(name, witnesses);
  }
  auto observed = Json::object();
  observed.set("platform", Json::string("qt_offscreen"));
  observed.set("qt_widgets", Json::string(required_text(result, "qt_widgets")));
  observed.set("traces", traces);
  observed.set("mutant_witnesses", detected);
  observed.set("application_delivered", Json::boolean(false));
  return observed;
}

Json verify_linux_dashboard(const fs::path &work, const Json &inputs, const Json &result, Json &artifacts) {
  const auto probes = result["probes"];
  check(result["schema"].text() == "unllm.linux-dashboard-trial/1" &&
            result["goal_sha256"].text() == inputs["goal_sha256"].text() &&
            result["capture_sha256"].text() == inputs["capture_sha256"].text() &&
            probes.is_object() && probes.size() == 3, "Incomplete or stale Linux dashboard receipt");
  const auto goal = Json::parse(read_file(fixtures / "monitor/linux-dashboard-goal.json"));
  const auto build = read_dashboard_build(work, "trial/dashboard", goal, artifacts);
  check(build["schema"].text() == "unllm.linux-dashboard-build/1" &&
            canonical(build) == canonical(result["build"]), "Unbound Linux dashboard build");
  const auto config = admit_dashboard(goal, DashboardTarget::procfs);
  auto checked = Json::object();
  for (const auto &name : {"live", "frozen", "missing_memory"}) {
    const std::string_view arm(name);
    const auto dir = fs::path("trial") / (arm == "missing_memory" ? "missing-memory" : name);
    const auto actual = Json::parse(diagnostic_artifact(work, dir / "observed.json", artifacts));
    const auto summary = check_linux(actual, config, arm == "live", arm == "frozen" ? inputs["frozen_memory_bytes"] : Json{});
    check(canonical(summary) == canonical(probes[name]), "Linux dashboard probe receipt differs from raw trace");
    checked.set(name, summary);
  }
  auto observed = Json::object();
  observed.set("platform", Json::string("qt_offscreen"));
  observed.set("qt_widgets", Json::string(required_text(result, "qt_widgets")));
  observed.set("procfs_probes", checked);
  observed.set("application_delivered", Json::boolean(false));
  return observed;
}

Json verify_nvidia_dashboard(const fs::path &work, const Json &inputs, const Json &result,
                             Json &artifacts, bool live) {
  check(result["schema"].text() == (live ? "unllm.nvidia-dashboard-live-trial/1" : "unllm.nvidia-dashboard-trial/1") &&
            result["oracle_sha256"].text() == inputs["oracle_sha256"].text(), "Unbound NVIDIA dashboard receipt");
  const auto goal = Json::parse(read_file(fixtures / "monitor/nvidia-dashboard-goal.json"));
  const auto oracle = Json::parse(read_file(fixtures / "monitor/nvidia-dashboard-oracle.json"));
  const auto config = admit_dashboard(goal, DashboardTarget::nvidia);
  const auto build = read_dashboard_build(work, "trial/dashboard", goal, artifacts);
  check(build["schema"].text() == "unllm.nvidia-dashboard-build/1" &&
            canonical(build) == canonical(result["build"]), "Unbound NVIDIA dashboard build");
  auto read_trace = [&](const fs::path &dir) {
    return Json::parse(diagnostic_artifact(work, dir / "observed.json", artifacts));
  };
  auto observed = Json::object();
  observed.set("platform", Json::string("qt_offscreen"));
  observed.set("application_delivered", Json::boolean(false));
  if (live) {
    const auto query = diagnostic_artifact(work, "trial/device-probe.stdout", artifacts);
    artifact(artifacts, work, "trial/device-probe.stderr");
    const auto delimiter = query.find(',');
    check(delimiter == 40 && sha256(query.substr(0, delimiter)) == inputs["nvidia_device_uuid_sha256"].text(),
          "Live NVIDIA tool reported a different device");
    auto verdict = check_nvidia(read_trace("trial/live"), oracle, config, GpuProbe::live, {});
    verdict.set("capture_sha256", inputs["capture_sha256"]);
    const auto receipt = Json::parse(diagnostic_artifact(work, "trial/live/receipt.json", artifacts));
    check(result["goal_sha256"].text() == inputs["goal_sha256"].text() &&
              canonical(receipt) == canonical(verdict) && canonical(result["live"]) == canonical(verdict),
          "Live NVIDIA summary differs from the raw trace");
    observed.set("hardware_availability", Json::string("available"));
    observed.set("probe", verdict);
    return observed;
  }

  const auto probes = result["probes"], mutants = result["mutants"], memory = inputs["frozen_memory_bytes"];
  check(result["procfs_capture_sha256"].text() == inputs["capture_sha256"].text() &&
            result["query_source_sha256"].text() == inputs["query_sha256"].text() &&
            probes.is_object() && probes.size() == 3 && mutants.is_object() && mutants.size() == 2,
        "Incomplete frozen NVIDIA evidence");
  (void)pin(result, "query_program_sha256");
  artifact(artifacts, work, "trial/query-double/query.cpp", result["query_source_sha256"]);
  artifact(artifacts, work, "trial/query-double/nvidia-smi", result["query_program_sha256"]);
  for (const auto &[name, mode] : {std::pair{"sequence", GpuProbe::sequence},
                                 std::pair{"unselected", GpuProbe::unselected}, std::pair{"cancel", GpuProbe::cancel}}) {
    const auto dir = fs::path("trial") / name;
    const auto verdict = check_nvidia(read_trace(dir), oracle, config, mode, memory);
    check(canonical(verdict) == canonical(probes[name]), "Frozen NVIDIA summary differs from raw trace");
  }
  const fs::path cancel = "trial/cancel";
  check(diagnostic_artifact(work, cancel / "child-started", artifacts) == "ready\n" &&
            diagnostic_artifact(work, cancel / "temperature-count", artifacts) == "1\n" &&
            !fs::exists(work / cancel / "child-completed") &&
            !fs::exists(work / "trial/unselected/temperature-count"), "Frozen NVIDIA query lifecycle markers changed");
  for (const auto &[name, mode] : {std::pair{"dropped-gpu-display", GpuProbe::sequence},
                                 std::pair{"abandoned-gpu-query", GpuProbe::cancel}}) {
    const auto dir = fs::path("trial/mutants") / name;
    const auto manifest = read_dashboard_build(work, dir, goal, artifacts);
    check(manifest["defect"].text() == name && manifest["program_sha256"].text() == mutants[name]["program_sha256"].text(),
          "Unbound NVIDIA mutant build");
    const auto trace = read_trace(dir / "witness");
    std::string failure;
    try {
      (void)check_nvidia(trace, oracle, config, mode, memory);
    } catch (const std::runtime_error &error) {
      failure = error.what();
    }
    const std::string_view expected = mode == GpuProbe::cancel ? "Shutdown did not clear gpu_busy_after_close"
                                                              : "GPU graph and status diverged at completion 1";
    check(failure == expected && failure == mutants[name]["failure"].text(), "NVIDIA mutant witness differs from raw trace");
  }
  observed.set("probes", probes);
  observed.set("mutants", mutants);
  return observed;
}

Json verify(const Test &test, const fs::path &work, const Json &inputs,
            const ProcessResult &process, Json &artifacts) {
  auto observed = Json::object();
  if (test.runner == Runner::language) return observed;
  if (test.runner == Runner::citations) {
    const auto result = Json::parse(process.out);
    const auto protocol = Json::parse(read_file(citation_fixture(test.spec["inputs"])));
    const auto cases = protocol["cases"];
    check(result.is_object() && result.size() == cases.size() && cases.size() > 0,
          "Incomplete citation verdict");
    for (const auto &row : cases.items())
      check(result.contains(required_text(row, "name")), "Missing citation verdict");
    observed.set("cases", Json::number(cases.size()));
    return observed;
  }

  if (test.runner == Runner::miner_measurement) {
    const auto bytes = read_file(fixtures / "hash_transfer.json", 64 * 1024);
    check(sha256(bytes) == inputs["fixture_sha256"].text(), "Main transfer fixture changed after preflight");
    return verify_miner_transfer(work, inputs, Json::parse(bytes), artifacts);
  }

  const fs::path receipt = "trial/receipt.json";
  const auto result = Json::parse(read_file(work / receipt));
  if (test.runner == Runner::h1b_membership) {
    const auto pins = test.spec["inputs"];
    check(result["schema"].text() == "unllm.h1b-membership-readback/1" &&
              result["candidate_sha256"].text() == pins["catalog_sha256"].text() &&
              result["review_sha256"].text() == pins["review_sha256"].text() &&
              result["active_manifest_sha256"].text() == pins["active_manifest_sha256"].text() &&
              result["active_rows"].integer() == static_cast<int64_t>(result["active_dispositions"].size()),
          "Incomplete or unbound H1b membership receipt");
    observed = result;
  } else if (test.runner == Runner::h1b_source_review) {
    const auto pins = test.spec["inputs"];
    check(result["schema"].text() == "unllm.h1b-source-review-readback/1" &&
              result["review_sha256"].text() == pins["review_sha256"].text() &&
              result["discovery_sha256"].text() == pins["discovery_sha256"].text() &&
              result["independent_qualifications"].is_integer() && result["independent_qualifications"].integer() == 0,
          "Incomplete or unbound H1b source review receipt");
    observed = result;
  } else if (test.runner == Runner::h1b_legacy_coverage) {
    const auto pins = test.spec["inputs"];
    const auto profile = Json::parse(read_file(fixtures / "h1b_legacy_sources.json"));
    check(result["schema"].text() == "unllm.h1b-legacy-coverage/1" &&
              result["candidate_sha256"].text() == pins["catalog_sha256"].text() &&
              result["ledger_sha256"].text() == pins["ledger_sha256"].text() &&
              result["summary_sha256"].text() == pins["summary_sha256"].text() &&
              result["profile_sha256"].text() == pins["profile_sha256"].text() &&
              result["packages"].size() == profile["sources"].size() && !result["states"].members().empty(),
          "Incomplete or unbound H1b legacy coverage receipt");
    std::map<std::string, int> states;
    for (size_t i = 0; i < profile["sources"].size(); ++i) {
      const auto package = result["packages"].at(i);
      check(package["path"].text() == profile["sources"].at(i)["path"].text() && package["checks"].size() > 0,
            "Missing supported legacy location in receipt");
      for (const auto &row : package["checks"].items()) ++states[required_text(row, "state")];
    }
    check(states.size() == result["states"].size(), "Unexpected legacy coverage totals");
    for (const auto &[state, count] : states)
      check(result["states"][state].integer() == count, "Incorrect legacy coverage total");
    const auto reviewed = result["reviewed_stage"];
    if (pins["exact_reviewed_stage"].flag()) {
      check(reviewed["schema"].text() == "unllm.h1b-reviewed-stage-join/1" &&
            reviewed["entries"].is_array() && reviewed["entries"].size() > 0 &&
            reviewed["unexpected_links"].is_array() && reviewed["matches"].is_boolean(),
            "Incomplete reviewed-stage join receipt");
      std::set<Args> identities;
      std::map<std::string, size_t> joined;
      for (const auto &row : reviewed["entries"].items()) {
        check(identities.insert({required_text(row, "kind"), required_text(row, "id")}).second &&
              row["occurrences"].is_integer(), "Invalid reviewed-stage identity");
        const auto state = required_text(row, "state");
        if (state == "linked")
          check(row["occurrences"].integer() == 1 &&
                pin(row, "expected_contract_sha256") == pin(row, "ledger_contract_sha256") &&
                required_text(row, "source_view") == required_text(row, "ledger_source_view"),
                "Scope differs on a linked occurrence");
        ++joined[state];
      }
      check(reviewed["states"].size() == joined.size(), "Unexpected reviewed-stage counts");
      for (const auto &[state, count] : joined)
        check(reviewed["states"][state].integer() == static_cast<int64_t>(count), "Incorrect reviewed-stage count");
      const bool matched = joined["linked"] == identities.size() && reviewed["unexpected_links"].size() == 0;
      check(reviewed["matches"].flag() == matched && (process.exit_code == 0) == matched,
            "Incorrect reviewed-stage join verdict");
    } else {
      check(reviewed.null(), "Unexpected reviewed-stage join");
    }
    observed = result;
  } else if (test.runner == Runner::h1b_category) {
    const auto comparisons = result["comparisons"];
    fields_only(comparisons, {"family_capabilities", "family_classes", "compatibility_categories", "compatibility_facets",
                              "binding_categories", "binding_facets", "binding_keys", "compatibility_lookup", "exact_lookup",
                              "category_interface", "retained_family_capabilities", "retained_family_classes", "family_binding_totals"});
    check(result["schema"].text() == "unllm.h1b-category-readback/1" &&
              result["candidate_sha256"].text() == test.spec["inputs"]["catalog_sha256"].text() &&
              result["passed"].is_boolean() && result["passed"].flag() == (process.exit_code == 0) &&
              result["unqualified_lookup_hits"].is_integer() && result["category_interface_present"].is_boolean() &&
              comparisons.size() == (result["category_interface_present"].flag() ? 13u : 10u),
          "Incomplete or unbound H1b category receipt");
    const auto discovery = result["discovery"];
    check(discovery["matches"].is_boolean(), "Missing live category discovery verdict");
    const auto classes = discovery["classes"];
    if (!classes.null()) {
      fields_only(classes, {"typed_identities", "direct_memberships", "exact_memberships", "exact_alias_memberships"});
      for (const auto *name : {"typed_identities", "direct_memberships", "exact_memberships", "exact_alias_memberships"})
        check(classes[name].is_array(), "Incomplete typed class readback");
    }
    bool passed = result["unqualified_lookup_hits"].integer() == 0 && discovery["matches"].flag();
    for (const auto &[_, comparison] : comparisons.members()) {
      const auto missing = comparison["missing"], unexpected = comparison["unexpected"], duplicates = comparison["duplicates"];
      check(missing.is_array() && unexpected.is_array() && duplicates.is_array() &&
                comparison["matches"].is_boolean() &&
                comparison["matches"].flag() == (missing.size() == 0 && unexpected.size() == 0 && duplicates.size() == 0),
            "Incorrect H1b category comparison summary");
      passed = passed && comparison["matches"].flag();
    }
    const auto rebuilds = test.spec["inputs"]["rebuilds"], comparison = result["rebuild_comparison"];
    if (test.spec["inputs"].contains("rebuilds")) {
      check(comparison["candidate"]["catalog_sha256"].text() == test.spec["inputs"]["catalog_sha256"].text() &&
            comparison["tantivy_release"].text() == "0.26.2", "Unbound replay baseline");
      bool equivalent = true, strict = true;
      for (const auto *name : {"clean", "incremental"}) {
        const auto arm = comparison[name];
        check(arm["catalog_sha256"].text() == rebuilds[name]["catalog_sha256"].text() &&
              arm["equivalent"].is_boolean(), "Unbound replay arm");
        if (arm["equivalent"].flag()) {
          check(arm["verified_payloads_match"].flag() &&
                arm["live_observation_sha256"].text() == digest(discovery) &&
                arm["managed_sha256"].is_string() && arm["mapped_managed_sha256"].is_string(),
                "Incomplete equivalent replay evidence");
          for (const auto *relation : {"CategoryAncestor.csv", "CategoryMembership.csv"})
            artifact(artifacts, work, fs::path("trial") / name / "deduced" / relation);
          if (!classes.null())
            for (const auto *relation : {"ClassCategoryMembership.csv", "ClassCategoryAlias.csv"})
              artifact(artifacts, work, fs::path("trial") / name / "deduced" / relation);
        } else {
          (void)required_text(arm, "mismatch");
        }
        equivalent = equivalent && arm["equivalent"].flag();
        strict = strict && arm["strict_segment_id_only"].flag();
      }
      check(comparison["equivalent"].is_boolean() && comparison["equivalent"].flag() == equivalent &&
            comparison["strict_segment_id_only"].is_boolean() && comparison["strict_segment_id_only"].flag() == strict,
            "Incorrect category rebuild verdict");
      passed = passed && equivalent;
    } else {
      check(comparison.null(), "Unexpected category rebuild verdict");
    }
    check(passed == result["passed"].flag(), "Incorrect H1b category verdict");
    if (discovery.contains("exact_memberships"))
      for (const auto *name : {"CategoryAncestor.csv", "CategoryMembership.csv"})
        artifact(artifacts, work, fs::path("trial/deduced") / name);
    if (!classes.null())
      for (const auto *name : {"ClassCategoryMembership.csv", "ClassCategoryAlias.csv"})
        artifact(artifacts, work, fs::path("trial/deduced") / name);
    observed = result;
  } else if (test.runner == Runner::miner_batch) {
    const auto pins = test.spec["inputs"]["batch"];
    check(result["schema"].text() == "unllm.miner-batch-projection-audit/1" &&
              result["catalog_sha256"].text() == pins["catalog_sha256"].text() &&
              static_cast<int64_t>(result["bindings"].size()) == result["row_bindings"].integer() + result["library_classes"].integer() &&
              result["bindings"].size() == result["tantivy"].size(), "Incomplete or unbound miner batch receipt");
    artifact(artifacts, work, "batch-inputs.json");
    for (const auto *relation : {"Observed", "ObservedEvent", "TestedMethod", "TestedTransform", "MeasuredOutput"})
      artifact(artifacts, work, fs::path("trial/deduced") / (std::string(relation) + ".csv"));
    observed = result;
  } else if (test.runner == Runner::miner_projection_delta) {
    const auto pins = test.spec["inputs"];
    if (projection_derives_additions(pins)) {
      const auto delta = result["implementation_additions"];
      const auto providers = result["providers"];
      check(delta.is_object() && providers.is_object() && providers.size() > 0 &&
                delta["new_bindings"].size() == providers.size() &&
                delta["parent_bundle_sha256"].text() != delta["target_bundle_sha256"].text(),
            "Missing derived implementation additions");
      for (const auto &[id, capability] : providers.members())
        check(delta["new_bindings"][id]["binding"]["brick"].text() == id &&
                  delta["new_bindings"][id]["binding"]["effect"].text() == capability.text(),
              "Derived implementation receipt differs from provider inventory");
    } else if (pins.contains("enriched_providers")) {
      const auto requested = projection_additions(pins);
      const auto providers = result["providers"];
      check(providers.is_object() && providers.size() == requested.size(), "Wrong projected enrichment count");
      for (const auto &provider : requested) (void)required_text(providers, provider);
    } else {
      check(result["provider"].text() == pins["enriched_provider"].text(), "Wrong projected enrichment provider");
    }
    check(result["schema"].text() == "unllm.miner-projection-delta/1" &&
              result["parent_sha256"].text() == pins["parent"]["catalog_sha256"].text() &&
              result["target_sha256"].text() == pins["target"]["catalog_sha256"].text() &&
              result["order"].text() == pins["order"].text() && result["duplicate_changesets_refused"].flag(),
          "Unbound miner projection delta receipt");
    for (const auto *arm : {"incremental", "clean"}) {
      const fs::path rel = fs::path("trial") / arm / "observations.json";
      check(canonical(Json::parse(read_file(work / rel))) == canonical(result["observations"]), "Projection arm changed after verification");
      artifact(artifacts, work, rel);
    }
    const auto logical = result["observations"]["souffle"];
    const auto deduction = result["souffle"];
    const auto controls = deduction["controls"];
    const auto stale = required_text(controls, "stale_output");
    check(deduction["engine_sha256"].text() == pins["tools"]["souffle"].text() &&
              deduction["launcher_sha256"].text() == pins["tools"]["souffle_launcher"].text() &&
              logical.contains(stale),
          "Unbound Datalog projection evidence");
    for (const auto &[arm, evidence] : std::map<std::string, Json>{
             {"clean", deduction["clean"]}, {"incremental", deduction["incremental"]},
             {"unchanged", controls["unchanged"]}, {"stale_repair", controls["stale_repair"]}}) {
      auto executed = Json::array();
      const auto rel = fs::path("trial") / arm;
      check(evidence["relations"].size() == logical.size(), "Wrong Datalog output inventory");
      for (const auto &[name, rows] : logical.members()) {
        (void)rows;
        const auto item = evidence["relations"][name];
        const auto action = item["action"].text();
        check(arm == "incremental" ? (action == "reused" || action == "recomputed") :
                  action == (arm == "clean" || (arm == "stale_repair" && name == stale) ? "recomputed" : "reused"),
              "Unexpected Datalog recomputation: " + arm + "/" + name);
        check(fs::path(name).filename() == name && fs::path(name).has_relative_path(), "Invalid Datalog output name");
        artifact(artifacts, work, rel / "deduced" / (name + ".csv"),
                 Json::string(pin(item, "output_sha256")));
        if (action == "recomputed") executed.push(Json::string(name));
      }
      check(canonical(executed) == canonical(evidence["executed_outputs"]) &&
                evidence["souffle_launches"].integer() == (executed.size() ? 1 : 0),
            "Datalog launch receipt conflicts with executed outputs");
      if (executed.size())
        artifact(artifacts, work, rel / "executed.dl", Json::string(pin(evidence, "executed_rules_sha256")));
      else
        check(!fs::exists(work / rel / "executed.dl"), "No-work Datalog replay produced a rule program");
    }
    const auto rejected = controls["stale_repair"]["relations"][stale];
    check(rejected["reason"].text() == "cached_output_digest_mismatch" &&
              rejected["rejected_cache_sha256"].text() != rejected["output_sha256"].text(),
          "Missing stale Datalog output control");
    artifact(artifacts, work, fs::path("trial/stale-cache") / (stale + ".csv"),
             Json::string(pin(rejected, "rejected_cache_sha256")));
    artifact(artifacts, work, "projection-inputs.json");
    artifact(artifacts, work, "trial/incremental/changesets.json");
    observed = result;
  } else if (test.runner == Runner::miner_recovery) {
    const auto pins = test.spec["inputs"];
    check(result["schema"].text() == "unllm.miner-recovery-comparison/1" &&
              result["recovery_sha256"].text() == pins["recovery"]["sha256"].text() &&
              result["recovered_catalog_sha256"].text() == pins["recovered"]["catalog_sha256"].text() &&
              result["clean_catalog_sha256"].text() == pins["clean"]["catalog_sha256"].text(), "Unbound paired miner receipt");
    for (const auto *arm : {"recovered", "clean"}) {
      const fs::path dir = fs::path("trial") / arm;
      check(canonical(Json::parse(read_file(work / dir / "observed.json"))) == canonical(result["matched_observations"]),
            "Miner arm observations differ from the paired receipt");
      artifact(artifacts, work, dir / "observed.json");
      artifact(artifacts, work, dir / "transfer/summary.json");
      artifact(artifacts, work, dir / "transfer/0/build/decision.json");
    }
    artifact(artifacts, work, "recovery-inputs.json");
    observed = result;
  } else if (test.runner == Runner::dashboard) {
    observed = verify_dashboard(work, inputs, result, artifacts);
  } else if (test.runner == Runner::linux_dashboard) {
    observed = verify_linux_dashboard(work, inputs, result, artifacts);
  } else if (test.runner == Runner::nvidia_dashboard || test.runner == Runner::nvidia_live) {
    observed = verify_nvidia_dashboard(work, inputs, result, artifacts, test.runner == Runner::nvidia_live);
  } else if (test.runner == Runner::generated_sequence) {
    check(result["schema"].text() == "unllm.sequence-generation-receipt/1" &&
              result["catalog_sha256"].text() == inputs["catalog_sha256"].text() &&
              result["fixture_sha256"].text() == inputs["fixture_sha256"].text(),
          "Incomplete or stale sequence verification receipt");
    const auto checks = result["checks"], configuration = result["configuration"],
               witness = result["minimal_counterexample"];
    check(canonical(configuration) == canonical(Json::parse(read_file(sequence_fixture(test.spec)))),
          "Sequence receipt configuration differs from the registered fixture");
    const auto generated = positive(configuration, "count", 64);
    check(checks.is_array() && checks.size() == static_cast<std::size_t>(generated + 6) &&
              result["reference_passed"].integer() == static_cast<int64_t>(checks.size()) &&
              result["mutant_mismatches"].integer() > 0 && witness["matched"].is_boolean() &&
              !witness["matched"].flag(), "Missing sequence or mutation checks");
    artifact(artifacts, work, "trial/inputs.json", result["inputs_sha256"]);
    for (const std::string name : {"reference", "mutant"}) {
      (void)pin(result["binaries"], name);
      artifact(artifacts, work, fs::path("trial") / name / "program", result["binaries"][name]);
    }
    observed.set("seed", configuration["seed"]);
    observed.set("file_checks", result["reference_passed"]);
    observed.set("mutant_mismatches", result["mutant_mismatches"]);
    observed.set("minimal_counterexample", witness);
    observed.set("application_delivered", Json::boolean(false));
    if (configuration["oracle"].text() == "ascending-bytewise-multiset/1") {
      unsigned order = 0, multiplicity = 0;
      for (const auto &pair : checks.items()) {
        const auto reference = pair["reference"], mutant = pair["mutant"];
        check(reference["order_matches"].flag() && reference["multiplicity_matches"].flag() &&
                  mutant["order_matches"].is_boolean() && mutant["multiplicity_matches"].is_boolean(),
              "Incomplete sorting property verdict");
        order += !mutant["order_matches"].flag();
        multiplicity += !mutant["multiplicity_matches"].flag();
      }
      const auto mutation = required_text(configuration, "mutation");
      check(result["mutant"].text() == mutation &&
                ((mutation == "descending_order" && order > 0 && multiplicity == 0) ||
                 (mutation == "drop_duplicates" && order == 0 && multiplicity > 0)) &&
                result["mutant_mismatches"].integer() == order + multiplicity,
            "Sorting mutant did not isolate its registered property");
      observed.set("order_mismatches", Json::number(order));
      observed.set("multiplicity_mismatches", Json::number(multiplicity));
    }
  } else if (test.runner == Runner::prefix) {
    check(result["schema"].text() == "unllm.typed-configuration-trial/1" &&
              result["catalog_sha256"].text() == inputs["catalog_sha256"].text() &&
              result["fixture_sha256"].text() == inputs["fixture_sha256"].text() &&
              result["valid"].size() == 2 && result["rejected"].size() == 3,
          "Incomplete or stale typed configuration receipt");
    for (const auto *name : {"empty", "literal"}) {
      const auto valid = result["valid"][name];
      check(valid["checks"].size() == 5, "Missing typed configuration checks");
      (void)pin(valid, "binary_sha256");
      artifact(artifacts, work, fs::path("trial") / name / "project/program", valid["binary_sha256"]);
    }
    observed.set("file_checks", Json::number(10));
    observed.set("expected_refusals", Json::number(3));
  } else {
    check(result["schema"].text() == "unllm.sampled-history-trial/1" &&
              result["oracle_sha256"].text() == inputs["oracle_sha256"].text() &&
              result["goal_bundle_sha256"].text() == inputs["goals_sha256"].text() &&
              result["passed"].is_integer() && result["passed"].integer() == 6 &&
              result["programs"].size() == 2 && result["mutants"].size() == 6,
          "Incomplete or stale sampled-history receipt");
    for (const auto *name : {"single_slot", "three_slots"}) {
      const auto program = result["programs"][name];
      check(program["checks"].size() == 3, "Missing sampled-history checks");
      for (const auto &[id, verdict] : program["checks"].members())
        check(verdict["matched"].is_boolean() && verdict["matched"].flag(), "Failed transcript: " + id);
      (void)pin(program, "program_sha256");
      artifact(artifacts, work, fs::path("trial") / name / "program", program["program_sha256"]);
    }
    for (const auto *name : {"repeat-slot", "shift-phase", "evict-newest", "allow-over-range", "ignore-regression", "ignore-stop"}) {
      const auto mutant = result["mutants"][name];
      check(mutant["witnesses"].is_array() && mutant["witnesses"].size(), "Missing mutant witness");
      (void)pin(mutant, "program_sha256");
      artifact(artifacts, work, fs::path("trial/mutants") / name / "program", mutant["program_sha256"]);
    }
    observed.set("transcripts", Json::number(6));
    observed.set("mutants_rejected", Json::number(6));
  }
  artifact(artifacts, work, receipt);
  return observed;
}

Json verify_refusal(const fs::path &work, const Json &inputs, int exit_code,
                    Json &artifacts) {
  auto read_artifact = [&](const fs::path &relative) {
    return Json::parse(diagnostic_artifact(work, relative, artifacts));
  };
  const auto task = read_artifact("task.json");
  const auto decision = read_artifact("trial/decision.json");
  const auto gap = read_artifact("trial/gap.json");
  Json plan;
  if (fs::exists(work / "trial/emission.json")) plan = read_artifact("trial/emission.json");
  for (const auto *file : {"program", "main.cpp", "component.hpp"})
    check(!fs::exists(work / "trial" / file), "Refusal produced build artifact: " + std::string(file));
  check(artifacts["task.json"].text() == inputs["task_sha256"].text(), "Native runner changed the task input");
  return check_semantic_refusal(task, required_text(inputs, "catalog_sha256"), exit_code, decision, gap, plan);
}

Json run_test(const Test &test, const fs::path &bin, const fs::path &work,
              const fs::path &selected_package, const fs::path &capture) {
  if (test.runner == Runner::rsi_evidence || test.runner == Runner::rsi_replay)
    return run_rsi(test.spec, source, capture, work, selected_package, test.wall_ms, test.output_bytes);
  const auto start = Clock::now();
  auto result = Json::object(), inputs = Json::object(), artifacts = Json::object();
  std::string status = "infrastructure_error", failure = "runner_unavailable", detail;
  Json exit;
  try {
    check(fs::create_directory(work), "Test directory already exists");
    const bool uses_package = test.runner == Runner::prefix || test.runner == Runner::generated_sequence ||
                              test.runner == Runner::semantic_refusal ||
                              test.runner == Runner::typed_wire_refusal || test.runner == Runner::miner_measurement;
    const auto package = uses_package ? selected_package : fs::path{};
    std::vector<fs::path> mounts, devices;
    if (test.runner == Runner::h1b_membership) {
      if (capture.empty() || !selected_package.empty()) throw InputError("H1b membership requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      const auto root = miner_run(capture, pins, "v5-queue-");
      const auto staged = root / "stage/package", review = root / "qualified-review.json";
      std::error_code ec;
      if (fs::canonical(staged, ec) != staged || ec || fs::canonical(review, ec) != review || ec)
        throw InputError("Missing or redirected H1b stage or review");
      const auto active = fs::canonical(capture / "unllm/boilerplate/active");
      verify_file(inputs, "catalog_sha256", staged / "manifest.json", pins);
      verify_file(inputs, "review_sha256", review, pins);
      verify_file(inputs, "active_manifest_sha256", active / "SHA256SUMS", pins);
      inputs.set("active_bundle_path", Json::string(active.string()));
      mounts.insert(mounts.end(), {staged, review, active});
    }
    if (test.runner == Runner::h1b_source_review) {
      if (capture.empty() || !selected_package.empty()) throw InputError("H1b source review requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      const auto review = miner_run(capture, pins, "v5-h1b-pending-review-") / "review";
      const auto registry = miner_run(capture, pins["registry"], "v5-h1b-full-inventory-baseline-") / "registry.json";
      std::error_code ec;
      if (fs::canonical(review, ec) != review || ec || fs::canonical(registry, ec) != registry || ec)
        throw InputError("Missing or redirected H1b review or frozen registry");
      verify_file(inputs, "review_sha256", review / "manifest.json", pins);
      verify_file(inputs, "discovery_sha256", review / "discovery.json", pins);
      verify_file(inputs, "git_leads_sha256", review / "git-leads.tsv", pins);
      auto source_registry = Json::object();
      verify_file(source_registry, "sha256", registry, pins["registry"]);
      inputs.set("registry", source_registry);
      mounts.insert(mounts.end(), {review, registry});
    }
    if (test.runner == Runner::h1b_legacy_coverage) {
      if (capture.empty() || !selected_package.empty()) throw InputError("H1b legacy coverage requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      const auto stage = category_stage(capture, pins);
      const auto snapshot = miner_run(capture, pins["snapshot"], "v5-migration-") / "snapshot";
      const auto profile = fixtures / "h1b_legacy_sources.json";
      verify_file(inputs, "profile_sha256", profile, pins);
      for (const auto &[field, file] :
           std::initializer_list<std::pair<const char *, fs::path>>{
               {"catalog_sha256", stage / "manifest.json"}, {"ledger_sha256", snapshot / "ledger.sqlite"},
               {"summary_sha256", snapshot / "summary.json"}}) {
        check(fs::canonical(file) == file, "Missing or redirected legacy coverage input");
        verify_file(inputs, field, file, pins);
        mounts.push_back(file);
      }
      if (pins["exact_reviewed_stage"].flag()) mounts.push_back(stage);
      const auto corpus = capture / "unllm";
      std::set<fs::path> legacy_sources{corpus / "boilerplate-sources"};
      for (const auto &row : Json::parse(read_file(profile))["sources"].items()) {
        const auto path = corpus / required_text(row, "path");
        const auto resolved = fs::canonical(path);
        check(resolved.string().starts_with(corpus.string() + "/") &&
                  (path == resolved || path == corpus / "boilerplate/active"), "Unsupported legacy mount");
        if (path != resolved) inputs.set("active_bundle_path", Json::string(resolved.string()));
        legacy_sources.insert(resolved);
      }
      mounts.insert(mounts.end(), legacy_sources.begin(), legacy_sources.end());
    }
    if (test.runner == Runner::h1b_category) {
      if (capture.empty() || !selected_package.empty()) throw InputError("H1b category requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      const auto stage = category_stage(capture, pins);
      check(fs::canonical(stage) == stage && fs::canonical(stage / "manifest.json") == stage / "manifest.json",
            "Missing or redirected H1b category stage");
      verify_file(inputs, "catalog_sha256", stage / "manifest.json", pins);
      mounts.push_back(stage);
      if (pins.contains("rebuilds")) {
        auto resolved = Json::object();
        for (const auto *name : {"clean", "incremental"}) {
          const auto arm = pins["rebuilds"][name];
          const auto rebuilt = category_stage(capture, arm);
          check(fs::canonical(rebuilt) == rebuilt && fs::canonical(rebuilt / "manifest.json") == rebuilt / "manifest.json",
                "Missing or redirected H1b category rebuild");
          auto arm_input = Json::object();
          verify_file(arm_input, "catalog_sha256", rebuilt / "manifest.json", arm);
          resolved.set(name, arm_input);
          mounts.push_back(rebuilt);
        }
        inputs.set("rebuilds", resolved);
      }
    }
    if (test.runner == Runner::miner_projection_delta) {
      if (capture.empty() || !selected_package.empty()) throw InputError("Miner projection delta requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      for (const auto *arm : {"parent", "target"}) {
        const auto root = miner_run(capture, pins[arm], "v5-queue-") / "stage/package";
        std::error_code ec;
        if (fs::canonical(root, ec) != root || ec) throw InputError("Missing or redirected projection snapshot");
        auto resolved = Json::object();
        verify_file(resolved, "catalog_sha256", root / "manifest.json", pins[arm]);
        inputs.set(arm, resolved);
        mounts.push_back(root);
      }
    }
    if (test.runner == Runner::miner_recovery || test.runner == Runner::miner_batch) {
      if (capture.empty() || !selected_package.empty()) throw InputError("Miner archive check requires --fixtures CORPUS_MOUNT");
      const auto pins = test.spec["inputs"];
      const bool batch = test.runner == Runner::miner_batch;
      std::error_code ec;
      if (!batch) {
        const auto receipt = miner_run(capture, pins["recovery"], "v5-recovery-") / "recovery.json";
        if (fs::canonical(receipt, ec) != receipt || ec) throw InputError("Missing or redirected miner recovery receipt");
        verify_file(inputs, "sha256", receipt, pins["recovery"]);
        mounts.push_back(receipt);
      }
      for (const auto &arm : batch ? Args{"batch"} : Args{"recovered", "clean"}) {
        const auto root = miner_run(capture, pins[arm], "v5-queue-");
        if (fs::canonical(root, ec) != root || ec) throw InputError("Missing or redirected miner queue");
        auto resolved = Json::object();
        verify_file(resolved, "queue_sha256", root / "queue.sqlite", pins[arm]);
        verify_file(resolved, "catalog_sha256", root / "stage/package/manifest.json", pins[arm]);
        inputs.set(arm, resolved);
        mounts.push_back(root);
      }
    }
    if (test.runner == Runner::linux_dashboard || test.runner == Runner::nvidia_dashboard)
      mounts = verify_procfs_capture(capture, test.spec["inputs"], inputs);
    if (test.runner == Runner::nvidia_live) {
      if (capture.empty()) throw InputError("Live NVIDIA dashboard requires --fixtures CAPTURE_DIR");
      mounts = verify_capture(capture, test.spec["inputs"], inputs, "NVIDIA",
                             {"uuid", "raw.csv", "expected-millicelsius", "version", "program-sha256"});
      devices = nvidia_devices(capture, inputs);
      mounts.push_back("/sys");
    }
    const auto command = prepare(test, bin, work, package, inputs, capture);
    inputs.set("runner_binary_sha256", Json::string(file_sha(command.front())));
    const auto argv = harness_sandbox(command, source, bin, work, package, mounts, devices);
    auto invocation = Json::array();
    for (const auto &arg : argv) invocation.push(Json::string(arg));
    result.set("argv", invocation);
    auto process = Process(argv, {}, test.output_bytes).finish(start + std::chrono::milliseconds(test.wall_ms));
    exit = Json::number(process.exit_code);
    save(work / "stdout", process.out);
    save(work / "stderr", process.err);
    artifact(artifacts, work, "stdout");
    artifact(artifacts, work, "stderr");
    auto record_refusal = [&](const Json &observed, bool matches) {
      result.set("observations", observed);
      status = matches ? "expected_refusal" : "verification_failure";
      failure = matches ? "" : "diagnostic_mismatch";
    };
    if (test.runner == Runner::typed_wire_refusal && process.exit_code == 0) {
      status = "verification_failure";
      failure = "invalid_diagnostic_evidence";
      const auto observed = check_typed_compile_refusal(work, inputs, artifacts);
      record_refusal(observed, observed["source_map"]["line"].integer() == test.spec["oracle"]["source_line"].integer());
    } else if (test.runner == Runner::semantic_refusal) {
      if (process.exit_code == 0) {
        status = "verification_failure";
        failure = "unexpected_success";
      } else if (fs::is_regular_file(work / "trial/decision.json") && fs::is_regular_file(work / "trial/gap.json")) {
        status = "verification_failure";
        failure = "invalid_diagnostic_evidence";
        const auto observed = verify_refusal(work, inputs, process.exit_code, artifacts);
        record_refusal(observed, observed["diagnosis"]["kind"].text() == test.spec["oracle"]["kind"].text());
      } else {
        failure = "diagnostic_evidence_unavailable";
      }
    } else if (test.runner == Runner::nvidia_live && process.exit_code == 77) {
      artifact(artifacts, work, "trial/device-probe.stdout");
      artifact(artifacts, work, "trial/device-probe.stderr");
      status = "environment_unavailable";
      failure = "nvidia_device_unavailable";
      detail = "The selected NVIDIA device did not answer the sandboxed query";
    } else if (test.runner == Runner::h1b_category && process.exit_code == 3) {
      failure = "invalid_runner_receipt";
      result.set("observations", verify(test, work, inputs, process, artifacts));
      status = "verification_failure";
      failure = "catalog_category_mismatch";
    } else if (test.runner == Runner::h1b_legacy_coverage && test.spec["inputs"]["exact_reviewed_stage"].flag() &&
               process.exit_code == 3) {
      failure = "invalid_runner_receipt";
      result.set("observations", verify(test, work, inputs, process, artifacts));
      status = "verification_failure";
      failure = "catalog_migration_ledger_mismatch";
    } else if (process.exit_code == 0) {
      failure = "invalid_runner_receipt";
      result.set("observations", verify(test, work, inputs, process, artifacts));
      status = "pass_verified";
      failure.clear();
    } else if (test.runner == Runner::generated_sequence && process.exit_code == 3) {
      status = "verification_failure";
      failure = "sequence_oracle_mismatch";
      artifact(artifacts, work, "trial/receipt.json");
    } else if (test.runner == Runner::citations && process.exit_code == 3) {
      status = "verification_failure";
      failure = "oracle_mismatch";
    } else if (test.runner == Runner::language && process.exit_code == 1 &&
               process.err.ends_with(" language-policy violations\n")) {
      status = "policy_violation";
      failure = "python_host_source";
    } else {
      failure = process.exit_code >= 128 ? "child_signal_or_exit" : "runner_failure_unlocalized";
    }
  } catch (const InputError &error) {
    failure = "pinned_input_unavailable";
    detail = error.what();
  } catch (const DeviceUnavailable &error) {
    status = "environment_unavailable";
    failure = "nvidia_device_unavailable";
    detail = error.what();
  } catch (const ProcessDeadlineExceeded &error) {
    status = "timeout";
    failure = "wall_budget";
    detail = error.what();
  } catch (const ResourceLimit &error) {
    status = "budget_exhausted";
    failure = "read_or_output_budget";
    detail = error.what();
  } catch (const std::exception &error) {
    detail = error.what();
  }
  result.set("test", test.spec);
  result.set("resolved_inputs", inputs);
  result.set("artifacts", artifacts);
  result.set("exit_code", exit);
  result.set("status", Json::string(status));
  result.set("failure_class", failure.empty() ? Json{} : Json::string(failure));
  if (!detail.empty()) result.set("diagnostic", Json::string(detail));
  result.set("elapsed_ms", Json::number(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()));
  return result;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc >= 2 && std::string_view(argv[1]) == "status")
    return report_acceptance_status(argc, argv, source);
  if (argc >= 2 && std::string_view(argv[1]) == "compare")
    return compare_prerequisites(argc, argv, source);
  check(argc >= 5 && std::string_view(argv[1]) == "run" && argc <= 11 && argc % 2 == 1,
        "Usage: unllm-harness run REGISTRY REGISTRY_SHA256 NEW_DIR [--package PACKAGE] [--fixtures CAPTURE_DIR] [--test ID | --changed-from COMMIT]");
  const auto registry_file = fs::canonical(argv[2]);
  const auto bytes = read_file(registry_file, 1024 * 1024);
  const auto registry_sha = sha256(bytes);
  check(registry_sha == argv[3], "Test registry digest mismatch");
  const auto tests = registry(bytes);
  fs::path package, capture;
  std::string id, base;
  for (int i = 5; i < argc; i += 2) {
    const std::string_view option = argv[i];
    if (option == "--package" && package.empty()) package = fs::weakly_canonical(argv[i + 1]);
    else if (option == "--fixtures" && capture.empty()) capture = fs::weakly_canonical(argv[i + 1]);
    else if (option == "--test" && id.empty()) id = argv[i + 1];
    else if (option == "--changed-from" && base.empty()) base = argv[i + 1];
    else throw Unsupported("Invalid test harness argument");
    check(argv[i + 1][0], "Empty test harness argument");
  }
  check(id.empty() || base.empty(), "Choose one selection mode");
  if (!id.empty()) {
    bool found = false;
    for (const auto &test : tests) found |= test.id == id;
    check(found, "Unknown selected test: " + id);
  }
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  std::set<std::string> selected;
  Json selection;
  if (!base.empty()) selection = select_changes(base, tests, bin, package, selected);
  const auto planned_work = fs::absolute(argv[4]).lexically_normal();
  const auto work = fs::canonical(planned_work.parent_path()) / planned_work.filename();
  check(fs::create_directory(work), "Use a fresh run directory");
  fs::permissions(work, fs::perms::owner_all);
  save(work / "registry.json", bytes);

  auto receipt = Json::object(), results = Json::array(), environment = Json::object();
  utsname host{};
  check(uname(&host) == 0, "Cannot identify current runtime");
  environment.set("kernel", Json::string(host.release));
  environment.set("machine", Json::string(host.machine));
  if (fs::is_regular_file(sandbox_tool))
    environment.set("bwrap_sha256", Json::string(file_sha(sandbox_tool)));
  receipt.set("schema", Json::string("unllm.test-receipt/1"));
  receipt.set("registry_sha256", Json::string(registry_sha));
  receipt.set("harness_sha256", Json::string(file_sha(bin / "unllm-harness")));
  receipt.set("environment", environment);
  if (!selection.null()) receipt.set("selection", selection);
  unsigned failed = 0, passed = 0;
  bool infra = false;
  for (const auto &test : tests) {
    if ((!id.empty() && test.id != id) || (!base.empty() && !selected.contains(test.id))) continue;
    const auto result = run_test(test, bin, work / test.id, package, capture);
    const auto status = required_text(result, "status");
    if (status == test.spec["expected"].text()) ++passed;
    else ++failed;
    infra |= status == "infrastructure_error" || status == "environment_unavailable";
    results.push(result);
  }
  receipt.set("results", results);
  receipt.set("passed", Json::number(passed));
  receipt.set("failed", Json::number(failed));
  const int code = infra ? 2 : failed ? 1 : 0;
  receipt.set("exit_code", Json::number(code));
  const auto report = canonical(receipt);
  save(work / "receipt.pending", report);
  fs::rename(work / "receipt.pending", work / "receipt.json");
  std::cout << report << '\n';
  return code;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}

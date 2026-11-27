#include "harness_rsi.h"
#include "harness_rsi_replay.h"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <sstream>

namespace v5 {
namespace {
using Pins = std::map<std::string, std::string>;
using Clock = std::chrono::steady_clock;
constexpr std::array arms{"ablation", "inherited", "candidate"};

std::string pin(const Json &value, const std::string &key) {
  const auto hash = required_text(value, key);
  check(hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == hash.npos, "Invalid RSI pin: " + key);
  return hash;
}

fs::path relative_path(const std::string &name) {
  const fs::path path(name);
  check(!name.empty() && name.find('\0') == name.npos && path.is_relative() && path.has_filename() &&
            path.lexically_normal() == path && *path.begin() != ".." && path != ".",
        "Invalid RSI artifact path");
  return path;
}

Pins sums(const std::string &bytes) {
  std::istringstream lines(bytes);
  Pins pins;
  for (std::string line; std::getline(lines, line);) {
    check(line.size() > 66 && line.substr(64, 2) == "  " &&
              line.substr(0, 64).find_first_not_of("0123456789abcdef") == std::string::npos &&
              pins.emplace(line.substr(66), line.substr(0, 64)).second, "Malformed RSI checksum list");
  }
  check(!pins.empty() && pins.size() <= 4096, "Invalid RSI checksum list size");
  return pins;
}

class Audit {
 public:
  explicit Audit(Deadline deadline) : deadline_(deadline) {}

  std::string read(const fs::path &root, const std::string &name, const std::string &expected,
                   std::size_t limit = 64 * 1024 * 1024) {
    if (Clock::now() >= deadline_) throw ProcessDeadlineExceeded("RSI artifact audit deadline exceeded");
    const auto path = root / relative_path(name);
    check(fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path,
          "Missing or redirected RSI artifact: " + name);
    const auto bytes = read_file(path, std::min(limit, remaining_));
    remaining_ -= bytes.size();
    check(sha256(bytes) == expected, "RSI artifact digest mismatch: " + name);
    if (Clock::now() >= deadline_) throw ProcessDeadlineExceeded("RSI artifact audit deadline exceeded");
    return bytes;
  }

  Pins tree(const fs::path &root, const std::string &manifest, const std::string &expected,
            const std::set<std::string> &allowed = {}) {
    const auto pins = sums(read(root, manifest, expected, 512 * 1024));
    if (!allowed.empty()) {
      check(pins.size() == allowed.size(), "Invalid RSI public receipt inventory");
      for (const auto &[name, hash] : pins) check(allowed.contains(name), "Unexpected RSI public receipt member");
    }
    members(root, pins);
    return pins;
  }

  void members(const fs::path &root, const Pins &pins) {
    for (const auto &[name, hash] : pins) (void)read(root, name, hash);
  }

  Json document(const fs::path &root, const std::string &name, const Pins &pins) {
    return Json::parse(read(root, name, pins.at(name), 256 * 1024));
  }

 private:
  Deadline deadline_;
  std::size_t remaining_ = 128 * 1024 * 1024;
};

int count(const Json &value, const std::string &key) {
  const auto field = value[key];
  check(field.is_integer() && field.integer() >= 0 && field.integer() <= 1000000,
        "Invalid RSI count: " + key);
  return static_cast<int>(field.integer());
}

void yes(const Json &object, const std::string &field) {
  check(object[field].is_boolean() && object[field].flag(), "Missing RSI check: " + field);
}

void check_score(const Json &group, int tasks) {
  fields_only(group, {"tasks", "verified", "exhausted", "returned_candidates", "rejected_candidates",
                      "held_checks", "held_pass", "expected_overflow_pass"});
  const auto candidates = count(group, "returned_candidates"), verified = count(group, "verified");
  check(count(group, "tasks") == tasks && candidates + count(group, "exhausted") == tasks &&
            candidates == verified && count(group, "rejected_candidates") == 0 &&
            count(group, "held_pass") == count(group, "held_checks") &&
            count(group, "expected_overflow_pass") <= count(group, "held_pass") &&
            (verified == 0 ? count(group, "held_checks") == 0 : count(group, "held_checks") >= verified),
        "Inconsistent or failed RSI score");
}

Json check_comparison(Audit &audit, const fs::path &public_root, const Pins &public_pins,
                      const Json &baseline, const std::string &catalog_path, const std::string &compiler) {
  const auto downstream = baseline["independent_downstream_comparison"];
  yes(downstream, "same_cmake_tree_corpus_compiler_and_search_budgets");
  const auto suite = audit.document(public_root, "suite-commitment.json", public_pins);
  const auto suite_pin = pin(suite, "suite_sha256");
  check(suite["schema"].text() == "unllm.rsi-suite-commitment/1" &&
            suite_pin == pin(downstream, "sealed_suite_sha256"), "RSI suite commitment mismatch");
  yes(suite, "suite_frozen_before_candidate_scoring");
  (void)pin(suite, "oracle_source_sha256");

  auto scores = Json::object();
  std::set<std::string> private_receipts, search_pins;
  std::string scorer, runtime;
  for (const std::string arm : arms) {
    const auto score = audit.document(public_root, arm + "-score.json", public_pins);
    fields_only(score, {"schema", "arm", "scorer_sha256", "private_receipt_sha256", "builder_sha256", "suite_sha256",
                        "compiler_sha256", "catalog_generation", "catalog_sha256", "runtime_sha256", "transfer",
                        "protected", "out_of_grammar", "repeated_verdicts_and_program_hashes_match"});
    check(score["schema"].text() == "unllm.rsi-score-summary/1" && score["arm"].text() == arm &&
              pin(score, "suite_sha256") == suite_pin && pin(score, "compiler_sha256") == compiler &&
              pin(score, "catalog_sha256") == pin(baseline["source_comparison"], "catalog_sha256") &&
              score["catalog_generation"].text() == catalog_path &&
              pin(score, "builder_sha256") == pin(downstream, arm + "_search_sha256") &&
              search_pins.insert(pin(score, "builder_sha256")).second &&
              private_receipts.insert(pin(score, "private_receipt_sha256")).second, "Mismatched RSI evaluation arm: " + arm);
    if (scorer.empty()) {
      scorer = pin(score, "scorer_sha256");
      runtime = pin(score, "runtime_sha256");
    }
    check(pin(score, "scorer_sha256") == scorer && pin(score, "runtime_sha256") == runtime, "RSI evaluator runtime changed between arms");
    yes(score, "repeated_verdicts_and_program_hashes_match");
    check_score(score["transfer"], count(suite, "transfer_tasks"));
    check_score(score["protected"], count(suite, "protected_tasks"));
    check_score(score["out_of_grammar"], count(suite, "out_of_grammar_tasks"));
    check(count(score["transfer"], "verified") == count(downstream["fresh_tasks"], arm + "_verified") &&
              count(score["out_of_grammar"], "returned_candidates") == 0, "RSI transfer score or exhaustion mismatch");
    scores.set(arm, score);
  }
  const auto fresh = scores["candidate"]["transfer"], parent = scores["inherited"]["transfer"];
  check(count(fresh, "tasks") == count(downstream["fresh_tasks"], "assigned") &&
            count(fresh, "verified") > count(parent, "verified") &&
            count(fresh, "held_pass") == count(suite, "transfer_held_observations") &&
            count(fresh, "expected_overflow_pass") == count(suite, "transfer_held_overflow"), "Missing held transfer gain");

  const auto retest = audit.document(public_root, "protected-retests.json", public_pins);
  int preserved = 0, held = 0;
  const auto protected_suites = suite["protected_retest_suite_sha256"];
  check(retest["schema"].text() == "unllm.rsi-regression-summary/1" && protected_suites.is_array() &&
            protected_suites.size() == 2 && count(retest, "fresh_transfer_credit_from_prior_suites") == 0,
        "Invalid protected RSI comparison");
  const std::array expected_suites{protected_suites.at(0).text(), protected_suites.at(1).text(), suite_pin};
  int index = 0;
  for (const auto *key : {"generation_one", "generation_two", "causal_protected"}) {
    const auto row = retest[key];
    yes(row, "all_prior_results_and_programs_identical");
    check(pin(row, "suite_sha256") == expected_suites[index++] &&
              count(row, "previously_verified") == count(row, "preserved"), "Protected RSI delivery was lost");
    preserved += count(row, "preserved");
    held += count(row, "prior_held_pass");
  }
  const auto current = retest["causal_protected"];
  for (const auto *arm : {"inherited", "candidate"})
    check(count(scores[arm]["protected"], "verified") == count(current, "preserved") &&
              count(scores[arm]["protected"], "held_pass") == count(current, "prior_held_pass"),
          "Protected RSI score differs from the matched retest");
  check(preserved == count(downstream, "all_prior_passing_programs_preserved") &&
            held == count(downstream, "prior_held_observations_preserved"), "RSI protected totals differ");

  const auto controls = audit.document(public_root, "controls.json", public_pins);
  check(controls["schema"].text() == "unllm.rsi-negative-controls/1" &&
            count(controls["out_of_grammar"], "candidates_returned") == 0, "Invalid RSI negative controls");
  for (const auto *key : {"seeded_defect_causal", "seeded_defect_generation_one", "seeded_defect_generation_two"}) {
    const auto row = controls[key], supplied = row["supplied"], hidden = row["held"];
    yes(row, "same_result_in_both_arms");
    check(count(supplied, "pass") > 0 && count(supplied, "pass") == count(supplied, "total") &&
              count(hidden, "pass") < count(hidden, "total"), "RSI mutant did not distinguish construction from held checks");
  }
  return scores;
}

Json inspect(const fs::path &source, const fs::path &corpus, const Json &registration,
             Deadline deadline, Json &resolved, RsiReplay *replay) {
  Audit audit(deadline);
  const auto baseline_pin = pin(registration["inputs"], "baseline_sha256");
  const auto baseline = Json::parse(audit.read(source, rsi_baseline, baseline_pin, 64 * 1024));
  const auto downstream = baseline["independent_downstream_comparison"], patch = baseline["self_authored_diff"],
             maintenance = baseline["maintenance_comparison"], sources = baseline["source_comparison"];
  const auto main_root = corpus / "unllm" / relative_path(required_text(baseline, "run_relative_to_corpus"));
  const auto public_root = corpus / "unllm" / relative_path(required_text(downstream, "public_receipts_relative_to_corpus"));
  const auto main_pin = pin(baseline, "evidence_manifest_sha256"), public_pin = pin(downstream, "public_manifest_sha256");
  const auto local = audit.tree(main_root, "evidence.sha256", main_pin);
  const auto public_pins = audit.tree(public_root, "SHA256SUMS", public_pin,
                                     {"suite-commitment.json", "maintenance-replay.json", "ablation-score.json",
                                      "inherited-score.json", "candidate-score.json", "protected-retests.json", "controls.json"});

  const auto toolchain = sums(audit.read(main_root, "toolchain.sha256", local.at("toolchain.sha256"), 4096));
  const auto score = audit.document(public_root, "inherited-score.json", public_pins);
  const auto catalog_path = required_text(score, "catalog_generation");
  const auto catalog_pin = pin(sources, "catalog_sha256");
  const auto catalog = audit.tree(corpus / relative_path(catalog_path), "SHA256SUMS", catalog_pin);
  const auto scores = check_comparison(audit, public_root, public_pins, baseline, catalog_path, toolchain.at("/usr/bin/c++"));

  auto builds = Json::object();
  for (const std::string arm : arms) {
    const auto manifest = arm + "-builder.sha256";
    const auto expected = arm == "candidate" ? pin(patch, "candidate_builder_manifest_sha256")
                                              : pin(maintenance, arm == "ablation" ? "ablated_manifest_sha256" : "inherited_manifest_sha256");
    check(local.at(manifest) == expected, "RSI builder manifest is unbound: " + arm);
    const auto binary = sums(audit.read(main_root, manifest, expected, 4096));
    for (const auto *name : {"unllm", "native/libunllm_native_logic.so", "native/unllm_algorithm",
                            "native/unllm_logic_worker", "native/unllm_symbolic_worker"})
      check(binary.contains(name), "Incomplete RSI builder: " + arm);
    check(binary.size() == 5 && binary.at("native/unllm_algorithm") == pin(scores[arm], "builder_sha256"),
          "Archived builder differs from the scored arm: " + arm);
    audit.members(main_root / (arm + "-bin"), binary);
    const auto revision_name = arm == "ablation" ? "ablation_revision" : "inherited_revision";
    const auto revision = arm == "candidate" ? required_text(patch, "candidate_revision") : required_text(sources, revision_name);
    check(audit.read(main_root, arm + "-revision", local.at(arm + "-revision"), 128) == revision + '\n',
          "Archived builder revision differs from the scored arm: " + arm);
    auto identity = Json::object();
    identity.set("manifest_sha256", Json::string(expected));
    identity.set("search_sha256", Json::string(binary.at("native/unllm_algorithm")));
    identity.set("revision", Json::string(revision));
    builds.set(arm, identity);
  }

  const auto trace = audit.document(public_root, "maintenance-replay.json", public_pins);
  check(public_pins.at("maintenance-replay.json") == pin(maintenance, "independent_replay_sha256") &&
            trace["schema"].text() == "unllm.rsi-causal-maintenance/1" &&
            local.at("public-task-template.json") == pin(trace, "public_task_template_sha256") &&
            pin(trace, "public_task_template_sha256") == pin(baseline, "public_task_template_sha256") &&
            trace["request_difference"].text() == "spec.base_commit", "Unbound RSI maintenance evidence");
  yes(trace, "inherited_diff_matches_main_first_submission");
  const auto diff = pin(patch, "sha256");
  check(local.at("first-submission.diff") == diff &&
            local.at("causal-parents.bundle") == pin(sources, "source_bundle_sha256") &&
            local.at("causal-candidate.bundle") == pin(patch, "candidate_bundle_sha256") &&
            patch["human_or_gpt_edits_to_diff"].is_boolean() && !patch["human_or_gpt_edits_to_diff"].flag() &&
            count(patch, "independent_gpt_review_merge_blockers") == 0, "Unbound RSI first submission or review");
  Json request;
  for (const auto *arm : {"ablation", "inherited"}) {
    const std::string name = arm, prefix = name + "-first/";
    auto input = audit.document(main_root, prefix + "input.json", local);
    auto spec = input["spec"];
    const auto commit = required_text(spec, "base_commit");
    const auto reply = audit.document(main_root, prefix + "reply.json", local), independent = trace[arm];
    check(commit == sources[name == "ablation" ? "ablation_revision" : "inherited_revision"].text() &&
              reply["base_commit"].text() == commit && independent["base_commit"].text() == commit &&
              reply["catalog_lookup"]["manifest_sha256"].text() == catalog_pin &&
              reply["catalog_lookup"]["components_sha256"].text() == catalog.at("components.json") &&
              count(reply, "runtime_model_calls") == 0 && count(independent, "runtime_model_calls") == 0 &&
              canonical(reply["repair_evidence"]) == canonical(independent["repair_evidence"]) &&
              reply["status"].text() == independent["status"].text() &&
              reply["patch_sha256"].text() == independent["patch_sha256"].text(), "RSI causal arm differs from independent replay");
    spec.erase("base_commit");
    if (request.null()) request = input;
    else check(canonical(input) == canonical(request), "RSI maintenance requests differ beyond the base commit");
  }
  const auto no_donor = trace["ablation"], donor = trace["inherited"], rejected = trace["wrong_public_donor_observation"];
  check(no_donor["repair_evidence"]["outcome"].text() == "installed_search_did_not_solve_donor" &&
            no_donor["patch_sha256"].null() && pin(donor, "patch_sha256") == diff &&
            donor["repair_evidence"]["outcome"].text() == "source_candidate" &&
            count(donor["repair_evidence"], "donor_held_checks_passed") == count(maintenance["inherited"], "public_non_training_donor_checks") &&
            rejected["repair_evidence"]["outcome"].text() == "donor_validation_failed" &&
            rejected["patch_sha256"].null() && count(rejected, "runtime_model_calls") == 0,
        "RSI causal or incorrect-donor control did not distinguish the patch");

  resolved.set("baseline_sha256", Json::string(baseline_pin));
  resolved.set("main_manifest_sha256", Json::string(main_pin));
  resolved.set("public_manifest_sha256", Json::string(public_pin));
  resolved.set("catalog_sha256", Json::string(catalog_pin));
  resolved.set("builds", builds);
  auto report = Json::object();
  report.set("schema", Json::string("unllm.rsi-evidence-audit/1"));
  report.set("scope", Json::string("pinned_public_receipts"));
  report.set("new_scoring_performed", Json::boolean(false));
  report.set("application_delivered", Json::boolean(false));
  report.set("catalog_members_verified", Json::number(catalog.size()));
  report.set("local_members_verified", Json::number(local.size()));
  report.set("public_members_verified", Json::number(public_pins.size()));
  report.set("scores", scores);
  report.set("preserved_programs", downstream["all_prior_passing_programs_preserved"]);
  report.set("preserved_held_observations", downstream["prior_held_observations_preserved"]);
  report.set("causal_replay", trace);
  report.set("patch_sha256", Json::string(diff));
  report.set("external_scaffolding", baseline["common_codex_scaffold"]);
  if (replay) {
    const auto wall = count(baseline["common_codex_scaffold"], "outer_isolated_limit_seconds");
    check(wall > 0 && wall <= 210, "Invalid archived RSI arm deadline");
    *replay = {main_root, corpus / relative_path(catalog_path), local, toolchain, wall};
  }
  return report;
}
} // namespace

Json run_rsi(const Json &test, const fs::path &source, const fs::path &corpus, const fs::path &work,
             const fs::path &package, int wall_ms, int output_bytes) {
  const auto start = Clock::now();
  auto result = Json::object(), inputs = Json::object(), artifacts = Json::object();
  std::string status = "infrastructure_error", failure = "pinned_rsi_evidence_unavailable";
  try {
    check(fs::create_directory(work), "RSI evidence audit directory already exists");
    check(package.empty() && !corpus.empty(), "RSI evidence audit requires --fixtures CORPUS_MOUNT and uses the recorded catalog");
    const bool live = test["runner"].text() == "main.rsi_replay";
    const auto deadline = start + std::chrono::milliseconds(wall_ms);
    RsiReplay replay;
    auto observations = inspect(source, fs::canonical(corpus), test, deadline, inputs, live ? &replay : nullptr);
    if (live)
      observations = replay_rsi(replay, test["inputs"], observations, source, work, deadline, output_bytes, inputs, artifacts);
    const auto bytes = canonical(observations);
    if (bytes.size() > static_cast<std::size_t>(output_bytes)) throw ResourceLimit("RSI audit output exceeds its budget");
    const auto report = live ? "replay.json" : "audit.json";
    save(work / report, bytes);
    artifacts.set(report, Json::string(sha256(bytes)));
    result.set("observations", observations);
    status = "pass_verified";
    failure.clear();
  } catch (const ProcessDeadlineExceeded &error) {
    status = "timeout";
    failure = "wall_budget";
    result.set("diagnostic", Json::string(error.what()));
  } catch (const ResourceLimit &error) {
    status = "budget_exhausted";
    failure = "read_or_output_budget";
    result.set("diagnostic", Json::string(error.what()));
  } catch (const RsiReplayMismatch &error) {
    status = "verification_failure";
    failure = "public_rsi_replay_mismatch";
    result.set("diagnostic", Json::string(error.what()));
  } catch (const std::exception &error) {
    result.set("diagnostic", Json::string(error.what()));
  }
  result.set("test", test);
  result.set("resolved_inputs", inputs);
  result.set("artifacts", artifacts);
  result.set("exit_code", {});
  result.set("status", Json::string(status));
  result.set("failure_class", failure.empty() ? Json{} : Json::string(failure));
  result.set("elapsed_ms", Json::number(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()));
  return result;
}
} // namespace v5

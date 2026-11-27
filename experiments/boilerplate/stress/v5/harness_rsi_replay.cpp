#include "harness_rsi_replay.h"
#include "harness_sandbox.h"
#include <algorithm>
#include <sstream>

namespace v5 {
namespace {
struct Runtime {
  std::vector<std::pair<fs::path, fs::path>> mounts;
  Json hashes = Json::object();
};

Runtime replay_runtime(const RsiReplay &replay, const Json &pins, const fs::path &source) {
  Runtime runtime;
  auto verify = [&](const fs::path &file, const std::string &pin, const std::string &name) {
    const auto path = fs::canonical(file);
    check(fs::is_regular_file(path) && sha256(read_file(path, 64 * 1024 * 1024)) == pin,
          "RSI replay runtime changed: " + name);
    runtime.hashes.set(name, Json::string(pin));
    return path;
  };
  for (const auto &[tool, digest] : replay.toolchain)
    (void)verify(tool, digest, tool);
  for (const auto *name : {"/usr/bin/bwrap", "/usr/bin/prlimit"})
    (void)verify(name, required_text(pins["isolation"], name), name);
  const fs::path ort_dir = std::string_view(UNLLM_RSI_ORT_DIR).empty() ? "/usr/lib" : UNLLM_RSI_ORT_DIR;
  const auto cvc5_dir = source / ".deps/cvc5-native/cvc5-Linux-x86_64-shared/lib";
  for (const fs::path &file : {ort_dir / "libonnxruntime.so.1", cvc5_dir / "libcvc5.so.1",
                              cvc5_dir / "libpoly.so.0", cvc5_dir / "libpolyxx.so.0"}) {
    const auto name = file.filename().string();
    runtime.mounts.emplace_back(verify(file, required_text(pins["libraries"], name), name), fs::path("/rsi-libs") / name);
  }
  return runtime;
}

Args git_environment() {
  auto args = harness_sandbox_base();
  args.insert(args.end(), {"--setenv", "GIT_CONFIG_NOSYSTEM", "1", "--setenv", "GIT_CONFIG_GLOBAL", "/dev/null",
                           "--setenv", "GIT_ALLOW_PROTOCOL", "file", "--setenv", "GIT_TERMINAL_PROMPT", "0",
                           "--setenv", "GIT_COMMITTER_NAME", "RSI replay", "--setenv", "GIT_COMMITTER_EMAIL", "replay@example.invalid"});
  return args;
}

void record(const fs::path &work, const fs::path &file, const std::string &data, Json &artifacts) {
  save(work / file, data);
  artifacts.set(file.string(), Json::string(sha256(data)));
}

std::string archive_file(const RsiReplay &replay, const std::string &name) {
  const auto bytes = read_file(replay.archive / name, 256 * 1024);
  check(sha256(bytes) == replay.files.at(name), "RSI replay input changed: " + name);
  return bytes;
}

void prepare_checkout(const RsiReplay &replay, const fs::path &work, const std::string &arm,
                      const std::string &commit, Deadline deadline, int limit, Json &artifacts) {
  const auto checkout = work / "checkouts" / arm;
  auto invoke = [&](const std::string &stage, const Args &git) {
    auto args = git_environment();
    args.insert(args.end(), {"--ro-bind", replay.archive / "source/.git", "/archive-git",
                             "--ro-bind", replay.archive / "causal-parents.bundle", "/parents.bundle",
                             "--bind", checkout, "/checkout", "--", "/usr/bin/git", "-c", "core.hooksPath=/dev/null"});
    args.insert(args.end(), git.begin(), git.end());
    const auto result = Process(args, {}, limit).finish(deadline);
    record(work, fs::path("setup") / (arm + "-" + stage + ".stdout"), result.out, artifacts);
    record(work, fs::path("setup") / (arm + "-" + stage + ".stderr"), result.err, artifacts);
    check(result.exit_code == 0, "Cannot prepare archived RSI checkout: " + arm + " " + stage);
    return result.out;
  };
  fs::create_directory(checkout);
  invoke("clone", {"clone", "--no-local", "--no-checkout", "--template=", "/archive-git", "/checkout"});
  invoke("bundle", {"-C", "/checkout", "bundle", "verify", "/parents.bundle"});
  invoke("checkout", {"-C", "/checkout", "checkout", "--detach", commit});
  check(invoke("head", {"-C", "/checkout", "rev-parse", "HEAD"}) == commit + '\n' &&
            invoke("status", {"-C", "/checkout", "status", "--porcelain"}).empty(), "Unclean or incorrect RSI checkout");
}

void check_one_changed_observation(const Json &good, Json bad) {
  auto bad_checks = bad["spec"]["issue"]["probe"]["donor_checks"];
  const auto good_checks = good["spec"]["issue"]["probe"]["donor_checks"];
  check(good_checks.is_array() && good_checks.size() == bad_checks.size(), "Invalid RSI donor control");
  unsigned changes = 0;
  for (std::size_t i = 0; i < good_checks.size(); ++i) {
    const auto good_output = good_checks.at(i)["output"], bad_output = bad_checks.at(i)["output"];
    check(good_output.is_array() && good_output.size() == bad_output.size(), "RSI donor control changed output shape");
    for (std::size_t j = 0; j < good_output.size(); ++j)
      changes += canonical(good_output.at(j)) != canonical(bad_output.at(j));
    bad_checks.at(i).set("output", good_output);
  }
  check(changes == 1 && canonical(good) == canonical(bad), "RSI control differs beyond one expected donor value");
}

void require_readonly(const std::string &mounts, const fs::path &path, bool read_only) {
  std::istringstream lines(mounts);
  for (std::string line; std::getline(lines, line);) {
    std::istringstream fields(line);
    std::string id, parent, device, root, target, options;
    fields >> id >> parent >> device >> root >> target >> options;
    if (target == path) {
      check(options.starts_with(read_only ? "ro," : "rw,") || options == (read_only ? "ro" : "rw"),
            "Incorrect mount permissions for RSI replay: " + target);
      return;
    }
  }
  throw std::runtime_error("Missing RSI replay mount: " + path.string());
}

Json replay_arm(const RsiReplay &replay, const Runtime &runtime, const fs::path &work, const std::string &name,
                const std::string &builder, const std::string &archived_case, const Json &reference,
                const std::string &catalog_pin, const std::string &patch_pin, Deadline deadline,
                int limit, Json &artifacts) {
  const fs::path prefix = name;
  const auto output = work / prefix;
  fs::create_directory(output);
  record(work, prefix / "input.json", archive_file(replay, archived_case + "/input.json"), artifacts);
  const auto expected = Json::parse(archive_file(replay, archived_case + "/reply.json"));
  const auto source_root = replay.archive / "source";
  auto sandbox = git_environment();
  for (const auto &[host, guest] : runtime.mounts)
    sandbox.insert(sandbox.end(), {"--ro-bind", host, guest});
  sandbox.insert(sandbox.end(), {"--ro-bind", work / "checkouts" / builder, source_root,
                                 "--ro-bind", replay.archive / (builder + "-bin"), "/builder",
                                 "--ro-bind", replay.catalog, "/qualified/boilerplate/active",
                                 "--bind", output, "/run-output", "--chdir", source_root,
                                 "--setenv", "LD_LIBRARY_PATH", "/rsi-libs:/builder/native",
                                 "--setenv", "HOME", "/run-output", "--setenv", "XDG_STATE_HOME", "/run-output/state",
                                 "--setenv", "UNLLM_FACT_DB", "/run-output/facts.sqlite",
                                 "--setenv", "UNLLM_ARTIFACTS", "/run-output/artifacts", "--setenv", "UNLLM_MODEL", "off",
                                 "--setenv", "UNLLM_NO_SERVER", "1", "--setenv", "QT_QPA_PLATFORM", "offscreen",
                                 "--setenv", "CORPUS_ROOT", "/qualified",
                                 "--setenv", "UNLLM_MAINTENANCE_CATALOG_SHA256", catalog_pin, "--"});
  auto invoke = [&](const Args &command) {
    auto args = sandbox;
    args.insert(args.end(), command.begin(), command.end());
    return Process(args, {}, limit).finish(deadline);
  };
  const auto mounts = invoke({"/usr/bin/cat", "/proc/self/mountinfo"});
  record(work, prefix / "mountinfo", mounts.out, artifacts);
  check(mounts.exit_code == 0, "RSI replay mount probe failed");
  for (const auto &location : {source_root, fs::path("/builder"), fs::path("/qualified/boilerplate/active")})
    require_readonly(mounts.out, location, true);
  for (const auto &mount : runtime.mounts) require_readonly(mounts.out, mount.second, true);
  require_readonly(mounts.out, "/run-output", false);
  const auto ns = invoke({"/usr/bin/readlink", "/proc/self/ns/net"});
  record(work, prefix / "network-namespace", ns.out, artifacts);
  check(ns.exit_code == 0 && ns.out.starts_with("net:[") &&
            ns.out != fs::read_symlink("/proc/self/ns/net").string() + '\n', "RSI replay lacks a private network namespace");

  Args command{"/usr/bin/prlimit", "--core=0", "--fsize=67108864:67108864", "--", "/builder/unllm", "--engine",
               "symbolic", "--code", "cpp", "--spec", "/run-output/input.json", "--json"};
  const auto result = invoke(command);
  record(work, prefix / "reply.json", result.out, artifacts);
  record(work, prefix / "stderr.log", result.err, artifacts);
  if (result.exit_code != 0) throw RsiReplayMismatch("RSI maintenance CLI exited early: " + name);
  const auto actual = Json::parse(result.out);
  for (const auto *key : {"route", "base_commit", "source_inspected", "catalog_lookup", "status", "patch_attempt",
                          "patch_sha256", "repair_evidence", "runtime_model_calls", "normal_build_verified", "compiler_candidate_exit"})
    if (canonical(actual[key]) != canonical(expected[key]))
      throw RsiReplayMismatch("RSI archived reply differs at " + name + "." + key);
  for (const auto *key : {"status", "patch_attempt", "repair_evidence", "runtime_model_calls"})
    if (canonical(actual[key]) != canonical(reference[key]))
      throw RsiReplayMismatch("RSI independent replay differs at " + name + "." + key);

  if (name == "inherited") {
    const auto patch = fs::path(required_text(actual, "patch_path")).lexically_relative("/run-output/artifacts");
    const auto candidate = output / "artifacts" / patch;
    if (patch.empty() || patch.parent_path().has_parent_path() ||
        !patch.parent_path().string().starts_with("maintenance-") || patch.filename() != "change.diff" ||
        fs::canonical(candidate) != candidate || !fs::is_regular_file(candidate))
      throw RsiReplayMismatch("RSI maintenance reported an invalid first submission path");
    const auto bytes = read_file(candidate, 64 * 1024);
    if (sha256(bytes) != patch_pin || actual["patch_sha256"].text() != patch_pin)
      throw RsiReplayMismatch("RSI maintenance emitted a different first submission");
    record(work, prefix / "first-submission.diff", bytes, artifacts);
  } else if (actual.contains("patch_path") || fs::exists(output / "artifacts")) {
    throw RsiReplayMismatch("RSI refusal produced maintenance artifacts: " + name);
  }

  auto summary = Json::object();
  for (const auto *key : {"base_commit", "status", "patch_attempt", "patch_sha256", "repair_evidence", "runtime_model_calls"})
    summary.set(key, actual[key]);
  summary.set("exit_code", Json::number(result.exit_code));
  summary.set("read_only_inputs", Json::boolean(true));
  summary.set("isolated_network", Json::boolean(true));
  return summary;
}
} // namespace

Json replay_rsi(const RsiReplay &replay, const Json &pins, const Json &audit, const fs::path &source,
                const fs::path &work, Deadline deadline, int output_bytes, Json &inputs, Json &artifacts) {
  const auto runtime = replay_runtime(replay, pins, source);
  inputs.set("replay_toolchain", runtime.hashes);
  const auto reference = audit["causal_replay"];
  check_one_changed_observation(Json::parse(archive_file(replay, "inherited-first/input.json")),
                                Json::parse(archive_file(replay, "invalid-donor-check/input.json")));
  fs::create_directory(work / "setup");
  fs::create_directory(work / "checkouts");
  for (const std::string arm : {"ablation", "inherited"})
    prepare_checkout(replay, work, arm, required_text(reference[arm], "base_commit"), deadline, output_bytes, artifacts);
  const auto patch_pin = required_text(audit, "patch_sha256"), catalog_pin = required_text(inputs, "catalog_sha256");
  auto results = Json::object();
  for (const std::string name : {"ablation", "inherited", "wrong_donor"}) {
    const bool control = name == "wrong_donor";
    results.set(name, replay_arm(replay, runtime, work, name, control ? "inherited" : name,
                                 control ? "invalid-donor-check" : name + "-first",
                                 reference[control ? "wrong_public_donor_observation" : name], catalog_pin, patch_pin,
                                 std::min(deadline, after_ms(1000 * replay.arm_wall_seconds)), output_bytes, artifacts));
  }
  for (const std::string arm : {"ablation", "inherited"}) fs::remove_all(work / "checkouts" / arm);
  fs::remove(work / "checkouts");

  auto report = Json::object();
  report.set("schema", Json::string("unllm.rsi-public-replay/1"));
  report.set("scope", Json::string("frozen_public_maintenance"));
  report.set("new_scoring_performed", Json::boolean(false));
  report.set("application_delivered", Json::boolean(false));
  report.set("arm_wall_seconds", Json::number(replay.arm_wall_seconds));
  report.set("first_submission_sha256", Json::string(patch_pin));
  report.set("arms", results);
  return report;
}
} // namespace v5

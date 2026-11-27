#include "harness_diagnostics.h"
#include "transfer_support.h"
#include <iostream>
#include <set>
#include <sys/utsname.h>

namespace {
using namespace v5;
using Clock = std::chrono::steady_clock;
const fs::path source = fs::canonical(UNLLM_SOURCE_DIR);
const fs::path fixtures = source / "experiments/boilerplate/stress/v5";
const fs::path sandbox_tool = "/usr/bin/bwrap";

struct InputError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

enum class Runner { citations, prefix, history, language, semantic_refusal, typed_wire_refusal };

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

Runner parse_runner(const Json &entry) {
  const auto name = required_text(entry, "runner");
  const auto inputs = entry["inputs"], oracle = entry["oracle"];
  auto expect_oracle = [&](std::string_view id) {
    check(required_text(oracle, "id") == id, "Unsupported oracle for " + name);
  };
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
  if (name == "main.sampled_history") {
    expect_oracle("sampled_history_transcripts");
    fields_only(inputs, {"goals_sha256", "oracle_sha256"});
    (void)pin(inputs, "goals_sha256");
    (void)pin(inputs, "oracle_sha256");
    return Runner::history;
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
    check(entry["owner"].text() == "unllm-upgrade" && entry["environment"].text() == "linux_bwrap" &&
              entry["expected"].text() == (refusal ? "expected_refusal" : "pass_verified") &&
              (suite == "development" || suite == "negative_control"),
          "Unsupported test owner, environment, expected outcome or suite");
    string_array(entry["milestones"]);
    string_array(entry["obligations"]);
    if (runner == Runner::semantic_refusal) fields_only(entry["oracle"], {"id", "scope", "kind"});
    else if (runner == Runner::typed_wire_refusal) fields_only(entry["oracle"], {"id", "scope", "source_line"});
    else fields_only(entry["oracle"], {"id", "scope"});
    check(entry["oracle"]["scope"].text() == "public_development", "Unsupported oracle scope");
    fields_only(entry["evidence"], {"baseline"});
    (void)required_text(entry["evidence"], "baseline");
    const auto budget = entry["budget"];
    fields_only(budget, {"wall_ms", "max_output_bytes"});
    tests.push_back({entry, id, runner, positive(budget, "wall_ms", 180000),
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

void bind(Args &args, std::string flag, const fs::path &path) {
  args.insert(args.end(), {std::move(flag), path, path});
}

Args isolated(const Args &command, const fs::path &bin, const fs::path &work,
              const fs::path &package) {
  Args args{sandbox_tool, "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
            "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8",
            "--setenv", "HOME", "/tmp", "--setenv", "TMPDIR", "/tmp", "--ro-bind", "/usr", "/usr",
            "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib",
            "--symlink", "usr/lib", "/lib64", "--proc", "/proc", "--dev", "/dev",
            "--size", "268435456", "--tmpfs", "/tmp"};
  bind(args, "--ro-bind", source);
  if (!bin.string().starts_with(source.string() + "/")) bind(args, "--ro-bind", bin);
  if (!package.empty()) bind(args, "--ro-bind", package);
  bind(args, "--bind", work);
  args.insert(args.end(), {"--chdir", work, "--", "/usr/bin/prlimit", "--core=0",
                           "--fsize=67108864:67108864", "--"});
  args.insert(args.end(), command.begin(), command.end());
  return args;
}

void artifact(Json &artifacts, const fs::path &work, const fs::path &relative,
              const Json &expected = {}) {
  const auto actual = file_sha(work / relative);
  if (!expected.null()) check(expected.text() == actual, "Artifact digest mismatch: " + relative.string());
  artifacts.set(relative.string(), Json::string(actual));
}

Args prepare(const Test &test, const fs::path &bin, const fs::path &work,
             const fs::path &package, Json &inputs) {
  const auto pins = test.spec["inputs"];
  switch (test.runner) {
  case Runner::citations: {
    const auto path = citation_fixture(pins);
    verify_file(inputs, "fixture_sha256", path, pins);
    inputs.set("citation_binary_sha256", Json::string(file_sha(bin / "v5-goal-citations")));
    return {bin / "v5-goal-citation-checks", bin / "v5-goal-citations", path};
  }
  case Runner::prefix:
  case Runner::typed_wire_refusal:
  case Runner::semantic_refusal: {
    if (package.empty()) throw InputError(test.id + " requires --package");
    verify_file(inputs, "catalog_sha256", package / "manifest.json", pins);
    inputs.set("provider_planner_sha256", Json::string(file_sha(bin / "brick-provider-plan")));
    inputs.set("logic_worker_sha256", Json::string(file_sha(bin / "unllm_logic_worker")));
    const auto catalog = required_text(inputs, "catalog_sha256");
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
  case Runner::language:
    return {bin / "unllm-language-check", "source", source};
  }
  throw Unsupported("Unavailable runner");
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

  const fs::path receipt = "trial/receipt.json";
  const auto result = Json::parse(read_file(work / receipt));
  if (test.runner == Runner::prefix) {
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
              const fs::path &selected_package) {
  const auto start = Clock::now();
  auto result = Json::object(), inputs = Json::object(), artifacts = Json::object();
  std::string status = "infrastructure_error", failure = "runner_unavailable", detail;
  Json exit;
  try {
    check(fs::create_directory(work), "Test directory already exists");
    const bool uses_package = test.runner == Runner::prefix || test.runner == Runner::semantic_refusal ||
                              test.runner == Runner::typed_wire_refusal;
    const auto package = uses_package ? selected_package : fs::path{};
    const auto command = prepare(test, bin, work, package, inputs);
    inputs.set("runner_binary_sha256", Json::string(file_sha(command.front())));
    const auto argv = isolated(command, bin, work, package);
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
    } else if (process.exit_code == 0) {
      failure = "invalid_runner_receipt";
      result.set("observations", verify(test, work, inputs, process, artifacts));
      status = "pass_verified";
      failure.clear();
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
  check(argc >= 5 && std::string_view(argv[1]) == "run" && argc <= 9 && argc % 2 == 1,
        "Usage: unllm-harness run REGISTRY REGISTRY_SHA256 NEW_DIR [--package PACKAGE] [--test ID]");
  const auto registry_file = fs::canonical(argv[2]);
  const auto bytes = read_file(registry_file, 1024 * 1024);
  const auto registry_sha = sha256(bytes);
  check(registry_sha == argv[3], "Test registry digest mismatch");
  const auto tests = registry(bytes);
  fs::path package;
  std::string id;
  for (int i = 5; i < argc; i += 2) {
    const std::string_view option = argv[i];
    if (option == "--package" && package.empty()) package = fs::weakly_canonical(argv[i + 1]);
    else if (option == "--test" && id.empty()) id = argv[i + 1];
    else throw Unsupported("Invalid test harness argument");
    check(argv[i + 1][0], "Empty test harness argument");
  }
  if (!id.empty()) {
    bool found = false;
    for (const auto &test : tests) found |= test.id == id;
    check(found, "Unknown selected test: " + id);
  }
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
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
  unsigned failed = 0, passed = 0;
  bool infra = false;
  for (const auto &test : tests) {
    if (!id.empty() && test.id != id) continue;
    const auto result = run_test(test, bin, work / test.id, package);
    const auto status = required_text(result, "status");
    if (status == test.spec["expected"].text()) ++passed;
    else ++failed;
    infra |= status == "infrastructure_error";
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

#include "harness_diagnostics.h"
#include "harness_sandbox.h"
#include "job_files.h"
#include "package_record.h"

#include <iostream>
#include <unistd.h>

namespace {
using namespace v5;

constexpr auto task_pin = "8e65b5f5b6e676d6821989f5e24d01ffb205b302941fc06450b7d8629fa90a2a";
constexpr auto oracle_pin = "5c148be2b90b9cfa47922bc267ffe58bcf69f3adc6f5ae27730229d60c1446d4";
constexpr auto protocol_pin = "881b14c501fd6683a3667faaed38dba77a04ef85126a34a372ac1a0dd849e6dd";
constexpr int wall_ms = 30000;
constexpr std::size_t output_bytes = 1048576;

std::string file_hash(const fs::path &path) {
  return sha256(read_file(path, 64 * 1024 * 1024));
}

bool regular(const fs::path &path) {
  return fs::is_regular_file(fs::symlink_status(path));
}

bool executable(const fs::path &path) {
  return regular(path) && ::access(path.c_str(), X_OK) == 0;
}

Json artifact(const fs::path &work, const fs::path &relative, Json &pins) {
  if (!fs::exists(fs::symlink_status(work / relative)))
    return {};
  return Json::parse(diagnostic_artifact(work, relative, pins));
}

void bind(Args &args, const char *mode, const fs::path &path) {
  args.insert(args.end(), {mode, path, path});
}

ProcessResult sandbox_run(Args args, const Args &command, Deadline deadline) {
  const auto limit = std::to_string(output_bytes);
  args.insert(args.end(), {"--", "/usr/bin/prlimit", "--core=0",
                          "--fsize=" + limit + ":" + limit, "--"});
  args.insert(args.end(), command.begin(), command.end());
  return Process(args, {}, output_bytes).finish(deadline);
}

Json score(const Json &cases, const fs::path &work, const fs::path &program,
           const fs::path &runtime) {
  auto rows = Json::array();
  const auto deadline = after_ms(wall_ms);
  std::size_t passed = 0;
  for (const auto &test : cases.items()) {
    const auto id = required_text(test, "id");
    const auto dir = work / "cases" / id;
    check(fs::create_directories(dir / "output"), "Expected new case output");
    save(dir / "input", required_text(test, "input"));
    auto observed = Json::object();
    const auto expected = test["expected"];
    bool pass = false;
    observed.set("id", Json::string(id));
    observed.set("expected", expected);
    observed.set("exit", {});
    observed.set("actual", {});
    auto args = harness_sandbox_base();
    if (!runtime.empty())
      bind(args, "--ro-bind", runtime);
    args.insert(args.end(), {"--ro-bind", program, "/program", "--ro-bind",
                            dir / "input", "/input", "--bind", dir / "output",
                            "/out", "--chdir", "/out"});
    try {
      const auto run = sandbox_run(std::move(args), {"/program", "/input", "/out/actual"},
                                   deadline);
      observed.set("exit", Json::number(run.exit_code));
      save(dir / "stdout", run.out);
      save(dir / "stderr", run.err);
      const auto output = dir / "output/actual";
      Json value;
      if (regular(output)) {
        const auto bytes = read_file(output, output_bytes);
        observed.set("output_path", Json::string(output.lexically_relative(work).string()));
        observed.set("output_sha256", Json::string(sha256(bytes)));
        if (bytes.find('\0') == bytes.npos) {
          try {
            value = Json::parse(bytes);
          } catch (const std::runtime_error &) {
            // Keep the original output bytes even when decoding fails.
          }
        }
      }
      observed.set("actual", value);
      if (expected.is_array()) {
        pass = run.exit_code == 0 && value.is_array() && value.size() == 1 &&
               value.at(0).is_integer() && canonical(value) == canonical(expected);
      } else {
        // Process death or a launcher error doesn't demonstrate input refusal.
        pass = run.exit_code > 0 && run.exit_code < 126 &&
               !run.err.starts_with("bwrap:") && !run.err.starts_with("prlimit:") &&
               !run.err.starts_with("/program: error while loading shared libraries:");
      }
    } catch (const ResourceLimit &error) {
      observed.set("diagnostic", Json::string(error.what()));
    }
    observed.set("passed", Json::boolean(pass));
    passed += pass;
    rows.push(observed);
  }
  auto result = Json::object();
  result.set("executed", Json::number(rows.size()));
  result.set("passed", Json::number(passed));
  result.set("cases", rows);
  return result;
}

std::string blocking_stage(const Json &task, const std::string &pin,
                           const ProcessResult &build, bool legacy,
                           const fs::path &catalog, const Json &decision,
                           const Json &gap, const Json &emission) {
  if (legacy && build.exit_code == 1 && decision.null() && gap.null() &&
      build.err == "Cannot open: " + (catalog / "manifest.json").string() + "\n")
    return "legacy_package_layout";
  const auto kind = gap["diagnosis"]["kind"].text();
  if (kind == "no_qualified_provider" || kind == "clarify" ||
      kind == "unsupported_semantics" || (kind == "planning_failed" && !emission.null()))
    return required_text(check_semantic_refusal(task, pin, build.exit_code, decision,
                                               gap, emission), "first_failed_stage");
  if (kind == "planning_failed")
    return "port_planning";
  if (kind == "build_failed")
    return "emission_or_build";
  if (decision["status"].is_string())
    return "qualified_provider_lookup";
  return "builder_execution";
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 6, "Usage: v5-demand-acceptance build CATALOG PIN FROZEN_DIR NEW_DIR\n"
                   "       v5-demand-acceptance score-control PROGRAM PIN FROZEN_DIR NEW_DIR");
  const std::string mode = argv[1], pin = argv[3];
  const bool control = mode == "score-control";
  check(control || mode == "build", "Unknown demand acceptance mode");
  const auto subject = fs::canonical(argv[2]), frozen = fs::canonical(argv[4]),
             work = fs::weakly_canonical(argv[5]);
  const auto task = pinned_json(frozen / "task.json", task_pin);
  const auto protocol = pinned_json(frozen / "protocol.json", protocol_pin);
  const auto cases = pinned_json(frozen / "development-oracle.json", oracle_pin)["cases"];
  check(cases.is_array() && cases.size() == 13 &&
            protocol["wall_ms"].integer() == wall_ms &&
            protocol["max_output_bytes"].integer() == output_bytes,
        "Frozen demand protocol differs from runner limits");
  const auto self = fs::canonical("/proc/self/exe"), bin = self.parent_path();
  const auto builder = bin / "v5-semantic-build";
  const bool legacy = !control && !fs::exists(subject / "manifest.json");
  const auto pinned = control ? subject : subject / (legacy ? "SHA256SUMS" : "manifest.json");
  check(file_hash(pinned) == pin, "Demand acceptance input pin mismatch");
  check(!control || executable(subject), "Scorer control requires an executable");
  check(fs::create_directory(work), "Use a fresh demand acceptance output directory");

  auto receipt = Json::object(), pins = Json::object();
  auto bindings = Json::array();
  receipt.set("schema", Json::string("unllm.h6-demand-acceptance/1"));
  receipt.set("mode", Json::string(mode));
  receipt.set("subject_sha256", Json::string(pin));
  receipt.set("task_sha256", Json::string(task_pin));
  receipt.set("oracle_sha256", Json::string(oracle_pin));
  receipt.set("protocol_sha256", Json::string(protocol_pin));
  receipt.set("runner_sha256", Json::string(file_hash(self)));
  receipt.set("entry", Json::string(control ? "scorer_control" : "dedicated_typed_entry"));
  receipt.set("ordinary_application_cli_exercised", Json::boolean(false));
  receipt.set("score_wall_ms", Json::number(wall_ms));
  receipt.set("output_limit_bytes", Json::number(output_bytes));
  receipt.set("runtime_model_calls", Json::number(0));
  receipt.set("supplied_operations", Json::number(0));

  auto behavior = Json::parse(R"({"executed":0,"passed":0,"cases":[]})");
  auto program = subject;
  bool emitted = false, passed = false;
  std::string stage;
  int exit = 0;
  if (!control) {
    receipt.set("catalog_layout", Json::string(legacy ? "legacy_bundle" : "reviewed_package"));
    receipt.set("builder_wall_ms", Json::number(wall_ms));
    receipt.set("builder_sha256", Json::string(file_hash(builder)));
    auto tools = Json::object();
    for (const auto *name : {"brick-provider-plan", "unllm_logic_worker"})
      tools.set(name, Json::string(file_hash(bin / name)));
    tools.set("c++", Json::string(file_hash("/usr/bin/c++")));
    receipt.set("build_tool_sha256", tools);
    const auto intake = work / "construction";
    check(fs::create_directory(intake), "Expected new construction directory");
    const auto task_copy = intake / "task.json";
    const auto task_bytes = read_file(frozen / "task.json", 65536);
    check(sha256(task_bytes) == task_pin, "Frozen task changed after preflight");
    save(task_copy, task_bytes);
    const auto build_dir = intake / "build";
    program = build_dir / "program";
    auto args = harness_sandbox_base();
    const fs::path source = UNLLM_SOURCE_DIR;
    bind(args, "--ro-bind", source);
    if (!bin.string().starts_with(source.string() + "/"))
      bind(args, "--ro-bind", bin);
    bind(args, "--ro-bind", subject);
    bind(args, "--bind", intake);
    bind(args, "--ro-bind", task_copy);
    args.insert(args.end(), {"--chdir", intake});
    try {
      const auto result = sandbox_run(std::move(args),
          {builder, "build", subject, pin, task_copy, build_dir}, after_ms(wall_ms));
      save(intake / "stdout", result.out);
      save(intake / "stderr", result.err);
      receipt.set("builder_exit", Json::number(result.exit_code));
      receipt.set("builder_diagnostic", Json::string(result.err));
      const fs::path build = "construction/build";
      const auto decision = artifact(work, build / "decision.json", pins);
      const auto gap = artifact(work, build / "gap.json", pins);
      const auto emission = artifact(work, build / "emission.json", pins);
      receipt.set("decision", decision);
      receipt.set("gap", gap);
      const auto providers = emission["providers"];
      if (providers.is_array() && providers.size() == 1)
        bindings = providers.at(0)["plan"]["steps"];
      if (result.exit_code == 0 && executable(program)) {
        check(bindings.is_array() && bindings.size() && decision["status"].text() == "selected",
              "Executable omitted the selected plan");
        emitted = true;
      } else if (result.exit_code == 0) {
        stage = "missing_executable";
        exit = 1;
      } else {
        stage = blocking_stage(task, pin, result, legacy, subject, decision, gap, emission);
        exit = stage == "builder_execution" ? 1 : 2;
      }
    } catch (const ResourceLimit &error) {
      receipt.set("builder_diagnostic", Json::string(error.what()));
      stage = "builder_budget";
      exit = 2;
    }
  }
  if (control || emitted) {
    receipt.set("program_sha256", Json::string(file_hash(program)));
    const auto runtime_path = subject / "bundle/runtime";
    const auto runtime = !control && fs::is_directory(runtime_path) ? runtime_path : fs::path{};
    behavior = score(cases, work, program, runtime);
    passed = behavior["passed"].integer() == static_cast<std::int64_t>(cases.size());
    if (!passed) {
      stage = "behavior_verification";
      exit = 3;
    }
  }
  receipt.set("emitted", Json::boolean(emitted));
  receipt.set("application_delivered", Json::boolean(emitted && passed));
  receipt.set("all_cases_passed", Json::boolean(passed));
  receipt.set("first_blocking_stage", stage.empty() ? Json{} : Json::string(stage));
  receipt.set("selected_bindings", bindings);
  receipt.set("behavior", behavior);
  receipt.set("artifacts", pins);
  const auto staged_receipt = work / ".receipt";
  save(staged_receipt, canonical(receipt) + "\n");
  flush_job_path(staged_receipt);
  fs::rename(staged_receipt, work / "receipt.json");
  flush_job_path(work, true);
  if (emitted)
    check(fs::remove(program), "Could not release the disposable executable");
  std::cout << "Demand acceptance receipt " << (work / "receipt.json") << '\n';
  return exit;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

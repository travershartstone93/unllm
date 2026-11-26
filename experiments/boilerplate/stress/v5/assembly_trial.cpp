#include "assembly_emit.h"
#include "dependency_search.h"
#include "package_record.h"
#include <charconv>
#include <iostream>
#include <set>

namespace {
using namespace v5;
const fs::path repo = UNLLM_SOURCE_DIR;
const fs::path tests = repo / "experiments/boilerplate/stress/v5";

Json plan_chain(const fs::path &bundle, const fs::path &bin,
                const fs::path &dir, const Json &goal, bool handoff) {
  auto required = Json::object(), outcomes = Json::array();
  const auto effects = string_list(goal["outcome_sequence"]);
  for (const auto &effect : effects) {
    auto op = Json::object();
    op.set("outcome", Json::string(effect));
    op.set("parameters", Json::object());
    outcomes.push(op);
  }
  required.set("operations", outcomes);
  required.set("uncovered", Json::array());
  auto candidates = Json::array();
  auto schema = Json::parse(read_file(bundle / "providers/contracts.json"));
  for (auto row : schema["providers"].items())
    if (std::find(effects.begin(), effects.end(), row["effect"].text()) !=
        effects.end())
      candidates.push(row);
  return emit_requirements(bundle, bin, dir, required_text(goal, "input"),
                           required_text(goal, "output"), required, candidates,
                           {}, {}, handoff);
}

Json check_hash_contract(const fs::path &pkg, const Json &manifest,
                         const Json &goal,
                         const std::vector<AssemblyStep> &steps) {
  auto files = manifest["files"];
  auto view = pinned_json(pkg / "semantic-ports.json",
                          required_text(files, "semantic-ports.json"));
  auto contracts = pinned_json(pkg / "contracts.json",
                               required_text(files, "contracts.json"));
  for (const auto &step : steps) {
    if (step.to != "integers")
      continue;
    for (auto port : view.items()) {
      const auto need = goal["semantic_output"];
      if (port["binding"].text() != step.binding ||
          port["provider"].text() != step.owner ||
          port["direction"].text() != "output" ||
          port["role_status"].text() != "observed" ||
          port["cardinality_status"].text() != "observed" ||
          port["role"].text() != need["role"].text() ||
          port["unit_status"].text() != need["unit_status"].text() ||
          port["cardinality"].text() != need["cardinality"].text())
        continue;
      for (auto contract : contracts.items())
        if (contract["provider_id"].text() == step.owner &&
            contract["capability_id"].text() == step.binding &&
            contract["interface"]["callable"].text() == step.callable &&
            contract["qualification"]["level"].text() ==
                "ordinary-emission-tested" &&
            contract["source"]["header"].text() == "headers/" + step.header &&
            contract["source"]["implementation_sha256"].text() ==
                files["bundle/headers/" + step.header].text() &&
            record_hash(contract) == port["contract_hash"].text())
          return port;
    }
  }
  throw std::runtime_error(
      "No reviewed measurement with the requested role, unit and cardinality");
}

struct Build {
  fs::path dir;
  Args modules, objects;

  ProcessResult compile_unit(const std::string &source,
                             const std::string &object) const {
    Args command{"c++", "-std=c++17", "-fPIC", "-Ibricks"};
    Args pkg{"pkg-config", "--cflags"};
    pkg.insert(pkg.end(), modules.begin(), modules.end());
    std::istringstream flags(run(pkg));
    for (std::string flag; flags >> flag;)
      command.push_back(flag);
    command.insert(command.end(), {"-c", source, "-o", object});
    return Process(command, dir).finish(after_ms(60000));
  }

  ProcessResult link(const std::string &binary, const Args &parts,
                     bool omit_hash = false) const {
    Args command{"c++", "-o", binary}, pkg{"pkg-config", "--libs"};
    command.insert(command.end(), parts.begin(), parts.end());
    for (const auto &module : modules)
      if (!omit_hash || module != "libxxhash")
        pkg.push_back(module);
    std::istringstream flags(run(pkg));
    for (std::string flag; flags >> flag;)
      command.push_back(flag);
    return Process(command, dir).finish(after_ms(60000));
  }
};

void compiler_check(const fs::path &log, const ProcessResult &result) {
  save(log, result.out + result.err);
  check(result.exit_code == 0, "Build failed. See " + log.string());
}

Json stage_source(const fs::path &pkg, const Json &manifest,
                  const fs::path &dir, const Json &planned,
                  AppDependencies &dependencies) {
  const auto bundle = pkg / "bundle";
  auto selected = Json::array();
  const auto needed = string_list(planned["providers"].at(0)["bricks"]);
  std::set<std::string> remaining(needed.begin(), needed.end());
  LocalModules local;
  for (auto component :
       Json::parse(read_file(bundle / "components.json")).items())
    if (remaining.erase(component["id"].text())) {
      selected.push(component);
      for (const auto &name : string_list(component["packages"]))
        add_direct(dependencies, local, {}, name);
    }
  check(remaining.empty(), "Incomplete selected component inventory");
  fs::create_directory(dir / "components");
  save(dir / "components/helpers.json", canonical(selected));
  save(dir / "components/emission.json", canonical(planned));
  run({repo / "experiments/boilerplate/integrated/stage-headers.sh", bundle},
      dir);
  auto inventory = Json::object();
  std::istringstream deps(read_file(dir / "components/header-deps.txt"));
  std::set<fs::path> staged;
  for (std::string source; deps >> source;) {
    const auto tail = source.substr(source.find('/') + 1);
    const auto path = dir / "bricks" / tail;
    const auto hash = sha256(read_file(path));
    check(hash == required_text(manifest["files"], "bundle/" + source),
          "Staged source is not byte-identical to the pinned header");
    auto entry = Json::object();
    entry.set("staged", Json::string("bricks/" + tail));
    entry.set("sha256", Json::string(hash));
    inventory.set(source, entry);
    staged.insert(path);
  }
  for (const auto &entry : fs::recursive_directory_iterator(dir / "bricks"))
    if (entry.is_regular_file())
      check(staged.contains(entry.path()), "Untracked staged header");
  check(inventory.size() > 0, "No reused source staged");
  return inventory;
}

Json stage_notices(const fs::path &pkg, const Json &manifest,
                   const fs::path &dir) {
  auto hashes = Json::object();
  fs::create_directory(dir / "notices");
  auto put = [&](const std::string &name, const std::string &bytes) {
    save(dir / "notices" / name, bytes);
    hashes.set(name, Json::string(sha256(bytes)));
  };
  put("project-LICENSE", read_file(repo / "LICENSE"));
  for (const std::string name : {"text-measures-LICENSE", "xxhash-LICENSE"}) {
    const auto path = "notices/" + name;
    const auto bytes = read_file(pkg / path);
    check(sha256(bytes) == required_text(manifest["files"], path),
          "Staged notice digest mismatch");
    put(name, bytes);
  }
  return hashes;
}

std::string unhex(const std::string &text) {
  check(text.size() % 2 == 0, "Invalid fixture hex");
  std::string bytes;
  for (std::size_t i = 0; i < text.size(); i += 2) {
    unsigned n = 0;
    const char *end = text.data() + i + 2;
    const auto [tail, ec] = std::from_chars(text.data() + i, end, n, 16);
    check(tail == end && ec == std::errc(), "Invalid fixture hex digit");
    bytes.push_back(static_cast<char>(n));
  }
  return bytes;
}

std::string gzip(const fs::path &dir, const std::string &text) {
  save(dir / "raw", text);
  return run({"gzip", "-n", "-c", dir / "raw"});
}

ProcessResult execute_integration(const fs::path &exe, const fs::path &dir,
                                  const std::string &compressed, bool missing,
                                  bool blocked) {
  fs::create_directories(dir / "tmp");
  fs::create_directory(dir / "output");
  if (blocked) {
    fs::create_directory(dir / "output/result");
    save(dir / "output/result/sentinel", "kept");
  } else {
    save(dir / "output/result", "kept");
  }
  Args args{"prlimit",
            "--core=0",
            "--",
            "bwrap",
            "--unshare-all",
            "--die-with-parent",
            "--clearenv",
            "--ro-bind",
            "/usr",
            "/usr",
            "--symlink",
            "usr/lib",
            "/lib",
            "--symlink",
            "usr/lib",
            "/lib64",
            "--dev",
            "/dev",
            "--bind",
            dir / "tmp",
            "/tmp",
            "--setenv",
            "TMPDIR",
            "/tmp",
            "--ro-bind",
            exe,
            "/program",
            "--bind",
            dir / "output",
            "/out"};
  if (!missing) {
    save(dir / "input.gz", compressed);
    args.insert(args.end(), {"--ro-bind", dir / "input.gz", "/input"});
  }
  args.insert(args.end(),
              {"--chdir", "/out", "/program", "/input", "/out/result"});
  auto result = Process(args).finish(after_ms(10000));
  save(dir / "stdout", result.out);
  save(dir / "stderr", result.err);
  return result;
}

Json verify_case(const fs::path &exe, const fs::path &dir,
                 const std::string &compressed, const Json &expected,
                 const std::string &error = {}, bool missing = false,
                 bool blocked = false) {
  const auto result =
      execute_integration(exe, dir, compressed, missing, blocked);
  check(fs::is_empty(dir / "tmp"),
        "Decoded input leaked after " + dir.string());
  const auto output = dir / "output";
  check(std::distance(fs::directory_iterator(output),
                      fs::directory_iterator{}) == 1,
        "Output staging file leaked");
  const auto actual =
      read_file(output / (blocked ? "result/sentinel" : "result"));
  if (error.empty())
    check(result.exit_code == 0 &&
              canonical(Json::parse(actual)) == canonical(expected),
          "Independent JSON oracle failed in " + dir.string());
  else
    check(
        result.exit_code == 1 && actual == "kept" &&
            result.err.starts_with(error),
        "Failure did not preserve the destination or had the wrong diagnostic");
  auto record = Json::object();
  record.set("exit", Json::number(result.exit_code));
  record.set("input_sha256", Json::string(sha256(compressed)));
  record.set("output_sha256", Json::string(sha256(actual)));
  record.set("cleanup", Json::boolean(true));
  record.set("diagnostic_prefix", Json::string(error));
  return record;
}

Json verify_program(const fs::path &exe, const fs::path &work) {
  const auto spec = Json::parse(read_file(tests / "hash_transfer.json"));
  Json checks = Json::object();
  for (auto fixture : spec["fixtures"].items()) {
    const auto name = required_text(fixture, "name");
    const auto bytes = fixture.contains("file_hex")
                           ? unhex(fixture["file_hex"].text())
                           : fixture["file"].text();
    checks.set(name, verify_case(exe, work / name, gzip(work, bytes),
                                 fixture["expected"].at(0)));
  }
  const auto first = gzip(work, "a"), second = gzip(work, "bc\n");
  const auto abc = Json::parse("[852579327]");
  checks.set("concatenated",
             verify_case(exe, work / "concatenated", first + second, abc));
  auto bad = second;
  bad.at(bad.size() - 8) ^= 1; // Corrupt the later member's footer CRC32.
  const std::string decode = "h3: gzip_intermediate:";
  checks.set(
      "corrupt_later_member",
      verify_case(exe, work / "corrupt_later_member", first + bad, {}, decode));
  checks.set("truncated",
             verify_case(exe, work / "truncated",
                         second.substr(0, second.size() - 2), {}, decode));
  checks.set("missing",
             verify_case(exe, work / "missing", {}, {}, decode, true));
  checks.set("failed_publish",
             verify_case(exe, work / "failed_publish", first + second, {},
                         "h3: publish:", false, true));
  return checks;
}

Json controls(const Build &build, const std::vector<AssemblyStep> &steps,
              const fs::path &work) {
  auto results = Json::object();
  auto duplicate = build.objects;
  duplicate.push_back(build.objects.front());
  const auto dupe = build.link("duplicate", duplicate);
  save(work / "duplicate.log", dupe.err);
  check(dupe.exit_code != 0 &&
            dupe.err.find("multiple definition") != dupe.err.npos &&
            dupe.err.find("h3_step_0") != dupe.err.npos,
        "Duplicate symbol control failed");
  results.set("duplicate_symbol", Json::string("h3_step_0"));
  const auto missing = build.link("unlinked", build.objects, true);
  save(work / "missing-dependency.log", missing.err);
  check(missing.exit_code != 0 &&
            missing.err.find("undefined reference") != missing.err.npos &&
            missing.err.find("XXH32") != missing.err.npos,
        "Missing dependency control failed");
  results.set("missing_dependency", Json::string("XXH32"));

  const auto first = gzip(work, "abc\n");
  for (bool drop_owner : {true, false}) {
    const std::string name = drop_owner ? "early_release" : "unhandled";
    save(build.dir / (name + ".cpp"),
         assembly_main(steps, drop_owner, !drop_owner));
    compiler_check(work / (name + "-compile.log"),
                   build.compile_unit(name + ".cpp", name + ".o"));
    auto parts = build.objects;
    parts.back() = name + ".o";
    compiler_check(work / (name + "-link.log"), build.link(name, parts));
    if (drop_owner) {
      const auto broken = verify_case(build.dir / name, work / name, first, {},
                                      "h3: decoded_text: Cannot open text");
      results.set(name, broken);
    } else {
      const auto execution = execute_integration(build.dir / name, work / name,
                                                 "not gzip", false, false);
      check(execution.exit_code != 0 && !execution.err.starts_with("h3: ") &&
                execution.err.find("terminate") != execution.err.npos &&
                read_file(work / name / "output/result") == "kept",
            "Unhandled error control failed");
      results.set(name, Json::number(execution.exit_code));
    }
  }
  return results;
}
void check_wrong_unit(const fs::path &pkg, const Json &manifest,
                      const fs::path &bin, const fs::path &work,
                      const Json &goal) {
  fs::create_directory(work);
  auto wrong = goal.clone();
  wrong.set("outcome_sequence",
            Json::parse(R"(["original_bytes","byte_lengths"])"));
  const auto planned =
      plan_chain(pkg / "bundle", bin, work, wrong, true)["providers"].at(0);
  check(planned["status"].text() == "complete",
        "Wrong measurement must pass structural port planning");
  const auto steps = assembly_steps(planned["integration_ir"]);
  try {
    check_hash_contract(pkg, manifest, goal, steps);
  } catch (const std::runtime_error &error) {
    const std::string detail = error.what();
    check(detail == "No reviewed measurement with the requested role, unit and "
                    "cardinality",
          "Unexpected failure in the wrong-unit control");
    save(work / "diagnostic", detail);
    return;
  }
  throw std::runtime_error("Structural match admitted the wrong measurement");
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-assembly-trial PACKAGE PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), work = fs::absolute(argv[3]);
  verify_bundle(pkg, argv[2]);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto manifest = pinned_json(pkg / "manifest.json", argv[2]);
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             bundle = pkg / "bundle";
  const auto goal = Json::parse(read_file(tests / "h3_assembly_goal.json"));
  const auto bound = work / "bound", ref = work / "reference",
             project = work / "project";
  fs::create_directory(bound);
  fs::create_directory(ref);
  fs::create_directory(project);
  const auto result = plan_chain(bundle, bin, bound, goal, true);
  const auto emitted = result["providers"].at(0);
  const auto baseline =
      plan_chain(bundle, bin, ref, goal, false)["providers"].at(0);
  check(!baseline.contains("integration_ir") &&
            canonical(baseline["plan"]) == canonical(emitted["plan"]) &&
            baseline["source"].text() == emitted["source"].text() &&
            emitted["status"].text() == "complete",
        "Integration mode changed the native plan");
  const auto ir = emitted["integration_ir"];
  const auto steps = assembly_steps(ir);
  const auto semantic = check_hash_contract(pkg, manifest, goal, steps);
  AppDependencies apps;
  const auto reused = stage_source(pkg, manifest, project, result, apps);
  const auto notices = stage_notices(pkg, manifest, project);
  const auto units = emit_assembly(project, steps);
  Build build{project, Args(apps.direct.begin(), apps.direct.end()), {}};
  save(project / "dependency-lock.json", canonical(dependency_lock(apps)));
  for (std::size_t i = 0; i < steps.size() + 1; ++i) {
    const auto name = i == steps.size() ? "app" : "step_" + std::to_string(i);
    const auto object = name + ".o";
    compiler_check(project / (name + "-compile.log"),
                   build.compile_unit(name + ".cpp", object));
    build.objects.push_back(object);
  }
  compiler_check(project / "link.log", build.link("program", build.objects));
  auto manifest_out = Json::object();
  manifest_out.set("schema", Json::string("unllm.multifile-trial/1"));
  manifest_out.set("catalog_sha256", Json::string(argv[2]));
  manifest_out.set("goal_sha256", Json::string(digest(goal)));
  manifest_out.set("native_plan_sha256", Json::string(digest(emitted["plan"])));
  manifest_out.set("integration_ir_sha256", Json::string(digest(ir)));
  manifest_out.set("semantic_output", semantic);
  manifest_out.set("reused_headers", reused);
  manifest_out.set("source_notices", notices);
  manifest_out.set("emitted_units", units);
  manifest_out.set("app_sha256",
                   Json::string(sha256(read_file(project / "app.cpp"))));
  manifest_out.set("declarations_sha256",
                   Json::string(sha256(read_file(project / "steps.hpp"))));
  manifest_out.set(
      "dependency_lock_sha256",
      Json::string(sha256(read_file(project / "dependency-lock.json"))));
  manifest_out.set("target", Json::string(run({"c++", "-dumpmachine"})));
  manifest_out.set("compiler", Json::string(run({"c++", "--version"})));
  manifest_out.set("binary_sha256",
                   Json::string(sha256(read_file(project / "program"))));
  manifest_out.set(
      "ownership",
      Json::parse(
          R"({"decoded_bytes":"owned temporary filename until the eager read returns","output":"owned sibling temporary until rename succeeds"})"));
  const auto checks = verify_program(project / "program", work);
  manifest_out.set(
      "oracle_fixture_sha256",
      Json::string(sha256(read_file(tests / "hash_transfer.json"))));
  manifest_out.set("behavior_receipt_sha256", Json::string(digest(checks)));
  auto receipt = Json::object();
  receipt.set("cases", checks);
  auto negative = controls(build, steps, work);
  check_wrong_unit(pkg, manifest, bin, work / "wrong_unit", goal);
  negative.set("wrong_unit", Json::string("rejected_before_emission"));
  receipt.set("negative_controls", negative);
  save(project / "manifest.json", canonical(manifest_out));
  receipt.set("manifest_sha256",
              Json::string(sha256(read_file(project / "manifest.json"))));
  save(work / "receipt.json", canonical(receipt));
  std::cout << steps.size() + 1 << " translation units, " << checks.size()
            << " behavior checks and " << receipt["negative_controls"].size()
            << " integration controls passed\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

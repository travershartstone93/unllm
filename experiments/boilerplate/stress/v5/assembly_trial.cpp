#include "assembly_build.h"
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

Json plan_operations(const fs::path &bundle, const fs::path &bin,
                     const fs::path &dir, const Json &goal,
                     const Json &outcomes, bool handoff) {
  auto required = Json::object();
  required.set("operations", outcomes);
  required.set("uncovered", Json::array());
  std::set<std::string> effects;
  for (auto op : outcomes.items())
    effects.insert(required_text(op, "outcome"));
  auto candidates = Json::array();
  auto schema = Json::parse(read_file(bundle / "providers/contracts.json"));
  for (auto row : schema["providers"].items())
    if (effects.contains(row["effect"].text()))
      candidates.push(row);
  return emit_requirements(bundle, bin, dir, required_text(goal, "input"),
                           required_text(goal, "output"), required, candidates,
                           {}, {}, handoff);
}

Json plan_chain(const fs::path &bundle, const fs::path &bin,
                const fs::path &dir, const Json &goal, bool handoff) {
  auto outcomes = Json::array();
  for (const auto &effect : string_list(goal["outcome_sequence"])) {
    auto op = Json::object();
    op.set("outcome", Json::string(effect));
    op.set("parameters", Json::object());
    outcomes.push(op);
  }
  return plan_operations(bundle, bin, dir, goal, outcomes, handoff);
}

struct MeasurementContract {
  Json port, source;
};

MeasurementContract measurement_contract(const fs::path &pkg,
                                         const Json &manifest, const Json &need,
                                         const AssemblyStep &step) {
  const auto files = manifest["files"];
  const auto view = pinned_json(pkg / "semantic-ports.json",
                                required_text(files, "semantic-ports.json"));
  const auto contracts = pinned_json(pkg / "contracts.json",
                                     required_text(files, "contracts.json"));
  for (auto port : view.items()) {
    if (port["binding"].text() != step.binding ||
        port["provider"].text() != step.owner ||
        port["direction"].text() != "output" ||
        port["role_status"].text() != "observed" ||
        port["cardinality_status"].text() != "observed" ||
        port["role"].text() != need["role"].text() ||
        port["unit_status"].text() != need["unit_status"].text() ||
        port["cardinality"].text() != need["cardinality"].text() ||
        !port.contains("unit") || port["unit"].dump() != need["unit"].dump())
      continue;
    for (auto contract : contracts.items()) {
      const auto interface = contract["interface"];
      const auto source = contract["source"];
      if (contract["provider_id"].text() != step.owner ||
          contract["capability_id"].text() != step.binding ||
          interface["callable"].text() != step.callable ||
          interface["structural_input"].text() != step.from ||
          interface["structural_output"].text() != step.to ||
          contract["qualification"]["level"].text() !=
              "ordinary-emission-tested" ||
          source["header"].text() != "headers/" + step.header ||
          source["implementation_sha256"].text() !=
              files["bundle/headers/" + step.header].text() ||
          record_hash(contract) != port["contract_hash"].text())
        continue;
      PinnedEvidence evidence(pkg, files);
      const auto refs = string_list(port["evidence"]);
      check(!refs.empty(), "Measurement has no reviewed evidence");
      for (const auto &ref : refs)
        evidence.check_reference(ref);
      return {port, source};
    }
  }
  throw std::runtime_error(
      "No reviewed measurement with the requested role, unit and cardinality");
}

Json check_hash_contract(const fs::path &pkg, const Json &manifest,
                         const Json &goal,
                         const std::vector<AssemblyStep> &steps) {
  check(steps.size() >= 2 && steps[steps.size() - 2].to == "integers",
        "Missing measurement producer");
  return measurement_contract(pkg, manifest, goal["semantic_output"],
                              steps[steps.size() - 2])
      .port;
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
                   const fs::path &dir,
                   std::initializer_list<std::string> upstream = {
                       "text-measures-LICENSE", "xxhash-LICENSE"}) {
  auto hashes = Json::object();
  fs::create_directory(dir / "notices");
  auto put = [&](const std::string &name, const std::string &bytes) {
    save(dir / "notices" / name, bytes);
    hashes.set(name, Json::string(sha256(bytes)));
  };
  put("project-LICENSE", read_file(repo / "LICENSE"));
  for (const auto &name : upstream) {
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
                                  const std::string &input, bool missing,
                                  bool blocked,
                                  const char *input_file = "input.gz") {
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
    save(dir / input_file, input);
    args.insert(args.end(), {"--ro-bind", dir / input_file, "/input"});
  }
  args.insert(args.end(),
              {"--chdir", "/out", "/program", "/input", "/out/result"});
  auto result = Process(args).finish(after_ms(10000));
  save(dir / "stdout", result.out);
  save(dir / "stderr", result.err);
  return result;
}

Json verify_case(const fs::path &exe, const fs::path &dir,
                 const std::string &input, const Json &expected,
                 const std::string &error = {}, bool missing = false,
                 bool blocked = false, bool text_files = false) {
  const auto result = execute_integration(
      exe, dir, input, missing, blocked, text_files ? "input.txt" : "input.gz");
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
              (text_files
                   ? actual == expected.text()
                   : canonical(Json::parse(actual)) == canonical(expected)),
          "Independent output oracle failed in " + dir.string());
  else
    check(
        result.exit_code == 1 && actual == "kept" &&
            result.err.starts_with(error),
        "Failure did not preserve the destination or had the wrong diagnostic");
  auto record = Json::object();
  record.set("exit", Json::number(result.exit_code));
  record.set("input_sha256", Json::string(sha256(input)));
  record.set("output_sha256", Json::string(sha256(actual)));
  record.set("cleanup", Json::boolean(true));
  record.set("diagnostic_prefix", Json::string(error));
  return record;
}

Json measurement_fixtures(const fs::path &exe, const fs::path &work,
                          const fs::path &fixture_file,
                          const std::string &binding) {
  const auto spec = Json::parse(read_file(fixture_file));
  const auto goals = spec["goals"].items();
  const auto goal =
      std::find_if(goals.begin(), goals.end(), [&](const auto &row) {
        return row["reference_binding"].text() == binding;
      });
  check(goal != goals.end(), "Missing independent measurement fixture");
  const auto index = std::distance(goals.begin(), goal);
  Json checks = Json::object();
  for (auto fixture : spec["fixtures"].items()) {
    const auto name = required_text(fixture, "name");
    const auto bytes = fixture.contains("file_hex")
                           ? unhex(fixture["file_hex"].text())
                           : fixture["file"].text();
    checks.set(name, verify_case(exe, work / name, gzip(work, bytes),
                                 fixture["expected"].at(index)));
  }
  return checks;
}

Json verify_program(const fs::path &exe, const fs::path &work) {
  auto checks = measurement_fixtures(exe, work, tests / "hash_transfer.json",
                                     "line_xxh32");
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

MeasurementType lower_type(const Json &port) {
  using namespace generated;
  if (port["role"].text() == "record_byte_length" &&
      port["unit_status"].text() == "observed" && port["unit"].text() == "byte")
    return {MeasurementRole::record_byte_length, MeasurementUnit::byte};
  if (port["role"].text() == "record_xxh32_seed_zero" &&
      port["unit_status"].text() == "not-applicable" &&
      port["unit"].dump() == "null")
    return {MeasurementRole::record_xxh32_seed_zero,
            MeasurementUnit::not_applicable};
  throw Unsupported("No C++ lowering for the admitted measurement");
}

Json mapped_error(const fs::path &dir, const Json &map, const Json &errors) {
  const auto file = required_text(map, "file");
  check(sha256(read_file(dir / file)) == required_text(map, "file_sha256"),
        "Source map does not apply to the generated file");
  check(errors["version"].text() == "2.1.0" && errors["runs"].is_array() &&
            errors["runs"].size() == 1,
        "Expected one GCC SARIF diagnostic run");
  const auto results = errors["runs"].at(0)["results"];
  check(results.is_array(), "Expected structured compiler results");
  Json mapped = Json::array();
  for (auto diagnostic : results.items()) {
    if (diagnostic["level"].text() != "error")
      continue;
    const auto locations = diagnostic["locations"];
    check(locations.size() && locations.is_array(),
          "Compiler error has no source location");
    const auto site = locations.at(0)["physicalLocation"];
    const auto message = required_text(diagnostic["message"], "text");
    check(site["artifactLocation"]["uri"].text() == file &&
              site["region"]["startLine"].integer() == map["line"].integer() &&
              message.find(map["producer"]["port"]["role"].text()) !=
                  std::string::npos &&
              message.find(map["consumer"]["required_port"]["role"].text()) !=
                  std::string::npos,
          "Unexpected compiler error at the typed measurement connection");
    auto item = map.clone();
    item.set("diagnostic", diagnostic);
    mapped.push(item);
  }
  check(mapped.size() > 0,
        "No compiler error at the typed measurement connection");
  return mapped;
}

void check_stale_map(const fs::path &project, const Json &map,
                     const Json &errors) {
  auto stale = map.clone();
  stale.set("file_sha256", Json::string(std::string(64, '0')));
  try {
    mapped_error(project, stale, errors);
  } catch (const std::runtime_error &error) {
    check(std::string(error.what()) ==
              "Source map does not apply to the generated file",
          "Unexpected failure in the stale source map control");
    return;
  }
  throw std::runtime_error("A stale source map accepted a compiler diagnostic");
}

Json typed_build(const fs::path &pkg, const Json &manifest,
                 const fs::path &work, const Json &plan,
                 const MeasurementContract &actual,
                 const MeasurementContract &required, bool inject_wrong_edge) {
  const auto ir = plan["providers"].at(0)["integration_ir"];
  const auto steps = assembly_steps(ir);
  const auto &producer = steps[steps.size() - 2];
  const auto &sink = steps.back();
  check(actual.port["binding"].text() == producer.binding &&
            actual.port["provider"].text() == producer.owner &&
            actual.port["cardinality"].text() == "per_input_item" &&
            required.port["cardinality"].text() == "per_input_item",
        "Measurement contract does not match the lowered edge");
  const MeasurementEdge edge{lower_type(actual.port),
                             lower_type(required.port)};
  check((edge.produced != edge.required) == inject_wrong_edge,
        "Measurement contract mismatch at normal lowering");
  const auto project = work / "project";
  fs::create_directories(project);
  AppDependencies apps;
  auto record = Json::object();
  record.set("reused_headers",
             stage_source(pkg, manifest, project, plan, apps));
  record.set("source_notices", stage_notices(pkg, manifest, project));
  const auto lock = canonical(dependency_lock(apps));
  save(project / "dependency-lock.json", lock);
  record.set("dependency_lock_sha256", Json::string(sha256(lock)));
  int site = 0;
  const auto runtime = read_file(tests / "measurement_values.hpp");
  save(project / "measurement_values.hpp", runtime);
  record.set("runtime_header_sha256", Json::string(sha256(runtime)));
  record.set("integration_ir_sha256", Json::string(digest(ir)));
  record.set("emitted_units", emit_assembly(project, steps, &edge, &site));
  record.set("declarations_sha256",
             Json::string(sha256(read_file(project / "steps.hpp"))));
  auto map = Json::object();
  map.set("file", Json::string("app.cpp"));
  map.set("file_sha256", Json::string(sha256(read_file(project / "app.cpp"))));
  map.set("line", Json::number(site));
  map.set("lowering", Json::string("measurement_to_json"));
  auto origin = Json::object();
  origin.set("port", actual.port);
  origin.set("source", actual.source);
  map.set("producer", origin);
  auto destination = Json::object();
  destination.set("binding", Json::string(sink.binding));
  destination.set("component", Json::string(sink.owner));
  destination.set("required_port", required.port);
  destination.set("required_source", required.source);
  map.set("consumer", destination);
  save(project / "source-map.json", canonical(map));
  record.set("source_map", map);

  Build build{project, Args(apps.direct.begin(), apps.direct.end()), {}};
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const auto name = "step_" + std::to_string(i);
    compiler_check(project / (name + "-compile.log"),
                   build.compile_unit(name + ".cpp", name + ".o"));
    build.objects.push_back(name + ".o");
  }
  if (inject_wrong_edge) {
    const auto result = build.compile_unit(
        "app.cpp", "app.o",
        {"-fdiagnostics-format=sarif-stderr", "-fdiagnostics-color=never"});
    save(project / "diagnostics.sarif", result.err);
    check(result.exit_code == 1 && !fs::exists(project / "app.o"),
          "Compiler did not reject the invalid measurement connection");
    const auto errors = Json::parse(result.err);
    const auto mapped = mapped_error(project, map, errors);
    check_stale_map(project, map, errors);
    record.set("mapped_errors", mapped);
    record.set("stale_source_map", Json::string("rejected"));
  } else {
    compiler_check(project / "app-compile.log",
                   build.compile_unit("app.cpp", "app.o"));
    build.objects.push_back("app.o");
    compiler_check(project / "link.log", build.link("program", build.objects));
    record.set("binary_sha256",
               Json::string(sha256(read_file(project / "program"))));
  }
  save(project / "manifest.json", canonical(record));
  return record;
}

int typed_trial(const fs::path &pkg, const Json &manifest,
                const std::string &pin, const fs::path &bin,
                const fs::path &work, const Json &hash_goal) {
  auto byte_goal = hash_goal.clone();
  byte_goal.set("outcome_sequence",
                Json::parse(R"(["original_bytes","byte_lengths"])"));
  byte_goal.set(
      "semantic_output",
      Json::parse(
          R"({"role":"record_byte_length","unit":"byte","unit_status":"observed","cardinality":"per_input_item"})"));
  const auto planned = [&](const std::string &name, const Json &goal) {
    const auto path = work / name;
    fs::create_directory(path);
    const auto plan = plan_chain(pkg / "bundle", bin, path, goal, true);
    check(plan["providers"].at(0)["status"].text() == "complete",
          "Native structural planner failed on " + name);
    return plan;
  };
  const auto hash_plan = planned("hash-plan", hash_goal);
  const auto byte_plan = planned("byte-plan", byte_goal);
  const auto contract = [&](const Json &plan, const Json &goal) {
    const auto steps =
        assembly_steps(plan["providers"].at(0)["integration_ir"]);
    return measurement_contract(pkg, manifest, goal["semantic_output"],
                                steps[steps.size() - 2]);
  };
  const auto hash = contract(hash_plan, hash_goal),
             bytes = contract(byte_plan, byte_goal);
  const auto hash_path = work / "checksum", byte_path = work / "bytes";
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.typed-measurement-trial/1"));
  receipt.set("catalog_sha256", Json::string(pin));
  receipt.set("compiler", Json::string(run({"c++", "--version"})));
  receipt.set("target", Json::string(run({"c++", "-dumpmachine"})));
  receipt.set("checksum", typed_build(pkg, manifest, hash_path, hash_plan, hash,
                                      hash, false));
  receipt.set("bytes", typed_build(pkg, manifest, byte_path, byte_plan, bytes,
                                   bytes, false));
  receipt.set("wrong_edge", typed_build(pkg, manifest, work / "wrong-edge",
                                        byte_plan, bytes, hash, true));
  const auto hash_checks =
      verify_program(hash_path / "project/program", hash_path);
  const auto byte_fixture = tests / "measurement_cases.json";
  const auto byte_checks = measurement_fixtures(
      byte_path / "project/program", byte_path, byte_fixture, "byte_lengths");
  receipt.set("checksum_checks", hash_checks);
  receipt.set("byte_checks", byte_checks);
  receipt.set("checksum_fixture_sha256",
              Json::string(sha256(read_file(tests / "hash_transfer.json"))));
  receipt.set("byte_fixture_sha256",
              Json::string(sha256(read_file(byte_fixture))));
  save(work / "receipt.json", canonical(receipt));
  std::cout << hash_checks.size() + byte_checks.size()
            << " behavioral checks passed; wrong edge rejected and mapped\n";
  return 0;
}

void compile_assembly(Build &build, std::size_t steps) {
  for (std::size_t i = 0; i <= steps; ++i) {
    const auto name = i == steps ? "app" : "step_" + std::to_string(i);
    const auto object = name + ".o";
    compiler_check(build.dir / (name + "-compile.log"),
                   build.compile_unit(name + ".cpp", object));
    build.objects.push_back(object);
  }
  compiler_check(build.dir / "link.log", build.link("program", build.objects));
}

Json qualified_configuration(const fs::path &pkg, const Json &manifest,
                             const std::string &outcome) {
  const auto files = manifest["files"];
  const auto contracts = pinned_json(pkg / "contracts.json",
                                     required_text(files, "contracts.json"));
  Json selected;
  for (auto contract : contracts.items()) {
    if (contract["capability_id"].text() != outcome ||
        contract["qualification"]["level"].text() != "ordinary-emission-tested")
      continue;
    check(selected.null(), "Ambiguous qualified configuration contract");
    const auto source = contract["source"];
    const auto header = required_text(source, "header");
    check(header.starts_with("headers/") &&
              required_text(source, "implementation_sha256") ==
                  required_text(files, "bundle/" + header),
          "Configuration source is outside the pinned catalog");
    PinnedEvidence evidence(pkg, files);
    const auto qualification = contract["qualification"];
    evidence.check_reference(required_text(qualification, "independent"));
    evidence.check_reference(required_text(qualification, "integration"));
    selected = contract;
  }
  check(!selected.null(), "No qualified configuration contract for " + outcome);
  return selected;
}

Json reject_configuration_ir(const Json &ir, const ConfigurationAdmission &goal,
                             const std::string &field, const Json &replacement,
                             const std::string &diagnostic) {
  auto altered = ir.clone();
  bool mutated = false;
  for (auto step : altered["steps"].items())
    if (step["id"].text() == goal.contract["capability_id"].text()) {
      step.set(field, replacement);
      mutated = true;
    }
  check(mutated, "Configuration control has no binding to alter");
  try {
    assembly_steps(altered, &goal);
  } catch (const std::runtime_error &error) {
    check(error.what() == diagnostic,
          "Unexpected configuration lowering error");
    return Json::string(diagnostic);
  }
  throw std::runtime_error("Altered configuration reached source emission");
}

Json build_configured(const fs::path &pkg, const Json &manifest,
                      const fs::path &dir, const Json &plan,
                      const ConfigurationAdmission &admitted) {
  const auto provider = plan["providers"].at(0);
  check(provider["status"].text() == "complete",
        "Configuration plan was incomplete");
  const auto ir = provider["integration_ir"];
  const auto steps = assembly_steps(ir, &admitted);
  const auto project = dir / "project";
  fs::create_directory(project);
  auto receipt = Json::object();
  AppDependencies apps;
  receipt.set("reused_headers",
              stage_source(pkg, manifest, project, plan, apps));
  receipt.set("source_notices",
              stage_notices(pkg, manifest, project, {"text-measures-LICENSE"}));
  const auto lock = canonical(dependency_lock(apps));
  save(project / "dependency-lock.json", lock);
  receipt.set("dependency_lock_sha256", Json::string(sha256(lock)));
  receipt.set("integration_ir_sha256", Json::string(digest(ir)));
  receipt.set("requirements_sha256",
              Json::string(sha256(read_file(dir / "requirements.json"))));
  const auto sources = emit_assembly(project, steps);
  save(project / "source-map.json", canonical(sources));
  receipt.set("emitted_units", sources);
  const auto decls = sha256(read_file(project / "steps.hpp"));
  receipt.set("declarations_sha256", Json::string(decls));
  receipt.set("app_sha256",
              Json::string(sha256(read_file(project / "app.cpp"))));
  Build build{project, Args(apps.direct.begin(), apps.direct.end()), {}};
  compile_assembly(build, steps.size());
  receipt.set("binary_sha256",
              Json::string(sha256(read_file(project / "program"))));
  return receipt;
}

int configuration_trial(const fs::path &pkg, const Json &manifest,
                        const std::string &pin, const fs::path &bin,
                        const fs::path &work) {
  const auto fixture_bytes = read_file(tests / "h3_configuration_cases.json");
  const auto fixture = Json::parse(fixture_bytes);
  const auto outcome = required_text(fixture, "outcome");
  const auto contract = qualified_configuration(pkg, manifest, outcome);
  const auto contract_pin = record_hash(contract);
  const auto plan = [&](const fs::path &path, const Json &values,
                        bool handoff = true) {
    check(fs::create_directory(path),
          "Configuration trial path already exists");
    auto op = Json::object(), operations = Json::array();
    op.set("outcome", Json::string(outcome));
    op.set("parameters", values);
    operations.push(op);
    return plan_operations(pkg / "bundle", bin, path, fixture, operations,
                           handoff);
  };
  auto receipt = Json::object(), valid = Json::object(),
       rejected = Json::object();
  for (const auto &[name, values] : fixture["valid"].members()) {
    const auto path = work / name;
    const auto planned = plan(path, values);
    const ConfigurationAdmission admitted{contract, values, contract_pin,
                                          "/r/operations/0/parameters"};
    const auto ordinary = plan(path / "ordinary", values, false);
    const auto native = ordinary["providers"].at(0);
    auto combined = planned["providers"].at(0).clone();
    combined.erase("integration_ir");
    check(canonical(combined) == canonical(native),
          "Configured integration handoff changed ordinary planning");
    auto result = build_configured(pkg, manifest, path, planned, admitted);
    const auto exe = path / "project/program";
    auto checks = Json::object();
    for (auto file : fixture["fixtures"].items()) {
      const auto case_name = required_text(file, "name");
      check(file["input"].is_string() && file[name].is_string(),
            "Configuration oracle is missing exact file bytes");
      checks.set(case_name,
                 verify_case(exe, path / case_name, file["input"].text(),
                             file[name], {}, false, false, true));
    }
    checks.set("missing-input",
               verify_case(exe, path / "missing-input", {}, {},
                           "h3: read_lines:", true, false, true));
    checks.set("failed-publish",
               verify_case(exe, path / "failed-publish", "a\n", {},
                           "h3: publish:", false, true, true));
    result.set("checks", checks);
    result.set("admitted_values", values);
    if (name == "literal") {
      const auto ir = planned["providers"].at(0)["integration_ir"];
      auto controls = Json::object();
      controls.set(
          "changed_value",
          reject_configuration_ir(
              ir, admitted, "bound_parameters",
              Json::parse(
                  R"([{"name":"prefix","schema":"text","value":"changed"}])"),
              "Configured argument disagrees with the admitted value or type: "
              "prefix"));
      controls.set(
          "untrusted_expression",
          reject_configuration_ir(
              ir, admitted, "arguments_cpp",
              Json::parse(R"json(["unreviewed_expression()"])json"),
              "Legacy expression disagrees with typed configuration: prefix"));
      controls.set(
          "removed_argument",
          reject_configuration_ir(
              ir, admitted, "bound_parameters", Json::array(),
              "Configured call has incomplete or extra parameter bindings"));
      result.set("ir_controls", controls);
    }
    save(path / "project/manifest.json", canonical(result));
    valid.set(name, result);
  }
  for (const auto &[name, values] : fixture["invalid"].members()) {
    const auto path = work / name;
    const auto planned = plan(path, values);
    const auto diagnostic = outcome + ".prefix expects \"text\", received " +
                            values["prefix"].dump();
    check(planned["providers"].is_array() && !planned["providers"].size() &&
              planned["interpretation_errors"]["r"].text() == diagnostic &&
              planned["gaps"]["r"].text() == diagnostic &&
              !fs::exists(path / "project"),
          "Invalid configuration escaped native parameter validation");
    rejected.set(name, planned["interpretation_errors"]["r"]);
  }
  receipt.set("schema", Json::string("unllm.typed-configuration-trial/1"));
  receipt.set("catalog_sha256", Json::string(pin));
  receipt.set("provider_contract_sha256", Json::string(contract_pin));
  receipt.set("fixture_sha256", Json::string(sha256(fixture_bytes)));
  receipt.set("compiler", Json::string(run({"c++", "--version"})));
  receipt.set("target", Json::string(run({"c++", "-dumpmachine"})));
  receipt.set("valid", valid);
  receipt.set("rejected", rejected);
  save(work / "receipt.json", canonical(receipt));
  std::cout << valid.size() << " typed settings verified and "
            << rejected.size() << " invalid settings refused before emission\n";
  return 0;
}
} // namespace

int main(int argc, char **argv) try {
  const bool typed = argc == 5 && std::string(argv[1]) == "--typed-trial";
  const bool configuration =
      argc == 5 && std::string(argv[1]) == "--configuration-trial";
  if (typed || configuration) {
    ++argv;
    --argc;
  }
  check(argc == 4,
        "Usage: v5-assembly-trial [--typed-trial|--configuration-trial] "
        "PACKAGE PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), work = fs::absolute(argv[3]);
  verify_bundle(pkg, argv[2]);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto manifest = pinned_json(pkg / "manifest.json", argv[2]);
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             bundle = pkg / "bundle";
  if (configuration)
    return configuration_trial(pkg, manifest, argv[2], bin, work);
  const auto goal = Json::parse(read_file(tests / "h3_assembly_goal.json"));
  if (typed)
    return typed_trial(pkg, manifest, argv[2], bin, work, goal);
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
  compile_assembly(build, steps.size());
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

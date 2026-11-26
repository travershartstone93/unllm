#include "assembly_build.h"
#include "assembly_emit.h"
#include "dependency_search.h"
#include "emission_ledger.h"
#include "package_record.h"
#include "project_revision.h"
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

Json stage_configured(const fs::path &pkg, const Json &manifest,
                      const fs::path &dir, const Json &plan,
                      const ConfigurationAdmission &admitted,
                      AppDependencies &apps,
                      const EmissionRun *emission = nullptr) {
  const auto provider = plan["providers"].at(0);
  check(provider["status"].text() == "complete",
        "Configuration plan was incomplete");
  const auto ir = provider["integration_ir"];
  const auto fields = emission ? bound_parameter_policy(emission->rules)
                               : BoundParameterPolicy::allow_annotations;
  const auto steps = assembly_steps(ir, &admitted, fields);
  const auto project = dir / "project";
  fs::create_directory(project);
  auto receipt = Json::object();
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
  if (emission) {
    auto inputs = Json::object();
    inputs.set("rules", emission->rules);
    inputs.set("rules_sha256", Json::string(digest(emission->rules)));
    inputs.set("emitter_sha256", Json::string(emission->emitter_sha256));
    inputs.set("catalog_manifest_sha256", Json::string(digest(manifest)));
    inputs.set("integration_ir_sha256", receipt["integration_ir_sha256"]);
    inputs.set("requirements_sha256", receipt["requirements_sha256"]);
    inputs.set("parameter_contract_sha256",
               Json::string(admitted.contract_sha256));
    inputs.set("admitted_values_sha256", Json::string(digest(admitted.values)));
    inputs.set("goal_parameters", Json::string(admitted.goal_parameters));
    receipt.set("emitted_units",
                materialize_emission(project, steps, inputs, emission->prior));
  } else {
    const auto sources = emit_assembly(project, steps);
    save(project / "source-map.json", canonical(sources));
    receipt.set("emitted_units", sources);
  }
  const auto decls = sha256(read_file(project / "steps.hpp"));
  receipt.set("declarations_sha256", Json::string(decls));
  receipt.set("app_sha256",
              Json::string(sha256(read_file(project / "app.cpp"))));
  return receipt;
}

Json build_configured(const fs::path &pkg, const Json &manifest,
                      const fs::path &dir, const Json &plan,
                      const ConfigurationAdmission &admitted) {
  AppDependencies apps;
  auto receipt = stage_configured(pkg, manifest, dir, plan, admitted, apps);
  const auto project = dir / "project";
  Build build{project, Args(apps.direct.begin(), apps.direct.end()), {}};
  compile_assembly(build, receipt["emitted_units"].size());
  receipt.set("binary_sha256",
              Json::string(sha256(read_file(project / "program"))));
  return receipt;
}

Json configuration_checks(const fs::path &path, const Json &fixture,
                          const std::string &setting) {
  const auto exe = path / "project/program";
  auto checks = Json::object();
  for (auto file : fixture["fixtures"].items()) {
    const auto case_name = required_text(file, "name");
    check(file["input"].is_string() && file[setting].is_string(),
          "Configuration oracle is missing exact file bytes");
    checks.set(case_name,
               verify_case(exe, path / case_name, file["input"].text(),
                           file[setting], {}, false, false, true));
  }
  checks.set("missing-input",
             verify_case(exe, path / "missing-input", {}, {},
                         "h3: read_lines:", true, false, true));
  checks.set("failed-publish",
             verify_case(exe, path / "failed-publish", "a\n", {},
                         "h3: publish:", false, true, true));
  return checks;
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
    result.set("checks", configuration_checks(path, fixture, name));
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

struct ConfigurationRevision {
  fs::path pkg, bin;
  Json catalog, fixture, contract;
  std::string fixture_pin, contract_pin;

  Json plan(const fs::path &dir, const Json &goal) const {
    check(fs::create_directory(dir), "Revision staging path already exists");
    return plan_operations(pkg / "bundle", bin, dir, fixture,
                           goal["r"]["operations"], true);
  }

  Json build(const fs::path &dir, const Json &goal, const std::string &setting,
             const Json &reference, const PriorObjects &prior = {},
             const EmissionRun *emission = nullptr) const {
    const auto planned = plan(dir, goal);
    const auto values = goal["r"]["operations"].at(0)["parameters"];
    const ConfigurationAdmission admitted{contract, values, contract_pin,
                                          "/r/operations/0/parameters"};
    AppDependencies apps;
    auto materialized =
        stage_configured(pkg, catalog, dir, planned, admitted, apps, emission);
    const auto project = dir / "project";
    const Args modules(apps.direct.begin(), apps.direct.end());
    Build build{project, modules, {}};
    const auto environment = tool_environment(modules);
    check(canonical(environment["pkg_config_lock"]) ==
              read_file(project / "dependency-lock.json"),
          "Revision toolchain disagrees with the dependency lock");
    Args files;
    for (auto step : materialized["emitted_units"].items())
      files.push_back(required_text(step, "file"));
    files.push_back("app.cpp");
    auto objects = Json::object(), actions = Json::object();
    for (const auto &source : files) {
      const auto object = fs::path(source).stem().string() + ".o";
      auto action = Json::object();
      objects.set(object, materialize_object(build, {source, object, {}},
                                             environment, prior, action));
      actions.set(source, action);
      build.objects.push_back(object);
    }
    compiler_check(project / "link.log", build.link("program", build.objects));
    const auto binary = sha256(read_file(project / "program"));
    materialized.set("binary_sha256", Json::string(binary));
    for (const auto &[field, value] : materialized.members())
      check(canonical(value) == canonical(reference[field]),
            "Revision differs from the saved materialization: " + field);
    save(project / "materialization.json", canonical(materialized));
    auto ledger = Json::object();
    ledger.set("schema", Json::string("unllm.incremental-objects/1"));
    ledger.set("environment", environment);
    ledger.set("objects", objects);
    ledger.set("link_order", strings_json(build.objects));
    save(project / "objects.json", canonical(ledger));
    save(dir / "actions.json", canonical(actions));
    const auto checks = configuration_checks(dir, fixture, setting);
    check(canonical(checks) == canonical(reference["checks"]),
          "Revision verification differs from the fixed clean reference");
    auto verification = Json::object();
    verification.set("status", Json::string("passed"));
    verification.set("fixture_sha256", Json::string(fixture_pin));
    verification.set("binary_sha256", Json::string(binary));
    verification.set("checks", checks);
    if (emission)
      verification.set(
          "emission_ledger_sha256",
          Json::string(sha256(read_file(project / "emission-ledger.json"))));
    save(dir / "verification.json", canonical(verification));
    return actions;
  }
};

Json prefix_delta(const Json &goal, const Json &expected,
                  const Json &replacement) {
  auto revised = goal.clone();
  const auto operations = revised["r"]["operations"];
  check(operations.size() == 1, "Expected a single configured operation");
  auto parameters = operations.at(0)["parameters"];
  check(expected.is_string() && parameters["prefix"].is_string() &&
            parameters["prefix"].text() == expected.text(),
        "Prefix delta conflicts with the accepted setting");
  parameters.set("prefix", replacement);
  return revised;
}

Json revision_record(const fs::path &dir, const std::string &project,
                     const std::string &parent, const Json &delta) {
  auto record = Json::object(), artifacts = Json::object();
  record.set("schema", Json::string("unllm.project-revision/1"));
  record.set("project_sha256", Json::string(project));
  record.set("parent_revision_sha256",
             parent.empty() ? Json() : Json::string(parent));
  record.set("goal_delta", delta);
  const auto pin = [&](const fs::path &path) {
    artifacts.set(path.generic_string(),
                  Json::string(sha256(read_file(dir / path))));
  };
  for (const std::string item :
       {"requirements.json", "emission.json", "verification.json"})
    pin(item);
  const auto project_dir = dir / "project";
  const auto emitted =
      Json::parse(read_file(project_dir / "materialization.json"));
  for (const std::string item :
       {"materialization.json", "source-map.json", "dependency-lock.json",
        "objects.json", "program", "app.cpp", "steps.hpp"})
    pin(fs::path("project") / item);
  if (fs::exists(project_dir / "emission-ledger.json"))
    pin("project/emission-ledger.json");
  for (auto unit : emitted["emitted_units"].items())
    pin(fs::path("project") / required_text(unit, "file"));
  for (const auto &[name, header] : emitted["reused_headers"].members())
    pin(fs::path("project") / required_text(header, "staged"));
  for (const auto &[name, hash] : emitted["source_notices"].members())
    pin(fs::path("project/notices") / name);
  const auto ledger = Json::parse(read_file(project_dir / "objects.json"));
  for (const auto &object : string_list(ledger["link_order"]))
    pin(fs::path("project") / object);
  record.set("artifacts", artifacts);
  return record;
}

void require_revision_refusal(const std::function<void()> &attempt,
                              const std::string &reason) {
  try {
    attempt();
  } catch (const std::runtime_error &error) {
    check(error.what() == reason,
          "Unexpected revision refusal: " + std::string(error.what()));
    return;
  }
  throw std::runtime_error("Invalid revision was admitted");
}

void verify_saved_configuration(const fs::path &source, const Json &reference) {
  const auto require_file = [&](const fs::path &file, const std::string &pin) {
    check(sha256(read_file(source / file)) == pin,
          "Saved configuration file changed: " + file.generic_string());
  };
  for (auto unit : reference["emitted_units"].items())
    require_file(required_text(unit, "file"), required_text(unit, "sha256"));
  require_file("app.cpp", required_text(reference, "app_sha256"));
  require_file("steps.hpp", required_text(reference, "declarations_sha256"));
  require_file("dependency-lock.json",
               required_text(reference, "dependency_lock_sha256"));
  require_file("program", required_text(reference, "binary_sha256"));
  for (const auto &[name, header] : reference["reused_headers"].members())
    require_file(required_text(header, "staged"),
                 required_text(header, "sha256"));
  check(canonical(Json::parse(read_file(source / "source-map.json"))) ==
            canonical(reference["emitted_units"]),
        "Saved configuration source map changed");
}

ConfigurationRevision configuration_context(const fs::path &pkg,
                                            const Json &manifest,
                                            const std::string &pin,
                                            const fs::path &bin,
                                            const Json &reference) {
  const auto fixture_bytes = read_file(tests / "h3_configuration_cases.json");
  const auto fixture = Json::parse(fixture_bytes);
  const auto contract =
      qualified_configuration(pkg, manifest, required_text(fixture, "outcome"));
  const ConfigurationRevision trial{pkg,
                                    bin,
                                    manifest,
                                    fixture,
                                    contract,
                                    sha256(fixture_bytes),
                                    record_hash(contract)};
  check(reference["schema"].text() == "unllm.typed-configuration-trial/1" &&
            reference["catalog_sha256"].text() == pin &&
            reference["fixture_sha256"].text() == trial.fixture_pin &&
            reference["provider_contract_sha256"].text() == trial.contract_pin,
        "Saved configuration belongs to a different experiment");
  return trial;
}

int configuration_revision(const fs::path &pkg, const Json &manifest,
                           const std::string &pin, const fs::path &bin,
                           const fs::path &work, const fs::path &origin,
                           const std::string &receipt_pin) {
  const auto reference = pinned_json(origin / "receipt.json", receipt_pin);
  const auto trial = configuration_context(pkg, manifest, pin, bin, reference);
  const auto &fixture = trial.fixture;
  const auto existing = reference["valid"]["empty"],
             revised = reference["valid"]["literal"];
  verify_saved_configuration(origin / "empty/project", existing);
  const auto goal = pinned_json(origin / "empty/requirements.json",
                                required_text(existing, "requirements_sha256"));
  const auto base_value = existing["admitted_values"]["prefix"];
  const auto new_value = revised["admitted_values"]["prefix"];
  const auto updated = prefix_delta(goal, base_value, new_value);
  auto delta = Json::object();
  delta.set("parameter", Json::string("/r/operations/0/parameters/prefix"));
  delta.set("from", base_value);
  delta.set("to", new_value);

  const auto root = fs::canonical(work) / "generated-project";
  ProjectRevisionStore store(root);
  const auto note = root / "user-notes.txt";
  const std::string annotation = "User-owned note for the generated filter.\n";
  save(note, annotation);
  const auto project = sha256(receipt_pin + ":empty");
  const auto initial = root / "staged/initial",
             candidate = root / "staged/revised";
  const auto cold = trial.build(initial, goal, "empty", existing);
  check(read_file(initial / "project/program") ==
            read_file(origin / "empty/project/program"),
        "Rebuilt parent differs from the saved accepted program");
  const auto parent =
      store.publish(initial, revision_record(initial, project, {}, {}), {});
  const auto parent_dir = store.directory(parent);
  check(store.current() == parent, "Initial revision was not selected");
  const auto parent_record = store.open(parent);
  const auto prev = parent_dir / "project";
  const PriorObjects prior{prev, Json::parse(read_file(prev / "objects.json"))};

  const auto bad = trial.plan(root / "staged/invalid",
                              prefix_delta(goal, base_value, Json::number(7)));
  const auto invalid_reason = bad["interpretation_errors"]["r"];
  check(!bad["providers"].size() &&
            invalid_reason.text() ==
                "prefixed_lines.prefix expects \"text\", received 7" &&
            store.current() == parent &&
            !fs::exists(root / "staged/invalid/project"),
        "Invalid delta reached publication");

  const auto discriminator = fixture["fixtures"].at(0);
  const auto wrong = work / "wrong-behavior";
  require_revision_refusal(
      [&] {
        verify_case(prev / "program", wrong, discriminator["input"].text(),
                    discriminator["literal"], {}, false, false, true);
      },
      "Independent output oracle failed in " + wrong.string());
  check(store.current() == parent, "A rejected output altered the project");

  const auto warm = trial.build(candidate, updated, "literal", revised, prior);
  const auto full = work / "clean";
  const auto clean = trial.build(full, updated, "literal", revised);
  check(warm.size() == 4 && warm["step_1.cpp"]["action"].text() == "compiled" &&
            warm["step_1.cpp"]["reason"].text() == "inputs_changed",
        "Revision did not rebuild the configured use");
  for (const std::string source : {"step_0.cpp", "step_2.cpp", "app.cpp"})
    check(warm[source]["action"].text() == "reused",
          "Unchanged object not reused: " + source);
  for (const auto &actions : {cold, clean}) {
    check(actions.size() == 4, "Unexpected cold unit count");
    for (const auto &[unit, action] : actions.members())
      check(action["action"].text() == "compiled", "Cold build was not cold");
  }
  const auto next_record = revision_record(candidate, project, parent, delta);
  const auto clean_record = revision_record(full, project, parent, delta);
  check(canonical(next_record) == canonical(clean_record),
        "Incremental and clean revision records differ");

  const auto next = store.publish(candidate, next_record, parent);
  check(store.current() == next, "Verified revision was not selected");
  require_revision_refusal([&] { store.rollback(parent); },
                           "Current revision differs from the expected parent");
  check(store.current() == next &&
            canonical(store.open(next)) == canonical(next_record),
        "Stale rollback altered the published revision");

  // Exercise edit detection in a separate copy of the project.
  const auto edited_root = fs::canonical(work) / "edited-control";
  ProjectRevisionStore edited(edited_root);
  fs::copy(root / "current.json", edited_root / "current.json");
  fs::copy(store.directory(next), edited.directory(next),
           fs::copy_options::recursive);
  const auto generated = edited.directory(next) / "project/step_1.cpp";
  const auto edited_bytes = read_file(generated) + "\n// Manual local edit\n";
  save(generated, edited_bytes);
  require_revision_refusal([&] { edited.rollback(next); },
                           "Revision artifact changed: project/step_1.cpp");
  check(edited.current() == next && read_file(generated) == edited_bytes,
        "Rollback changed a manually edited generated file");

  check(
      store.rollback(next) == parent && store.current() == parent &&
          canonical(store.open(parent)) == canonical(parent_record) &&
          canonical(store.open(next)) == canonical(next_record) &&
          read_file(note) == annotation,
      "Rollback did not preserve the two valid revisions and user-owned file");
  const auto restored = work / "restored";
  fs::create_directory(restored);
  fs::create_directory(restored / "project");
  fs::copy_file(prev / "program", restored / "project/program");
  const auto checks = configuration_checks(restored, fixture, "empty");
  check(canonical(checks) == canonical(existing["checks"]),
        "Rolled-back program did not reproduce the original behavior");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.configuration-revision-trial/1"));
  receipt.set("reference_sha256", Json::string(receipt_pin));
  receipt.set("catalog_sha256", Json::string(pin));
  receipt.set("fixture_sha256", Json::string(trial.fixture_pin));
  receipt.set("parent_revision", Json::string(parent));
  receipt.set("revised_revision", Json::string(next));
  receipt.set("goal_delta", delta);
  receipt.set("actions", warm);
  receipt.set("compiled_cold", clean);
  receipt.set("clean_match", Json::boolean(true));
  receipt.set("invalid_delta", invalid_reason);
  receipt.set("wrong_behavior", Json::string("refused_by_file_oracle"));
  receipt.set("stale_rollback", Json::string("refused"));
  receipt.set("manual_generated_edit", Json::string("refused_and_preserved"));
  receipt.set("restored_revision", Json::string(store.current()));
  receipt.set("user_file_sha256", Json::string(sha256(read_file(note))));
  receipt.set("restored_checks", checks);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "One translation unit compiled, three reused. "
               "Verified revision matched clean build and rollback passed.\n";
  return 0;
}

void verify_emission_rule_change(const fs::path &baseline,
                                 const ConfigurationAdmission &admitted,
                                 const Json &legacy, const Json &strict) {
  const auto plan = Json::parse(read_file(baseline / "emission.json"));
  auto ir = plan["providers"].at(0)["integration_ir"].clone();
  bool altered = false;
  for (auto step : ir["steps"].items()) {
    if (step["id"].text() != admitted.contract["capability_id"].text())
      continue;
    auto argument = step["bound_parameters"].at(0);
    argument.set("unreviewed_annotation", Json::string("fixture"));
    altered = true;
  }
  check(altered &&
            !assembly_steps(ir, &admitted, bound_parameter_policy(legacy))
                 .empty(),
        "Legacy rule did not admit the annotated control");
  require_revision_refusal(
      [&] { assembly_steps(ir, &admitted, bound_parameter_policy(strict)); },
      "Unknown field: unreviewed_annotation");
}

int emitter_rules_trial(const fs::path &pkg, const Json &manifest,
                        const std::string &pin, const fs::path &bin,
                        const fs::path &work, const fs::path &origin,
                        const std::string &reference_pin) {
  const auto reference = pinned_json(origin / "receipt.json", reference_pin);
  const auto trial = configuration_context(pkg, manifest, pin, bin, reference);
  const auto saved = reference["valid"]["literal"];
  const auto goal = pinned_json(origin / "literal/requirements.json",
                                required_text(saved, "requirements_sha256"));
  verify_saved_configuration(origin / "literal/project", saved);
  const auto rules_bytes = read_file(tests / "h3a_emission_rules.json");
  const auto profiles = Json::parse(rules_bytes);
  const auto emitter = sha256(read_file("/proc/self/exe"));
  const auto root = fs::canonical(work) / "generated-project";
  ProjectRevisionStore store(root);
  const auto project = sha256(reference_pin + ":emitter-rules");
  const auto baseline = root / "staged/legacy";
  const EmissionRun first{profiles["legacy"], emitter, {}};
  const auto baseline_actions =
      trial.build(baseline, goal, "literal", saved, {}, &first);
  const auto parent =
      store.publish(baseline, revision_record(baseline, project, {}, {}), {});
  const auto committed = store.open(parent)["artifacts"];
  const auto base = store.directory(parent), previous = base / "project";
  const PriorObjects prior{
      previous, pinned_json(previous / "objects.json",
                            required_text(committed, "project/objects.json"))};
  const PriorEmission cached{
      previous, required_text(committed, "project/emission-ledger.json")};
  const EmissionRun legacy{profiles["legacy"], emitter, cached},
      strict{profiles["strict"], emitter, cached},
      cold{profiles["strict"], emitter, {}};
  const ConfigurationAdmission admitted{
      trial.contract, saved["admitted_values"], trial.contract_pin,
      "/r/operations/0/parameters"};
  verify_emission_rule_change(base, admitted, legacy.rules, strict.rules);

  const auto record_arm = [&](const fs::path &path, const Json &actions,
                              const std::string &step,
                              const std::string &reason,
                              const std::string &object_step) {
    const auto dir = path / "project";
    const auto emission = Json::parse(read_file(dir / "emission-action.json"));
    check(emission["action"].text() == step &&
              emission["reason"].text() == reason && actions.size() == 4,
          "Unexpected lowering action for " + path.filename().string());
    for (const auto &[file, action] : actions.members())
      check(action["action"].text() == object_step,
            "Unexpected compiler action for " + file);
    auto arm = Json::object();
    arm.set("emission", emission);
    arm.set("objects", actions);
    arm.set("ledger_sha256",
            Json::string(sha256(read_file(dir / "emission-ledger.json"))));
    arm.set("verification_sha256",
            Json::string(sha256(read_file(path / "verification.json"))));
    return arm;
  };
  auto arms = Json::object();
  arms.set("baseline",
           record_arm(base, baseline_actions, "emitted", "cold", "compiled"));
  const auto held = work / "same-rules", refreshed = root / "staged/strict",
             clean = work / "clean", recovered = work / "recovered";
  const auto warm_actions =
      trial.build(held, goal, "literal", saved, prior, &legacy);
  arms.set("same_rules", record_arm(held, warm_actions, "reused",
                                    "verified_inputs_and_outputs", "reused"));
  const auto revised_actions =
      trial.build(refreshed, goal, "literal", saved, prior, &strict);
  arms.set("rule_change", record_arm(refreshed, revised_actions, "emitted",
                                     "inputs_changed", "reused"));
  const auto clean_actions =
      trial.build(clean, goal, "literal", saved, {}, &cold);
  arms.set("clean",
           record_arm(clean, clean_actions, "emitted", "cold", "compiled"));

  const auto dirty = work / "altered-emission";
  fs::copy(previous, dirty, fs::copy_options::recursive);
  const auto changed = dirty / "step_1.cpp";
  const auto altered = read_file(changed) + "\n// Altered cache artifact.\n";
  save(changed, altered);
  const EmissionRun damaged{
      legacy.rules, emitter, {dirty, cached.ledger_sha256}};
  const auto repair_actions =
      trial.build(recovered, goal, "literal", saved, prior, &damaged);
  arms.set("changed_output", record_arm(recovered, repair_actions, "emitted",
                                        "output_digest_mismatch", "reused"));
  check(read_file(changed) == altered,
        "Refreshing materialization altered the prior source");

  for (const auto &path : {held, recovered})
    check(read_file(path / "project/emission-ledger.json") ==
                  read_file(previous / "emission-ledger.json") &&
              read_file(path / "verification.json") ==
                  read_file(base / "verification.json"),
          "Same-rule render or evidence did not reproduce");
  const auto new_ledger =
      Json::parse(read_file(refreshed / "project/emission-ledger.json"));
  const auto old_ledger =
      pinned_json(previous / "emission-ledger.json", cached.ledger_sha256);
  auto old_inputs = old_ledger["inputs"].clone(),
       new_inputs = new_ledger["inputs"].clone();
  old_inputs.erase("rules");
  old_inputs.erase("rules_sha256");
  new_inputs.erase("rules");
  new_inputs.erase("rules_sha256");
  check(canonical(old_inputs) == canonical(new_inputs) &&
            old_ledger["inputs_sha256"].text() !=
                new_ledger["inputs_sha256"].text() &&
            canonical(old_ledger["outputs"]) ==
                canonical(new_ledger["outputs"]) &&
            arms["baseline"]["verification_sha256"].text() !=
                arms["rule_change"]["verification_sha256"].text() &&
            read_file(refreshed / "project/program") ==
                read_file(previous / "program"),
        "Rule change must refresh evidence and preserve generated bytes");

  auto delta = Json::object();
  delta.set("rule_from_sha256", Json::string(digest(legacy.rules)));
  delta.set("rule_to_sha256", Json::string(digest(strict.rules)));
  const auto next_record = revision_record(refreshed, project, parent, delta);
  check(canonical(next_record) ==
            canonical(revision_record(clean, project, parent, delta)),
        "Rule revision differs from a clean build");
  const auto stale = root / "staged/stale-verification";
  fs::copy(clean, stale, fs::copy_options::recursive);
  save(stale / "verification.json", read_file(base / "verification.json"));
  const auto stale_record = revision_record(stale, project, parent, delta);
  require_revision_refusal(
      [&] { store.publish(stale, stale_record, parent); },
      "Revision verification refers to different emission evidence");
  check(store.current() == parent,
        "Stale evidence changed the accepted project");
  const auto next = store.publish(refreshed, next_record, parent);
  check(store.current() == next && next != parent,
        "Rule revision was not published");
  store.open(next);

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.emitter-rules-trial/1"));
  receipt.set("catalog_sha256", Json::string(pin));
  receipt.set("reference_sha256", Json::string(reference_pin));
  receipt.set("emitter_sha256", Json::string(emitter));
  receipt.set("rule_profiles_sha256", Json::string(sha256(rules_bytes)));
  receipt.set("rule_delta", delta);
  receipt.set("parent", Json::string(parent));
  receipt.set("verified", Json::string(next));
  receipt.set("arms", arms);
  receipt.set("strict_control",
              Json::string("Unknown field: unreviewed_annotation"));
  receipt.set("stale_verification", Json::string("publication_refused"));
  receipt.set("clean_record_match", Json::boolean(true));
  receipt.set("generated_output_unchanged", Json::boolean(true));
  receipt.set("checks_per_arm", Json::number(saved["checks"].size()));
  save(work / "receipt.json", canonical(receipt));
  std::cout
      << "Rule change regenerated emission evidence and reused four objects. "
         "Clean build, strict validation and altered output controls "
         "matched.\n";
  return 0;
}
} // namespace

int main(int argc, char **argv) try {
  const bool typed = argc == 5 && std::string(argv[1]) == "--typed-trial";
  const bool configuration =
      argc == 5 && std::string(argv[1]) == "--configuration-trial";
  const bool revision =
      argc == 7 && std::string(argv[1]) == "--configuration-revision";
  const bool rules =
      argc == 7 && std::string(argv[1]) == "--emitter-rules-trial";
  if (typed || configuration || revision || rules) {
    ++argv;
    --argc;
  }
  check(revision || rules ? argc == 6 : argc == 4,
        "Usage: v5-assembly-trial [--typed-trial|--configuration-trial] "
        "PACKAGE PIN NEW_DIRECTORY or "
        "[--configuration-revision|--emitter-rules-trial] "
        "PACKAGE PIN SAVED_RUN RECEIPT_PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]),
             work = fs::absolute(argv[revision || rules ? 5 : 3]);
  verify_bundle(pkg, argv[2]);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto manifest = pinned_json(pkg / "manifest.json", argv[2]);
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             bundle = pkg / "bundle";
  if (rules)
    return emitter_rules_trial(pkg, manifest, argv[2], bin, work,
                               fs::canonical(argv[3]), argv[4]);
  if (revision)
    return configuration_revision(pkg, manifest, argv[2], bin, work,
                                  fs::canonical(argv[3]), argv[4]);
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

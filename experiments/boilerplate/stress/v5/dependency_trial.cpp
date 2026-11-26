#include "dependency_search.h"
#include <iostream>

namespace {
using namespace v5;
const fs::path fixtures =
    fs::path(UNLLM_SOURCE_DIR) /
    "experiments/boilerplate/stress/v5/dependency_fixtures";
const std::string fixture_header_names[] = {"pcre_records.hpp", "pcre8.hpp",
                                            "pcre16.hpp", "glib_records.hpp",
                                            "ascii_io.hpp"};

Json initialize_bundle(const fs::path &reference, const fs::path &bundle,
                       const Json &catalog) {
  fs::create_directories(bundle / "providers");
  fs::create_directory(bundle / "headers");
  for (const auto &entry : fs::directory_iterator(reference / "providers"))
    if (entry.path().filename() != "contracts.json")
      fs::create_symlink(entry.path(),
                         bundle / "providers" / entry.path().filename());
  for (const auto &entry : fs::directory_iterator(reference / "headers"))
    fs::create_symlink(entry.path(),
                       bundle / "headers" / entry.path().filename());
  for (const auto &name : fixture_header_names)
    fs::copy_file(fixtures / name, bundle / "headers" / name);
  auto schema = Json::parse(read_file(reference / "providers/contracts.json"));
  auto effects = schema["outcomes"];
  auto components = Json::parse(read_file(reference / "components.json"));
  auto adapters = Json::array();
  for (auto row : schema["providers"].items()) {
    const auto id = row["id"].text();
    if (id == "read_lines" || id == "write_lines") {
      row.set("brick", Json::string("fixture_ascii_io"));
      row.set("header", Json::string("ascii_io.hpp"));
      row.set("call",
              Json::string(id == "read_lines" ? "dependency_trial::read"
                                              : "dependency_trial::write"));
    }
    adapters.push(row);
  }
  components.push(Json::parse(R"({"id":"fixture_ascii_io","packages":[]})"));
  schema.set("providers", adapters);
  auto bindings = Json::object();
  for (auto row : catalog.items()) {
    auto id = required_text(row, "id"), effect = required_text(row, "effect");
    auto usage = Json::object();
    usage.set("parameters", Json::object());
    effects.set(effect, usage);
    auto component = Json::object();
    component.set("id", Json::string(id));
    component.set("packages",
                  strings_json(Args{required_text(row, "package")}));
    components.push(component);
    auto binding =
        Json::parse(R"({"from":"strings","to":"strings","args":[]})");
    binding.set("id", Json::string(id));
    binding.set("brick", Json::string(id));
    binding.set("effect", Json::string(effect));
    binding.set("call", Json::string("dependency_trial::" + id));
    binding.set("header", row["header"]);
    bindings.set(id, binding);
  }
  schema.set("outcomes", effects);
  save(bundle / "providers/contracts.json", canonical(schema));
  save(bundle / "components.json", canonical(components));
  return bindings;
}

Json emit_path(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
               const Json &bindings, const Args &path) {
  auto rows = Json::array(), operations = Json::array();
  for (const auto &id : path) {
    const auto binding = bindings[id];
    check(binding.is_object(), "Missing selected binding");
    rows.push(binding);
    auto op = Json::object();
    op.set("outcome", binding["effect"]);
    op.set("parameters", Json::object());
    operations.push(op);
  }
  auto goal = Json::object();
  goal.set("operations", operations);
  goal.set("uncovered", Json::array());
  auto result = emit_requirements(bundle, bin, dir, "text/plain", "text/plain",
                                  goal, rows);
  const auto plan = result["providers"].at(0);
  const auto steps = plan["plan"]["steps"].items();
  check(plan["plan"]["status"].text() == "complete" &&
            steps.size() == path.size() + 2,
        "Native emitter did not complete the dependency plan: " +
            result.dump());
  check(steps.front()["provider"].text() == "read_lines" &&
            steps.back()["provider"].text() == "write_lines",
        "Unexpected file adapters");
  for (std::size_t i = 0; i < path.size(); ++i) {
    const auto name =
        path.size() == 1 ? path[i] : "op_" + std::to_string(i) + "_" + path[i];
    check(steps.at(i + 1)["provider"].text() == name,
          "Native emitter changed provider");
  }
  return plan;
}

std::string ascii_oracle(std::string record, const Args &effects) {
  for (const auto &effect : effects) {
    check(effect == "extract_digits" || effect == "extract_triple",
          "Unknown test operation");
    const std::size_t minimum = effect == "extract_triple" ? 3 : 1;
    std::string match;
    for (std::size_t start = 0; start < record.size();) {
      if (record[start] < '0' || record[start] > '9') {
        ++start;
        continue;
      }
      std::size_t end = start + 1;
      while (end < record.size() && record[end] >= '0' && record[end] <= '9')
        ++end;
      if (end - start >= minimum) {
        match = record.substr(start, minimum == 3 ? 3 : end - start);
        break;
      }
      start = end;
    }
    record = match;
  }
  return record + '\n';
}

Json verify(const fs::path &run_path, const Args &effects) {
  std::vector<Args> tests{
      {},
      {""},
      {"a12b123", "-006789", "N/A", "123", "12", ""},
      {"two 22, then 222222", "01a234", "ABC 42", "1a2a3", "x93y"},
      {" 9.999", "z999z777", "a", "a123", "a123", "  000  "}};
  Args all{""}, frontier{""};
  for (int length = 1; length <= 4; ++length) {
    Args next;
    for (const auto &prefix : frontier)
      for (char c : std::string_view("a-019"))
        next.push_back(prefix + c);
    all.insert(all.end(), next.begin(), next.end());
    frontier = std::move(next);
  }
  tests.push_back(std::move(all));
  auto receipts = Json::array();
  for (std::size_t i = 0; i < tests.size(); ++i) {
    std::string input, expected;
    for (const auto &record : tests[i]) {
      input += record + '\n';
      expected += ascii_oracle(record, effects);
    }
    auto dir = run_path / ("case-" + std::to_string(i));
    fs::create_directory(dir);
    save(dir / "expected", expected);
    auto actual = execute(run_path / "program", dir, input);
    check(actual == expected,
          "Emitted application failed the ASCII oracle in " + dir.string());
    auto receipt = Json::object();
    receipt.set("records", Json::number(tests[i].size()));
    receipt.set("input_sha256", Json::string(sha256(input)));
    receipt.set("output_sha256", Json::string(sha256(actual)));
    receipts.push(receipt);
  }
  return receipts;
}

void execute_case(const fs::path &bundle, const fs::path &bin,
                  const fs::path &dir, const Json &test, const Json &bindings,
                  const Json &catalog, bool rank, const std::string &parent_pin,
                  const std::string &fixture_pin) {
  fs::create_directory(dir);
  const auto effects = string_list(test["effects"]);
  auto candidates = Json::array();
  for (const auto &id : string_list(test["visible"])) {
    check(catalog.contains(id), "Unknown fixture candidate");
    candidates.push(catalog[id]);
  }
  const auto project = string_list(test["project_packages"]);
  const auto denied = string_list(test["denied_packages"]);
  DependencyPolicy policy;
  policy.denied.insert(denied.begin(), denied.end());
  for (auto [name, minimum] : test["minimum_versions"].members()) {
    auto version = minimum.text();
    check(!version.empty() &&
              version.find_first_not_of("0123456789.") == std::string::npos,
          "Invalid fixture version bound");
    policy.minimum_versions.emplace(module_name(name), version);
  }
  LocalModules local;
  AppDependencies base;
  DependencySelection selection;
  const auto max_trials = test["budget"].integer(32);
  check(!effects.empty() && effects.size() <= 3 && max_trials > 0 &&
            max_trials <= 32,
        "Invalid trial bounds");
  auto report = Json::object();
  report.set("fixture_sha256", Json::string(fixture_pin));
  report.set("catalog_manifest_sha256", Json::string(parent_pin));
  report.set("policy", Json::string(rank ? "marginal" : "reference"));
  report.set("case", test);
  try {
    for (const auto &module : project)
      add_direct(base, local, policy, module);
    selection = choose_dependencies(candidates, effects, base, local, policy,
                                    rank, max_trials);
  } catch (const DependencyRejection &missing) {
    selection.status = missing.status;
    report.set("project_requirement", Json::string(missing.detail));
  }
  const auto outcome = test["expected"][rank ? "marginal" : "reference"];
  const auto selected = strings_json(selection.providers);
  report.set("trials", selection.trials);
  report.set("complete_paths", Json::number(selection.complete_paths));
  report.set("status", Json::string(selection.status));
  report.set("selected", selected);
  save(dir / "receipt.json", canonical(report));
  if (selection.status != "selected") {
    check(outcome.text() == selection.status,
          "Unexpected refusal in " + dir.string());
    return;
  }
  check(canonical(selected) == canonical(outcome),
        "Unexpected dependency plan");
  const auto plan = emit_path(bundle, bin, dir, bindings, selection.providers);
  Args flags;
  if (selection.app.pcre_width)
    flags.push_back("-DPCRE2_CODE_UNIT_WIDTH=" +
                    std::to_string(selection.app.pcre_width));
  std::string driver = "#include \"component.hpp\"\n";
  const bool use_glib =
      std::find(project.begin(), project.end(), "glib-2.0") != project.end();
  if (use_glib)
    driver += "#include <glib.h>\n";
  driver += "int main(int n,char**v){if(n!=3)return 2;";
  if (use_glib)
    driver += "g_set_prgname(\"dependency-trial\");";
  driver += "try{component_0(v[1],v[2]);}catch(...){return 1;}}\n";
  const auto build_start = std::chrono::steady_clock::now();
  compile(bundle, dir, plan, driver, project, flags);
  const auto build_time = std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::steady_clock::now() - build_start)
                              .count();
  save(dir / "build-microseconds", std::to_string(build_time));
  const auto actual =
      string_list(Json::parse(read_file(dir / "link-packages.json")));
  check(std::set<std::string>(actual.begin(), actual.end()) ==
            selection.app.direct,
        "Emitter dependencies differ from the selected lock");
  const auto lock = dependency_lock(selection.app);
  save(dir / "dependency-lock.json", canonical(lock));
  const auto links = run({"readelf", "-d", dir / "program"});
  save(dir / "dynamic.txt", links);
  if (selection.app.pcre_width)
    check(links.find("libpcre2-" + std::to_string(selection.app.pcre_width)) !=
              std::string::npos,
          "Emitted executable did not link the chosen PCRE2 ABI");
  // The emitted program is a trusted fixture. Capture the loader's actual
  // transitive shared-object graph separately from pkg-config requirements.
  auto runtime = Json::object();
  std::istringstream dependencies(run({"ldd", dir / "program"}));
  for (std::string row; std::getline(dependencies, row);) {
    std::istringstream words(row);
    std::string name, marker, path;
    words >> name >> marker;
    if (marker == "=>")
      words >> path;
    else if (fs::path(name).is_absolute())
      path = name;
    if (path.empty())
      continue; // vDSO.
    check(fs::path(path).is_absolute(), "Unresolved runtime library " + name);
    const auto real = fs::canonical(path);
    auto dependency = Json::object();
    dependency.set("file", Json::string(real.string()));
    const auto checksum = run({"sha256sum", real});
    dependency.set("sha256", Json::string(checksum.substr(0, 64)));
    runtime.set(name, dependency);
  }
  check(runtime.size() && !runtime.contains("libQt6Core.so.6"),
        "Isolated fixture pulled in the production Qt adapter");
  save(dir / "runtime-lock.json", canonical(runtime));
  const auto cost = marginal_cost(base, selection.app);
  report.set("base_lock_sha256", Json::string(digest(dependency_lock(base))));
  report.set("dependency_lock_sha256",
             Json::string(sha256(read_file(dir / "dependency-lock.json"))));
  report.set("runtime_lock_sha256", Json::string(digest(runtime)));
  report.set("runtime_libraries", Json::number(runtime.size()));
  report.set("new_closure_modules", Json::number(cost.first));
  report.set("new_direct_modules", Json::number(cost.second));
  report.set("source_sha256",
             Json::string(sha256(read_file(dir / "component.hpp"))));
  report.set("main_sha256", Json::string(sha256(read_file(dir / "main.cpp"))));
  report.set("executable_sha256",
             Json::string(sha256(read_file(dir / "program"))));
  report.set("executable_bytes", Json::number(fs::file_size(dir / "program")));
  report.set("checks", verify(dir, effects));
  report.set("status", Json::string("verified"));
  save(dir / "receipt.json", canonical(report));
}

void force_conflict(const fs::path &bundle, const fs::path &bin,
                    const fs::path &dir, const Json &bindings) {
  fs::create_directory(dir);
  auto plan = emit_path(bundle, bin, dir, bindings, {"digits8", "triple16"});
  const auto driver = "#include \"component.hpp\"\nint main() {}\n";
  // Compile a control the dependency planner rejected. Both packages exist.
  try {
    compile(bundle, dir, plan, driver, {}, {"-DPCRE2_CODE_UNIT_WIDTH=8"});
  } catch (const std::runtime_error &error) {
    const std::string diagnostic = error.what();
    save(dir / "compile.log", diagnostic);
    check(diagnostic.find(
              "The 16-bit adapter requires PCRE2_CODE_UNIT_WIDTH=16") !=
              std::string::npos,
          "Conflict failed for an unexpected reason");
    return;
  }
  throw std::runtime_error("Forced conflict compiled");
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4,
        "Usage: v5-dependency-trial PACKAGE MANIFEST_PIN NEW_DIRECTORY");
  const auto reference = fs::canonical(argv[1]);
  const std::string pin = argv[2];
  verify_bundle(reference, pin);
  const auto work = fs::absolute(argv[3]),
             bin = fs::canonical("/proc/self/exe").parent_path();
  check(fs::create_directory(work), "Need a fresh trial directory");
  const auto source = read_file(fixtures / "trial.json");
  const auto fixture = Json::parse(source);
  auto catalog = Json::object();
  for (const auto &provider : fixture["providers"].items())
    catalog.set(required_text(provider, "id"), provider);
  const auto bundle = work / "bundle";
  const auto bindings =
      initialize_bundle(reference / "bundle", bundle, fixture["providers"]);
  for (const auto &test : fixture["cases"].items())
    for (bool rank : {false, true}) {
      const auto id =
          required_text(test, "id") + (rank ? "-marginal" : "-reference");
      execute_case(bundle, bin, work / id, test, bindings, catalog, rank, pin,
                   sha256(source));
    }
  force_conflict(bundle, bin, work / "forced-conflict", bindings);
  std::cout << fixture["cases"].size() * 2 << " trial arms checked\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

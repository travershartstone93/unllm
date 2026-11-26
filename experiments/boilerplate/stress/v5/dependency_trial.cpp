#include "dependency_fixture_support.h"
#include <iostream>

namespace {
using namespace v5;
using namespace v5::dependency_fixture;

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

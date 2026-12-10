#include "transfer_support.h"
#include "dependency_search.h"
#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
namespace v5 {
void check(bool ok, const std::string &why) {
  if (!ok)
    throw std::runtime_error(why);
}
void save(const fs::path &p, const std::string &s) {
  std::ofstream f(p, std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f << s;
  f.close();
}
std::string run(const Args &args, const fs::path &dir) {
  auto r = Process(args, dir).finish(after_ms(60000));
  check(!r.exit_code, args.front() + ": " + r.err);
  return r.out;
}
void verify_bundle(const fs::path &pkg, const std::string &pin) {
  auto manifest_bytes = read_file(pkg / "manifest.json");
  check(sha256(manifest_bytes) == pin, "Staged manifest hash mismatch");
  auto manifest = Json::parse(manifest_bytes);
  const auto bundle = pkg / "bundle";
  verify_bundle_files(bundle, required_text(manifest, "bundle_sha256"));
}
void verify_bundle_files(const fs::path &bundle, const std::string &pin) {
  check(sha256(read_file(bundle / "SHA256SUMS")) == pin,
        "Provider bundle generation differs from the staged manifest");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, bundle);
}
Json emit(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
          const std::string &input, const std::string &output,
          const std::string &effect, const Json &params,
          const Json &candidates) {
  auto goal = Json::object();
  goal.set("outcome", Json::string(effect));
  goal.set("parameters", params);
  goal.set("uncovered", Json::array());
  return emit_requirements(bundle, bin, dir, input, output, goal, candidates);
}
Json emit_requirements(const fs::path &bundle, const fs::path &bin,
                       const fs::path &dir, const std::string &input,
                       const std::string &output, const Json &goal,
                       const Json &candidates,
                       const std::string &excluded_binding,
                       const std::string &required_writer,
                       bool integration_ir,
                       bool use_legacy_connectors,
                       const VerifiedFileProvider *added_provider) {
  const auto *installed = std::getenv("UNLLM_FILE_BUILD_RESOURCES");
  const fs::path repo = installed && *installed ? installed : UNLLM_SOURCE_DIR;
  auto goals = Json::object();
  goals.set("r", goal);
  auto role = Json::parse(R"({"id":"r","content":"whole","multiple":false})");
  role.set("output_type", Json::string(output));
  role.set("requirement", goal);
  auto roles = Json::array();
  roles.push(role);
  auto spec = Json::object();
  spec.set("input_type", Json::string(input));
  spec.set("roles", roles);
  // A writer-specific trial keeps the upstream catalog intact.
  auto catalog = Json::parse(read_file(bundle / "providers/contracts.json"));
  auto providers = Json::array();
  if (use_legacy_connectors)
    for (auto &row : catalog["providers"].items())
      if (row["effect"].null() && row["id"].text() != excluded_binding &&
          (required_writer.empty() || row["to"].text() != "out:" + output ||
           row["id"].text() == required_writer))
        providers.push(row);
  for (auto &row : candidates.items())
    providers.push(row);
  auto components = bundle / "components.json";
  if (added_provider) {
    const auto binding = added_provider->binding;
    auto definitions = catalog["outcomes"];
    const auto effect = required_text(binding, "effect");
    check(!definitions.contains(effect), "Conditional provider shadows an ordinary outcome");
    definitions.set(effect, Json::parse(R"({"parameters":{}})"));
    providers.push(binding);
    auto inventory = Json::parse(read_file(components));
    check(std::ranges::none_of(inventory.items(), [&](const Json &entry) {
            return entry["id"].text() == added_provider->component["id"].text();
          }), "Conditional provider shadows an ordinary component");
    inventory.push(added_provider->component);
    components = dir / "components.json";
    save(components, inventory.dump());
    save(dir / required_text(binding, "header"), added_provider->implementation);
  }
  catalog.set("providers", providers);
  save(dir / "contracts.json", catalog.dump());
  save(dir / "requirements.json", goals.dump());
  save(dir / "response.json", spec.dump());
  save(dir / "route.json", R"({"rows":[{"role":"r","bound":false}]})");
  save(dir / "picks.json", "[]");
  Args invocation{bin / "brick-provider-plan"};
  if (integration_ir)
    invocation.push_back("--integration-ir");
  Args arguments{repo,
                 bin / "unllm_logic_worker",
                 dir / "contracts.json",
                 components,
                 dir / "picks.json",
                 dir / "response.json",
                 dir / "route.json",
                 dir / "requirements.json"};
  invocation.insert(invocation.end(), arguments.begin(), arguments.end());
  auto planned = Json::parse(run(invocation, dir));
  save(dir / "emission.json", planned.dump());
  return planned;
}
namespace {
void check_package_exclusion(const fs::path &dir, const BuildPackageExclusion &exclusion,
                             const Args &packages, const Args &defaults, const Json &components) {
  auto report = Json::object();
  report.set("schema", Json::string("unllm.file-build-package-check/1"));
  report.set("excluded_package", Json::string(exclusion.name));
  report.set("obligations", exclusion.obligations);
  report.set("direct_packages", strings_json(packages));
  report.set("project_packages", strings_json(defaults));
  report.set("component_packages", components);

  AppDependencies dependencies;
  LocalModules modules;
  DependencyPolicy policy;
  policy.denied.insert(exclusion.name);
  try {
    // Resolve all emitted modules and both Requires lists before checking deny
    // policy so even a directly excluded module has a complete audit.
    for (const auto &name : packages) add_direct(dependencies, modules, {}, name);
    report.set("closure", dependency_lock(dependencies)["modules"]);
    for (const auto &[name, _] : dependencies.closure) check_denied_module(policy, name);
  } catch (const DependencyRejection &failure) {
    report.set("status", Json::string(failure.status));
    report.set("rejected_detail", Json::string(failure.detail));
    save(dir / "dependency-policy.json", canonical(report));
    std::string citations;
    for (const auto &id : exclusion.obligations.items()) {
      if (!citations.empty()) citations += ", ";
      citations += id.text();
    }
    if (failure.status == "dependency_policy_rejected")
      throw Unsupported("Build package " + failure.detail + " is excluded by " + citations);
    throw Unsupported("Could not check the build package exclusion from " + citations +
                      " because dependency metadata is unavailable for " + failure.detail);
  }
  report.set("status", Json::string("allowed"));
  save(dir / "dependency-policy.json", canonical(report));
}
} // namespace

void compile(const fs::path &bundle, const fs::path &dir, const Json &plan,
             const std::string &driver, const Args &project_packages,
             const Args &compile_options, Deadline deadline, const BuildPackageExclusion &exclusion,
             const VerifiedFileProvider *added_provider, const std::string &explicit_compiler) {
  auto invoke = [&](const Args &command) {
    const auto result =
        Process(command, dir).finish(std::min(deadline, after_ms(60000)));
    check(!result.exit_code, command.front() + ": " + result.err);
    return result.out;
  };
  save(dir / "component.hpp", required_text(plan, "source"));
  save(dir / "main.cpp", driver);
  // Keep the original experimental toolchain/link order reproducible. Add
  // dependencies from the exact bricks used in this emitted program.
  Args pkg = {"pkg-config", "--cflags", "--libs"};
  std::set<std::string> included, needed;
  auto component_packages = Json::object();
  auto add_package = [&](const std::string &name) {
    check(valid_pkg_config_module(name), "Invalid pkg-config module");
    if (included.insert(name).second)
      pkg.push_back(name);
  };
  for (const auto &name : project_packages)
    add_package(name);
  check(plan["bricks"].is_array(), "Missing emitted brick inventory");
  for (auto id : plan["bricks"].items())
    needed.insert(id.text());
  auto inventory = Json::parse(read_file(bundle / "components.json"));
  if (added_provider) inventory.push(added_provider->component);
  for (const auto &component : inventory.items()) {
    if (!needed.erase(component["id"].text()))
      continue;
    auto packages = component["packages"];
    check(packages.is_array(),
          "Missing package declarations for selected component");
    if (!exclusion.name.empty()) component_packages.set(component["id"].text(), packages);
    for (auto item : packages.items())
      add_package(item.text());
  }
  check(needed.empty(), "Emitted component is absent from the pinned catalog");
  if (!exclusion.name.empty())
    check_package_exclusion(dir, exclusion, Args(pkg.begin() + 3, pkg.end()), project_packages, component_packages);
  auto flags = pkg.size() == 3 ? std::string{} : invoke(pkg);
  auto linked = Json::array();
  for (auto it = pkg.begin() + 3; it != pkg.end(); ++it)
    linked.push(Json::string(*it));
  save(dir / "link-packages.json", canonical(linked));
  if (added_provider)
    check(read_file(dir / required_text(added_provider->binding, "header")) ==
              added_provider->implementation,
          "Conditional implementation changed after planning");
  Args compile = {explicit_compiler.empty() ? (added_provider ? "/usr/bin/c++" : "c++") : explicit_compiler,
                  "-std=c++17",
                  "-fPIC",
                  "-I" + (bundle / "providers").string(),
                  "-I" + (bundle / "headers").string(),
                  "main.cpp",
                  "-o",
                  "program"};
  compile.insert(compile.end(), compile_options.begin(), compile_options.end());
  std::istringstream parts(flags);
  for (std::string s; parts >> s;)
    compile.push_back(s);
  if (!explicit_compiler.empty()) {
    auto argv = Json::array();
    for (const auto &arg : compile) argv.push(Json::string(arg));
    save(dir / "compiler-argv.json", canonical(argv));
  }
  invoke(compile);
}
std::string execute(const fs::path &program, const fs::path &dir,
                    const std::string &data) {
  return execute(program, dir, data, after_ms(60000), false);
}
std::string execute(const fs::path &program, const fs::path &dir,
                    const std::string &data, Deadline deadline,
                    bool sanitized, bool (*cancelled)()) {
  if (cancelled && cancelled()) throw ProcessCancelled("File verification cancelled");
  save(dir / "input", data);
  check(fs::create_directory(dir / "output"), "Use a fresh probe directory");
  Args args{"bwrap",   "--unshare-all", "--die-with-parent",
       "--clearenv",   "--ro-bind",     "/usr",
       "/usr",         "--symlink",     "usr/lib",
       "/lib",         "--symlink",     "usr/lib",
       "/lib64",       "--dev",         "/dev",
       "--tmpfs",      "/tmp",          "--ro-bind",
       program,        "/program",      "--ro-bind",
       dir / "input",  "/input",        "--bind",
       dir / "output", "/out",          "--chdir", "/out"};
  if (sanitized)
    args.insert(args.end(), {"--proc", "/proc",
                            "--setenv", "ASAN_OPTIONS", "detect_leaks=0"});
  args.insert(args.end(), {"/program", "/input", "/out/actual"});
  const auto result = Process(args).finish(deadline, cancelled);
  check(!result.exit_code, args.front() + ": " + result.err);
  return read_file(dir / "output/actual");
}
} // namespace v5

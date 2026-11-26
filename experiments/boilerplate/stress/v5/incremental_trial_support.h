#pragma once
#include "dependency_fixture_support.h"
#include "incremental_objects.h"
#include "package_record.h"
namespace v5::incremental_fixture {
inline constexpr char shared_header[] = "bricks/pcre_records.hpp";
inline const Args effects{"extract_digits", "extract_triple"};

struct Project {
  fs::path source;
  std::vector<ObjectUnit> units;
  Json file_pins, environment;
  Args modules;
};

inline Json tool_environment(const Args &modules) {
  auto environment = Json::object();
  auto put = [&](const char *name, const Args &command) {
    environment.set(name, Json::string(run(command)));
  };
  put("compiler", {"c++", "--version"});
  put("target", {"c++", "-dumpmachine"});
  put("assembler", {"as", "--version"});
  put("linker", {"ld", "--version"});
  auto frontend = run({"c++", "-print-prog-name=cc1plus"});
  check(!frontend.empty() && frontend.back() == '\n', "Missing GCC frontend");
  frontend.pop_back();
  check(fs::path(frontend).is_absolute(), "Expected an absolute GCC frontend");
  const auto checksum = run({"sha256sum", frontend});
  environment.set("frontend_sha256", Json::string(checksum.substr(0, 64)));
  LocalModules local;
  AppDependencies dependencies;
  for (const auto &module : modules)
    add_direct(dependencies, local, {}, module);
  environment.set("pkg_config_lock", dependency_lock(dependencies));
  return environment;
}

inline Project admit(const fs::path &origin, const std::string &pin) {
  const auto prior = pinned_json(origin / "receipt.json", pin);
  const auto arm = prior["separate"];
  check(arm["abi_audit"].text() == "passed" && arm["files"].size() == 5,
        "Expected the verified H3 scoped build");
  Project project{origin / "separate",
                  {},
                  arm["headers"].clone(),
                  {},
                  string_list(prior["dependency_lock"]["direct"])};
  for (auto file : arm["files"].items()) {
    const auto source = required_text(file, "file");
    const auto stem = fs::path(source).stem().string();
    check(source == "app.cpp" ||
              (source == stem + ".cpp" && stem.starts_with("step_") &&
               stem.size() == 6 && stem.back() >= '0' && stem.back() <= '3'),
          "Unexpected generated source in reference");
    auto flags = string_list(file["arguments"]);
    check(flags.size() >= 3 && flags.at(flags.size() - 3) == "-MMD" &&
              flags.at(flags.size() - 2) == "-MF" &&
              flags.back() == stem + ".d",
          "Unexpected reference dependency options");
    flags.resize(flags.size() - 3);
    project.units.push_back({source, stem + ".o", std::move(flags)});
    project.file_pins.set(source, file["source_sha256"]);
  }
  project.file_pins.set("steps.hpp", arm["shared_declarations_sha256"]);
  check(project.file_pins.size() == 11 &&
            project.file_pins.contains(shared_header),
        "Unexpected reference source inventory");
  project.environment = tool_environment(project.modules);
  check(canonical(project.environment["pkg_config_lock"]) ==
            canonical(prior["dependency_lock"]),
        "Installed module lock differs from the admitted reference");
  project.environment.set("reference_sha256", Json::string(pin));
  return project;
}

enum class Revision { original, reserve_less, deliberately_invalid };

inline void prepare_tree(const Project &project, const fs::path &dir,
                         Revision revision) {
  check(fs::create_directory(dir), "Use a fresh build generation");
  fs::create_directory(dir / "bricks");
  for (auto [name, pin] : project.file_pins.members()) {
    const fs::path path(name);
    check(!path.is_absolute() &&
              (path.parent_path().empty() || path.parent_path() == "bricks") &&
              (path.extension() == ".cpp" || path.extension() == ".hpp"),
          "Unexpected admitted source path");
    const auto origin = project.source / path;
    auto bytes = read_file(origin);
    check(sha256(bytes) == pin.text(), "Staged reference source changed");
    if (name == shared_header && revision != Revision::original) {
      const std::string anchor = "  return output;\n";
      const auto at = bytes.find(anchor);
      check(at != bytes.npos &&
                bytes.find(anchor, at + anchor.size()) == bytes.npos,
            "Shared implementation differs from the reviewed revision");
      bytes.insert(at, "  output.shrink_to_fit();\n");
      if (revision == Revision::deliberately_invalid)
        bytes += "\nstatic_assert(false, \"H3a seeded compile failure\");\n";
    }
    const auto output = dir / path;
    save(output, bytes);
    fs::last_write_time(output, fs::last_write_time(origin));
    check(fs::last_write_time(output) == fs::last_write_time(origin),
          "Could not preserve the reference source timestamp");
  }
}

inline void finish_generation(const Project &project, const Build &build,
                              const fs::path &dir, const Json &objects,
                              const Json &actions) {
  const auto target = (dir / "program").lexically_relative(build.dir);
  compiler_check(dir / "link.log", build.link(target.string(), build.objects));
  const auto imports = run({"nm", "-D", "-u", dir / "program"});
  check(imports.find("pcre2_match_8") != imports.npos &&
            imports.find("pcre2_match_16") != imports.npos,
        "Incremental executable lost a required PCRE2 API");
  save(dir / "imports.txt", imports);
  auto manifest = Json::object();
  manifest.set("schema", Json::string("unllm.incremental-objects/1"));
  manifest.set("environment", project.environment);
  manifest.set("objects", objects);
  manifest.set("link_order", strings_json(build.objects));
  manifest.set("executable_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  manifest.set("behavior", dependency_fixture::verify(dir, effects));
  save(dir / "manifest.pending", canonical(manifest));
  fs::rename(dir / "manifest.pending", dir / "manifest.json");
  save(dir / "actions.json", canonical(actions));
}

inline Json build_generation(const Project &project, const fs::path &dir,
                             Revision revision,
                             const PriorObjects &prior = {}) {
  prepare_tree(project, dir, revision);
  Build build{dir, project.modules, {}};
  auto objects = Json::object(), actions = Json::object();
  for (const auto &unit : project.units) {
    auto action = Json::object();
    const auto compiled =
        materialize_object(build, unit, project.environment, prior, action);
    actions.set(unit.source, action);
    objects.set(unit.object, compiled);
    build.objects.push_back(unit.object);
  }
  finish_generation(project, build, dir, objects, actions);
  return actions;
}

inline PriorObjects open_prior(const fs::path &dir) {
  return {dir, Json::parse(read_file(dir / "manifest.json", 16 * 1024 * 1024))};
}

inline void same_build(const PriorObjects &a, const PriorObjects &b) {
  check(canonical(a.manifest) == canonical(b.manifest),
        "Normalized build manifests differ");
  check(read_file(a.dir / "program") == read_file(b.dir / "program"),
        "Executables differ");
}

inline void check_compiled(const Json &actions,
                           const std::set<std::string> &expected) {
  std::set<std::string> compiled;
  for (auto [source, record] : actions.members())
    if (record["action"].text() == "compiled")
      compiled.insert(source);
  check(actions.size() == 5 && compiled == expected,
        "Unexpected recompiled source set: " + actions.dump());
}

} // namespace v5::incremental_fixture

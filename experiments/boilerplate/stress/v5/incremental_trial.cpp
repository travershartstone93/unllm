#include "dependency_fixture_support.h"
#include "incremental_objects.h"
#include "package_record.h"
#include <iostream>

namespace {
using namespace v5;

constexpr char shared_header[] = "bricks/pcre_records.hpp";
const Args effects{"extract_digits", "extract_triple"};

struct Project {
  fs::path source;
  std::vector<ObjectUnit> units;
  Json file_pins, environment;
  Args modules;
};

Json tool_environment(const Args &modules) {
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

Project admit(const fs::path &origin, const std::string &pin) {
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

void prepare_tree(const Project &project, const fs::path &dir,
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

Json build_generation(const Project &project, const fs::path &dir,
                      Revision revision, const PriorObjects &prior = {}) {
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
  compiler_check(dir / "link.log", build.link("program", build.objects));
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
  return actions;
}

PriorObjects open_prior(const fs::path &dir) {
  return {dir, Json::parse(read_file(dir / "manifest.json", 16 * 1024 * 1024))};
}

void same_build(const PriorObjects &a, const PriorObjects &b) {
  check(canonical(a.manifest) == canonical(b.manifest),
        "Normalized build manifests differ");
  check(read_file(a.dir / "program") == read_file(b.dir / "program"),
        "Executables differ");
}

void check_compiled(const Json &actions,
                    const std::set<std::string> &expected) {
  std::set<std::string> compiled;
  for (auto [source, record] : actions.members())
    if (record["action"].text() == "compiled")
      compiled.insert(source);
  check(actions.size() == 5 && compiled == expected,
        "Unexpected recompiled source set: " + actions.dump());
}

PriorObjects corrupt_fixture(const PriorObjects &base, const fs::path &work) {
  fs::create_directory(work);
  for (auto [file, record] : base.manifest["objects"].members()) {
    if (file == "step_2.o")
      continue;
    if (file == "step_1.o")
      save(work / file, "H3a damaged artifact");
    else
      fs::copy_file(base.dir / file, work / file);
  }
  return {work, base.manifest};
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4,
        "Usage: v5-incremental-trial H3_INPUT_DIR RECEIPT_SHA NEW_DIRECTORY");
  const auto project = admit(fs::canonical(argv[1]), argv[2]);
  const auto work = fs::absolute(argv[3]);
  check(fs::create_directory(work), "Use a fresh experiment directory");

  auto actions = Json::object();
  const std::set<std::string> all{"step_0.cpp", "step_1.cpp", "step_2.cpp",
                                  "step_3.cpp", "app.cpp"};
  const std::set<std::string> two{"step_1.cpp", "step_2.cpp"};
  auto execute = [&](const std::string &name, Revision revision,
                     const std::set<std::string> &changed,
                     const PriorObjects &prior = PriorObjects{}) {
    const auto done = build_generation(project, work / name, revision, prior);
    check_compiled(done, changed);
    actions.set(name, done);
    return open_prior(work / name);
  };
  const auto base = execute("base", Revision::original, all);
  const auto unchanged = execute("unchanged", Revision::original, {}, base);
  same_build(base, unchanged);
  const auto incremental =
      execute("incremental", Revision::reserve_less, two, base);
  const auto clean = execute("clean", Revision::reserve_less, all);
  same_build(incremental, clean);

  check(base.manifest["executable_sha256"].text() !=
            clean.manifest["executable_sha256"].text(),
        "Reviewed implementation edit did not reach the executable");
  check(canonical(base.manifest["behavior"]) ==
            canonical(clean.manifest["behavior"]),
        "Implementation-only revision changed the behavior receipt");
  for (const auto &unit : project.units) {
    const auto before = base.manifest["objects"][unit.object];
    const auto after = incremental.manifest["objects"][unit.object];
    check((before["object_sha256"].text() != after["object_sha256"].text()) ==
              two.contains(unit.source),
          "Object bytes differ outside the two consumers");
    check(before["inputs"]["dependencies"]["steps.hpp"].text() ==
              after["inputs"]["dependencies"]["steps.hpp"].text(),
          "Public interface changed");
    check(before["inputs"]["dependencies"].contains(shared_header) ==
              two.contains(unit.source),
          "Unexpected transitive dependency");
  }

  const auto recovered =
      execute("recovered", Revision::reserve_less, two,
              corrupt_fixture(incremental, work / "damaged-cache"));
  same_build(incremental, recovered);
  check(actions["recovered"]["step_1.cpp"]["reason"].text() ==
                "object_digest_mismatch" &&
            actions["recovered"]["step_2.cpp"]["reason"].text() ==
                "object_missing",
        "Damaged and missing objects were not distinguished");
  const auto old_manifest =
      read_file(incremental.dir / "manifest.json", 16 * 1024 * 1024);
  const auto old_executable = read_file(incremental.dir / "program");
  bool blocked = false;
  try {
    build_generation(project, work / "broken", Revision::deliberately_invalid,
                     incremental);
  } catch (const ObjectBuildFailure &error) {
    blocked =
        std::string_view(error.what()).find("H3a seeded compile failure") !=
        std::string_view::npos;
  }
  check(blocked && !fs::exists(work / "broken/manifest.json") &&
            !fs::exists(work / "broken/program") &&
            old_manifest == read_file(incremental.dir / "manifest.json",
                                      16 * 1024 * 1024) &&
            old_executable == read_file(incremental.dir / "program"),
        "Compile failure altered the accepted generation");

  auto receipt = Json::object();
  receipt.set("reference_sha256", Json::string(argv[2]));
  receipt.set("actions", actions);
  receipt.set("unchanged_manifest_sha256", Json::string(digest(base.manifest)));
  receipt.set("updated_manifest_sha256",
              Json::string(digest(incremental.manifest)));
  receipt.set("base_binary_sha256", base.manifest["executable_sha256"]);
  receipt.set("revised_binary_sha256",
              incremental.manifest["executable_sha256"]);
  receipt.set("independent_file_checks_per_build",
              Json::number(clean.manifest["behavior"].size()));
  receipt.set("mtime_preserved", Json::boolean(true));
  receipt.set("failed_compile_preserved_accepted_generation",
              Json::boolean(true));
  save(work / "receipt.json", canonical(receipt));
  std::cout << "5 baseline, 0 unchanged and 2 edited units compiled. "
            << "Clean build and damaged-cache recovery matched. Failed compile "
               "preserved accepted generation.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

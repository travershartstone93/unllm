#include "assembly_build.h"
#include "assembly_emit.h"
#include "dependency_fixture_support.h"
#include "package_record.h"
#include <iostream>

namespace {
using namespace v5;
using namespace v5::dependency_fixture;

struct Unit {
  std::string source, binding, header, module;
  int width = 0;
};

struct SettingConflict {
  std::string source, binding, header;
  int required, requested;
};

Args unit_options(const Unit &unit, bool separate_symbols,
                  int shared_width = 0) {
  if (!unit.width)
    return {};
  if (shared_width && unit.width != shared_width)
    throw SettingConflict{unit.source, unit.binding, unit.header, unit.width,
                          shared_width};
  auto width = std::to_string(unit.width);
  Args flags{"-DPCRE2_CODE_UNIT_WIDTH=" + width};
  // The historical inline helper has a width-dependent definition. Bind each
  // copy to its own symbol while keeping the stored adapters byte-identical.
  if (separate_symbols)
    flags.push_back("-Dpcre_records=pcre_records_width" + width);
  return flags;
}

std::vector<Unit> units_for(const std::vector<AssemblyStep> &steps,
                            const Json &catalog) {
  std::vector<Unit> units;
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const auto &step = steps[i];
    Unit unit{"step_" + std::to_string(i), step.binding, step.header, {}, 0};
    if (auto row = catalog[step.binding]; row.is_object()) {
      unit.width = static_cast<int>(row["width"].integer());
      unit.module = required_text(row, "package");
      check((unit.width == 8 || unit.width == 16) &&
                unit.module == "libpcre2-" + std::to_string(unit.width) &&
                step.owner == step.binding &&
                row["header"].text() == step.header &&
                step.input == "std::vector<std::string>" &&
                step.result == "std::vector<std::string>",
            "PCRE2 policy or ABI does not match the native binding");
    } else {
      check(step.owner == "fixture_ascii_io", "Unreviewed fixture adapter");
    }
    units.push_back(unit);
  }
  units.push_back({"app", "application_entry", "steps.hpp", "Qt6Core", 0});
  return units;
}

Json copy_headers(const fs::path &pkg, const Json &manifest,
                  const fs::path &dir) {
  fs::create_directory(dir / "bricks");
  auto hashes = Json::object();
  auto copy = [&](const std::string &file, const std::string &bytes) {
    save(dir / "bricks" / file, bytes);
    hashes.set("bricks/" + file, Json::string(sha256(bytes)));
  };
  const std::string path = "bundle/providers/provider_types.hpp";
  const auto types = read_file(pkg / path);
  check(sha256(types) == required_text(manifest["files"], path),
        "Provider types changed");
  copy("provider_types.hpp", types);
  for (const auto *file :
       {"ascii_io.hpp", "pcre_records.hpp", "pcre8.hpp", "pcre16.hpp"})
    copy(file, read_file(fixtures / file));
  return hashes;
}

std::size_t mentions(const std::string &text, const std::string &needle) {
  std::size_t count = 0;
  for (auto offset = text.find(needle); offset != text.npos;
       offset = text.find(needle, offset + needle.size()))
    ++count;
  return count;
}

Json build_and_check(const fs::path &dir, const Json &source_map,
                     const std::vector<Unit> &units, const Args &effects,
                     const AppDependencies &dependencies, bool isolate) {
  Build build{
      dir, Args(dependencies.direct.begin(), dependencies.direct.end()), {}};
  auto files = Json::array();
  for (const auto &unit : units) {
    const auto file = unit.source + ".cpp", object = unit.source + ".o";
    auto flags = unit_options(unit, isolate);
    flags.insert(flags.end(), {"-MMD", "-MF", unit.source + ".d"});
    compiler_check(dir / (unit.source + ".compile.log"),
                   build.compile_unit(file, object, flags));
    build.objects.push_back(object);
    auto record = Json::object();
    record.set("file", Json::string(file));
    record.set("binding", Json::string(unit.binding));
    record.set("header", Json::string(unit.header));
    record.set("module", Json::string(unit.module));
    record.set("arguments", strings_json(flags));
    record.set("source_sha256", Json::string(sha256(read_file(dir / file))));
    const auto includes = read_file(dir / (unit.source + ".d"));
    check((includes.find("bricks/pcre_records.hpp") != includes.npos) ==
              (unit.width != 0),
          "PCRE2 header escaped its owning translation unit");
    record.set("dependency_file_sha256", Json::string(sha256(includes)));
    if (unit.width) {
      const auto width = std::to_string(unit.width);
      const auto other = unit.width == 8 ? "16" : "8";
      const auto undefined = run({"nm", "-u", object}, dir);
      const auto defined = run({"nm", "-C", "--defined-only", object}, dir);
      save(dir / (unit.source + ".symbols"), undefined + defined);
      check(mentions(undefined, "pcre2_compile_" + width) == 1 &&
                mentions(undefined, "pcre2_match_" + width) == 1 &&
                !mentions(undefined, "pcre2_compile_" + std::string(other)),
            "Object uses the wrong PCRE2 entry points");
      const auto helper =
          isolate ? "pcre_records_width" + width : "pcre_records";
      check(mentions(defined, " W dependency_trial::" + helper + "(") == 1,
            "Unexpected inline helper identity");
      record.set("helper", Json::string(helper));
    }
    files.push(record);
  }
  compiler_check(dir / "link.log", build.link("program", build.objects));
  const auto symbols = run({"nm", "-C", "--defined-only", "program"}, dir);
  save(dir / "linked-symbols.txt", symbols);
  const auto imports = run({"nm", "-D", "-u", "program"}, dir);
  save(dir / "imports.txt", imports);
  if (isolate) {
    for (const auto &width : {"8", "16"})
      check(mentions(symbols, " W dependency_trial::pcre_records_width" +
                                  std::string(width) + "(") == 1 &&
                mentions(imports, "pcre2_compile_" + std::string(width)) == 1 &&
                mentions(imports, "pcre2_match_" + std::string(width)) == 1,
            "Linked application lost a required provider ABI");
    check(!mentions(symbols, " W dependency_trial::pcre_records("),
          "Unscoped PCRE2 helper survived the link");
  } else {
    check(mentions(symbols, " W dependency_trial::pcre_records(") == 1,
          "The unisolated control did not coalesce the two helper definitions");
  }
  auto receipt = Json::object();
  receipt.set("files", files);
  receipt.set("emitted_provider_calls", source_map);
  receipt.set(
      "abi_audit",
      Json::string(isolate ? "passed" : "rejected_coalesced_definition"));
  receipt.set("binary_sha256",
              Json::string(sha256(read_file(dir / "program"))));
  receipt.set("checks", verify(dir, effects));
  return receipt;
}

Json shared_controls(const fs::path &dir, const std::vector<Unit> &units,
                     const AppDependencies &dependencies) {
  Build build{
      dir, Args(dependencies.direct.begin(), dependencies.direct.end()), {}};
  auto results = Json::array();
  for (int shared_width : {8, 16}) {
    bool blocked = false;
    for (const auto &unit : units) {
      try {
        unit_options(unit, true, shared_width);
      } catch (const SettingConflict &reason) {
        check(!blocked, "Unexpected second conflicting unit in this fixture");
        blocked = true;
        const auto tag = "shared-" + std::to_string(shared_width);
        const auto result = build.compile_unit(
            unit.source + ".cpp", tag + ".o",
            {"-DPCRE2_CODE_UNIT_WIDTH=" + std::to_string(shared_width)});
        save(dir / (tag + ".log"), result.out + result.err);
        check(result.exit_code != 0 &&
                  result.err.find("bricks/" + reason.header) !=
                      result.err.npos &&
                  result.err.find("requires PCRE2_CODE_UNIT_WIDTH=" +
                                  std::to_string(reason.required)) !=
                      result.err.npos,
              "Compiler did not corroborate the scoped setting diagnostic");
        auto record = Json::object();
        record.set("code", Json::string("compile_setting_conflict"));
        record.set("unit", Json::string(reason.source + ".cpp"));
        record.set("binding", Json::string(reason.binding));
        record.set("origin", Json::string("bricks/" + reason.header));
        record.set("setting", Json::string("PCRE2_CODE_UNIT_WIDTH"));
        record.set("required", Json::number(reason.required));
        record.set("shared", Json::number(reason.requested));
        record.set("compiler_exit", Json::number(result.exit_code));
        results.push(record);
      }
    }
    check(blocked, "Shared setting was accepted");
  }
  return results;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-settings-trial PACKAGE PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), work = fs::absolute(argv[3]);
  verify_bundle(pkg, argv[2]);
  const auto manifest = pinned_json(pkg / "manifest.json", argv[2]);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto recipe =
      Json::parse(read_file(fixtures.parent_path() / "h3_settings_goal.json"));
  const auto selected = string_list(recipe["fixture_candidates"]),
             effects = string_list(recipe["outcomes"]);
  auto catalog = Json::object(), visible = Json::array();
  const auto original = Json::parse(read_file(fixtures / "trial.json"));
  for (auto row : original["providers"].items()) {
    const auto id = required_text(row, "id");
    if (std::find(selected.begin(), selected.end(), id) != selected.end()) {
      catalog.set(id, row);
      visible.push(row);
    }
  }
  check(visible.size() == 2 && selected.size() == 2 && effects.size() == 2,
        "Invalid PCRE2 challenge");

  const auto bundle = work / "fixture-bundle";
  const auto bindings = initialize_bundle(pkg / "bundle", bundle, visible);
  fs::create_directory(work / "bound");
  fs::create_directory(work / "reference");
  const auto emitted =
      emit_path(bundle, bin, work / "bound", bindings, selected, true);
  const auto reference =
      emit_path(bundle, bin, work / "reference", bindings, selected);
  check(canonical(emitted["plan"]) == canonical(reference["plan"]) &&
            emitted["source"].text() == reference["source"].text(),
        "Handoff changed the native plan");
  const auto steps = assembly_steps(emitted["integration_ir"]);
  const auto units = units_for(steps, catalog);
  LocalModules local;
  AppDependencies dependencies;
  for (const auto &unit : units)
    if (!unit.module.empty())
      add_direct(dependencies, local, {}, unit.module);

  auto receipt = Json::object();
  receipt.set("catalog_sha256", Json::string(argv[2]));
  receipt.set("goal_sha256", Json::string(digest(recipe)));
  receipt.set("native_plan_sha256", Json::string(digest(emitted["plan"])));
  receipt.set("dependency_lock", dependency_lock(dependencies));
  for (const std::string label : {"separate", "coalesced"}) {
    const auto dir = work / label;
    fs::create_directory(dir);
    const auto headers = copy_headers(pkg, manifest, dir);
    const auto source_map = emit_assembly(dir, steps);
    auto arm = build_and_check(dir, source_map, units, effects, dependencies,
                               label == "separate");
    arm.set("headers", headers);
    arm.set("shared_declarations_sha256",
            Json::string(sha256(read_file(dir / "steps.hpp"))));
    receipt.set(label, arm);
  }
  const auto failures = shared_controls(work / "separate", units, dependencies);
  receipt.set("shared_setting_controls", failures);
  save(work / "receipt.json", canonical(receipt));
  std::cout << units.size() << " units passed scoped build, "
            << receipt["separate"]["checks"].size() << " files matched, "
            << failures.size()
            << " shared settings and one coalesced symbol rejected\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

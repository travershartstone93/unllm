#include "incremental_trial_support.h"
#include <iostream>

namespace {
using namespace v5;

using namespace v5::incremental_fixture;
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

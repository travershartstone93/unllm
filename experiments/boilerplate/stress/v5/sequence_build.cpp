// Staged example-to-program entry point. The lookup child never receives a goal
// name.
#include "sequence_domain.h"
#include "transfer_support.h"
#include <iostream>
using namespace v5;
int main(int argc, char **argv) try {
  check(argc == 7, "Usage: v5-sequence-build PACKAGE PACKAGE_SHA SQLITE "
                   "SQLITE_SHA EXAMPLES_JSON NEW_DIRECTORY");
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             pkg = fs::canonical(argv[1]);
  const auto dir = fs::absolute(argv[6]), bundle = pkg / "bundle";
  check(fs::create_directory(dir), "Use a fresh build directory");
  auto answer = Json::parse(
      run({bin / "v5-sequence-lookup", argv[3], argv[4], argv[2], argv[5]}));
  save(dir / "decision.json", canonical(answer));
  if (answer["status"].text() != "selected")
    return 2;
  verify_bundle(pkg, argv[2]);
  const auto id = answer["matched"].at(0).text();
  auto population = Json::object(), selected = Json::array();
  auto catalog = Json::parse(read_file(bundle / "providers/contracts.json"));
  for (const auto &row : catalog["providers"].items()) {
    if (!sequence_candidate(row))
      continue;
    auto current = required_text(row, "id");
    check(!population.contains(current), "Duplicate provider identity");
    population.set(current, Json::string(digest(row)));
    if (current == id)
      selected.push(row);
  }
  check(digest(population) == required_text(answer, "population_digest") &&
            selected.size() == 1,
        "Projected candidate inventory differs from pinned package");
  const auto goal = required_text(selected.at(0), "effect");
  auto plans = emit(bundle, bin, dir, "text/plain", "text/plain", goal,
                    Json::object(), selected)["providers"];
  check(plans.size() == 1 && plans.at(0)["status"].text() == "complete",
        "Planner could not satisfy selected operation");
  compile(bundle, dir, plans.at(0));
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

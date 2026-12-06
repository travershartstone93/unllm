// Consumer-side typed lookup experiment for the miner's existing staged format.
#include "contract_compatibility_lookup.h"
#include "pinned_database.h"
#include "qualified_binding_view.h"
#include "unllm/symbolic/common.h"
#include <algorithm>
#include <iostream>
#include <memory>
#include <set>
#include <sqlite3.h>

using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
void require(bool condition, const std::string &reason) {
  if (!condition)
    throw std::runtime_error(reason);
}
std::string contents(const fs::path &path, const std::string &expected) {
  auto bytes = read_file(path, 64 * 1024 * 1024);
  require(sha256(bytes) == expected,
          "Digest mismatch for " + path.filename().string());
  return bytes;
}
} // namespace
int main(int argc, char **argv) try {
  require(argc >= 5 && argc <= 16,
          "Usage: v5-contract-lookup PACKAGE EXPECTED_MANIFEST_SHA256 "
          "INPUT_PORT OUTPUT_PORT [--qualified] [--binding ID] [REQUIRED_OBSERVED_PROPERTY ...]");
  int first_property = 5;
  const bool qualified = argc > 5 && std::string_view(argv[5]) == "--qualified";
  if (qualified) ++first_property;
  std::string binding;
  if (argc > first_property && std::string_view(argv[first_property]) == "--binding") {
    require(argc > first_property + 1 && argv[first_property + 1][0] != '\0',
            "Exact lookup requires a binding identity");
    binding = argv[first_property + 1];
    first_property += 2;
  }
  require(!qualified || !binding.empty(), "Qualified lookup requires --binding ID");
  require(argc - first_property <= 8, "Property lookup budget exceeded");
  const fs::path package = fs::canonical(argv[1]);
  const auto manifest =
      Json::parse(contents(package / "manifest.json", argv[2]));
  require(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
              manifest["contract_version"].text() == "unllm.brick-contract/1" &&
              manifest["vocabulary_version"].text() ==
                  "unllm.brick-vocabulary/1",
          "Unsupported staged schema");
  auto files = manifest["files"];
  auto legacy = Json::parse(
      contents(package / "bundle/providers/contracts.json",
               required_text(files, "bundle/providers/contracts.json")));
  v5::PinnedDatabase db(package / "contracts.sqlite",
                        required_text(files, "contracts.sqlite"));
  std::set<std::string> needed(argv + first_property, argv + argc);
  if (qualified) {
    const v5::binding_admission::Package pinned{package, manifest};
    const v5::binding_admission::QualifiedBindingView view(pinned);
    const auto selection = view.select(db.get(), legacy["providers"], binding, argv[3], argv[4], needed);
    auto hits = Json::array();
    if (!selection.null()) hits.push(selection["raw"]);
    std::cout << hits.dump() << '\n';
  } else {
    std::cout << v5::compatibility_lookup(db.get(), legacy["providers"], argv[3], argv[4], needed, binding).dump() << '\n';
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

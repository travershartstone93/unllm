// Consumer-side typed lookup experiment for the miner's existing staged format.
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
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
Json select(sqlite3 *db, const Json &bindings, const std::string &input,
            const std::string &output,
            const std::set<std::string> &properties, const std::string &binding) {
  const auto rows = bindings["providers"];
  Json exact;
  if (!binding.empty()) {
    for (const auto &row : rows.items()) {
      if (row["id"].text() != binding) continue;
      require(exact.null(), "Duplicate raw binding identity: " + binding);
      exact = row;
    }
    if (exact.null() || exact["from"].text() != input || exact["to"].text() != output ||
        !exact["effect"].is_string())
      return Json::array();
  }
  // Each requested property needs an observation for this exact provider.
  std::string sql =
      "SELECT p.capability,p.provider FROM provider p JOIN port s "
      "USING(provider) "
      "WHERE p.level='ordinary-emission-tested' AND s.input=? AND s.output=?";
  if (!exact.null())
    sql += " AND p.provider=? AND p.capability=?";
  for (size_t i = 0; i < properties.size(); ++i)
    sql += " AND EXISTS(SELECT 1 FROM property x WHERE x.provider=p.provider "
           "AND x.name=? AND x.status='observed')";
  sql += " ORDER BY p.provider LIMIT 9";
  sqlite3_stmt *raw = nullptr;
  int rc = sqlite3_prepare_v2(db, sql.c_str(), -1, &raw, nullptr);
  Stmt query(raw, sqlite3_finalize);
  require(rc == SQLITE_OK, sqlite3_errmsg(db));
  int param = 1;
  auto bind = [&](const std::string &value) {
    require(sqlite3_bind_text(raw, param++, value.c_str(), -1,
                              SQLITE_TRANSIENT) == SQLITE_OK,
            sqlite3_errmsg(db));
  };
  bind(input);
  bind(output);
  if (!exact.null()) {
    bind(required_text(exact, "brick"));
    bind(required_text(exact, "effect"));
  }
  for (const auto &p : properties)
    bind(p);
  auto result = Json::array();
  while ((rc = sqlite3_step(raw)) == SQLITE_ROW) {
    require(sqlite3_column_type(raw, 0) == SQLITE_TEXT &&
                sqlite3_column_type(raw, 1) == SQLITE_TEXT,
            "Missing capability or provider identity");
    auto cap = std::string(
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 0)));
    auto brick = std::string(
        reinterpret_cast<const char *>(sqlite3_column_text(raw, 1)));
    unsigned matches = 0;
    for (const auto &row : rows.items()) {
      if (row["brick"].text() == brick && row["effect"].text() == cap &&
          row["from"].text() == input && row["to"].text() == output) {
        ++matches;
        if (binding.empty() || row["id"].text() == binding)
          result.push(row);
      }
    }
    require(matches == 1,
            "Staged capability has no unique implementation mapping: " + cap);
  }
  require(rc == SQLITE_DONE, sqlite3_errmsg(db));
  require(result.size() <= 8, "Candidate budget exceeded");
  return result;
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
    std::cout << select(db.get(), legacy, argv[3], argv[4], needed, binding).dump() << '\n';
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

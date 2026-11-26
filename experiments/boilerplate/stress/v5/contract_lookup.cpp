// Consumer-side typed lookup experiment for the miner's existing staged format.
#include "unllm/symbolic/common.h"
#include <QCryptographicHash>
#include <QFile>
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
using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
Json select(sqlite3 *db, const Json &bindings, const std::string &input,
            const std::string &output,
            const std::set<std::string> &properties) {
  // Each requested property needs an observation for this exact provider.
  std::string sql =
      "SELECT p.capability,p.provider FROM provider p JOIN port s "
      "USING(provider) "
      "WHERE p.level='ordinary-emission-tested' AND s.input=? AND s.output=?";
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
    for (const auto &row : bindings["providers"].items()) {
      if (row["brick"].text() == brick && row["effect"].text() == cap &&
          row["from"].text() == input && row["to"].text() == output) {
        ++matches;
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
  require(argc >= 5 && argc <= 13,
          "Usage: v5-contract-lookup PACKAGE EXPECTED_MANIFEST_SHA256 "
          "INPUT_PORT OUTPUT_PORT [REQUIRED_OBSERVED_PROPERTY ...]");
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
  QFile projection(QString::fromStdString(package / "contracts.sqlite"));
  require(projection.open(QIODevice::ReadOnly),
          "Cannot open contract projection");
  QCryptographicHash hasher(QCryptographicHash::Sha256);
  require(hasher.addData(&projection) &&
              hasher.result().toHex().toStdString() ==
                  required_text(files, "contracts.sqlite"),
          "Contract projection hash mismatch");
  const auto uri = "file:/proc/self/fd/" + std::to_string(projection.handle()) +
                   "?immutable=1";
  sqlite3 *handle = nullptr;
  int rc = sqlite3_open_v2(uri.c_str(), &handle,
                           SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr);
  Db db(handle, sqlite3_close);
  require(rc == SQLITE_OK, "Cannot open immutable SQLite projection");
  std::set<std::string> needed(argv + 5, argv + argc);
  std::cout << select(db.get(), legacy, argv[3], argv[4], needed).dump()
            << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

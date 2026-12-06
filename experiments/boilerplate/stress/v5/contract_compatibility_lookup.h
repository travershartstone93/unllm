#pragma once

#include "pinned_database.h"
#include "transfer_support.h"
#include <set>

namespace v5 {
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
inline Json compatibility_lookup(sqlite3 *db, const Json &rows, const std::string &input,
            const std::string &output,
            const std::set<std::string> &properties, const std::string &binding) {
  Json exact;
  if (!binding.empty()) {
    for (const auto &row : rows.items()) {
      if (row["id"].text() != binding) continue;
      check(exact.null(), "Duplicate raw binding identity: " + binding);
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
  check(rc == SQLITE_OK, sqlite3_errmsg(db));
  int param = 1;
  auto bind = [&](const std::string &value) {
    check(sqlite3_bind_text(raw, param++, value.c_str(), -1,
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
    check(sqlite3_column_type(raw, 0) == SQLITE_TEXT &&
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
    check(matches == 1,
            "Staged capability has no unique implementation mapping: " + cap);
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(db));
  check(result.size() <= 8, "Candidate budget exceeded");
  return result;
}
} // namespace v5

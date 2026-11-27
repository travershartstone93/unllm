#pragma once
#include <memory>
#include <sqlite3.h>
#include <stdexcept>
#include <string>

namespace v5 {
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
inline Stmt prepare(sqlite3 *db, const char *sql) {
  sqlite3_stmt *raw = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
  return Stmt(raw, sqlite3_finalize);
}
inline void bind_text(Stmt &s, int n, const std::string &value) {
  if (sqlite3_bind_text(s.get(), n, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
    throw std::runtime_error("Cannot bind query parameter");
}
} // namespace v5

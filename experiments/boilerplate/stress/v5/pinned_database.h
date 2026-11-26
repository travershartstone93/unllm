#pragma once
#include <QCryptographicHash>
#include <QFile>
#include <filesystem>
#include <memory>
#include <sqlite3.h>
#include <stdexcept>

namespace v5 {
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
inline Stmt prepare(sqlite3 *db, const char *sql) {
  sqlite3_stmt *raw = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
  return Stmt(raw, sqlite3_finalize);
}
inline void bind_text(Stmt &s, int n, const std::string &value) {
  if (sqlite3_bind_text(s.get(), n, value.c_str(), -1, SQLITE_TRANSIENT) !=
      SQLITE_OK)
    throw std::runtime_error("Cannot bind query parameter");
}
class PinnedDatabase {
  QFile projection;
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};

public:
  PinnedDatabase(const std::filesystem::path &path, const std::string &hash)
      : projection(QString::fromStdString(path)) {
    if (!projection.open(QIODevice::ReadOnly))
      throw std::runtime_error("Cannot open projection");
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    if (!hasher.addData(&projection) ||
        hasher.result().toHex().toStdString() != hash)
      throw std::runtime_error("Contract projection hash mismatch");
    const auto uri = "file:/proc/self/fd/" +
                     std::to_string(projection.handle()) + "?immutable=1";
    sqlite3 *handle = nullptr;
    const int rc = sqlite3_open_v2(
        uri.c_str(), &handle, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr);
    db.reset(handle);
    if (rc != SQLITE_OK)
      throw std::runtime_error("Cannot open immutable SQLite projection");
  }
  sqlite3 *get() const { return db.get(); }
};
} // namespace v5

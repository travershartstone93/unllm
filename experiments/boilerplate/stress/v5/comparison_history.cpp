#include "comparison_history.h"

namespace v5 {
namespace {
int step(Stmt &stmt) {
  const int rc = sqlite3_step(stmt.get());
  if (rc != SQLITE_ROW && rc != SQLITE_DONE)
    throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(stmt.get())));
  return rc;
}

std::string text(Stmt &stmt, int index) {
  const auto *bytes = sqlite3_column_text(stmt.get(), index);
  return bytes ? std::string(reinterpret_cast<const char *>(bytes), sqlite3_column_bytes(stmt.get(), index))
               : std::string{};
}

void bind_number(Stmt &stmt, int index, std::int64_t value) {
  check(sqlite3_bind_int64(stmt.get(), index, value) == SQLITE_OK, "Cannot bind comparison history parameter");
}
} // namespace

void ComparisonHistory::exec(const char *sql) const {
  if (sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db.get()));
}

void ComparisonHistory::changed(Stmt &stmt) const {
  check(step(stmt) == SQLITE_DONE && sqlite3_changes(db.get()) == 1,
        "Invalid comparison history transition");
}

ComparisonHistory::ComparisonHistory(const fs::path &file, const Json &identity, bool resume) {
  sqlite3 *handle = nullptr;
  const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW | (resume ? 0 : SQLITE_OPEN_CREATE);
  const int code = sqlite3_open_v2(file.c_str(), &handle, flags, nullptr);
  db.reset(handle);
  check(code == SQLITE_OK, "Cannot open comparison history: " + file.string());
  exec("PRAGMA synchronous=FULL; PRAGMA trusted_schema=OFF");
  const auto key = canonical(identity);
  if (resume) {
    auto current = prepare(db.get(), "SELECT identity,state FROM run WHERE id=1");
    check(step(current) == SQLITE_ROW && text(current, 0) == key, "Comparison history inputs or tools changed");
    const auto state = text(current, 1);
    current.reset();
    if (state != "complete") {
      exec("BEGIN IMMEDIATE; "
           "UPDATE attempts SET state='interrupted', ended=unixepoch() WHERE state='running'; "
           "UPDATE run SET state='running' WHERE id=1; COMMIT");
    }
    return;
  }

  exec(R"sql(BEGIN IMMEDIATE;
    CREATE TABLE run (
      id INTEGER PRIMARY KEY CHECK(id=1), identity TEXT NOT NULL,
      state TEXT NOT NULL CHECK(state IN ('running','paused','complete')),
      final_receipt TEXT, final_sha256 TEXT
    );
    CREATE TABLE attempts (
      serial INTEGER PRIMARY KEY, case_id TEXT NOT NULL, arm TEXT NOT NULL,
      ordinal INTEGER NOT NULL CHECK(ordinal>0),
      state TEXT NOT NULL CHECK(state IN ('running','complete','cancelled','interrupted')),
      started INTEGER NOT NULL DEFAULT (unixepoch()), ended INTEGER,
      child_pid INTEGER, receipt TEXT, receipt_sha256 TEXT,
      UNIQUE(case_id,arm,ordinal)
    );
    CREATE UNIQUE INDEX complete_arm ON attempts(case_id,arm) WHERE state='complete';)sql");
  auto insert = prepare(db.get(), "INSERT INTO run(id,identity,state) VALUES(1,?,'running')");
  bind_text(insert, 1, key);
  changed(insert);
  insert.reset();
  exec("COMMIT");
}

std::optional<CommittedArm> ComparisonHistory::committed(const std::string &case_id,
                                                          const std::string &arm) const {
  auto row = prepare(db.get(), "SELECT ordinal,receipt,receipt_sha256 FROM attempts "
                               "WHERE case_id=? AND arm=? AND state='complete'");
  bind_text(row, 1, case_id);
  bind_text(row, 2, arm);
  if (step(row) == SQLITE_DONE) return {};
  CommittedArm result{sqlite3_column_int(row.get(), 0), text(row, 1)};
  check(result.ordinal > 0 && !result.receipt.empty() && sha256(result.receipt) == text(row, 2),
        "Invalid committed arm receipt in comparison history");
  return result;
}

ComparisonAttempt ComparisonHistory::begin(const std::string &case_id, const std::string &arm) {
  auto row = prepare(db.get(), "INSERT INTO attempts(case_id,arm,ordinal,state) "
                               "SELECT ?1,?2,COALESCE(MAX(ordinal),0)+1,'running' FROM attempts "
                               "WHERE case_id=?1 AND arm=?2 RETURNING serial,ordinal");
  bind_text(row, 1, case_id);
  bind_text(row, 2, arm);
  check(step(row) == SQLITE_ROW, "Cannot reserve comparison arm");
  const ComparisonAttempt result{sqlite3_column_int64(row.get(), 0), sqlite3_column_int(row.get(), 1)};
  check(step(row) == SQLITE_DONE, "Comparison reservation did not commit");
  return result;
}

void ComparisonHistory::child_started(ComparisonAttempt attempt, pid_t pid) {
  auto row = prepare(db.get(), "UPDATE attempts SET child_pid=? WHERE serial=? AND state='running'");
  bind_number(row, 1, pid);
  bind_number(row, 2, attempt.serial);
  changed(row);
}

void ComparisonHistory::seal(ComparisonAttempt attempt, const std::string &receipt, bool cancelled) {
  auto row = prepare(db.get(), "UPDATE attempts SET state=?,receipt=?,receipt_sha256=?,ended=unixepoch() "
                               "WHERE serial=? AND state='running'");
  bind_text(row, 1, cancelled ? "cancelled" : "complete");
  bind_text(row, 2, receipt);
  bind_text(row, 3, sha256(receipt));
  bind_number(row, 4, attempt.serial);
  changed(row);
}

void ComparisonHistory::pause() {
  auto row = prepare(db.get(), "UPDATE run SET state='paused' WHERE id=1 AND state='running'");
  changed(row);
}

std::string ComparisonHistory::final_receipt() const {
  auto row = prepare(db.get(), "SELECT state,final_receipt,final_sha256 FROM run WHERE id=1");
  check(step(row) == SQLITE_ROW, "Missing comparison run record");
  if (text(row, 0) != "complete") return {};
  auto receipt = text(row, 1);
  check(!receipt.empty() && sha256(receipt) == text(row, 2), "Invalid published comparison receipt");
  return receipt;
}

void ComparisonHistory::publish(const std::string &receipt) {
  auto row = prepare(db.get(), "UPDATE run SET state='complete',final_receipt=?,final_sha256=? "
                               "WHERE id=1 AND state='running' AND NOT EXISTS(SELECT 1 FROM attempts WHERE state='running')");
  bind_text(row, 1, receipt);
  bind_text(row, 2, sha256(receipt));
  changed(row);
}

Json ComparisonHistory::stats() const {
  auto result = Json::parse(R"({"attempts":0,"complete":0,"cancelled":0,"interrupted":0,"running":0})");
  auto row = prepare(db.get(), "SELECT state,COUNT(*) FROM attempts GROUP BY state");
  std::int64_t total = 0;
  while (step(row) == SQLITE_ROW) {
    const auto count = sqlite3_column_int64(row.get(), 1);
    result.set(text(row, 0), Json::number(count));
    total += count;
  }
  result.set("attempts", Json::number(total));
  return result;
}
} // namespace v5

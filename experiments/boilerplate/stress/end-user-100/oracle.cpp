// Recompute the frozen answers from independently specified SQL and logical
// records.
#include "oracle.h"
#include <algorithm>
#include <iostream>
#include <memory>
#include <sqlite3.h>
using namespace unllm::native;
namespace {
class Table {
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};
  using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
  void expect(bool ok) const {
    if (!ok)
      throw std::runtime_error(sqlite3_errmsg(db.get()));
  }
  Statement statement(const std::string &sql) {
    sqlite3_stmt *s = nullptr;
    const char *tail = nullptr;
    auto status = sqlite3_prepare_v2(db.get(), sql.c_str(), -1, &s, &tail);
    Statement result(s, sqlite3_finalize);
    expect(status == SQLITE_OK);
    if (*tail)
      throw std::runtime_error("Unexpected trailing SQL");
    return result;
  }

public:
  Table(const Json &columns, const Json &rows) {
    sqlite3 *raw = nullptr;
    auto rc = sqlite3_open(":memory:", &raw);
    db.reset(raw);
    expect(rc == SQLITE_OK);
    std::string schema = "CREATE TABLE t(seq INTEGER", marks = "?";
    for (auto &column : columns.items()) {
      auto name = required_text(column, "name"),
           type = required_text(column, "type");
      if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") != name.npos ||
          (type != "TEXT" && type != "INTEGER"))
        throw std::runtime_error("Invalid oracle column");
      schema += ",\"" + name + "\" " + type;
      marks += ",?";
    }
    expect(sqlite3_step(statement(schema + ")").get()) == SQLITE_DONE);
    auto insert = statement("INSERT INTO t VALUES(" + marks + ")");
    std::int64_t i = 0;
    for (auto &row : rows.items()) {
      if (row.size() != columns.size())
        throw std::runtime_error("Invalid oracle row");
      expect(sqlite3_reset(insert.get()) == SQLITE_OK);
      expect(sqlite3_bind_int64(insert.get(), 1, ++i) == SQLITE_OK);
      int k = 1;
      for (auto &v : row.items()) {
        ++k;
        if (v.is_integer())
          expect(sqlite3_bind_int64(insert.get(), k, v.integer()) == SQLITE_OK);
        else if (v.is_string()) {
          auto s = v.text();
          expect(sqlite3_bind_text(insert.get(), k, s.data(), s.size(),
                                   SQLITE_TRANSIENT) == SQLITE_OK);
        } else
          throw std::runtime_error("Invalid oracle field");
      }
      expect(sqlite3_step(insert.get()) == SQLITE_DONE);
    }
  }
  Json result(const Json &task) {
    auto out = Json::array();
    auto queries = task["queries"], formats = task["formats"];
    if (queries.size() != formats.size())
      throw std::runtime_error("Missing output format");
    for (size_t i = 0; i < queries.size(); ++i) {
      auto s = statement(queries.at(i).text());
      auto rows = Json::array();
      if (!sqlite3_stmt_readonly(s.get()))
        throw std::runtime_error("Oracle query must be read-only");
      int rc;
      while ((rc = sqlite3_step(s.get())) == SQLITE_ROW) {
        int n = sqlite3_column_count(s.get());
        if (formats.at(i).text() == "JSON" &&
            (n != 1 || sqlite3_column_type(s.get(), 0) != SQLITE_TEXT))
          throw std::runtime_error("Expected a single string");
        std::string line;
        for (int k = 0; k < n; ++k) {
          if (k)
            line += '\t';
          auto text = sqlite3_column_text(s.get(), k);
          if (text)
            line.append(reinterpret_cast<const char *>(text),
                        sqlite3_column_bytes(s.get(), k));
          else
            line += "None"; // Frozen TSV rendering of a SQL null.
        }
        rows.push(Json::string(line));
      }
      expect(rc == SQLITE_DONE);
      out.push(rows);
    }
    return out;
  }
};
} // namespace
void hard_suite::verify_gold(const Json &tasks, const Json &gold,
                             const Json &inputs) {
  size_t count = 0;
  for (size_t i = 0; i < tasks.size(); ++i) {
    auto t = tasks.at(i), reference = gold.at(i);
    auto domain = inputs.at(t["domain"].integer());
    for (auto split : {"ordinary", "boundary", "empty", "transfer", "sparse"}) {
      Table table(domain["columns"], domain["rows"][split]);
      if (canonical(table.result(t)) != canonical(reference["expected"][split]))
        throw std::runtime_error(t["id"].text() + "/" + split +
                                 ": oracle disagrees with frozen output");
      ++count;
    }
  }
  std::cout << count << " frozen expected outputs reproduced with SQLite\n";
}

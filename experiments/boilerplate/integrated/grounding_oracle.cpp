// Independent SQLite and byte-offset checks for native report planning.
#include "unllm/symbolic/common.h"
#include <iostream>
#include <memory>
#include <sqlite3.h>
using namespace unllm::native;
namespace {
void expect(bool ok, const std::string &why) {
  if (!ok)
    throw std::runtime_error(why);
}
void spans(const Json &plan, const std::string &request) {
  auto winner = plan["providers"].at(0)["grounding"]["winner"];
  for (auto pair : {std::pair{"byte_start", "byte_end"},
                    std::pair{"tie_reference_start", "tie_reference_end"}}) {
    auto start = winner[pair.first].integer(-1),
         end = winner[pair.second].integer(-1);
    expect(start >= 0 && end >= start &&
               static_cast<std::size_t>(end) <= request.size(),
           "Invalid source span");
    expect(request.substr(start, end - start) == "highest reading",
           "Wrong cited source text");
  }
}

void conditioned(const Json &plan) {
  sqlite3 *db = nullptr;
  auto status = sqlite3_open(":memory:", &db);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> owner(db, sqlite3_close);
  expect(status == SQLITE_OK, "Cannot create reference database");
  const char *setup =
      "CREATE TABLE readings(label TEXT,reading TEXT);"
      "INSERT INTO readings "
      "VALUES('a','1'),('b','11'),('a','10'),('b','2'),('x','-1');";
  expect(sqlite3_exec(db, setup, nullptr, nullptr, nullptr) == SQLITE_OK,
         sqlite3_errmsg(db));
  std::string query =
                  "SELECT rowid AS pos,label AS c0,reading AS c1 FROM readings",
              key;
  auto col = [](std::string value) {
    expect(value == "0" || value == "1", "Unknown fixture column");
    return "c" + value;
  };
  for (auto op : plan["providers"].at(0)["planned_operations"].items()) {
    auto effect = required_text(op, "outcome");
    auto p = op["parameters"];
    if (effect == "group_rows")
      key = col(required_text(p, "keys"));
    else if (effect == "select_group_row") {
      expect(!key.empty() && p["which"].text() == "last",
             "Missing last-row grouping");
      query = "SELECT * FROM (SELECT *,row_number() OVER(PARTITION BY " + key +
              " ORDER BY pos DESC) n FROM (" + query + ")) WHERE n=1";
    } else if (effect == "filter_records") {
      auto column = col(p["column"].dump());
      if (p["type"].text() == "int")
        column = "CAST(" + column + " AS INTEGER)";
      auto cmp = required_text(p, "comparison");
      expect(cmp == "ne" || cmp == "lt", "Unknown comparison");
      auto value = required_text(p, "value");
      char *quoted = sqlite3_mprintf("%Q", value.c_str());
      if (!quoted)
        throw std::bad_alloc();
      std::string literal = quoted;
      sqlite3_free(quoted);
      if (p["type"].text() == "int")
        literal = "CAST(" + literal + " AS INTEGER)";
      query = "SELECT * FROM (" + query + ") WHERE " + column +
              (cmp == "ne" ? " <> " : " < ") + literal;
    } else {
      expect(effect == "ordered_column" && !key.empty(), "Unknown operation");
      query = "SELECT " + col(p["column"].dump()) + " FROM (" + query +
              ") ORDER BY " + key;
    }
  }
  sqlite3_stmt *stmt = nullptr;
  status = sqlite3_prepare_v2(db, query.c_str(), -1, &stmt, nullptr);
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> rows(
      stmt, sqlite3_finalize);
  expect(status == SQLITE_OK, sqlite3_errmsg(db));
  expect(sqlite3_column_count(stmt) == 1 && sqlite3_step(stmt) == SQLITE_ROW &&
             sqlite3_column_type(stmt, 0) == SQLITE_TEXT &&
             std::string(reinterpret_cast<const char *>(
                 sqlite3_column_text(stmt, 0))) == "b" &&
             sqlite3_step(stmt) == SQLITE_DONE,
         "Unexpected retained rows");
}
} // namespace
int main(int argc, char **argv) try {
  if (argc == 2)
    conditioned(Json::parse(read_file(argv[1])));
  else if (argc == 3)
    spans(Json::parse(read_file(argv[1])), read_file(argv[2]));
  else
    throw std::runtime_error("Usage: grounding-oracle PLAN [REQUEST]");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

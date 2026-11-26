// Independent SQL reference for grouped-report source, rank, scope and tie
// fixtures.
#include "unllm/symbolic/process.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <sqlite3.h>
#include <sstream>
namespace fs = std::filesystem;
using namespace unllm::native;
namespace {
std::string value(const Json &v) { return v.is_string() ? v.text() : v.dump(); }
Json records(const Json &c, const Json &f) {
  auto input = f["rows"].items();
  std::vector<size_t> order(input.size());
  std::iota(order.begin(), order.end(), 0);
  auto result = Json::array();
  int n = 0;
  do {
    std::ostringstream group;
    group << "group-" << std::setw(3) << std::setfill('0') << n++;
    for (auto i : order) {
      auto row = input[i], next = Json::array();
      next.push(f["permutations"].flag() ? Json::string(group.str())
                                         : row.at(0));
      next.push(row.at(1));
      auto num = row.at(2).integer();
      next.push(Json::number(c["extreme"].text() == "max" ? num : -num));
      next.push(c[row.at(3).flag() ? "accepted" : "rejected"]);
      result.push(next);
    }
  } while (f["permutations"].flag() &&
           std::next_permutation(order.begin(), order.end()));
  return result;
}
std::vector<std::string> expected(const Json &c, const Json &rows) {
  bool before = c["scope"].text() == "eligible";
  std::string sql =
      "WITH rec AS (SELECT key pos,value->>0 grp,value->>1 item,value->>2 "
      "val,value->>3 state FROM json_each(?1)), "
      " ranked AS (SELECT *,row_number() OVER (PARTITION BY grp ORDER BY val ";
  sql += c["extreme"].text() == "max" ? "DESC" : "ASC";
  sql += ",pos ";
  sql += c["tie"].text() == "first" ? "ASC" : "DESC";
  sql += ") place FROM rec ";
  if (before)
    sql += "WHERE state=?2";
  sql += ") SELECT grp,item FROM ranked WHERE place=1 ";
  if (!before)
    sql += "AND state=?2";
  sql += " ORDER BY grp";
  sqlite3 *db = nullptr;
  auto rc = sqlite3_open(":memory:", &db);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> owner(db, sqlite3_close);
  sqlite3_stmt *s = nullptr;
  if (rc != SQLITE_OK ||
      sqlite3_prepare_v2(db, sql.c_str(), -1, &s, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> st(
      s, sqlite3_finalize);
  if (sqlite3_bind_text(s, 1, rows.dump().c_str(), -1, SQLITE_TRANSIENT) !=
          SQLITE_OK ||
      sqlite3_bind_text(s, 2, c["accepted"].text().c_str(), -1,
                        SQLITE_TRANSIENT) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
  std::vector<std::string> output;
  while ((rc = sqlite3_step(s)) == SQLITE_ROW)
    output.push_back(
        std::string(reinterpret_cast<const char *>(sqlite3_column_text(s, 0))) +
        "\t" + reinterpret_cast<const char *>(sqlite3_column_text(s, 1)));
  if (rc != SQLITE_DONE)
    throw std::runtime_error(sqlite3_errmsg(db));
  return output;
}
Json first_four(const std::vector<std::string> &v) {
  auto result = Json::array();
  for (size_t i = 0; i < std::min<size_t>(4, v.size()); ++i)
    result.push(Json::string(v[i]));
  return result;
}
Json check(const fs::path &program, const fs::path &work, const fs::path &lib,
           const Json &c, const Json &f) {
  if (!fs::create_directories(work))
    throw std::runtime_error("Fixture path exists: " + work.string());
  auto output = work / "out";
  fs::create_directory(output);
  auto input = work / "in.tsv";
  auto rows = records(c, f);
  auto want = expected(c, rows);
  auto layout = c.contains("layout") ? c["layout"] : Json::parse("[0,1,2,3]");
  std::ofstream src(input);
  src.exceptions(std::ios::badbit | std::ios::failbit);
  for (auto row : rows.items()) {
    for (size_t i = 0; i < layout.size(); ++i) {
      if (i)
        src << '\t';
      src << value(row.at(layout.at(i).integer()));
    }
    src << '\n';
  }
  src.close();
  auto result = Json::object();
  result.set("pass_", Json::boolean(false));
  try {
    auto run = Process({"prlimit",
                        "--cpu=6:6",
                        "--fsize=4194304:4194304",
                        "--as=805306368:805306368",
                        "--core=0:0",
                        "--",
                        "bwrap",
                        "--die-with-parent",
                        "--unshare-all",
                        "--new-session",
                        "--ro-bind",
                        "/usr",
                        "/usr",
                        "--symlink",
                        "usr/lib",
                        "/lib",
                        "--symlink",
                        "usr/lib",
                        "/lib64",
                        "--dev",
                        "/dev",
                        "--tmpfs",
                        "/tmp",
                        "--ro-bind",
                        lib,
                        "/libs",
                        "--setenv",
                        "LD_LIBRARY_PATH",
                        "/libs",
                        "--ro-bind",
                        program,
                        "/prog",
                        "--ro-bind",
                        input,
                        "/input",
                        "--bind",
                        output,
                        "/out",
                        "/prog",
                        "/input",
                        "/out/report"})
                   .finish(after_ms(10000));
    result.set("exit", Json::number(run.exit_code));
    auto file = output / "report";
    bool available = fs::is_regular_file(fs::symlink_status(file)) &&
                     fs::file_size(file) <= 262144;
    std::vector<std::string> observed;
    if (available) {
      std::istringstream report(read_file(file));
      for (std::string line; std::getline(report, line);) {
        if (line.ends_with('\r'))
          line.pop_back();
        observed.push_back(line);
      }
    }
    bool passed = !run.exit_code && available && observed == want;
    result.set("pass_", Json::boolean(passed));
    if (!passed) {
      result.set("expected_rows", Json::number(want.size()));
      result.set("expected_sample", first_four(want));
      result.set("observed_rows",
                 available ? Json::number(observed.size()) : Json{});
      result.set("observed_sample", available ? first_four(observed) : Json{});
    }
  } catch (const ResourceLimit &e) {
    result.set("error", Json::string(e.what()));
  }
  return result;
}
} // namespace
int main(int argc, char **argv) try {
  bool held = argc == 4 && std::string_view(argv[3]) == "held";
  auto key = getenv("TRANSFER_CASE"),
       bundle = getenv("BRICK_COMPONENT_CATALOG");
  if ((argc != 3 && !held) || !key || !bundle)
    throw std::runtime_error("Set TRANSFER_CASE and BRICK_COMPONENT_CATALOG; "
                             "use PROGRAM OUTPUT_DIR [held]");
  fs::path suite = REPORT_SUITE;
  Json selected;
  for (auto file :
       {"eligibility-transfer.json",
        "field-population/eligibility-transfer.json",
        "field-population/confirmation.json", "field-population/reserved.json",
        "repeated-rank/cases.json", "rank-consensus/cases.json"}) {
    auto data = Json::parse(read_file(suite / file));
    if (data["cases"].contains(key)) {
      if (selected.is_object())
        throw std::runtime_error("Ambiguous case");
      selected = data;
    }
  }
  if (!selected.is_object())
    throw std::runtime_error("Unknown TRANSFER_CASE");
  auto checks = Json::object();
  for (auto f : selected["fixtures"].items())
    if (f["split"].text() == (held ? "held" : "visible")) {
      auto name = required_text(f, "name");
      checks.set(name,
                 check(fs::canonical(argv[1]), fs::absolute(argv[2]) / name,
                       fs::canonical(fs::path(bundle) / "runtime/duckdb/lib"),
                       selected["cases"][key], f));
    }
  auto result = Json::object();
  result.set("checks", checks);
  std::cout << result.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

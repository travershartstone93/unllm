#include "relational_reference.h"
#include "original_pg_cohort.h"
#include <charconv>
#include <iostream>
#include <sqlite3.h>

namespace v5::relational_reference {
Json migration(const Json &reference, const std::string &pin) {
  check(reference["schema"].text() == "unllm.postgresql-reference/1", "Invalid PostgreSQL reference for migration control");
  const std::map<std::string, std::string> equivalents{
    {"text_char_count", "length"}, {"text_byte_count", "octet_length"}, {"text_find_literal", "instr"},
    {"text_replace_literal", "replace"}, {"text_slice_count", "substr"}, {"ascii_lower", "lower"},
    {"ascii_upper", "upper"}, {"int64_absolute", "abs"}, {"text_trim_members", "trim"},
    {"text_trim_left_members", "ltrim"}, {"text_trim_right_members", "rtrim"}
  };
  sqlite3 *handle = nullptr;
  const auto opened = sqlite3_open_v2(":memory:", &handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
  const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(handle, sqlite3_close);
  check(opened == SQLITE_OK && sqlite3_exec(handle, "PRAGMA query_only=ON", nullptr, nullptr, nullptr) == SQLITE_OK,
        "Cannot initialize read-only SQLite migration control");
  const auto operations = index(reference["operations"], "id");
  auto rows = Json::array();
  for (auto row : reference["rows"].items()) {
    const auto name = required_text(row, "operation");
    const auto &op = operations.at(name);
    const auto found = equivalents.find(name);
    auto outcome = object({{"status", s("unsupported")}, {"reason", s("No checked SQLite migration mapping")}});
    if (found != equivalents.end() && op["status"].text() == "documented_native_overload") {
      const auto arguments = row["arguments"];
      std::string sql = "SELECT " + found->second + "(";
      for (std::size_t i = 0; i < arguments.size(); ++i) sql += i == 0 ? "?" : ",?";
      sqlite3_stmt *raw = nullptr;
      const auto prepared = sqlite3_prepare_v2(handle, (sql + ")").c_str(), -1, &raw, nullptr);
      const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
      check(prepared == SQLITE_OK && sqlite3_stmt_readonly(raw), "SQLite migration query failed admission");
      for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto arg = arguments.at(i);
        const auto scalar = arg["value"];
        int code;
        if (scalar.null()) code = sqlite3_bind_null(raw, i + 1);
        else if (arg["type"].text() == "text") {
          const auto text = scalar.text();
          code = sqlite3_bind_text(raw, i + 1, text.data(), text.size(), SQLITE_TRANSIENT);
        } else {
          check(arg["type"].text() == "int4" || arg["type"].text() == "int8", "Unsupported SQLite migration argument");
          code = sqlite3_bind_int64(raw, i + 1, std::stoll(scalar.text()));
        }
        check(code == SQLITE_OK, "Could not bind SQLite migration argument");
      }
      check(sqlite3_step(raw) == SQLITE_ROW && sqlite3_column_count(raw) == 1, "SQLite migration scalar execution failed");
      const auto type = required_text(op, "result");
      const auto actual_type = sqlite3_column_type(raw, 0);
      Json value;
      if (actual_type == SQLITE_INTEGER && (type == "int4" || type == "int8"))
        value = s(std::to_string(sqlite3_column_int64(raw, 0)));
      else if (actual_type == SQLITE_TEXT && type == "text")
        value = s(std::string(reinterpret_cast<const char *>(sqlite3_column_text(raw, 0)), sqlite3_column_bytes(raw, 0)));
      else check(actual_type == SQLITE_NULL, "SQLite migration scalar result type differs");
      outcome = object({{"status", s("value")}, {"value", normalize_value(object({{"type", s(type)}, {"value", value}}), type, "exact")}});
    }
    row.set("outcome", outcome);
    rows.push(row);
  }
  return object({{"schema", s("unllm.relational-observations/1")}, {"reference_sha256", s(pin)}, {"rows", rows},
      {"engine", object({{"name", s("sqlite")}, {"version", s(sqlite3_libversion())}, {"source_id", s(sqlite3_sourceid())},
          {"scope", s("migration_control")}})}});
}
} // namespace v5::relational_reference

int main(int argc, char **argv) {
  using namespace v5;
  using namespace v5::relational_reference;
  try {
    const std::string_view mode = argc >= 2 ? argv[1] : "";
    if (mode == "postgres-worker" && argc == 2) {
      std::cout << canonical(postgres_inside(Json::parse(read_file("/worker-input.json")))) << "\n";
      return 0;
    }
    if (mode == "reference" && (argc == 5 || argc == 7)) {
      const auto policy = pinned_json(argv[2], argv[3]);
      const auto operations = read_operations(policy);
      const auto cases = cases_for(operations, argc == 7 ? pinned_json(argv[5], argv[6]) : Json{});
      const auto root = fs::absolute(argv[4]);
      check(fs::create_directory(root), "Reference output requires a fresh directory");
      auto report = postgres(policy, operations, cases, root);
      report.set("policy_sha256", s(argv[3]));
      if (argc == 7) report.set("fresh_cases_sha256", s(argv[6]));
      report.set("alias_review", alias_review(report));
      store_json(root / "reference.json", report);
      return 0;
    }
    if (mode == "original-pg" && (argc == 6 || argc == 8)) {
      const auto policy = pinned_json(argv[2], argv[3]);
      check(policy["schema"].text() == "unllm.original-pg-policy/1", "Unsupported original PostgreSQL policy");
      const std::string_view text = argv[5];
      std::uint64_t seed = 0;
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seed);
      check(error == std::errc{} && end == text.data() + text.size(), "Expected an unsigned cohort seed");
      const auto fresh = argc == 8 ? pinned_json(argv[6], argv[7]) : Json{};
      const auto root = fs::absolute(argv[4]);
      check(fs::create_directory(root), "Original PostgreSQL output requires a fresh directory");
      auto report = postgres(policy, {}, fresh, root, seed);
      report.set("policy_sha256", s(argv[3]));
      if (argc == 8) report.set("fresh_cases_sha256", s(argv[7]));
      store_json(root / "reference.json", report);
      pg_cohort::write_ledger(report, policy, root);
      return 0;
    }
    if (mode == "migration" && argc == 5) {
      check(!fs::exists(argv[4]), "Migration output must be new");
      store_json(argv[4], migration(pinned_json(argv[2], argv[3]), argv[3]));
      return 0;
    }
    if (mode == "compare" && argc == 7) {
      check(!fs::exists(argv[6]), "Comparison output must be new");
      store_json(argv[6], compare(pinned_json(argv[2], argv[3]), argv[3], pinned_json(argv[4], argv[5])));
      return 0;
    }
    if (mode == "wire-observations" && argc == 7) {
      check(!fs::exists(argv[6]), "Native observation output must be new");
      store_json(argv[6], wire_observations(pinned_json(argv[2], argv[3]), argv[3], pinned_json(argv[4], argv[5])));
      return 0;
    }
    throw std::runtime_error("Usage: v5-relational-reference reference POLICY SHA NEW_DIR [CASES SHA] | "
        "original-pg POLICY SHA NEW_DIR SEED [CASES SHA] | "
        "migration REFERENCE SHA NEW_REPORT | compare REFERENCE SHA OBSERVATIONS SHA NEW_REPORT | "
        "wire-observations REFERENCE SHA FILE_EVIDENCE SHA NEW_REPORT");
  } catch (const std::exception &error) {
    std::cerr << error.what() << "\n";
    return 2;
  }
}

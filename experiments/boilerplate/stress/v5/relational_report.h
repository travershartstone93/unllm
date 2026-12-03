#pragma once
#include "unllm/symbolic/common.h"

#include <set>
#include <string_view>

namespace v5 {
inline constexpr char relational_report[] = "relational_report";
inline constexpr char sqlite_relation_media[] = "application/vnd.sqlite3";

inline bool relational_report_task(const unllm::native::Json &task) {
  return task["operation"]["kind"].text() == relational_report;
}

// Typed projection, normalization, aggregation and presentation. These are
// requirements of the report, even when lookup stops at its first input edge.
inline void validate_relational_report(const unllm::native::Json &task) {
  using namespace unllm::native;
  const auto in = task["input"], out = task["output"], op = task["operation"];
  if (task["input_type"].text() != sqlite_relation_media ||
      in["port"].text() != "rows" || in["role"].text() != "relation_rows" ||
      in["cardinality"].text() != "sequence" || in["access"].text() != "read_only" ||
      task["output_type"].text() != "text/tab-separated-values" ||
      out["port"].text() != "rows" || out["role"].text() != relational_report ||
      out["cardinality"].text() != "sequence" ||
      out["replacement_policy"].text() != "replace_file")
    throw Unsupported("Relational report needs a read-only relation and a replacement TSV file");
  fields_only(in, {"port", "role", "cardinality", "access"});
  fields_only(out, {"port", "role", "cardinality", "replacement_policy"});
  fields_only(op, {"kind", "source", "normalize", "aggregate", "filter", "order", "format"});

  const auto source = op["source"], columns = source["columns"];
  fields_only(source, {"table", "columns", "association", "duplicates"});
  const auto identifier = [](const Json &object, const char *key) {
    const auto name = required_text(object, key);
    constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    if (name.empty() || name.size() > 128 || letters.find(name.front()) == letters.npos ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != name.npos)
      throw Unsupported("Invalid relational identifier");
    return name;
  };
  (void)identifier(source, "table");
  if (!columns.is_array() || columns.size() != 2 ||
      source["association"].text() != "preserve" || source["duplicates"].text() != "preserve")
    throw Unsupported("Report needs paired source columns with row multiplicity preserved");
  std::set<std::string> names;
  Json text_column, integer_column;
  for (const auto &column : columns.items()) {
    fields_only(column, {"name", "type", "nullable", "domain", "extra_ascii_bytes"});
    if (!names.insert(identifier(column, "name")).second || !column["nullable"].is_boolean())
      throw Unsupported("Expected distinct, typed relational columns");
    if (column["type"].text() == "text" && column["domain"].text() == "ascii_alphanumeric_plus") {
      const auto extra = required_text(column, "extra_ascii_bytes");
      for (const unsigned char c : extra)
        if (c < 32 || c > 126) throw Unsupported("Expected ordinary ASCII text bytes");
      text_column = column;
    } else if (column["type"].text() == "integer" && column["domain"].text() == "positive" &&
               !column["nullable"].flag() && !column.contains("extra_ascii_bytes")) {
      integer_column = column;
    } else {
      throw Unsupported("Unsupported relational column domain");
    }
  }
  if (text_column.null() || integer_column.null())
    throw Unsupported("Report needs a text key column and an integer value column");

  const auto norm = op["normalize"], aggregate = op["aggregate"], filter = op["filter"],
             order = op["order"], format = op["format"];
  fields_only(norm, {"column", "trim", "case", "nulls", "empty"});
  fields_only(aggregate, {"group_by", "kind", "column"});
  fields_only(filter, {"field", "comparison", "threshold"});
  fields_only(order, {"field", "comparator", "direction"});
  fields_only(format, {"columns", "encoding", "header", "separator", "row_terminator", "integer", "empty", "invocation", "success_exit"});
  if (norm["column"].text() != text_column["name"].text() ||
      norm["trim"].text() != "surrounding_ascii_spaces" || norm["case"].text() != "ascii_lowercase" ||
      norm["nulls"].text() != "discard" || norm["empty"].text() != "discard" ||
      aggregate["group_by"].text() != "normalized_key" || aggregate["kind"].text() != "count_distinct" ||
      aggregate["column"].text() != integer_column["name"].text() ||
      filter["field"].text() != "count" || filter["comparison"].text() != "greater_than" ||
      !filter["threshold"].is_integer() || filter["threshold"].integer() < 0 ||
      order["field"].text() != "normalized_key" || order["comparator"].text() != "unsigned_ascii_bytes" ||
      order["direction"].text() != "ascending")
    throw Unsupported("Unsupported normalized-key aggregation");
  if (canonical(format["columns"]) != R"(["normalized_key","count"])" ||
      format["encoding"].text() != "ascii" || !format["header"].is_boolean() || format["header"].flag() ||
      format["separator"].text() != "tab" || format["row_terminator"].text() != "lf_each_row" ||
      format["integer"].text() != "unpadded_decimal" || format["empty"].text() != "zero_bytes" ||
      format["invocation"].text() != "input_output_paths" ||
      !format["success_exit"].is_integer() || format["success_exit"].integer() != 0)
    throw Unsupported("Unsupported relational report serialization");
}
} // namespace v5

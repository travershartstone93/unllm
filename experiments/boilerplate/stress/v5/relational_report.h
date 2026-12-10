#pragma once
#include "unllm/symbolic/common.h"

#include <limits>
#include <set>
#include <sstream>
#include <string_view>

namespace v5 {
inline constexpr char relational_report[] = "relational_report";
inline constexpr char relational_update[] = "relational_update";
inline constexpr char sqlite_relation_media[] = "application/vnd.sqlite3";
inline constexpr char relation_scope[] = "relation_scope";

inline bool relational_report_task(const unllm::native::Json &task) {
  return task["operation"]["kind"].text() == relational_report;
}

inline bool relational_update_task(const unllm::native::Json &task) {
  return task["operation"]["kind"].text() == relational_update;
}

inline bool relational_row_task(const unllm::native::Json &task) {
  return relational_report_task(task) || relational_update_task(task);
}

namespace row_pipeline {
using namespace unllm::native;

inline void require(bool condition, const std::string &why) {
  if (!condition) throw Unsupported(why);
}

inline std::string identifier(const Json &value) {
  const auto name = value.text();
  constexpr std::string_view first = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
  require(!name.empty() && name.size() <= 128 && first.find(name.front()) != first.npos &&
              name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") == name.npos,
          "Invalid relational field identifier");
  return name;
}

inline Json object(std::initializer_list<std::pair<std::string, Json>> fields) {
  auto result = Json::object();
  for (const auto &[key, value] : fields) result.set(key, value);
  return result;
}

// Retain readback of the archived relational envelope while checking and
// lowering it with the same independent stages as new goals.
inline Json archived_stages(const Json &op) {
  fields_only(op, {"kind", "source", "normalize", "aggregate", "filter", "order", "format"});
  const auto normalize = op["normalize"], aggregate = op["aggregate"],
             filter = op["filter"], order = op["order"];
  fields_only(normalize, {"column", "trim", "case", "nulls", "empty"});
  fields_only(aggregate, {"group_by", "kind", "column"});
  fields_only(filter, {"field", "comparison", "threshold"});
  fields_only(order, {"field", "comparator", "direction"});
  require(normalize["trim"].text() == "surrounding_ascii_spaces" &&
              normalize["case"].text() == "ascii_lowercase" &&
              normalize["nulls"].text() == "discard" && normalize["empty"].text() == "discard" &&
              filter["comparison"].text() == "greater_than" && filter["threshold"].is_integer() &&
              filter["threshold"].integer() < std::numeric_limits<std::int64_t>::max() &&
              order["comparator"].text() == "unsigned_ascii_bytes" && order["direction"].text() == "ascending",
          "Unsupported archived row operations");
  const auto str = Json::string;
  auto stages = Json::array(), terms = Json::array();
  stages.push(object({{"op", str("normalize_ascii_key")}, {"field", normalize["column"]},
                      {"as", str("normalized_key")}}));
  stages.push(object({{"op", str("group_reduce")}, {"key", aggregate["group_by"]},
                      {"value", aggregate["column"]}, {"reduce", aggregate["kind"]}, {"as", str("count")}}));
  stages.push(object({{"op", str("filter_integer")}, {"field", filter["field"]},
                      {"low", Json::number(filter["threshold"].integer() + 1)}}));
  terms.push(order["field"]);
  stages.push(object({{"op", str("sort_ascending")}, {"fields", terms}}));
  return stages;
}

enum class Type { text, integer, day };

struct Field {
  std::string name;
  Type type;
  bool nullable = false;
  int signed_bits = 0;
};
using Fields = std::vector<Field>;

inline std::size_t find(const Fields &fields, const Json &name) {
  const auto key = identifier(name);
  for (std::size_t i = 0; i < fields.size(); ++i)
    if (fields[i].name == key) return i;
  throw Unsupported("Unknown relational field: " + key);
}

inline void append(Fields &fields, Field field) {
  for (const auto &prior : fields)
    require(prior.name != field.name, "Duplicate relational field: " + field.name);
  fields.push_back(std::move(field));
}

inline std::int64_t integer(const Json &value) {
  require(value.is_integer() && std::to_string(value.integer()) == value.dump(),
          "Expected a signed integer in the row plan");
  return value.integer();
}

inline std::string literal(std::int64_t value) {
  if (value == std::numeric_limits<std::int64_t>::min()) return "(-9223372036854775807LL-1)";
  return std::to_string(value) + "LL";
}

inline std::string extra_ascii(const Json &field, bool spaces) {
  require(field.is_string(), "Expected explicit ASCII field characters");
  const auto extra = field.text();
  for (const unsigned char c : extra)
    require((spaces && c == ' ') || c == '.' || c == '_' || c == '-' || c == '@',
            "Unsupported extra ASCII field character");
  return extra;
}

inline std::string decoder(const Json &column, bool prefix) {
  const auto type = required_text(column, "type");
  if (type == "ascii_identifier") {
    fields_only(column, {"name", "type", "extra_ascii_bytes"});
    return "{Decoder::ascii_identifier," + Json::string(extra_ascii(column["extra_ascii_bytes"], false)).dump() +
           ",0,0,false}";
  }
  if (type == "signed_decimal_int32" && !prefix) {
    fields_only(column, {"name", "type"});
    return "{Decoder::signed_decimal_int32,{},0,0,false}";
  }
  require(type == "gregorian_date", "Unsupported LF field decoder");
  fields_only(column, {"name", "type", "first_year", "last_year", "impossible"});
  const auto first = integer(column["first_year"]), last = integer(column["last_year"]);
  const auto impossible = required_text(column, "impossible");
  require(first >= 1 && last <= 9999 && first <= last &&
              (impossible == "reject" || (!prefix && impossible == "discard_row")),
          "Unsupported Gregorian date decoder");
  return "{Decoder::gregorian_date,{}," + std::to_string(first) + "," +
         std::to_string(last) + "," + (impossible == "discard_row" ? "true" : "false") + "}";
}

struct Lowering {
  Json stages;
  std::string input;
  std::string rows;
  std::string output;
};

inline Json update_projection(const Json &target, const Fields &fields, bool complete_net) {
  fields_only(target, {"resource", "table", "key", "quantity", "using", "change", "transaction"});
  (void)identifier(target["table"]);
  const auto key = target["key"], quantity = target["quantity"], use = target["using"],
             change = target["change"], tx = target["transaction"];
  fields_only(key, {"column", "type", "primary_key", "matching"});
  fields_only(quantity, {"column", "type", "nullable", "domain"});
  fields_only(use, {"key", "delta"});
  fields_only(change, {"kind", "arithmetic", "unknown_key", "minimum_final", "empty_batch"});
  fields_only(tx, {"scope", "on_accept", "on_reject", "preserve", "invocation", "accepted_exit", "rejected_exit"});
  require(target["resource"].text() == "existing_database" &&
              identifier(key["column"]) != identifier(quantity["column"]) &&
              key["type"].text() == "text" && key["primary_key"].is_boolean() && key["primary_key"].flag() &&
              key["matching"].text() == "case_sensitive_exact" &&
              quantity["type"].text() == "signed_int32" && quantity["nullable"].is_boolean() &&
              !quantity["nullable"].flag() && quantity["domain"].text() == "nonnegative",
          "Update needs typed key and quantity columns of an existing database");
  require(change["kind"].text() == "add_net_once" && change["arithmetic"].text() == "signed_int32" &&
              change["unknown_key"].text() == "reject_batch" && integer(change["minimum_final"]) == 0 &&
              change["empty_batch"].text() == "accept" && tx["scope"].text() == "batch" &&
              tx["on_accept"].text() == "commit" && tx["on_reject"].text() == "rollback" &&
              tx["invocation"].text() == "input_output_paths" &&
              integer(tx["accepted_exit"]) == 0 && integer(tx["rejected_exit"]) == 2,
          "Update needs explicit whole-batch validation, commit and rollback");
  const auto preserve = tx["preserve"];
  std::set<std::string> properties;
  for (const auto &property : preserve.items()) properties.insert(property.text());
  require(preserve.is_array() && preserve.size() == 4 &&
              properties == std::set<std::string>{"row_keys", "schema", "unrelated_contents", "untouched_rows"},
          "Update must preserve database identity and untouched contents");
  const auto key_index = find(fields, use["key"]), delta_index = find(fields, use["delta"]);
  require(complete_net && key_index == 0 && delta_index == 1 && fields.size() == 2 &&
              fields[key_index].type == Type::text && fields[delta_index].signed_bits == 32,
          "Update needs one exact key and a signed int32 net for every submitted key");
  auto columns = Json::array();
  columns.push(use["key"]);
  columns.push(use["delta"]);
  return columns;
}

inline std::string indices(const Json &names, const Fields &fields) {
  require(names.is_array() && names.size() > 0, "Expected a nonempty field projection");
  std::string list = "{";
  for (const auto &name : names.items()) {
    const auto index = find(fields, name);
    require(!fields[index].nullable && fields[index].type != Type::day,
            "Ordering and presentation require nonnull text or integer fields");
    if (list.size() > 1) list += ",";
    list += std::to_string(index);
  }
  return list + "}";
}

inline Lowering lower(const Json &task) {
  const auto input = task["input"], output = task["output"], op = task["operation"];
  const auto source = op["source"], columns = source["columns"], format = op["format"];
  const bool sqlite = task["input_type"].text() == sqlite_relation_media;
  const bool update = relational_update_task(task);
  require(input["role"].text() == "relation_rows" && input["cardinality"].text() == "sequence" &&
              input["access"].text() == "read_only", "Row operations need a read-only source");
  if (update) {
    fields_only(output, {"port", "role"});
    require(!sqlite && task["output_type"].text() == sqlite_relation_media &&
                output["port"].text() == "database" && output["role"].text() == relational_update,
            "An atomic row update needs an existing SQLite destination");
  } else {
    fields_only(output, {"port", "role", "cardinality", "replacement_policy"});
    require(task["output_type"].text() == "text/tab-separated-values" &&
                output["port"].text() == "rows" && output["role"].text() == relational_report &&
                output["cardinality"].text() == "sequence" && output["replacement_policy"].text() == "replace_file",
            "Relational report needs a replacement TSV output");
  }
  require(columns.is_array() && columns.size() != 0 && columns.size() <= 16,
          "Expected 1 to 16 projected source columns");
  Lowering plan;
  Fields fields;
  std::string prefix_name;
  bool all_rows = true, complete_net = false;
  if (sqlite) {
    fields_only(input, {"port", "role", "cardinality", "access", relation_scope});
    if (input.contains(relation_scope)) {
      const auto scope = input[relation_scope];
      require(scope.is_object() && scope.size(), "Expected a cited SQLite relation scope");
      fields_only(scope, {"access", "file_type", "file_format", "sidecars", "concurrent_writers",
                          "schema", "relation", "columns", "storage_classes", "ordering"});
      if (scope.contains("columns")) fields_only(scope["columns"], {"min", "max", "names"});
    }
    fields_only(source, {"table", "columns", "association", "duplicates"});
    (void)identifier(source["table"]);
    require(input["port"].text() == "rows" && source["association"].text() == "preserve" &&
                source["duplicates"].text() == "preserve",
            "SQLite source needs an explicit projection preserving row association and multiplicity");
    for (const auto &column : columns.items()) {
      fields_only(column, {"name", "type", "nullable", "domain", "extra_ascii_bytes"});
      const auto name = identifier(column["name"]), type = required_text(column, "type");
      require(column["nullable"].is_boolean(), "Expected explicit relational field nullability");
      if (type == "text") {
        require(column["domain"].text() == "ascii_alphanumeric_plus", "Unsupported text column domain");
        (void)extra_ascii(column["extra_ascii_bytes"], true);
        append(fields, {name, Type::text, column["nullable"].flag()});
      } else {
        require(type == "integer" && column["domain"].text() == "positive" &&
                    !column["nullable"].flag() && !column.contains("extra_ascii_bytes"),
                "Unsupported SQLite column domain");
        append(fields, {name, Type::integer});
      }
    }
  } else {
    fields_only(input, {"port", "role", "cardinality", "access", "domain", "record_framing", "separator_policy"});
    if (update) {
      fields_only(source, {"columns", "separator", "header", "record_termination", "empty"});
      require(source["header"].text() == "absent" &&
                  source["record_termination"].text() == "lf_each_row" && source["empty"].text() == "zero_rows",
              "Update needs a headerless LF batch with an explicit empty input rule");
    } else {
      fields_only(source, {"prefix", "columns", "separator"});
    }
    require(task["input_type"].text() == "text/plain" && input["port"].text() == "strings" &&
                input["domain"].text() == "ascii_text" && input["record_framing"].text() == "lf_delimited_bytes" &&
                input["separator_policy"].text() == "exclude_from_record" && source["separator"].text() == "tab",
            "Row decoding needs LF text records and explicit tab-separated fields");
    std::size_t first_row = 0;
    if (source.contains("prefix")) {
      const auto prefix = source["prefix"];
      prefix_name = identifier(prefix["name"]);
      require(prefix["type"].text() == "gregorian_date", "Unsupported scalar prefix type");
      plan.input = "  if (lines.empty()) throw std::runtime_error(\"Missing prefix record\");\n"
                   "  const auto reference = decode(lines.front(), " + decoder(prefix, true) + ");\n";
      first_row = 1;
    }
    std::string decoders;
    for (const auto &column : columns.items()) {
      const auto name = identifier(column["name"]), type = required_text(column, "type");
      const auto integer_column = type == "signed_decimal_int32";
      all_rows &= column["impossible"].text() != "discard_row";
      append(fields, {name, integer_column ? Type::integer : type == "gregorian_date" ? Type::day : Type::text,
                      false, integer_column ? 32 : 0});
      if (!decoders.empty()) decoders += ",";
      decoders += decoder(column, false);
    }
    plan.input += "  auto rows = split_rows(lines, " + std::to_string(first_row) + ", {" + decoders + "});\n";
  }

  if (op.contains("stages")) {
    fields_only(op, {"kind", "source", "stages", update ? "destination" : "format"});
    plan.stages = op["stages"];
  } else {
    require(sqlite, "Expected typed row stages");
    plan.stages = archived_stages(op);
  }
  require(plan.stages.is_array() && plan.stages.size() <= 16, "Expected up to 16 typed row stages");
  std::ostringstream code;
  for (const auto &stage : plan.stages.items()) {
    const auto kind = required_text(stage, "op");
    if (kind == "day_difference") {
      fields_only(stage, {"op", "field", "reference", "as"});
      const auto field = find(fields, stage["field"]);
      require(fields[field].type == Type::day && !prefix_name.empty() &&
                  identifier(stage["reference"]) == prefix_name,
              "Day difference needs a date column and the declared date reference");
      append(fields, {identifier(stage["as"]), Type::integer});
      code << "  day_difference(rows, " << field << ", reference);\n";
    } else if (kind == "normalize_ascii_key") {
      fields_only(stage, {"op", "field", "as"});
      const auto field = find(fields, stage["field"]);
      require(fields[field].type == Type::text, "ASCII normalization needs a text field");
      append(fields, {identifier(stage["as"]), Type::text});
      code << "  normalize_ascii_key(rows, " << field << ");\n";
      all_rows = complete_net = false;
    } else if (kind == "filter_integer") {
      fields_only(stage, {"op", "field", "low", "high"});
      const auto field = find(fields, stage["field"]);
      const auto low = stage.contains("low") ? integer(stage["low"]) : std::numeric_limits<std::int64_t>::min();
      const auto high = stage.contains("high") ? integer(stage["high"]) : std::numeric_limits<std::int64_t>::max();
      require(fields[field].type == Type::integer && !fields[field].nullable && low <= high &&
                  (stage.contains("low") || stage.contains("high")), "Invalid integer range");
      code << "  filter_integer(rows, " << field << ", " << literal(low) << ", " << literal(high) << ");\n";
      all_rows = complete_net = false;
    } else if (kind == "group_reduce") {
      fields_only(stage, {"op", "key", "value", "reduce", "as"});
      const auto key = find(fields, stage["key"]), value = find(fields, stage["value"]);
      const auto reduction = required_text(stage, "reduce");
      const bool signed_sum = reduction == "sum" && fields[value].signed_bits == 32;
      require(!fields[key].nullable && fields[key].type != Type::day &&
                  !fields[value].nullable && fields[value].type != Type::day &&
                  (signed_sum || reduction == "count_distinct" ||
                   (reduction == "min" && fields[value].type == Type::integer)),
              "Unsupported typed group reduction");
      complete_net = all_rows && signed_sum;
      all_rows = false;
      const auto key_field = fields[key];
      fields = {key_field};
      append(fields, {identifier(stage["as"]), Type::integer, false, signed_sum ? 32 : 0});
      code << "  reduce_" << (signed_sum ? "sum_int32" : reduction) << "(rows, " << key << ", " << value << ");\n";
    } else if (kind == "sort_ascending") {
      fields_only(stage, {"op", "fields"});
      code << "  sort_rows(rows, " << indices(stage["fields"], fields) << ");\n";
    } else {
      throw Unsupported("Unknown typed row operation: " + kind);
    }
  }
  plan.rows = code.str();
  if (update) {
    const auto projection = update_projection(op["destination"], fields, complete_net);
    plan.output = "  render_ascii_tsv(std::cout, rows, " + indices(projection, fields) + ");\n";
    return plan;
  }
  fields_only(format, {"columns", "encoding", "header", "separator", "row_terminator",
                       "integer", "empty", "invocation", "success_exit"});
  require(format["encoding"].text() == "ascii" && format["header"].is_boolean() && !format["header"].flag() &&
              format["separator"].text() == "tab" && format["row_terminator"].text() == "lf_each_row" &&
              format["integer"].text() == "unpadded_decimal" && format["empty"].text() == "zero_bytes" &&
              format["invocation"].text() == "input_output_paths" && integer(format["success_exit"]) == 0,
          "Unsupported relational report serialization");
  plan.output = "  write_ascii_tsv(output_path, rows, " + indices(format["columns"], fields) + ");\n";
  return plan;
}
} // namespace row_pipeline

inline void validate_relational_report(const unllm::native::Json &task) {
  (void)row_pipeline::lower(task);
}
} // namespace v5

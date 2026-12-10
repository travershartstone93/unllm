#pragma once

#include "relational_report.h"
#include "relational_runtime.h"
#include "transfer_support.h"

namespace v5 {
inline constexpr char typed_projection_runtime[] = R"cpp(
namespace row_report {
static_assert(std::is_same_v<Cell, unllm_row_trial_v1::Cell>);
static_assert(std::is_same_v<Row, unllm_row_trial_v1::Fields>);

struct ProjectionColumn {
  enum Kind { positive_integer, ascii_text };
  Kind kind;
  bool nullable;
  std::string extra;
};

static void check_projected_cell(const Cell &value, const ProjectionColumn &column) {
  if (std::holds_alternative<std::monostate>(value)) {
    if (column.nullable) return;
    throw std::runtime_error("NULL in a required projection column");
  }
  if (column.kind == ProjectionColumn::positive_integer) {
    const auto *number = std::get_if<Integer>(&value);
    if (number && *number > 0) return;
    throw std::runtime_error("Expected a positive int64 projection cell");
  }
  const auto *text = std::get_if<std::string>(&value);
  const auto allowed = [&](unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || column.extra.find(c) != std::string::npos;
  };
  if (!text || !std::all_of(text->begin(), text->end(), allowed))
    throw std::runtime_error("Expected a text projection cell in the declared ASCII domain");
}

static Rows collect_typed_rows(const unllm_row_trial_v1::Rows &visit,
                               const std::vector<ProjectionColumn> &columns) {
  if (!visit) throw std::runtime_error("Missing typed row traversal");
  Rows rows;
  visit([&](std::int64_t number, const unllm_row_trial_v1::Fields &values) {
    if (number <= 0 || std::uint64_t(number - 1) != rows.size() ||
        values.size() != columns.size())
      throw std::runtime_error("Typed projection row differs from the declared visitation or width");
    for (std::size_t i = 0; i < columns.size(); ++i)
      check_projected_cell(values[i], columns[i]);
    rows.push_back(values);
  });
  return rows;
}
} // namespace row_report
)cpp";

// The admitted source supplies the projection. The caller supplies a reader
// with separately verified authority. This emitter performs no admission.
inline std::string emit_typed_row_report(const Json &task) {
  check(relational_report_task(task) && task["input_type"].text() == sqlite_relation_media,
        "Typed projection emission needs a relational SQLite report");
  const auto lowered = row_pipeline::lower(task);
  const auto source = task["operation"]["source"];
  std::string names, constraints;
  for (const auto &column : source["columns"].items()) {
    if (!names.empty()) {
      names += ", ";
      constraints += ", ";
    }
    names += column["name"].dump();
    const auto type = column["type"].text() == "integer" ? "positive_integer" : "ascii_text";
    constraints += "{ProjectionColumn::" + std::string(type) + ", " +
                   column["nullable"].dump() + ", " +
                   Json::string(column["extra_ascii_bytes"].text()).dump() + "}";
  }
  std::ostringstream out;
  out << "#pragma once\n#include \"typed_row_trial_v1.hpp\"\n#include <type_traits>\n"
      << group_reduce_runtime << ascii_text_runtime << relational_runtime << typed_projection_runtime
      << "\ninline row_report::Rows collect_component_0(unllm_row_trial_v1::Reader reader, const char* input_path) {\n"
      << "  using namespace row_report;\n"
      << "  if (!reader) throw std::runtime_error(\"Missing typed projection reader\");\n"
      << "  const auto visit = reader(input_path, " << source["table"].dump() << ", {" << names << "});\n"
      << "  return collect_typed_rows(visit, {" << constraints << "});\n}\n"
      << "\ninline void render_component_0(row_report::Rows rows, const char* output_path) {\n"
      << "  using namespace row_report;\n"
      << lowered.rows << lowered.output << "}\n"
      << "\ninline void component_0(unllm_row_trial_v1::Reader reader, const char* input_path, const char* output_path) {\n"
      << "  render_component_0(collect_component_0(reader, input_path), output_path);\n}\n";
  return out.str();
}
} // namespace v5

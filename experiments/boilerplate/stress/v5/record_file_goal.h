#pragma once

#include "transfer_support.h"
#include "unllm/symbolic/record_domain.h"
#include <charconv>

namespace v5 {
inline constexpr char lf_delimited_bytes[] = "lf_delimited_bytes";
inline constexpr char exclude_record_separator[] = "exclude_from_record";

inline const char *lf_boundary_field(std::string_view field) {
  if (field == "blank_records") return "include";
  if (field == "unterminated_record") return "include_nonempty";
  if (field == "trailing_separator") return "terminates_record";
  if (field == "empty_input") return "zero_records";
  return nullptr;
}

inline bool bounded_file_task(const Json &task) {
  const auto input = task["input"];
  return input.contains("domain") || input.contains("record_guard") ||
         input.contains("record_framing") || input.contains("separator_policy");
}

inline Json file_record_guard(const Json &task) {
  const auto input = task["input"];
  if (!input.contains("domain")) return input["record_guard"];
  check(!input.contains("record_guard"), "Specify the runtime record guard once");
  const auto domain = required_text(input, "domain");
  std::string_view bytes = domain;
  constexpr std::string_view prefix = "lf_records_max_", suffix = "_bytes";
  if (bytes.size() <= prefix.size() + suffix.size() || !bytes.starts_with(prefix) ||
      !bytes.ends_with(suffix))
    throw Unsupported("Unsupported bounded file input domain");
  bytes.remove_prefix(prefix.size());
  bytes.remove_suffix(suffix.size());
  std::int64_t max_bytes{};
  const auto [end, error] = std::from_chars(bytes.data(), bytes.data() + bytes.size(), max_bytes);
  if (error != std::errc{} || end != bytes.data() + bytes.size() || max_bytes < 0)
    throw Unsupported("Invalid LF record byte limit");
  auto guard = Json::object();
  guard.set("max_bytes", Json::number(max_bytes));
  return guard;
}

inline Json validate_bounded_file_task(const Json &task) {
  const auto input = task["input"], output = task["output"];
  check(task["admission"].is_object(), "File record restrictions require confirmed obligations");
  fields_only(input, {"port", "role", "unit", "unit_status", "cardinality", "record_framing",
                      "separator_policy", "domain", "record_guard", "access"});
  fields_only(output, {"port", "role", "unit", "unit_status", "cardinality", "order"});
  const auto guard = file_record_guard(task);
  check(record_guard_facts(guard).upper.has_value() &&
            task["input_type"].text() == "text/plain" && input["port"].text() == "strings" &&
            input["role"].text() == "ordered_text_records" && input["cardinality"].text() == "sequence" &&
            input["record_framing"].text() == lf_delimited_bytes &&
            input["separator_policy"].text() == exclude_record_separator &&
            (!input.contains("access") || input["access"].text() == "read_only"),
        "This file build requires reviewed LF byte records and a confirmed byte limit");
  check(task["output_type"].text() == "application/json" &&
            (output["port"].text() == "strings" || output["port"].text() == "integers") &&
            (!output.contains("order") || (output["order"].text() == "input" &&
                                           output["cardinality"].text() == "per_input_item")),
        "This file build requires a supported JSON sequence");
  return guard;
}
} // namespace v5

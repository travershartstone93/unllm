#pragma once

#include "transfer_support.h"
#include "unllm/symbolic/record_domain.h"
#include <charconv>

namespace v5 {
inline constexpr char lf_delimited_bytes[] = "lf_delimited_bytes";
inline constexpr char exclude_record_separator[] = "exclude_from_record";
inline constexpr char archive_member_selection[] = "member_selection";

inline bool zip_record_source(const Json &task) {
  return task["input_type"].text() == "application/zip";
}

inline void validate_record_composition(const Json &task) {
  const auto input = task["input"], output = task["output"], composition = task["composition"];
  fields_only(task, {"version", "input", "output", "input_type", "output_type",
                     "composition", "parameters", "admission"});
  fields_only(input, {"port", "role", "cardinality", "member_selection", "record_guard", "access"});
  fields_only(output, {"port", "cardinality", "publication"});
  fields_only(composition, {"map", "reduction"});
  fields_only(task["parameters"], {});
  check(zip_record_source(task) && input["port"].text() == "strings" &&
            input["role"].text() == "ordered_text_records" && input["cardinality"].text() == "sequence" &&
            input["access"].text() == "read_only" &&
            canonical(input[archive_member_selection]) == canonical(Json::parse(R"({
              "filter":"regular_files","order":"archive_entry_order","pathname_bytes":"reported",
              "entry_name_domain":"utf8","duplicates":"preserve","zero_length":"include"
            })")), "Expected reviewed ordered ZIP regular-file reported names");
  const auto map = composition["map"];
  fields_only(map, {"operator", "algorithm", "encoding", "order"});
  const auto algorithm = required_text(map, "algorithm");
  check(algorithm.size() <= 32 && algorithm.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") == algorithm.npos &&
            map["operator"].text() == "bounded_record_digest" &&
            map["encoding"].text() == "lowercase_hex" && map["order"].text() == "input",
        "Expected a bounded digest map in input order");
  const auto reduction = composition["reduction"];
  fields_only(reduction, {"operator", "comparison", "position_origin", "multiple_matches", "empty_result"});
  check(reduction["operator"].text() == "first_lexicographic_maximum" &&
            reduction["comparison"].text() == "lexicographic_stored_bytes" &&
            reduction["position_origin"].is_integer() && reduction["position_origin"].integer() == 0 &&
            reduction["multiple_matches"].text() == "first" &&
            reduction["empty_result"].is_integer() && reduction["empty_result"].integer() == 0 &&
            task["output_type"].text() == "application/json" && output["port"].text() == "integers" &&
            output["cardinality"].text() == "singleton" &&
            output["publication"].text() == "replace_on_success_preserve_on_failure",
        "Expected one zero-based first-maximum ordinal with transactional JSON output");
}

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
  if (task.contains("composition")) {
    validate_record_composition(task);
    const auto guard = file_record_guard(task);
    check(record_guard_facts(guard).upper.has_value(), "A composed record map needs a confirmed byte limit");
    return guard;
  }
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

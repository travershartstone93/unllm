#pragma once

#include "aligned_group_contract.h"
#include "pkg_config_module.h"
#include "relational_report.h"
#include "unllm/symbolic/common.h"
#include "unllm/symbolic/record_domain.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <set>
#include <string_view>

namespace v5 {
using unllm::native::Json;
using unllm::native::Unsupported;
using unllm::native::fields_only;
using unllm::native::required_text;

inline constexpr char semantic_task_schema[] = "unllm.semantic-task/1";
inline constexpr char strict_int64_array_domain[] = "strict_json_int64_array";
inline constexpr char valid_utf8_domain[] = "valid_utf8";
inline constexpr char lf_delimited_bytes[] = "lf_delimited_bytes";
inline constexpr char exclude_record_separator[] = "exclude_from_record";
inline constexpr char preserve_on_write_failure[] = "preserve_on_write_failure";
inline constexpr char file_revision_edit_schema[] = "unllm.file-goal-revision-edit/1";
inline constexpr char consecutive_run_lengths[] = "consecutive_run_lengths";
inline constexpr char first_adjacent_pair_index[] = "first_adjacent_pair_index";
inline constexpr char ordered_record_positions[] = "ordered_record_positions";
inline constexpr char aligned_values[] = "aligned_values";
inline constexpr char aligned_pair_values[] = "aligned_pair_values";
inline constexpr char read_records[] = "read_records";
inline constexpr char transformed_records[] = "transformed_records";
inline constexpr std::size_t position_result_limit = 8;
inline constexpr char ascii_alphanumeric_records[] = "ascii_alphanumeric_records";
inline constexpr char ascii_text_domain[] = "ascii_text";
// One nonempty ASCII string matching [A-Za-z0-9_-]+ per record.
inline constexpr char ascii_identifier_records[] = "ascii_identifier_records";
inline constexpr char stable_run_representatives[] = "stable_run_representatives";
inline constexpr char one_lf_per_record[] = "one_lf_per_record";
inline constexpr char record_byte_length[] = "record_byte_length";
inline constexpr char archive_member_selection[] = "member_selection";

struct ConfirmedField {
  const char *key;
  const char *path;
  const char *obligations;
};
inline constexpr std::array confirmed_input_fields{
    ConfirmedField{"domain", R"(["input","domain"])", "input_domain_obligations"},
    ConfirmedField{"record_framing", R"(["input","record_framing"])", "input_record_framing_obligations"},
    ConfirmedField{"separator_policy", R"(["input","separator_policy"])", "input_separator_policy_obligations"},
    ConfirmedField{"access", R"(["input","access"])", "input_access_obligations"},
    ConfirmedField{relation_scope, R"(["input","relation_scope"])", "input_relation_scope_obligations"},
    ConfirmedField{"blank_records", R"(["input","blank_records"])", "input_blank_records_obligations"},
    ConfirmedField{"unterminated_record", R"(["input","unterminated_record"])", "input_unterminated_record_obligations"},
    ConfirmedField{"trailing_separator", R"(["input","trailing_separator"])", "input_trailing_separator_obligations"},
    ConfirmedField{"empty_input", R"(["input","empty_input"])", "input_empty_input_obligations"},
    ConfirmedField{"record_guard", R"(["input","record_guard"])", "input_record_guard_obligations"},
    ConfirmedField{archive_member_selection, R"(["input","member_selection"])", "input_member_selection_obligations"},
};
inline constexpr ConfirmedField output_write_failure{
    "write_failure_policy", R"(["output","write_failure_policy"])", "output_write_failure_policy_obligations"};
inline constexpr ConfirmedField output_replacement{
    "replacement_policy", R"(["output","replacement_policy"])", "output_replacement_policy_obligations"};
inline constexpr ConfirmedField output_order{
    "order", R"(["output","order"])", "output_order_obligations"};
inline constexpr ConfirmedField output_record_termination{
    "record_termination", R"(["output","record_termination"])", "output_record_termination_obligations"};
inline constexpr ConfirmedField excluded_build_package{
    "excluded_build_package", R"(["excluded_build_package"])", "excluded_build_package_obligations"};
inline constexpr ConfirmedField file_operation{
    "operation", R"(["operation"])", "operation_obligations"};
inline constexpr ConfirmedField record_preprocess{
    "preprocess", R"(["operation","preprocess"])", "operation_preprocess_obligations"};
inline constexpr ConfirmedField result_record_stream{
    "result_stream", R"(["operation","result_stream"])", "operation_result_stream_obligations"};

inline const char *lf_boundary_field(std::string_view field) {
  if (field == "blank_records") return "include";
  if (field == "unterminated_record") return "include_nonempty";
  if (field == "trailing_separator") return "terminates_record";
  if (field == "empty_input") return "zero_records";
  return nullptr;
}

inline bool run_operation_field(const Json &path) {
  if (path.size() < 2 || path.at(0).text() != file_operation.key) return false;
  const auto field = path.at(1).text();
  if (path.size() == 2)
    return field == "kind" || field == "runs" || field == "order" ||
           field == "comparison" || field == "representative" ||
           field == "trailing_run" || field == "after_delimiter_eof" ||
           field == "without_delimiter_eof" || field == "empty_result" ||
           field == "measure" || field == "empty_runs";
  return path.size() == 3 && field == "predicate" &&
         (path.at(2).text() == "comparison" || path.at(2).text() == "threshold_int64");
}

inline bool adjacent_operation_field(const Json &path) {
  if (path.size() != 2 || path.at(0).text() != file_operation.key) return false;
  const auto field = path.at(1).text();
  return field == "relation" || field == "position" || field == "index_base" ||
         field == "no_match" || field == "empty";
}

inline bool file_operation_field(const Json &path) {
  if (path.size() >= 3 && path.at(0).text() == file_operation.key &&
      path.at(1).text() == aligned_values) {
    if (path.size() == 4 && path.at(2).text() == "input") {
      const auto key = path.at(3).text();
      return key == "port" || key == "domain" || key == "access" || key == "cardinality";
    }
    const auto key = path.at(2).text();
    return path.size() == 3 && (key == "input_type" || key == "invocation" || key == "alignment" ||
                                key == "projection" || key == "no_match");
  }
  if (path.size() == 3 && path.at(0).text() == file_operation.key &&
      path.at(1).text() == record_preprocess.key) {
    const auto leaf = path.at(2).text();
    return leaf == "role" || leaf == "cardinality" || leaf == "order";
  }
  return run_operation_field(path) || adjacent_operation_field(path) ||
         unllm::native::canonical(path) == R"(["operation","results"])" ||
         unllm::native::canonical(path) == record_preprocess.path ||
         unllm::native::canonical(path) == result_record_stream.path;
}

inline bool adjacent_pair_task(const Json &task) {
  return task["operation"]["kind"].text() == first_adjacent_pair_index;
}

inline bool ordered_positions_task(const Json &task) {
  return task["operation"]["kind"].text() == ordered_record_positions;
}

inline bool aligned_group_task(const Json &task) {
  return task["operation"]["kind"].text() == aligned_group_sum;
}

inline bool stable_run_representatives_task(const Json &task) {
  return task["operation"]["kind"].text() == stable_run_representatives;
}

inline bool aligned_values_task(const Json &task) {
  return (ordered_positions_task(task) || aligned_group_task(task)) &&
         task["operation"].contains(aligned_values);
}

inline bool preprocessed_measurement_task(const Json &task) {
  const auto operation = task["operation"];
  return operation.contains(record_preprocess.key) && !operation.contains("kind");
}

inline bool zip_record_source(const Json &task) {
  return task["input_type"].text() == "application/zip" &&
         task["input"].contains(archive_member_selection);
}

inline bool reported_zip_records(const Json &task) {
  return zip_record_source(task) &&
         task["input"][archive_member_selection]["pathname_bytes"].text() == "reported";
}

inline bool lf_record_source(const Json &task) {
  return task["input_type"].text() == "text/plain" &&
         task["input"]["record_framing"].text() == lf_delimited_bytes &&
         task["input"]["separator_policy"].text() == exclude_record_separator;
}

inline Json lf_record_size_guard(const Json &input) {
  const auto domain = input["domain"].text();
  std::string_view bytes = domain;
  constexpr std::string_view prefix = "lf_records_max_", suffix = "_bytes";
  if (!bytes.starts_with(prefix) || !bytes.ends_with(suffix)) return {};
  bytes.remove_prefix(prefix.size());
  if (bytes.size() < suffix.size()) throw Unsupported("Invalid LF record byte limit");
  bytes.remove_suffix(suffix.size());
  std::int64_t maximum{};
  const auto [end, error] = std::from_chars(bytes.data(), bytes.data() + bytes.size(), maximum);
  if (error != std::errc{} || end != bytes.data() + bytes.size() || maximum < 0)
    throw Unsupported("Invalid LF record byte limit");
  auto guard = Json::object();
  guard.set("max_bytes", Json::number(maximum));
  return guard;
}

inline Json requested_record_guard(const Json &task) {
  const auto input = task["input"];
  const auto bounds = lf_record_size_guard(input);
  if (bounds.null()) return input["record_guard"];
  if (input.contains("record_guard"))
    throw Unsupported("Specify the runtime record guard once");
  return bounds;
}

inline void validate_zip_record_source(const Json &task) {
  const auto in = task["input"], members = in[archive_member_selection];
  fields_only(members, {"filter", "order", "duplicates", "zero_length", "pathname_bytes", "entry_name_domain"});
  const auto representation = required_text(members, "pathname_bytes");
  if (!zip_record_source(task) || (!ordered_positions_task(task) && !preprocessed_measurement_task(task)) ||
      in["port"].text() != "strings" || in["cardinality"].text() != "sequence" ||
      in["role"].text() != "ordered_text_records" || in["access"].text() != "read_only" ||
      in.contains("record_framing") || in.contains("separator_policy") ||
      in.contains("domain") ||
      (in.contains("record_guard") &&
       (!reported_zip_records(task) || !task["operation"].contains(record_preprocess.key))) ||
      members["filter"].text() != "regular_files" ||
      members["order"].text() != "archive_entry_order" ||
      members["duplicates"].text() != "preserve" ||
      members["zero_length"].text() != "include" ||
      members["entry_name_domain"].text() != "ascii" ||
      (representation != "stored" && representation != "reported"))
    throw Unsupported("Unsupported ZIP record source or member selection");
}

inline void validate_record_preprocess(const Json &task) {
  const auto preprocess = task[file_operation.key][record_preprocess.key];
  fields_only(preprocess, {"role", "cardinality", "order"});
  const auto role = required_text(preprocess, "role");
  const auto input = task["input"];
  if ((!lf_record_source(task) && !reported_zip_records(task)) ||
      role.size() > 64 || role.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != role.npos ||
      preprocess["cardinality"].text() != "per_input_item" ||
      preprocess["order"].text() != "input" || input["role"].text() != "ordered_text_records" ||
      input["port"].text() != "strings" || input["cardinality"].text() != "sequence" ||
      input["access"].text() != "read_only")
    throw Unsupported("Preprocessing needs one text record per input record in input order");
}

inline void validate_result_stream(const Json &task) {
  const auto operation = task[file_operation.key];
  if (!operation.contains(result_record_stream.key)) return;
  const auto stream = required_text(operation, result_record_stream.key);
  const bool preprocess = operation.contains(record_preprocess.key);
  if (stream == read_records && preprocess)
    throw Unsupported("The result uses original records and the goal also requires a transform. The shared builder cannot deliver that two-stream goal.");
  if (stream == transformed_records && !preprocess)
    throw Unsupported("Identify the transform that produces the records consumed by the result");
  if (stream != read_records && stream != transformed_records)
    throw Unsupported("Choose a supported record stream for the result");
}

inline void validate_preprocessed_measurement(const Json &task) {
  fields_only(task[file_operation.key], {record_preprocess.key, result_record_stream.key});
  validate_record_preprocess(task);
  validate_result_stream(task);
  const auto output = task["output"];
  if (task["output_type"].text() != "application/json" ||
      output["port"].text() != "integers" || output["cardinality"].text() != "per_input_item" ||
      output[output_order.key].text() != "input")
    throw Unsupported("Record measurement needs one ordered JSON integer per input record");
  required_text(output, "role");
  required_text(output, "unit");
}

// Translate the earlier single-position goal onto the same evidence dimensions
// as an entry in an ordered result list.
inline Json position_requirements(const Json &task) {
  const auto operation = task["operation"];
  if (ordered_positions_task(task)) return operation["results"];
  if (!adjacent_pair_task(task)) return {};
  const auto first = operation["position"].text() == "first";
  auto requirement = Json::object();
  requirement.set("role", Json::string(first ? "first_adjacent_equal_pair_position"
                                             : "second_in_first_adjacent_equal_pair_position"));
  requirement.set("comparison", Json::string(operation["relation"].text() == "byte_equal"
                    ? "adjacent_stored_byte_equality" : "adjacent_stored_byte_inequality"));
  requirement.set("multiple_matches", Json::string("first"));
  requirement.set("position_origin", Json::number(operation["index_base"].text() == "zero" ? 0 : 1));
  requirement.set("nonempty_no_match", Json::string(operation["no_match"].text() == "input_length"
                    ? "input_record_count" : "minus_one"));
  requirement.set("empty_result", Json::number(operation["empty"].text() == "zero" ? 0 : -1));
  auto results = Json::array();
  results.push(requirement);
  return results;
}

inline void validate_position_results(const Json &results) {
  if (!results.is_array() || !results.size() || results.size() > position_result_limit)
    throw Unsupported("Specify one to eight positional results in output order");
  for (const auto &result : results.items()) {
    fields_only(result, {"role", "comparison", "multiple_matches", "position_origin",
                         "nonempty_no_match", "empty_result"});
    for (auto field : {"role", "comparison", "multiple_matches", "nonempty_no_match"}) {
      const auto term = required_text(result, field);
      if (term.size() > 64 ||
          term.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != term.npos)
        throw Unsupported("Invalid positional requirement term");
    }
    if (!result["position_origin"].is_integer() || !result["empty_result"].is_integer())
      throw Unsupported("Positional origin and empty result must be integers");
  }
}

inline void validate_aligned_record_inputs(const Json &task, const char *output_role) {
  const auto op = task["operation"], in = task["input"], out = task["output"];
  const auto values = op[aligned_values], input = values["input"];
  fields_only(input, {"port", "cardinality", "domain", "access"});
  validate_record_preprocess(task);
  validate_result_stream(task);
  if (!lf_record_source(task) || !in.contains("record_guard") ||
      in["access"].text() != "read_only" || task["output_type"].text() != "application/json" ||
      out["port"].text() != "integers" || out["cardinality"].text() != "sequence" ||
      op[result_record_stream.key].text() != transformed_records ||
      out["role"].text() != output_role || out.contains("unit") ||
      out["unit_status"].text() != "not-applicable" ||
      out[output_write_failure.key].text() != preserve_on_write_failure ||
      out[output_replacement.key].text() != "replace_file" ||
      values["input_type"].text() != "application/json" || input["port"].text() != "integers" ||
      input["cardinality"].text() != "sequence" || input["domain"].text() != strict_int64_array_domain ||
      input["access"].text() != "read_only" || values["alignment"].text() != "equal_length_input_order" ||
      values["invocation"].text() != "two_inputs_and_output")
    throw Unsupported("Aligned values need read-only guarded LF records, a strict integer array, equal lengths and protected JSON output");
}

inline void validate_aligned_group(const Json &task) {
  const auto operation = task["operation"];
  fields_only(operation, {"kind", record_preprocess.key, result_record_stream.key, aligned_values, group_reduce});
  fields_only(operation[aligned_values], {"input_type", "input", "alignment", "invocation"});
  validate_aligned_record_inputs(task, aligned_group_totals);
  validate_aligned_group_reduction(operation[group_reduce]);
}

inline void validate_ordered_positions(const Json &task) {
  const auto op = task[file_operation.key], in = task["input"], out = task["output"];
  fields_only(op, {"kind", "results", record_preprocess.key, result_record_stream.key, aligned_values});
  validate_position_results(op["results"]);
  if (zip_record_source(task)) validate_zip_record_source(task);
  if (op.contains(record_preprocess.key)) validate_record_preprocess(task);
  validate_result_stream(task);
  if ((!lf_record_source(task) && !zip_record_source(task)) || task["output_type"].text() != "application/json" ||
      in["port"].text() != "strings" || in["cardinality"].text() != "sequence" ||
      in["access"].text() != "read_only" ||
      out["port"].text() != "integers" || out["cardinality"].text() != "sequence")
    throw Unsupported("Ordered positions need read-only ordered file records and a JSON sequence of positions");
  if (!aligned_values_task(task)) {
    if (out["role"].text() != ordered_record_positions || out["unit"].text() != "record_index")
      throw Unsupported("Ordered positions need a JSON sequence of record indices");
    return;
  }
  const auto values = op[aligned_values];
  fields_only(values, {"input_type", "input", "alignment", "projection", "no_match", "invocation"});
  validate_aligned_record_inputs(task, aligned_pair_values);
  if (values["projection"].text() != "start_and_next" || values["no_match"].text() != "empty_sequence")
    throw Unsupported("Aligned pair values need the start and next values or an empty sequence");
  const auto positions = op["results"];
  const auto position = positions.at(0);
  if (positions.size() != 1 || position["role"].text() != "first_adjacent_equal_pair_position" ||
      position["position_origin"].integer() != 0 || position["empty_result"].integer() != 0 ||
      position["nonempty_no_match"].text() != "input_record_count")
    throw Unsupported("Aligned pair values need a zero-based first-pair start and a count sentinel");
}

inline void validate_adjacent_operation(const Json &task) {
  const auto op = task[file_operation.key];
  fields_only(op, {"kind", "relation", "position", "index_base", "no_match", "empty"});
  auto one_of = [&](const char *field, const char *a, const char *b) {
    const auto value = required_text(op, field);
    return value == a || value == b;
  };
  if (!one_of("relation", "byte_equal", "byte_not_equal") ||
      !one_of("position", "first", "second") ||
      !one_of("index_base", "zero", "one") ||
      !one_of("no_match", "input_length", "minus_one") ||
      !one_of("empty", "zero", "minus_one"))
    throw Unsupported("Unsupported adjacent-pair index policy");
  const auto in = task["input"], out = task["output"];
  if (task["input_type"].text() != "text/plain" ||
      task["output_type"].text() != "application/json" ||
      in["port"].text() != "strings" || in["cardinality"].text() != "sequence" ||
      in["record_framing"].text() != lf_delimited_bytes ||
      in["separator_policy"].text() != exclude_record_separator ||
      in["access"].text() != "read_only" ||
      out["port"].text() != "integers" || out["cardinality"].text() != "singleton" ||
      out["role"].text() != first_adjacent_pair_index ||
      out["unit"].text() != "record_index")
    throw Unsupported("Adjacent-pair indices need read-only LF records and one JSON record index");
}

inline void validate_run_threshold(const std::string &threshold) {
  // Decimal text preserves the signed operand before JSON numeric conversion.
  std::int64_t value = 0;
  const auto end = threshold.data() + threshold.size();
  const auto parsed = std::from_chars(threshold.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || std::to_string(value) != threshold)
    throw Unsupported("Run threshold must be canonical signed int64 decimal text");
}

inline void validate_run_operation(const Json &task) {
  const auto op = task[file_operation.key], predicate = op["predicate"];
  fields_only(op, {"kind", "predicate", "runs", "order", "trailing_run", "empty_result", "measure", "empty_runs",
                   "after_delimiter_eof", "without_delimiter_eof"});
  fields_only(predicate, {"comparison", "threshold_int64"});
  const auto comparison = required_text(predicate, "comparison");
  constexpr std::array<std::string_view, 6> comparisons{
      "less_than", "less_equal", "equal", "not_equal", "greater_equal", "greater_than"};
  if (std::find(comparisons.begin(), comparisons.end(), comparison) == comparisons.end())
    throw Unsupported("Unsupported signed run comparison");
  validate_run_threshold(required_text(predicate, "threshold_int64"));
  const auto runs = op["runs"].text(), empty = op["empty_runs"].text();
  const bool boundary_policy = (runs == "maximal" && !op.contains("empty_runs")) ||
      (runs == "delimited" && (empty == "include" || empty == "discard"));
  const auto eof_policy = [](const Json &value) {
    return value.is_string() && (value.text() == "include" || value.text() == "discard");
  };
  const bool scoped = op.contains("after_delimiter_eof") || op.contains("without_delimiter_eof");
  if (scoped && (runs != "delimited" || op.contains("trailing_run") ||
                 !eof_policy(op["after_delimiter_eof"]) || !eof_policy(op["without_delimiter_eof"])))
    throw Unsupported("Scoped EOF requires both delimiter policies on a delimited run and no global trailing_run");
  if (op["kind"].text() != consecutive_run_lengths || !boundary_policy ||
      op["order"].text() != "input" || (!scoped && !eof_policy(op["trailing_run"])) ||
      op["empty_result"].text() != "empty_sequence" || op["measure"].text() != "element_count")
    throw Unsupported("Unsupported consecutive run policy");
  const auto input = task["input"], output = task["output"];
  if (task["input_type"].text() != "application/json" || task["output_type"].text() != "application/json" ||
      input["domain"].text() != strict_int64_array_domain ||
      input["port"].text() != "integers" || input["cardinality"].text() != "sequence" ||
      output["port"].text() != "integers" || output["cardinality"].text() != "sequence" ||
      output["role"].text() != consecutive_run_lengths)
    throw Unsupported("Run lengths require the typed integer sequence file ports");
  const auto unit = required_text(output, "unit");
  if (unit.size() > 64 || unit.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != unit.npos)
    throw Unsupported("Run length needs a named unit for one input element");
}

inline void validate_stable_run_representatives(const Json &task) {
  const auto operation = task["operation"], in = task["input"], out = task["output"];
  fields_only(operation, {"kind", "comparison", "runs", "representative", "order", "empty_result"});
  if (operation["comparison"].text() != "byte_equal" ||
      operation["runs"].text() != "maximal_consecutive" ||
      operation["representative"].text() != "first" ||
      operation["order"].text() != "input" || operation["empty_result"].text() != "empty_sequence")
    throw Unsupported("Expected the first record of each maximal byte-equal run in input order");
  if (!lf_record_source(task) || in["role"].text() != "ordered_text_records" ||
      in["port"].text() != "strings" || in["cardinality"].text() != "sequence" ||
      in["access"].text() != "read_only" || in["empty_input"].text() != "zero_records" ||
      in["unterminated_record"].text() != "include_nonempty" ||
      in["trailing_separator"].text() != "terminates_record" ||
      task["output_type"].text() != "text/plain" || out["role"].text() != "ordered_text_records" ||
      out["port"].text() != "strings" || out["cardinality"].text() != "sequence" ||
      out[output_record_termination.key].text() != one_lf_per_record ||
      out[output_replacement.key].text() != "replace_file")
    throw Unsupported("Run representatives require reviewed LF input and one LF per output record");
}

inline Json required_file_operation(const Json &task) {
  if (!task.contains(file_operation.key)) return {};
  if (adjacent_pair_task(task)) validate_adjacent_operation(task);
  else if (ordered_positions_task(task)) validate_ordered_positions(task);
  else if (aligned_group_task(task)) validate_aligned_group(task);
  else if (stable_run_representatives_task(task)) validate_stable_run_representatives(task);
  else if (preprocessed_measurement_task(task)) validate_preprocessed_measurement(task);
  else if (relational_row_task(task)) validate_relational_report(task);
  else validate_run_operation(task);
  auto requirement = Json::object();
  requirement.set("operation", task[file_operation.key]);
  requirement.set("unit", task["output"]["unit"]);
  return requirement;
}

inline Json confirmed_field_obligations(const Json &decisions, const ConfirmedField &field) {
  auto ids = Json::array();
  for (const auto &entry : decisions.items()) {
    const auto bindings = entry["bindings"].items();
    const bool matches = std::ranges::any_of(bindings, [&](const Json &link) {
      const auto path = link["path"];
      if (path.size() == 3 &&
          ((field.key == std::string_view(archive_member_selection) &&
            path.at(0).text() == "input" && path.at(1).text() == field.key) ||
           (field.key == std::string_view(record_preprocess.key) &&
            path.at(0).text() == file_operation.key && path.at(1).text() == field.key &&
            file_operation_field(path))))
        return true;
      return unllm::native::canonical(path) == field.path ||
             (std::string_view(field.key) == file_operation.key && file_operation_field(path));
    });
    if (matches) ids.push(entry["id"]);
  }
  return ids;
}

inline void validate_semantic_envelope(const Json &task) {
  fields_only(task, {"version", "input", "output", "input_type", "output_type",
                     "parameters", "admission", excluded_build_package.key, file_operation.key});
  if (task["version"].text() != semantic_task_schema)
    throw Unsupported("Unsupported task version");
  required_text(task, "input_type");
  required_text(task, "output_type");
  if (task.contains(file_operation.key)) (void)required_file_operation(task);
  else if (task["output"]["role"].text() == consecutive_run_lengths)
    throw Unsupported("Consecutive run lengths require a typed operation");
  else if (task["output"]["role"].text() == first_adjacent_pair_index ||
           task["output"]["role"].text() == ordered_record_positions ||
           task["output"]["role"].text() == aligned_pair_values ||
           task["output"]["role"].text() == aligned_group_totals)
    throw Unsupported("Record indices require a typed operation");
  if (task.contains(excluded_build_package.key)) {
    const auto name = required_text(task, excluded_build_package.key);
    if (name.size() > 128 || !valid_pkg_config_module(name))
      throw Unsupported("Choose one valid pkg-config build package name");
  }
  // This pilot admits only nullary transforms.
  fields_only(task["parameters"], {});
}

// Validate both ports even if one contains an explicitly unresolved unit.
inline bool semantic_ports_resolved(const Json &task) {
  if (relational_row_task(task)) {
    validate_relational_report(task);
    return true;
  }
  bool resolved = true;
  for (const auto *direction : {"input", "output"}) {
    const auto port = task[direction];
    fields_only(port, {"port", "role", "unit", "unit_status", "cardinality", "domain", "access",
                       "record_framing", "separator_policy", output_write_failure.key,
                       output_replacement.key, output_order.key, output_record_termination.key, "blank_records",
                       "unterminated_record", "trailing_separator", "empty_input", "record_guard",
                       archive_member_selection});
    required_text(port, "port");
    if (port.contains(output_write_failure.key) &&
        (std::string_view(direction) != "output" ||
         required_text(port, output_write_failure.key) != preserve_on_write_failure))
      throw Unsupported("Unsupported output write-failure policy");
    if (port.contains(output_replacement.key) &&
        (std::string_view(direction) != "output" ||
         (task["input"]["record_framing"].text() != lf_delimited_bytes && !zip_record_source(task)) ||
         task["input"]["access"].text() != "read_only" ||
         (!stable_run_representatives_task(task) &&
          (task["output_type"].text() != "application/json" || port["port"].text() != "integers")) ||
         required_text(port, output_replacement.key) != "replace_file"))
      throw Unsupported("Unsupported output replacement policy");
    if (port.contains(output_record_termination.key) &&
        (std::string_view(direction) != "output" || !stable_run_representatives_task(task) ||
         required_text(port, output_record_termination.key) != one_lf_per_record))
      throw Unsupported("Unsupported output record termination");
    if (port.contains(archive_member_selection)) {
      if (std::string_view(direction) != "input")
        throw Unsupported("Archive member selection belongs to the input");
      validate_zip_record_source(task);
    }
    if (port.contains(output_order.key) &&
        (std::string_view(direction) != "output" ||
         port["cardinality"].text() != "per_input_item" ||
         required_text(port, output_order.key) != "input"))
      throw Unsupported("Reviewed record measurements only deliver in input order");
    for (const auto *field : {"blank_records", "unterminated_record", "trailing_separator", "empty_input"})
      if (port.contains(field) &&
          (std::string_view(direction) != "input" ||
           port["record_framing"].text() != lf_delimited_bytes ||
           required_text(port, field) != lf_boundary_field(field)))
        throw Unsupported("Unsupported LF record boundary policy: " + std::string(field));
    if (port.contains("domain")) {
      const auto domain = required_text(port, "domain");
      if (std::string_view(direction) != "input")
        throw Unsupported("A file input domain belongs on the input port");
      if (domain == strict_int64_array_domain) {
        if (task["input_type"].text() != "application/json" || port["port"].text() != "integers")
          throw Unsupported("Strict JSON int64 input domain requires a JSON integer input");
      } else if (!lf_record_size_guard(port).null()) {
        if (!lf_record_source(task))
          throw Unsupported("A bounded LF domain requires the byte-record framing and separator policy");
      } else if (domain == valid_utf8_domain || domain == ascii_alphanumeric_records ||
                 domain == ascii_identifier_records ||
                 domain == ascii_text_domain) {
        if (task["input_type"].text() != "text/plain" || port["port"].text() != "strings")
          throw Unsupported("A text domain requires a plain text string input");
      } else {
        throw Unsupported("Unsupported file input domain");
      }
    }
    if (port.contains("access") &&
        (std::string_view(direction) != "input" || port["access"].text() != "read_only"))
      throw Unsupported("File inputs only support read-only access");
    if (port.contains("record_framing") || port.contains("separator_policy")) {
      if (std::string_view(direction) != "input" ||
          task["input_type"].text() != "text/plain" ||
          port["port"].text() != "strings" || port["cardinality"].text() != "sequence")
        throw Unsupported("Record framing requires a plain text sequence input");
      if (required_text(port, "record_framing") != lf_delimited_bytes ||
          required_text(port, "separator_policy") != exclude_record_separator)
        throw Unsupported("Unsupported record framing or separator policy");
    }
    if (port.contains("record_guard")) {
      if (std::string_view(direction) != "input" ||
          (!lf_record_source(task) && !reported_zip_records(task)) ||
          port["access"].text() != "read_only")
        throw Unsupported("A record guard needs a read-only LF or reported ZIP record source");
      (void)unllm::native::record_guard_facts(requested_record_guard(task));
      if (port["record_guard"].null())
        throw Unsupported("Expected an explicit record guard");
    }
    for (const auto *key : {"role", "unit", "cardinality"})
      if (port.contains(key))
        required_text(port, key);
    if (port.contains("unit_status")) {
      const auto status = required_text(port, "unit_status");
      if (port.contains("unit") ||
          (status != "not-applicable" && status != "unknown"))
        throw Unsupported(
            "Use a named unit, not-applicable, or an unresolved unit");
      if (status == "unknown")
        resolved = false;
    }
  }
  return resolved;
}

// The caller supplies only an admitted task. The scorer's examples, expected
// outputs, and the identities of reference providers have no field here.
inline Json admitted_identity(const Json &task) {
  const auto input = task["input"], output = task["output"];
  if (!task.contains("admission")) {
    for (const auto &field : confirmed_input_fields)
      if (input.contains(field.key))
        throw Unsupported("Input " + std::string(field.key) + " requires confirmed obligations");
    if (output.contains(output_write_failure.key))
      throw Unsupported("Output write-failure policy requires confirmed obligations");
    if (output.contains(output_replacement.key))
      throw Unsupported("Output replacement requires confirmed obligations");
    if (output.contains(output_order.key))
      throw Unsupported("Output order requires confirmed obligations");
    if (output.contains(output_record_termination.key))
      throw Unsupported("Output record termination requires confirmed obligations");
    if (task.contains(excluded_build_package.key))
      throw Unsupported("Excluded build package requires confirmed obligations");
    if (task.contains(file_operation.key))
      throw Unsupported("File operation requires confirmed obligations");
    return {};
  }
  const auto admission = task["admission"];
  fields_only(admission, {"kind", "goal_id", "obligation_ids", "input_domain_obligations",
                          "input_record_framing_obligations", "input_separator_policy_obligations",
                          "input_access_obligations", "input_relation_scope_obligations", "input_blank_records_obligations",
                          "input_unterminated_record_obligations", "input_trailing_separator_obligations",
                          "input_empty_input_obligations", output_order.obligations,
                          "input_record_guard_obligations",
                          "input_member_selection_obligations",
                          output_write_failure.obligations, output_replacement.obligations, output_record_termination.obligations,
                          excluded_build_package.obligations,
                          file_operation.obligations, record_preprocess.obligations, result_record_stream.obligations});
  if (required_text(admission, "kind") != "confirmed-typed-input")
    throw Unsupported("Only explicit typed obligations can be exported");
  auto id = [](const Json &value) {
    const auto name = value.text();
    if (!value.is_string() || name.empty() || name.size() > 128 ||
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                              "0123456789-_.") != std::string::npos)
      throw Unsupported("Invalid obligation or goal identifier");
    return name;
  };
  const auto obligations = admission["obligation_ids"];
  if (!obligations.is_array() || !obligations.size() || obligations.size() > 64)
    throw Unsupported("Expected 1 to 64 obligation identities");
  std::set<std::string> ids;
  for (const auto &value : obligations.items())
    if (!ids.insert(id(value)).second)
      throw Unsupported("Duplicate obligation identity");
  auto normalized = Json::array(), identity = Json::object(),
       typed = Json::object();
  for (const auto &name : ids)
    normalized.push(Json::string(name));
  for (const auto &[key, value] : task.members())
    if (key != "admission")
      typed.set(key, value);
  identity.set("goal_id", Json::string(id(admission["goal_id"])));
  identity.set("obligation_ids", normalized);
  auto bind = [&](const Json &port, const ConfirmedField &field, std::string_view direction) {
    if (!port.contains(field.key) && !admission.contains(field.obligations)) return;
    const auto name_of_field = std::string(direction) + " " + field.key;
    const auto requirements = admission[field.obligations];
    if (!port.contains(field.key) || !requirements.is_array() || !requirements.size() ||
        requirements.size() > ids.size())
      throw Unsupported("Confirmed " + name_of_field + " and its obligations must travel together");
    std::set<std::string> field_ids;
    for (const auto &value : requirements.items()) {
      const auto name = id(value);
      if (!ids.contains(name) || !field_ids.insert(name).second)
        throw Unsupported("Invalid " + name_of_field + " obligation identity");
    }
    auto field_requirements = Json::array();
    for (const auto &name : field_ids) field_requirements.push(Json::string(name));
    identity.set(field.obligations, field_requirements);
  };
  for (const auto &field : confirmed_input_fields) bind(input, field, "input");
  bind(output, output_write_failure, "output");
  bind(output, output_replacement, "output");
  bind(output, output_order, "output");
  bind(output, output_record_termination, "output");
  bind(task, excluded_build_package, "project");
  bind(task, file_operation, "file goal");
  bind(task[file_operation.key], record_preprocess, "file goal");
  bind(task[file_operation.key], result_record_stream, "file goal");
  identity.set("typed_task", typed);
  return identity;
}
} // namespace v5

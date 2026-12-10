// Only trusted bundle metadata supplies C++ types, functions, and headers.
#include "catalog_snapshot.h"
#include "../stress/v5/aligned_group_contract.h"
#include "../stress/v5/ascii_text_runtime.h"
#include "../stress/v5/group_reduce_runtime.h"
#include "group_report.h"
#include "report_goal.h"
#include "source_words.h"
#include "record_guard_emit.h"
#include "provider_plan.h"
#include "provider_text_argument.h"
#include <algorithm>
#include <charconv>
#include <iostream>
#include <sstream>
#include <string_view>

using namespace unllm::native;

namespace {
struct InvalidParameter : std::runtime_error {
  using std::runtime_error::runtime_error;
};
Json load(const char *path) { return Json::parse(read_file(path)); }

Json capture_catalog(const std::filesystem::path &selected) {
  const auto snapshot = capture_reviewed_catalog(selected);
  auto result = Json::object();
  result.set("package", Json::string(snapshot.package.string()));
  result.set("manifest_sha256", Json::string(snapshot.manifest_sha256));
  result.set("bundle", Json::string(snapshot.bundle.string()));
  result.set("bundle_sha256", Json::string(snapshot.bundle_sha256));
  return result;
}

// Validate the compact, string-valued column selectors before quoting the C++ argument.
bool valid_column_terms(std::string_view terms, bool ordered) {
  if (terms.empty())
    return ordered;
  while (true) {
    auto comma = terms.find(',');
    auto term = terms.substr(0, comma);
    if (term.starts_with('+'))
      term.remove_prefix(1);
    std::size_t column{};
    if (term.empty())
      return false;
    auto [end, error] = std::from_chars(term.data(), term.data() + term.size(), column);
    if (error != std::errc{})
      return false;
    auto suffix = term.substr(static_cast<std::size_t>(end - term.data()));
    if (ordered ? (suffix != ":num:asc" && suffix != ":num:desc" &&
                   suffix != ":text:asc" && suffix != ":text:desc") : !suffix.empty())
      return false;
    if (comma == terms.npos)
      return true;
    terms.remove_prefix(comma + 1);
  }
}

std::string argument(const Json &type, Json value) {
  if (type.is_object() && type["type"].text() == "string" && value.is_string()) {
    const auto text = value.text();
    if (type.contains("enum")) {
      const auto options = type["enum"].items();
      if (std::none_of(options.begin(), options.end(), [&](const Json &v) {
            return v.is_string() && v.text() == text;
          }))
        throw Unsupported("Value outside the provider's string domain");
    }
    auto format = type["format"].text();
    if (!format.empty() && ((format != "column-list" && format != "column-order") ||
                            !valid_column_terms(text, format == "column-order")))
      throw Unsupported("Invalid structured string argument");
    return provider_text_argument(text);
  }
  if (type.is_array()) {
    if (value.is_array() && value.size() == 1)
      value = value.at(0);
    for (auto option : type.items())
      if (value.is_string() && value.text() == option.text())
        return value.text();
  }
  if (type.text() == "text" && value.is_string())
    return provider_text_argument(value.text());
  if (type.text() == "integer" || type.text() == "column") {
    // A lossless decimal spelling is common in otherwise valid model JSON.
    if (value.is_string()) {
      auto spelling = value.text();
      std::int64_t parsed = 0;
      auto [end, error] = std::from_chars(
          spelling.data(), spelling.data() + spelling.size(), parsed);
      if (error == std::errc{} && end == spelling.data() + spelling.size() &&
          std::to_string(parsed) == spelling)
        value = Json::number(parsed);
    }
    if (value.is_integer() &&
        (type.text() != "column" || value.integer() >= 0)) {
      if (value.integer() == INT64_MIN)
        return "(-9223372036854775807LL-1)";
      return std::to_string(value.integer()) + "LL";
    }
  }
  if (type.text() == "comparison" && value.is_string()) {
    static const std::map<std::string, std::string> cmp{{"lt", "less"},
                                                        {"le", "less_equal"},
                                                        {"eq", "equal_to"},
                                                        {"ge", "greater_equal"},
                                                        {"gt", "greater"}};
    if (cmp.contains(value.text()))
      return "std::" + cmp.at(value.text()) + "<>{}";
  }
  throw Unsupported("Invalid or missing requirement parameter");
}
std::string value_type(const Json &schema, const std::string &port) {
  if (port.starts_with("in:") || port.starts_with("out:"))
    return "const char*";
  return required_text(schema["types"], port);
}

std::string provider_call(const Json &descriptor, const std::string &input,
                          bool sink, const std::vector<std::string> &args) {
  auto call = required_text(descriptor, "call") + "(";
  if (sink && descriptor["destination_first"].flag()) call += "output_path, ";
  call += input;
  for (const auto &arg : args) call += ", " + arg;
  if (sink && !descriptor["destination_first"].flag()) call += ", output_path";
  return call;
}

Json direct_file_connector(const Json &schema, const std::set<std::string> &available,
                           const std::string &from, const std::string &to) {
  Json selected;
  for (const auto &row : schema["providers"].items()) {
    if (!row["effect"].null() || row["from"].text() != from || row["to"].text() != to ||
        !available.contains(required_text(row, "brick")))
      continue;
    if (!selected.null()) throw Unsupported("Ambiguous file connector for " + from + " to " + to);
    selected = row;
  }
  if (selected.null() || selected["args"].size() || selected["when"].size())
    throw Unsupported("Expected a direct file connector for " + from + " to " + to);
  return selected;
}

void emit_guarded_transform(std::ostream &src, const Json &preprocess, const std::string &call) {
  src << "    if (input.size() > std::numeric_limits<std::int64_t>::max())\n"
      << "      throw std::length_error(\"Record positions exceed int64\");\n"
      << "    for (const auto& record : input)\n"
      << "      if (record.size() >= std::numeric_limits<std::ptrdiff_t>::max())\n"
      << "        throw std::length_error(\"Record exceeds signed byte-operation size\");\n"
      << "    using record_transform = std::vector<std::string> (*)(const std::vector<std::string>&);\n"
      << "    static_assert(std::is_same_v<decltype(&" << required_text(preprocess, "call")
      << "), record_transform>, \"Reviewed transform ABI differs\");\n"
      << "    const auto transformed = " << call << ");\n"
      << "    if (transformed.size() != input.size())\n"
      << "      throw std::runtime_error(\"Expected one transformed record per input record\");\n";
}

Json plan_role(const Json &schema, const std::set<std::string> &available,
               const std::set<std::string> &preferred, const Json &requirements,
               const Json &role, const std::string &mime, std::size_t slot,
               NativeEngine &engine, const std::string &request,
               bool integration_ir, const std::string &internal_output = {}) {
  auto residual = requirements["uncovered"].clone();
  if (!residual.is_array())
    throw Unsupported("Expected uncovered requirements");
  for (auto item : residual.items())
    if (!item.is_string() || item.text().empty())
      throw Unsupported("Invalid uncovered requirement");
  auto sequence = requirements["operations"];
  BoundReport bound;
  Json verified_rows;
  if (requirements.contains("goal")) {
    try {
      fields_only(requirements, {"goal", "runtime", "uncovered"});
      bound = bind_report_goal(requirements["goal"], mime, required_text(role, "output_type"),
                               request, schema, available);
      sequence = bound.operations;
    } catch (const Unsupported &error) {
      throw InvalidParameter(error.what());
    }
  } else if (requirements.contains("report")) {
    try {
      fields_only(requirements, {"report", "runtime", "uncovered", "operations"});
      if (!sequence.null() && !(sequence.is_array() && !sequence.size()))
        throw Unsupported("A report cannot also prescribe operations");
      sequence = plan_group_report(requirements["report"], mime,
                                   required_text(role, "output_type"), verified_rows);
    } catch (const Unsupported &error) {
      throw InvalidParameter(error.what());
    }
  } else if (sequence.null()) {
    sequence = Json::array();
    sequence.push(requirements);
  } else if (requirements.contains("outcome") &&
             !requirements["outcome"].null()) {
    throw Unsupported("Ambiguous single and multiple outcomes");
  }
  if (!sequence.is_array() || !sequence.size() || sequence.size() > 32)
    throw Unsupported("Expected between one and 32 ordered outcomes");
  const auto input = "in:" + mime;
  const bool file_sink = internal_output.empty();
  const auto output = file_sink ? "out:" + required_text(role, "output_type") : internal_output;
  struct Binding {
    Json descriptor;
    std::map<std::string, std::string> arguments;
    Json parameter_schema, parameter_values;
  };
  Names effects;
  std::map<std::string, Binding> descriptors;
  std::vector<PortProvider> catalog;
  for (std::size_t i = 0; i < sequence.size(); ++i) {
    auto op = sequence.at(i);
    auto effect = required_text(op, "outcome");
    auto definition = schema["outcomes"][effect];
    if (!definition.is_object())
      throw Unsupported("Unknown observable outcome: " + effect);
    effects.push_back(effect);
    auto params = op["parameters"], fields = definition["parameters"];
    if (!params.is_object())
      throw Unsupported("Expected outcome parameters");
    std::map<std::string, std::string> args;
    for (const auto &[key, value] : params.members())
      if (!fields.contains(key))
        residual.push(
            Json::string("Unverified parameter " + key + " = " + value.dump()));
    for (const auto &[key, type] : fields.members()) {
      try {
        args[key] = argument(type, params[key]);
      } catch (const Unsupported &) {
        throw InvalidParameter(effect + "." + key + " expects " + type.dump() +
                               ", received " + params[key].dump());
      }
    }
    bool rejected_selector = false, bound_implementation = false;
    for (auto p : schema["providers"].items()) {
      auto id = required_text(p, "id"), owner = required_text(p, "brick");
      auto from = required_text(p, "from"), to = required_text(p, "to"),
           behavior = p["effect"].text();
      if (!available.contains(owner) ||
          (from.starts_with("in:") && from != input) ||
          (to.starts_with("out:") && to != output))
        continue;
      if (behavior.empty() ? i != 0 : behavior != effect)
        continue;
      if (!behavior.empty() && i == 0 && !bound.reader_id.empty() && id != bound.reader_id)
        continue;
      bool eligible = true;
      for (auto &[key, v] : p["when"].members())
        if (!args.contains(key) || args.at(key) != v.text())
          eligible = false;
      if (!eligible)
        continue;
      if (p["row_source"].is_object() &&
          !reader_accepts_fields(p["row_source"], params["fields"].text())) {
        rejected_selector = true;
        continue;
      }
      if (!behavior.empty()) bound_implementation = true;
      if (sequence.size() > 1 && !behavior.empty())
        id = "op_" + std::to_string(i) + "_" + id;
      catalog.push_back({id, from, to, behavior, preferred.contains(owner), i});
      descriptors.emplace(id, Binding{p, args, fields, params});
    }
    if (rejected_selector && !bound_implementation)
      throw InvalidParameter("Unsupported selector for " + effect + ": " + params["fields"].dump());
  }
  auto plan = checked_port_plan(catalog, input, output, effects, engine,
                                after_ms(15000));
  if (plan["status"].text() == "unsupported")
    throw Unsupported("No provider chain for requested outcomes: " +
                      sequence.dump());
  const auto predicate = requirements["record_guard"];
  if (integration_ir && !predicate.null())
    throw Unsupported("Integration IR cannot carry a runtime record guard");
  const auto guard = record_guard_flow(predicate, plan["steps"], false, "value_1");
  const auto encoding = requirements["record_encoding"];
  if (!encoding.null() && (guard.null() || encoding.text() != "utf8"))
    throw Unsupported("Record encoding validation needs a guarded UTF-8 reader");
  if (!guard.null()) plan.set("record_guard", guard);
  if (!encoding.null()) plan.set("record_encoding", encoding);
  const auto fn = "component_" + std::to_string(slot);
  auto holes = Json::array(), ids = Json::array(), includes = Json::array();
  auto bound_steps = Json::array();
  std::set<std::string> bricks, headers;
  std::ostringstream body;
  std::string variable = "input_path";
  int index = 0;
  for (auto step : plan["steps"].items()) {
    auto from = step["from"].text(), to = step["to"].text();
    bool sink = file_sink && to == output;
    std::string call;
    if (step.contains("provider")) {
      const auto &binding = descriptors.at(step["provider"].text());
      const auto &p = binding.descriptor;
      if (integration_ir) {
        auto bound_step = p.clone(), arguments = Json::array();
        auto parameters = Json::array();
        bound_step.set("provider", step["provider"]);
        bound_step.set("input_cpp", Json::string(value_type(schema, from)));
        bound_step.set("result_cpp",
                       Json::string(sink ? "void" : value_type(schema, to)));
        for (auto name : p["args"].items()) {
          const auto key = name.text();
          arguments.push(Json::string(binding.arguments.at(key)));
          auto parameter = Json::object();
          parameter.set("name", name);
          parameter.set("schema", binding.parameter_schema[key]);
          parameter.set("value", binding.parameter_values[key]);
          parameters.push(parameter);
        }
        bound_step.set("arguments_cpp", arguments);
        if (parameters.size())
          bound_step.set("bound_parameters", parameters);
        bound_steps.push(bound_step);
      }
      headers.insert(required_text(p, "header"));
      bricks.insert(required_text(p, "brick"));
      std::vector<std::string> args;
      for (auto name : p["args"].items())
        args.push_back(binding.arguments.at(name.text()));
      call = provider_call(p, variable, sink, args);
    } else {
      auto hole = Json::object();
      auto name = "gap_" + std::to_string(slot) + "_" + std::to_string(index);
      auto param = from == input
                       ? "const char* input_path"
                       : "const " + value_type(schema, from) + "& value";
      auto signature = "inline " + (sink ? "void" : value_type(schema, to)) +
                       " " + name + "(" + param +
                       (sink ? ", const char* output_path)" : ")");
      hole.set("name", Json::string(name));
      hole.set("signature", Json::string(signature));
      hole.set("from", step["from"]);
      hole.set("to", step["to"]);
      holes.push(hole);
      call = name + "(" + variable + (sink ? ", output_path" : "");
    }
    auto next = "value_" + std::to_string(++index);
    const bool guarded_reader = !guard.null() && index == 1;
    body << "    " << (sink ? "" : (guarded_reader ? "const auto " : "auto ") + next + " = ")
         << call << ");\n";
    if (guarded_reader) {
      body << record_guard_call(next, predicate);
      if (!encoding.null()) body << record_utf8_guard_call(next);
    }
    variable = next;
  }
  std::ostringstream src;
  src << "#pragma once\n#include \"provider_types.hpp\"\n";
  if (!guard.null()) src << record_guard_definition(predicate);
  if (!encoding.null()) src << record_utf8_guard_source;
  for (const auto &h : headers) {
    src << "#include \"" << h << "\"\n";
    includes.push(Json::string(h));
  }
  if (holes.size())
    src << "#include \"gaps.hpp\"\n";
  if (file_sink)
    src << "inline void " << fn << "(const char* input_path, const char* output_path) {\n";
  else
    src << "inline " << value_type(schema, output) << " " << fn << "(const char* input_path) {\n";
  src << body.str();
  if (!file_sink) src << "    return " << variable << ";\n";
  src << "}\n";
  for (const auto &id : bricks)
    ids.push(Json::string(id));
  auto result = Json::object();
  result.set("function", Json::string(fn));
  result.set("slot", Json::number(slot));
  result.set("source", Json::string(src.str()));
  result.set("bricks", ids);
  result.set("headers", includes);
  result.set("typed_gaps", holes);
  result.set("uncovered", residual);
  result.set(
      "status",
      Json::string(holes.size() || residual.size() ? "partial" : "complete"));
  result.set("plan", plan);
  if (integration_ir && !holes.size() && !residual.size()) {
    auto ir = Json::object();
    ir.set("version", Json::number(1));
    ir.set("input", Json::string(input));
    ir.set("output", Json::string(output));
    ir.set("steps", bound_steps);
    result.set("integration_ir", ir);
  }
  if (requirements.contains("goal"))
    result.set("grounding", bound.trace);
  if (!verified_rows.null())
    result.set("verified_row_expression", verified_rows);
  if (requirements.contains("report") || requirements.contains("goal"))
    result.set("planned_operations", sequence);
  return result;
}

// Use the ordinary port solver for each result. Positional branches share a
// reader and writer, while a per-record result keeps the full measured vector.
Json plan_record_results(const Json &schema, const std::set<std::string> &available,
                         const std::set<std::string> &preferred, const Json &requirement,
                         const Json &role, const std::string &mime, std::size_t slot,
                         NativeEngine &engine) {
  fields_only(requirement, {"ordered_results", "runtime", "uncovered", "record_guard",
                            "input_source", "preprocess", "per_record_result", "aligned_values"});
  const bool measure = requirement.contains("per_record_result");
  const auto aligned = requirement["aligned_values"];
  auto outcomes = requirement["ordered_results"];
  if (measure) {
    if (requirement.contains("ordered_results") || !requirement.contains("preprocess"))
      throw Unsupported("A preprocessed record measurement needs one measured result");
    outcomes = Json::array();
    outcomes.push(requirement["per_record_result"]);
  }
  if (!outcomes.is_array() || !outcomes.size() || outcomes.size() > 8)
    throw Unsupported("Expected one to eight ordered result branches");

  auto branches = Json::array(), transforms = Json::array();
  Json reader, writer, reader_step, writer_step, preprocess, preprocess_step;
  std::set<std::string> headers, bricks;
  const auto input_source = requirement["input_source"];
  if (!input_source.null()) fields_only(input_source, {"outcome", "parameters"});
  const bool shared_preprocess = requirement.contains("preprocess");
  const auto preprocess_request = requirement["preprocess"];
  const auto predicate = requirement["record_guard"];
  const auto guard_facts = record_guard_facts(predicate);
  const auto enforce = guard_facts.seven_bit || guard_facts.upper.has_value();
  if (shared_preprocess) {
    fields_only(preprocess_request, {"outcome", "parameters"});
    if (!guard_facts.seven_bit)
      throw Unsupported("Shared record preprocessing needs an ASCII guard on the reader's output");
  }
  const std::size_t result_step = shared_preprocess ? 2 : 1;
  const auto sink_step = result_step + 1;
  for (const auto &outcome : outcomes.items()) {
    fields_only(outcome, {"outcome", "parameters"});
    auto branch_request = Json::object(), operations = Json::array();
    if (!input_source.null()) operations.push(input_source);
    if (shared_preprocess) operations.push(preprocess_request);
    operations.push(outcome);
    branch_request.set("operations", operations);
    branch_request.set("uncovered", requirement["uncovered"]);
    auto branch = plan_role(schema, available, preferred, branch_request, role,
                            mime, slot, engine, {}, true);
    const auto plan = branch["plan"], bound = branch["integration_ir"]["steps"];
    if (branch["status"].text() != "complete" || bound.size() != sink_step + 1 ||
        bound.at(result_step - 1)["to"].text() != bound.at(result_step)["from"].text() ||
        bound.at(result_step)["to"].text() != "integers" || bound.at(sink_step)["from"].text() != "integers")
      throw Unsupported("Incomplete typed route for an ordered file result");
    if (shared_preprocess &&
        (bound.at(0)["to"].text() != "strings" || bound.at(1)["from"].text() != "strings" ||
         bound.at(1)["to"].text() != "strings" || bound.at(1)["arguments_cpp"].size()))
      throw Unsupported("Shared preprocessing needs one argument of ordered text records");
    if (reader.null()) {
      reader = bound.at(0);
      writer = bound.at(sink_step);
      reader_step = plan["steps"].at(0).clone();
      reader_step.set("provider", reader["id"]);
      writer_step = plan["steps"].at(sink_step).clone();
      writer_step.set("provider", writer["id"]);
      if (shared_preprocess) {
        preprocess = bound.at(1);
        preprocess_step = plan["steps"].at(1).clone();
        preprocess_step.set("provider", preprocess["id"]);
      }
    } else if (reader.dump() != bound.at(0).dump() || writer.dump() != bound.at(sink_step).dump() ||
               (shared_preprocess && preprocess.dump() != bound.at(1).dump())) {
      throw Unsupported("Ordered result branches disagree on their shared call path");
    }
    transforms.push(bound.at(result_step));
    branches.push(plan);
    for (const auto &header : branch["headers"].items()) headers.insert(header.text());
    for (const auto &brick : branch["bricks"].items()) bricks.insert(brick.text());
  }

  Json aligned_reader;
  if (!aligned.null()) {
    const auto port = aligned["input"];
    const auto from = "in:" + required_text(aligned, "input_type");
    const auto to = required_text(port, "port");
    if (measure || !shared_preprocess || transforms.size() != 1 || to != "integers" ||
        aligned["alignment"].text() != "equal_length_input_order" ||
        aligned["projection"].text() != "start_and_next" ||
        aligned["no_match"].text() != "empty_sequence" ||
        aligned["invocation"].text() != "two_inputs_and_output")
      throw Unsupported("Expected one guarded start index and an aligned integer input");
    aligned_reader = direct_file_connector(schema, available, from, to);
    headers.insert(required_text(aligned_reader, "header"));
    bricks.insert(required_text(aligned_reader, "brick"));
  }
  auto call = [](const Json &step, const std::string &input, bool sink = false) {
    std::vector<std::string> args;
    for (const auto &arg : step["arguments_cpp"].items()) args.push_back(arg.text());
    return provider_call(step, input, sink, args);
  };
  auto includes = Json::array(), ids = Json::array();
  const auto function = "component_" + std::to_string(slot);
  std::ostringstream src;
  src << "#pragma once\n#include <stdexcept>\n#include \"provider_types.hpp\"\n";
  if (enforce) src << record_guard_definition(predicate);
  if (shared_preprocess)
    src << "#include <cstddef>\n#include <cstdint>\n#include <limits>\n#include <type_traits>\n";
  for (const auto &header : headers) {
    src << "#include \"" << header << "\"\n";
    includes.push(Json::string(header));
  }
  for (const auto &brick : bricks) ids.push(Json::string(brick));
  if (aligned.null())
    src << "inline void " << function << "(const char* input_path, const char* output_path) {\n";
  else
    src << "inline " << value_type(schema, "integers") << " " << function
        << "(const char* input_path, const char* values_path) {\n";
  src
      << "    const auto input = " << call(reader, "input_path") << ");\n";
  if (enforce) src << record_guard_call("input", predicate);
  auto steps = Json::array();
  steps.push(reader_step);
  if (shared_preprocess) {
    emit_guarded_transform(src, preprocess, call(preprocess, "input"));
    steps.push(preprocess_step);
  }
  if (measure) {
    src << "    for (const auto& record : transformed)\n"
        << "      if (record.size() > std::numeric_limits<std::int64_t>::max())\n"
        << "        throw std::length_error(\"Measurement input exceeds signed int64 byte size\");\n";
  } else if (aligned.null()) {
    src << "    " << value_type(schema, "integers") << " results;\n"
        << "    results.reserve(" << transforms.size() << ");\n";
  }
  const auto branch_value = shared_preprocess ? "transformed" : "input";
  for (std::size_t i = 0; i < transforms.size(); ++i) {
    const auto result = "result_" + std::to_string(i);
    src << "    const auto " << result << " = " << call(transforms.at(i), branch_value) << ");\n";
    if (measure) {
      src << "    if (" << result << ".size() != transformed.size())\n"
          << "      throw std::runtime_error(\"Expected one measurement per transformed record\");\n";
    } else {
      src << "    if (" << result << ".size() != 1)\n"
          << "      throw std::runtime_error(\"Expected one value from an ordered result branch\");\n";
      if (aligned.null()) src << "    results.push_back(" << result << ".front());\n";
    }
    auto step = branches.at(i)["steps"].at(result_step).clone();
    step.set("provider", transforms.at(i)["id"]);
    steps.push(step);
  }
  Json aligned_flow;
  if (aligned.null()) {
    src << "    " << call(writer, measure ? "result_0" : "results", true) << ");\n}\n";
  } else {
    src << "    const auto values = " << call(aligned_reader, "values_path") << ");\n"
        << "    if (values.size() != input.size())\n"
        << "      throw std::runtime_error(\"Aligned inputs have different lengths\");\n"
        << "    const auto start = result_0.front();\n"
        << "    if (start < 0 || static_cast<std::uint64_t>(start) > values.size())\n"
        << "      throw std::runtime_error(\"Start index is outside the aligned inputs\");\n"
        << "    const auto index = static_cast<std::size_t>(start);\n"
        << "    if (index == values.size()) return {};\n"
        << "    if (values.size() - index < 2)\n"
        << "      throw std::runtime_error(\"Start index does not identify a complete pair\");\n"
        << "    return {values[index], values[index + 1]};\n}\n"
        << "inline void write_" << function << "(const char* output_path, const "
        << value_type(schema, "integers") << "& result) {\n"
        << "    " << call(writer, "result", true) << ");\n}\n";
    auto companion = Json::object(), projection = Json::object();
    companion.set("provider", aligned_reader["id"]);
    companion.set("from", aligned_reader["from"]);
    companion.set("to", aligned_reader["to"]);
    companion.set("binding", aligned_reader);
    companion.set("path_argument", Json::number(2));
    projection.set("implementation", Json::string("native_aligned_pair_projection"));
    projection.set("from", Json::string("integers"));
    projection.set("to", Json::string("integers"));
    projection.set("alignment", aligned["alignment"]);
    projection.set("projection", aligned["projection"]);
    projection.set("no_match", aligned["no_match"]);
    projection.set("index_value", Json::string("result_0"));
    projection.set("integer_values", Json::string("values"));
    steps.push(companion);
    steps.push(projection);
    aligned_flow = Json::object();
    aligned_flow.set("required", aligned);
    aligned_flow.set("reader", companion);
    aligned_flow.set("projection", projection);
  }
  steps.push(writer_step);

  auto plan = Json::object(), result = Json::object();
  plan.set("kind", Json::string(measure ? "per_record_result" : "ordered_results"));
  plan.set("branches", branches);
  plan.set("steps", steps);
  if (shared_preprocess) plan.set("preprocess", preprocess_step);
  if (!aligned_flow.null()) plan.set("aligned_values", aligned_flow);
  const auto guard = record_guard_flow(requirement["record_guard"], steps, !shared_preprocess, "input");
  if (!guard.null()) plan.set("record_guard", guard);
  result.set("function", Json::string(function));
  result.set("slot", Json::number(slot));
  result.set("source", Json::string(src.str()));
  result.set("bricks", ids);
  result.set("headers", includes);
  result.set("typed_gaps", Json::array());
  result.set("uncovered", Json::array());
  result.set("status", Json::string("complete"));
  result.set("plan", plan);
  return result;
}

Json plan_aligned_group(const Json &schema, const std::set<std::string> &available,
                        const std::set<std::string> &preferred, const Json &requirement,
                        const Json &role, const std::string &mime, std::size_t slot,
                        NativeEngine &engine) {
  fields_only(requirement, {"group_reduce", "aligned_values", "preprocess", "record_guard",
                            "runtime", "uncovered"});
  const auto reduction = requirement[v5::group_reduce], aligned = requirement["aligned_values"];
  v5::validate_aligned_group_reduction(reduction);
  if (aligned["alignment"].text() != "equal_length_input_order" ||
      aligned["invocation"].text() != "two_inputs_and_output" ||
      !record_guard_facts(requirement["record_guard"]).seven_bit)
    throw Unsupported("Grouping needs two length-aligned inputs and a guarded key stream");

  auto prefix_request = Json::object(), operations = Json::array();
  operations.push(requirement["preprocess"]);
  prefix_request.set("operations", operations);
  prefix_request.set("uncovered", requirement["uncovered"]);
  const auto prefix = plan_role(schema, available, preferred, prefix_request, role, mime, slot,
                                engine, {}, true, "strings");
  const auto bound = prefix["integration_ir"]["steps"];
  if (prefix["status"].text() != "complete" || bound.size() != 2 ||
      bound.at(0)["to"].text() != "strings" || bound.at(1)["from"].text() != "strings" ||
      bound.at(1)["to"].text() != "strings" || bound.at(1)["arguments_cpp"].size())
    throw Unsupported("Grouping needs a complete file-to-normalized-keys prefix");
  const auto reader = bound.at(0), preprocess = bound.at(1);
  const auto integer_source = "in:" + required_text(aligned, "input_type");
  const auto values = direct_file_connector(schema, available, integer_source, "integers");
  const auto writer = direct_file_connector(schema, available, "integers",
                                             "out:" + required_text(role, "output_type"));
  auto connector_step = [](const Json &binding) {
    auto step = Json::object();
    step.set("provider", binding["id"]);
    step.set("from", binding["from"]);
    step.set("to", binding["to"]);
    return step;
  };
  auto steps = Json::array(), companion = connector_step(values);
  companion.set("binding", values);
  companion.set("path_argument", Json::number(2));
  auto group = Json::object();
  group.set("implementation", Json::string("native_group_reduce"));
  group.set("from", Json::string("aligned_rows"));
  group.set("to", Json::string("integers"));
  group.set("contract", reduction);
  group.set("key_value", Json::string("transformed"));
  group.set("integer_values", Json::string("values"));
  group.set("alignment", aligned["alignment"]);
  steps.push(connector_step(reader));
  steps.push(connector_step(preprocess));
  steps.push(companion);
  steps.push(group);
  steps.push(connector_step(writer));

  auto headers = Json::array(), bricks = Json::array();
  std::set<std::string> header_names, component_names;
  for (const auto &binding : {reader, preprocess, values, writer}) {
    header_names.insert(required_text(binding, "header"));
    component_names.insert(required_text(binding, "brick"));
  }
  std::ostringstream src;
  src << "#pragma once\n#include \"provider_types.hpp\"\n#include <type_traits>\n"
      << record_guard_source << v5::group_reduce_runtime;
  for (const auto &header : header_names) {
    src << "#include \"" << header << "\"\n";
    headers.push(Json::string(header));
  }
  for (const auto &component : component_names) bricks.push(Json::string(component));
  const auto function = "component_" + std::to_string(slot);
  const auto integers = value_type(schema, "integers");
  const auto strings = value_type(schema, "strings");
  src << "inline " << integers << " sum_aligned_int64(const " << strings << "& keys, const "
      << integers << "& values) {\n"
      << R"cpp(    if (keys.size() != values.size())
      throw std::runtime_error("Aligned inputs have different lengths");
    typed_groups::Groups<std::string, typed_groups::ExactSignedSum> groups;
    for (std::size_t index = 0; index < keys.size(); ++index)
      groups.for_key(keys[index]).add(values[index]);
)cpp"
      << "    " << integers << " result;\n"
      << R"cpp(    result.reserve(groups.states.size());
    for (const auto &sum : groups.states) result.push_back(sum.int64_value());
    return result;
}
)cpp"
      << "inline " << integers << " " << function << "(const char* input_path, const char* values_path) {\n"
      << "    const auto input = " << provider_call(reader, "input_path", false, {}) << ");\n"
      << record_guard_call("input");
  emit_guarded_transform(src, preprocess, provider_call(preprocess, "input", false, {}));
  src << "    const auto values = " << provider_call(values, "values_path", false, {}) << ");\n"
      << "    return sum_aligned_int64(transformed, values);\n}\n"
      << "inline void write_" << function << "(const char* output_path, const " << integers << "& result) {\n"
      << "    " << provider_call(writer, "result", true, {}) << ");\n}\n";

  auto flow = Json::object(), plan = Json::object(), emitted = Json::object();
  flow.set("required", aligned);
  flow.set("reader", companion);
  flow.set("projection", group);
  plan.set("kind", Json::string(v5::aligned_group_sum));
  plan.set("prefix", prefix["plan"]);
  plan.set("steps", steps);
  plan.set("preprocess", steps.at(1));
  plan.set("aligned_values", flow);
  plan.set("record_guard", record_guard_flow(requirement["record_guard"], steps, false, "input"));
  emitted.set("function", Json::string(function));
  emitted.set("slot", Json::number(slot));
  emitted.set("source", Json::string(src.str()));
  emitted.set("bricks", bricks);
  emitted.set("headers", headers);
  emitted.set("typed_gaps", Json::array());
  emitted.set("uncovered", Json::array());
  emitted.set("status", Json::string("complete"));
  emitted.set("plan", plan);
  return emitted;
}
Json plan_native_lf_text(const Json &schema, const std::set<std::string> &available,
                         const std::set<std::string> &preferred, const Json &requirements,
                         const Json &role, const std::string &mime, std::size_t slot,
                         NativeEngine &engine) {
  fields_only(requirements, {"outcome", "parameters", "uncovered", "native_lf_output", "runtime"});
  if (role["output_type"].text() != "text/plain" ||
      requirements["native_lf_output"].text() != "printable_ascii_lf")
    throw Unsupported("Native LF output requires a printable ASCII sequence and text destination");
  auto prefix = requirements.clone();
  prefix.erase("native_lf_output");
  auto result = plan_role(schema, available, preferred, prefix, role, mime, slot, engine, {}, false, "strings");
  if (result["status"].text() != "complete") return result;
  const auto function = required_text(result, "function");
  std::ostringstream source;
  source << required_text(result, "source") << v5::ascii_text_runtime
         << "inline void " << function << "(const char* input_path, const char* output_path) {\n"
         << "    const auto records = " << function << "(input_path);\n"
         << R"cpp(    native_ascii_text::write_file(output_path, [&](std::ostream &sink) {
        for (const auto &record : records) {
            native_ascii_text::field(sink, record);
            sink.put('\n');
        }
    });
}
)cpp";
  auto plan = result["plan"];
  auto steps = plan["steps"];
  steps.push(Json::parse(R"({"implementation":"native_ascii_lf","from":"strings","to":"out:text/plain"})"));
  plan.set("kind", Json::string("native_lf_text"));
  plan.set("steps", steps);
  result.set("source", Json::string(source.str()));
  return result;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc == 3 && std::string_view(argv[1]) == "capture-catalog") {
    std::cout << capture_catalog(argv[2]).dump() << '\n';
    return 0;
  }
  const bool integration_ir = argc > 1 &&
                              std::string_view(argv[1]) == "--integration-ir";
  if (integration_ir) {
    ++argv;
    --argc;
  }
  if (argc == 3 && std::string_view(argv[1]) == "source-words") {
    const auto request = read_file(argv[2]);
    std::cout << SourceWords(request).table().dump() << '\n';
    return 0;
  }
  if (argc == 5 && std::string_view(argv[1]) == "check-projection") {
    std::cout << check_projection(load(argv[2]), load(argv[3]), load(argv[4])).dump() << '\n';
    return 0;
  }
  if (argc < 9 || argc > 11)
    throw std::runtime_error(
        "Usage: brick-provider-plan [--integration-ir] ROOT WORKER CONTRACTS COMPONENTS PICKS "
        "SPEC ROUTE REQUIREMENTS [RUNTIME [ENGLISH_REQUEST]]");
  NativeEngine engine(argv[1], argv[2]);
  auto schema = load(argv[3]), components = load(argv[4]),
       selected = load(argv[5]);
  auto spec = load(argv[6]), route = load(argv[7]), requests = load(argv[8]);
  auto runtime = argc >= 10 ? load(argv[9]) : Json::object();
  auto request = argc == 11 ? read_file(argv[10]) : std::string{};
  std::set<std::string> available, preferred;
  for (auto c : components.items())
    available.insert(required_text(c, "id"));
  for (auto c : selected.items())
    preferred.insert(required_text(c, "id"));
  auto result = Json::object(), providers = Json::array(),
       gaps = Json::object();
  auto issues = Json::object(), clarifications = Json::object(), goal_gaps = Json::object();
  auto roles = spec["roles"];
  for (std::size_t i = 0; i < roles.size(); ++i) {
    auto role = roles.at(i), row = route["rows"].at(i);
    auto id = required_text(role, "id");
    if (row["role"].text() != id)
      throw std::runtime_error("Route and role IDs differ");
    if (row["bound"].flag())
      continue;
    try {
      if (role["multiple"].flag() || role["content"].text() != "whole")
        throw Unsupported("Unsupported output shape");
      auto claims = requests[id]["runtime"];
      if (!claims.null() && !claims.is_array())
        throw Unsupported("Invalid runtime requirements");
      auto requirement = requests[id];
      auto residual = requirement["uncovered"];
      if (requirement.is_object() && residual.null()) {
        residual = Json::array();
        residual.push(Json::string("Interpreter did not explicitly account for "
                                   "additional constraints"));
      }
      auto recognized = Json::array();
      for (auto claim : claims.items()) {
        if (!claim.is_string() || claim.text().empty())
          throw Unsupported("Invalid runtime guarantee");
        if (runtime.contains(claim.text()))
          recognized.push(claim);
        else if (residual.is_array())
          residual.push(
              Json::string("Unverified runtime guarantee: " + claim.text()));
      }
      requirement.set("uncovered", residual);
      if (requirement.contains("record_guard") && requirement["record_guard"].null())
        throw Unsupported("Expected an explicit runtime record guard");
      if (integration_ir && (requirement.contains("record_guard") || requirement.contains("native_lf_output")))
        throw Unsupported("The integration IR does not carry a runtime record guard or native LF writer");
      const auto mime = required_text(spec, "input_type");
      auto provider = requirement.contains("native_lf_output")
          ? plan_native_lf_text(schema, available, preferred, requirement, role, mime, i, engine)
          : requirement.contains(v5::group_reduce)
          ? plan_aligned_group(schema, available, preferred, requirement, role, mime, i, engine)
          : requirement.contains("ordered_results") || requirement.contains("per_record_result")
          ? plan_record_results(schema, available, preferred, requirement, role, mime, i, engine)
          : plan_role(schema, available, preferred, requirement, role, mime, i, engine, request,
                      integration_ir);
      provider.set("runtime", recognized);
      providers.push(provider);
    } catch (const Ambiguous &e) {
      if (!requests[id].contains("goal")) throw;
      clarifications.set(id, Json::string(e.what()));
    } catch (const GoalGap &e) {
      goal_gaps.set(id, Json::string(e.what()));
      gaps.set(id, Json::string(e.what()));
    } catch (const InvalidParameter &e) {
      issues.set(id, Json::string(e.what()));
      gaps.set(id, Json::string(e.what()));
    } catch (const Unsupported &e) {
      gaps.set(id, Json::string(e.what()));
      if (requests[id].contains("goal")) goal_gaps.set(id, Json::string(e.what()));
    }
  }
  if (issues.size())
    result.set("interpretation_errors", issues);
  if (clarifications.size()) result.set("clarifications", clarifications);
  if (goal_gaps.size()) result.set("unresolved_goals", goal_gaps);
  result.set("providers", providers);
  result.set("gaps", gaps);
  std::cout << result.dump() << '\n';
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

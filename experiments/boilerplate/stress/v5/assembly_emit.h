#pragma once
#include "../../integrated/provider_text_argument.h"
#include "measurement_values.hpp"
#include "transfer_support.h"
#include <algorithm>
#include <sstream>

namespace v5 {
namespace generated = unllm::generated;

struct AssemblyStep {
  std::string binding, owner, header, callable, from, to, input, result;
  bool destination_first;
  Json configuration;
};

struct ConfigurationAdmission {
  Json contract, values;
  std::string contract_sha256, goal_parameters;
};

enum class BoundParameterPolicy { allow_annotations, exact_fields };

inline Json bind_configuration(const Json &row, const AssemblyStep &step,
                               const ConfigurationAdmission &admitted,
                               BoundParameterPolicy fields) {
  const auto &contract = admitted.contract;
  const auto interface = contract["interface"];
  check(interface["callable"].text() == step.callable &&
            interface["structural_input"].text() == step.from &&
            interface["structural_output"].text() == step.to &&
            contract["source"]["header"].text() == "headers/" + step.header &&
            row["effect"].text() == step.binding,
        "Configured call does not match the admitted provider interface");

  const auto schema = interface["parameters"];
  const auto args = row["bound_parameters"], cpp = row["arguments_cpp"],
             names = row["args"];
  check(schema.is_object() && admitted.values.is_object() && args.is_array() &&
            cpp.is_array() && names.is_array() && args.size() &&
            args.size() == schema.size() &&
            args.size() == admitted.values.size() &&
            args.size() == cpp.size() && args.size() == names.size(),
        "Configured call has incomplete or extra parameter bindings");
  std::vector<std::string> seen;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto item = args.at(i);
    if (fields == BoundParameterPolicy::exact_fields)
      fields_only(item, {"name", "schema", "value"});
    const auto name = required_text(item, "name");
    const auto value = item["value"];
    check(names.at(i).text() == name &&
              std::find(seen.begin(), seen.end(), name) == seen.end() &&
              schema[name].text() == "text" &&
              item["schema"].text() == "text" && value.is_string() &&
              admitted.values[name].is_string() &&
              admitted.values[name].text() == value.text(),
          "Configured argument disagrees with the admitted value or type: " +
              name);
    check(cpp.at(i).text() == provider_text_argument(value.text()),
          "Legacy expression disagrees with typed configuration: " + name);
    seen.push_back(name);
  }
  auto provenance = Json::object();
  provenance.set("arguments", args);
  provenance.set("provider", row["provider"]);
  provenance.set("contract_sha256", Json::string(admitted.contract_sha256));
  provenance.set("implementation_sha256",
                 contract["source"]["implementation_sha256"]);
  provenance.set("goal_parameters", Json::string(admitted.goal_parameters));
  return provenance;
}

struct MeasurementType {
  generated::MeasurementRole role;
  generated::MeasurementUnit unit;
  bool operator==(const MeasurementType &) const = default;

  std::string cpp() const {
    using namespace generated;
    const auto role_name = role == MeasurementRole::record_byte_length
                               ? "record_byte_length"
                               : "record_xxh32_seed_zero";
    const auto unit_name =
        unit == MeasurementUnit::byte ? "byte" : "not_applicable";
    return std::string("unllm::generated::Measurements<") +
           "unllm::generated::MeasurementRole::" + role_name +
           ", unllm::generated::MeasurementUnit::" + unit_name + ">";
  }
};

struct MeasurementEdge {
  MeasurementType produced, required;
};

inline std::vector<AssemblyStep> assembly_steps(
    const Json &ir, const ConfigurationAdmission *admitted = nullptr,
    BoundParameterPolicy fields = BoundParameterPolicy::allow_annotations) {
  check(ir["version"].integer() == 1 && ir["steps"].is_array() &&
            ir["steps"].size() >= 2 && ir["steps"].size() <= 8,
        "Unsupported multi-file integration IR");
  std::vector<AssemblyStep> steps;
  auto port = required_text(ir, "input");
  check(port.starts_with("in:"), "Expected an external source");
  std::string type = "const char*";
  bool configured = false;
  for (auto row : ir["steps"].items()) {
    AssemblyStep step{
        required_text(row, "id"),        required_text(row, "brick"),
        required_text(row, "header"),    required_text(row, "call"),
        required_text(row, "from"),      required_text(row, "to"),
        required_text(row, "input_cpp"), required_text(row, "result_cpp"),
        row["destination_first"].flag(), {}};
    if (admitted &&
        admitted->contract["capability_id"].text() == step.binding &&
        admitted->contract["provider_id"].text() == step.owner) {
      check(!configured, "Configuration goal matched more than one call");
      step.configuration = bind_configuration(row, step, *admitted, fields);
      configured = true;
    } else {
      check(row["arguments_cpp"].is_array() && !row["arguments_cpp"].size() &&
                !row.contains("bound_parameters") && !row["args"].size(),
            "Parameterized calls need an admitted integration lowering");
    }
    check(step.from == port && step.input == type, "Integration port mismatch");
    check(step.binding.find_first_not_of(
              "abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos,
          "Invalid assembly binding identity");
    port = step.to;
    type = step.result;
    steps.push_back(std::move(step));
  }
  check(configured == bool(admitted),
        "Configured provider is missing from the plan");
  check(port == required_text(ir, "output") && port.starts_with("out:") &&
            type == "void",
        "Expected an external sink");
  for (std::size_t i = 0; i + 1 < steps.size(); ++i) {
    check(!steps[i].to.starts_with("out:") && steps[i].result != "void",
          "Unexpected intermediate sink");
    if (steps[i].to == "decoded_bytes")
      check(i + 1 < steps.size() - 1 &&
                steps[i + 1].binding == "decoded_text" &&
                steps[i + 1].to == "strings" &&
                steps[i].result == "brick_data::ByteFile",
            "File owner requires a reviewed eager consumer");
  }
  return steps;
}

inline std::string step_signature(const AssemblyStep &step, std::size_t index,
                                  bool first, bool sink) {
  const auto parameter =
      first ? step.input + " input" : "const " + step.input + "& input";
  return step.result + " h3_step_" + std::to_string(index) + "(" + parameter +
         (sink ? ", const char* output)" : ")");
}

inline std::string assembly_main(const std::vector<AssemblyStep> &steps,
                                 bool drop_owner, bool unhandled,
                                 int *sink_call_line = nullptr) {
  std::ostringstream out;
  out << "#include \"steps.hpp\"\n"
         "#include <QTemporaryFile>\n#include <filesystem>\n"
         "#include <iostream>\n#include <stdexcept>\n\n"
         "int main(int argc, char** argv) {\n"
         "  if (argc != 3) return 2;\n"
         "  const char* operation = \"input\";\n"
         "  try {\n";
  for (std::size_t i = 0; i + 1 < steps.size(); ++i) {
    const auto &step = steps[i];
    const auto argument = i ? "value_" + std::to_string(i) : "argv[1]";
    if (step.to == "decoded_bytes") {
      const auto file = "value_" + std::to_string(i + 1);
      out << "    const auto value_" << i + 2 << " = [&] {\n"
          << "      operation = \"" << step.binding << "\";\n"
          << "      auto " << file << " = h3_step_" << i << "(" << argument
          << ");\n"
          << "      operation = \"" << steps[i + 1].binding << "\";\n";
      if (drop_owner) {
        out << "      auto borrowed = std::make_shared<const std::string>(*"
            << file << ");\n"
            << "      " << file << ".reset();\n";
      }
      out << "      return h3_step_" << i + 1 << "("
          << (drop_owner ? "borrowed" : file) << ");\n    }();\n";
      ++i;
    } else {
      out << "    operation = \"" << step.binding << "\";\n"
          << "    const auto value_" << i + 1 << " = h3_step_" << i << "("
          << argument << ");\n";
    }
  }
  out << "    operation = \"" << steps.back().binding
      << "\";\n"
         "    const std::filesystem::path destination(argv[2]);\n"
         "    const auto pattern = destination.parent_path() / "
         "\".unllm-XXXXXX\";\n"
         "    QTemporaryFile "
         "staged(QString::fromStdString(pattern.string()));\n"
         "    if (!staged.open()) throw std::runtime_error(\"Cannot stage "
         "output\");\n"
         "    const auto path = staged.fileName().toStdString();\n"
         "    staged.close();\n";
  if (sink_call_line) {
    const auto prefix = out.str();
    *sink_call_line = 1 + std::count(prefix.begin(), prefix.end(), '\n');
  }
  out << "    h3_step_" << steps.size() - 1 << "(value_" << steps.size() - 1
      << ", path.c_str());\n"
         "    operation = \"publish\";\n"
         "    std::filesystem::rename(path, destination);\n"
         "    return 0;\n"
         "  } catch (const std::exception& error) {\n";
  if (unhandled)
    out << "    throw;\n";
  else
    out << "    std::cerr << \"h3: \" << operation << \": \" << error.what() "
           "<< '\\n';\n"
           "    return 1;\n";
  out << "  }\n}\n";
  return out.str();
}

inline Json emit_assembly(const fs::path &dir, std::vector<AssemblyStep> steps,
                          const MeasurementEdge *measurement = nullptr,
                          int *sink_call_line = nullptr) {
  std::ostringstream header;
  header << "#pragma once\n#include \"provider_types.hpp\"\n";
  if (measurement) {
    check(steps.size() >= 2,
          "Measurement lowering requires a producer and sink");
    auto &producer = steps[steps.size() - 2], &sink = steps.back();
    check(producer.from == "strings" && producer.to == "integers" &&
              producer.result == "std::vector<std::int64_t>" &&
              sink.from == "integers" && sink.input == producer.result &&
              sink.binding == "write_numbers" && sink.result == "void",
          "No semantic adapter lowering for these structural ports");
    producer.result = measurement->produced.cpp();
    sink.input = measurement->required.cpp();
    header << "#include \"measurement_values.hpp\"\n";
  }
  header << '\n';
  auto sources = Json::array();
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const auto &step = steps[i];
    const bool sink = i + 1 == steps.size();
    const bool wrap = measurement && i + 2 == steps.size();
    const auto signature = step_signature(step, i, !i, sink);
    header << signature << ";\n";
    std::ostringstream unit;
    unit << "#include \"steps.hpp\"\n#include \"" << step.header << "\"\n\n"
         << signature << " {\n";
    const auto configured = step.configuration.is_object();
    int call_line = 0;
    if (configured) {
      const auto prefix = unit.str();
      call_line = 1 + std::count(prefix.begin(), prefix.end(), '\n');
    }
    unit << "  " << (sink ? "" : "return ");
    if (wrap)
      unit << step.result << '{';
    unit << step.callable << "(";
    if (sink && step.destination_first)
      unit << "output, ";
    unit << (measurement && sink ? "input.values()" : "input");
    for (auto argument : step.configuration["arguments"].items())
      unit << ", " << provider_text_argument(argument["value"].text());
    if (sink && !step.destination_first)
      unit << ", output";
    unit << (wrap ? ")};\n}\n" : ");\n}\n");
    const auto filename = "step_" + std::to_string(i) + ".cpp";
    save(dir / filename, unit.str());
    auto entry = Json::object();
    entry.set("file", Json::string(filename));
    entry.set("sha256", Json::string(sha256(unit.str())));
    entry.set("binding", Json::string(step.binding));
    entry.set("component", Json::string(step.owner));
    entry.set("from", Json::string(step.from));
    entry.set("to", Json::string(step.to));
    entry.set("construct",
              Json::string(configured            ? "configured_provider_call"
                           : wrap                ? "bind_measurement"
                           : measurement && sink ? "serialize_measurement"
                                                 : "typed_provider_call"));
    if (configured) {
      auto map = step.configuration.clone();
      map.set("line", Json::number(call_line));
      entry.set("configuration", map);
    }
    sources.push(entry);
  }
  save(dir / "steps.hpp", header.str());
  save(dir / "app.cpp", assembly_main(steps, false, false, sink_call_line));
  return sources;
}
} // namespace v5

#pragma once
#include "dependency_search.h"
namespace v5::dependency_fixture {
inline const fs::path fixtures =
    fs::path(UNLLM_SOURCE_DIR) /
    "experiments/boilerplate/stress/v5/dependency_fixtures";
inline const std::string fixture_header_names[] = {
    "pcre_records.hpp", "pcre8.hpp", "pcre16.hpp", "glib_records.hpp",
    "ascii_io.hpp"};

inline Json initialize_bundle(const fs::path &reference, const fs::path &bundle,
                              const Json &catalog) {
  fs::create_directories(bundle / "providers");
  fs::create_directory(bundle / "headers");
  for (const auto &entry : fs::directory_iterator(reference / "providers"))
    if (entry.path().filename() != "contracts.json")
      fs::create_symlink(entry.path(),
                         bundle / "providers" / entry.path().filename());
  for (const auto &entry : fs::directory_iterator(reference / "headers"))
    fs::create_symlink(entry.path(),
                       bundle / "headers" / entry.path().filename());
  for (const auto &name : fixture_header_names)
    fs::copy_file(fixtures / name, bundle / "headers" / name);
  auto schema = Json::parse(read_file(reference / "providers/contracts.json"));
  auto effects = schema["outcomes"];
  auto components = Json::parse(read_file(reference / "components.json"));
  auto adapters = Json::array();
  for (auto row : schema["providers"].items()) {
    const auto id = row["id"].text();
    if (id == "read_lines" || id == "write_lines") {
      row.set("brick", Json::string("fixture_ascii_io"));
      row.set("header", Json::string("ascii_io.hpp"));
      row.set("call",
              Json::string(id == "read_lines" ? "dependency_trial::read"
                                              : "dependency_trial::write"));
    }
    adapters.push(row);
  }
  components.push(Json::parse(R"({"id":"fixture_ascii_io","packages":[]})"));
  schema.set("providers", adapters);
  auto bindings = Json::object();
  for (auto row : catalog.items()) {
    auto id = required_text(row, "id"), effect = required_text(row, "effect");
    auto usage = Json::object();
    usage.set("parameters", Json::object());
    effects.set(effect, usage);
    auto component = Json::object();
    component.set("id", Json::string(id));
    component.set("packages",
                  strings_json(Args{required_text(row, "package")}));
    components.push(component);
    auto binding =
        Json::parse(R"({"from":"strings","to":"strings","args":[]})");
    binding.set("id", Json::string(id));
    binding.set("brick", Json::string(id));
    binding.set("effect", Json::string(effect));
    binding.set("call", Json::string("dependency_trial::" + id));
    binding.set("header", row["header"]);
    bindings.set(id, binding);
  }
  schema.set("outcomes", effects);
  save(bundle / "providers/contracts.json", canonical(schema));
  save(bundle / "components.json", canonical(components));
  return bindings;
}

inline Json emit_path(const fs::path &bundle, const fs::path &bin,
                      const fs::path &dir, const Json &bindings,
                      const Args &path, bool integration = false) {
  auto rows = Json::array(), operations = Json::array();
  for (const auto &id : path) {
    const auto binding = bindings[id];
    check(binding.is_object(), "Missing selected binding");
    rows.push(binding);
    auto op = Json::object();
    op.set("outcome", binding["effect"]);
    op.set("parameters", Json::object());
    operations.push(op);
  }
  auto goal = Json::object();
  goal.set("operations", operations);
  goal.set("uncovered", Json::array());
  auto result = emit_requirements(bundle, bin, dir, "text/plain", "text/plain",
                                  goal, rows, {}, {}, integration);
  const auto plan = result["providers"].at(0);
  const auto steps = plan["plan"]["steps"].items();
  check(plan["plan"]["status"].text() == "complete" &&
            steps.size() == path.size() + 2,
        "Native emitter did not complete the dependency plan: " +
            result.dump());
  check(steps.front()["provider"].text() == "read_lines" &&
            steps.back()["provider"].text() == "write_lines",
        "Unexpected file adapters");
  for (std::size_t i = 0; i < path.size(); ++i) {
    const auto name =
        path.size() == 1 ? path[i] : "op_" + std::to_string(i) + "_" + path[i];
    check(steps.at(i + 1)["provider"].text() == name,
          "Native emitter changed provider");
  }
  return plan;
}

inline std::string ascii_oracle(std::string record, const Args &effects) {
  for (const auto &effect : effects) {
    check(effect == "extract_digits" || effect == "extract_triple",
          "Unknown test operation");
    const std::size_t minimum = effect == "extract_triple" ? 3 : 1;
    std::string match;
    for (std::size_t start = 0; start < record.size();) {
      if (record[start] < '0' || record[start] > '9') {
        ++start;
        continue;
      }
      std::size_t end = start + 1;
      while (end < record.size() && record[end] >= '0' && record[end] <= '9')
        ++end;
      if (end - start >= minimum) {
        match = record.substr(start, minimum == 3 ? 3 : end - start);
        break;
      }
      start = end;
    }
    record = match;
  }
  return record + '\n';
}

inline Json verify(const fs::path &run_path, const Args &effects) {
  std::vector<Args> tests{
      {},
      {""},
      {"a12b123", "-006789", "N/A", "123", "12", ""},
      {"two 22, then 222222", "01a234", "ABC 42", "1a2a3", "x93y"},
      {" 9.999", "z999z777", "a", "a123", "a123", "  000  "}};
  Args all{""}, frontier{""};
  for (int length = 1; length <= 4; ++length) {
    Args next;
    for (const auto &prefix : frontier)
      for (char c : std::string_view("a-019"))
        next.push_back(prefix + c);
    all.insert(all.end(), next.begin(), next.end());
    frontier = std::move(next);
  }
  tests.push_back(std::move(all));
  auto receipts = Json::array();
  for (std::size_t i = 0; i < tests.size(); ++i) {
    std::string input, expected;
    for (const auto &record : tests[i]) {
      input += record + '\n';
      expected += ascii_oracle(record, effects);
    }
    auto dir = run_path / ("case-" + std::to_string(i));
    fs::create_directory(dir);
    save(dir / "expected", expected);
    auto actual = execute(run_path / "program", dir, input);
    check(actual == expected,
          "Emitted application failed the ASCII oracle in " + dir.string());
    auto receipt = Json::object();
    receipt.set("records", Json::number(tests[i].size()));
    receipt.set("input_sha256", Json::string(sha256(input)));
    receipt.set("output_sha256", Json::string(sha256(actual)));
    receipts.push(receipt);
  }
  return receipts;
}
} // namespace v5::dependency_fixture

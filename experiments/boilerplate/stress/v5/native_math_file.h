#pragma once

#include "qualified_binding_view.h"
#include "transactional_file_driver.h"
#include "unllm/reviewed_native_math.h"

#include <map>
#include <regex>

namespace v5 {
inline constexpr std::string_view native_math_scope =
    "finite normal binary64 values or zero; integer auxiliaries exact within +/-4096; "
    "RNE; numeric result only; errno, flags, nonfinite, underflow and other precisions outside projection";

inline void validate_native_math_goal(const Json &goal) {
  fields_only(goal, {"version", "operation", "manual_sha256", "arguments", "result", "wire"});
  check(goal["version"].text() == unllm::native_math_goal_version &&
            goal["wire"].text() == "binary64-hex-tuples/1" && goal["result"].text() == "double" &&
            std::regex_match(required_text(goal, "operation"), std::regex("[a-z][a-z0-9_]{0,63}")) &&
            std::regex_match(required_text(goal, "manual_sha256"), std::regex("[a-f0-9]{64}")),
        "Invalid reviewed native math goal");
  const auto arguments = goal["arguments"];
  check(arguments.is_array() && arguments.size() > 0 && arguments.size() <= 2,
        "Native math goal needs a bounded ordered signature");
  for (const auto &argument : arguments.items())
    check(argument.text() == "double", "The binary64 math wire needs numeric operands");
}

inline Json resolve_native_math_file(const fs::path &root, const std::string &pin, const Json &goal) {
  using binding_admission::object;
  validate_native_math_goal(goal);
  const binding_admission::Package package{root, pinned_json(root / "manifest.json", pin)};
  check(package.manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            package.manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Native math file construction needs a reviewed catalog");
  const auto inventory = package.json("qualified-bindings.json")["records"];
  check(inventory.is_array() && inventory.size() <= 2500, "Invalid qualified native math inventory");
  const auto contracts = package.json("contracts.json");
  std::map<std::string, Json> eligible_contracts;
  for (const auto &contract : contracts.items()) {
    const auto face = contract["interface"], claims = contract["claims"];
    if (face["semantic_input"].text() != "JSON array of bounded math call arguments" ||
        face["semantic_output"].text() != "ordered JSON array of native math results" ||
        claims["upstream_usage"]["detail"].text() != goal["operation"].text() ||
        claims["postconditions"]["status"].text() != "observed") continue;
    check(eligible_contracts.emplace(required_text(contract, "provider_id"), contract).second,
          "Repeated qualified native math contract");
  }
  auto considered = Json::array();
  std::vector<Json> hits;
  for (const auto &entry : inventory.items()) {
    const auto binding = entry["binding"], key = binding["key"];
    const auto found = eligible_contracts.find(key["component_id"].text());
    if (found == eligible_contracts.end()) continue;
    const auto manifest_path = required_text(entry, "manifest");
    check(entry["manifest_sha256"].text() == package.pin(manifest_path), "Crossed native math qualification manifest");
    const auto proof = package.json(manifest_path);
    const auto detached = fs::path(manifest_path).parent_path();
    const auto member = [&](const char *name) {
      const auto path = (detached / name).generic_string();
      check(proof["files"][name].text() == package.pin(path), "Crossed native math evidence");
      return package.json(path);
    };
    const auto candidate = member("scope.json")["candidate"], declaration = candidate["declaration"];
    const auto profile = candidate["profile"], manual = declaration["selected_manual"];
    const bool match = profile["id"].text() == "native-abi-batch" && profile["method"].text() == "math" &&
        profile["scope"].text() == native_math_scope &&
        declaration["symbol"].text() == goal["operation"].text() &&
        canonical(declaration["args"]) == canonical(goal["arguments"]) &&
        declaration["result"].text() == goal["result"].text() &&
        manual["block_sha256"].text() == goal["manual_sha256"].text() &&
        canonical(manual) == canonical(candidate["manual"]);
    considered.push(object({{"binding", binding["logical_id"]}, {"matches", Json::boolean(match)}}));
    if (!match) continue;
    const PinnedDatabase db(package.root / "contracts.sqlite", package.pin("contracts.sqlite"));
    const binding_admission::QualifiedBindingView qualified(package);
    const auto rows = package.json("bundle/providers/contracts.json")["providers"];
    const auto selected = qualified.select(db.get(), rows, required_text(key, "binding_id"),
                                           "in:application/json", "out:application/json", {"postconditions"});
    check(canonical(selected["record"]) == canonical(binding) &&
              canonical(member("contract.json")) == canonical(found->second) &&
              selected["raw"]["args"].is_array() && selected["raw"]["args"].size() == 0 &&
              candidate["operation"].text() == selected["raw"]["effect"].text() &&
              candidate["adapter_sha256"].text() == binding["header_sha256"].text(),
          "Native math qualification crosses the selected binding");
    const auto libraries = member("environment.json")["runtime"];
    auto runtime = Json::object();
    const auto runtime_id = required_text(candidate, "runtime_id");
    check(runtime_id == "libm.so.6", "This native math family requires the signed libm runtime");
    for (const auto &name : {runtime_id, std::string("libc.so.6")}) {
      const auto ref = libraries[name];
      const fs::path path = "/usr/lib/" + name;
      check(required_text(ref, "path") == path.string() &&
                binding_admission::file_pin(path) == required_text(ref, "sha256"),
            "Installed native math runtime differs from the reviewed pin: " + name);
      runtime.set(name, ref);
    }
    hits.push_back(object({{"qualified", binding}, {"raw", selected["raw"]}, {"runtime", runtime},
        {"declaration", declaration}, {"contract", found->second}}));
  }
  auto result = object({{"schema", Json::string("unllm.native-math-file-decision/1")},
      {"status", Json::string(hits.empty() ? "no_qualified_provider" : hits.size() == 1 ? "selected" : "ambiguous")},
      {"catalog_sha256", Json::string(pin)}, {"goal_sha256", Json::string(digest(goal))},
      {"considered", considered}, {"search_complete", Json::boolean(true)}, {"development_only", Json::boolean(false)}});
  if (hits.size() == 1) result.set("selected", hits.front());
  return result;
}

inline int build_native_math_file(const fs::path &root, const std::string &pin, const Json &goal,
                                  const fs::path &work, const fs::path &tools) {
  using binding_admission::object;
  check(fs::create_directory(work), "Native math construction needs a fresh directory");
  const auto decision = resolve_native_math_file(root, pin, goal);
  save(work / "decision.json", canonical(decision) + "\n");
  if (decision["status"].text() != "selected") return 2;
  verify_bundle(root, pin);
  const auto selected = decision["selected"], raw = selected["raw"];
  auto eligible = Json::array();
  eligible.push(raw);
  const auto plans = emit_requirements(root / "bundle", tools, work, "application/json", "application/json",
      object({{"outcome", raw["effect"]}, {"parameters", Json::object()}, {"uncovered", Json::array()}}),
      eligible, {}, {}, false, false)["providers"];
  check(plans.size() == 1 && plans.at(0)["status"].text() == "complete" &&
            plans.at(0)["plan"]["steps"].size() == 1 &&
            plans.at(0)["plan"]["steps"].at(0)["provider"].text() == raw["id"].text(),
        "Ordinary planner did not emit the signed native math binding");
  compile(root / "bundle", work, plans.at(0), transactional_file_driver, {"Qt6Core"}, {"-DUNLLM_REQUIRE_DISTINCT_IO"});
  const auto link = object({{"schema", Json::string("unllm.native-math-file-link/1")},
      {"catalog_sha256", Json::string(pin)}, {"binding", selected["qualified"]},
      {"runtime", selected["runtime"]},
      {"program_sha256", Json::string(binding_admission::file_pin(work / "program"))}});
  save(work / "runtime-link.json", canonical(link) + "\n");
  return 0;
}
} // namespace v5

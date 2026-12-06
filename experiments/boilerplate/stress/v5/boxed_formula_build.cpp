#include "boxed_formula_build.h"
#include "boxed_formula_transport.h"
#include "qualified_binding_view.h"
#include "transactional_file_driver.h"
#include <regex>

namespace v5 {
namespace {
using binding_admission::object;
using binding_admission::Package;
constexpr auto ports_in = "in:application/json", ports_out = "out:application/json";
constexpr auto transport = "bundle/headers/boxed_formula_transport.h";

void fields(const Json &value, std::initializer_list<const char *> expected) {
  check(value.is_object() && value.size() == expected.size(), "Unexpected boxed formula fields");
  for (const auto *name : expected) check(value.contains(name), "Missing boxed formula field " + std::string(name));
}

bool pin_text(const std::string &pin) {
  return pin.size() == 64 && pin.find_first_not_of("0123456789abcdef") == pin.npos;
}

Json text(const std::string &value) { return Json::string(value); }
bool same(const Json &left, const Json &right) { return canonical(left) == canonical(right); }

void validate_signature(const Json &sig) {
  fields(sig, {"parameters", "required", "result"});
  check(sig["required"].is_integer(), "Boxed formula required count must be an integer");
  (void)unllm::boxed_formula::parse_signature(QJsonDocument::fromJson(QByteArray::fromStdString(sig.dump())).object());
}

std::string replace_once(std::string code, const std::string &target, const std::string &value) {
  const auto offset = code.find(target);
  check(offset != std::string::npos, "Boxed formula driver integration point is missing");
  code.replace(offset, target.size(), value);
  return code;
}

void exact_transport(const Package &pkg) {
  const auto path = pkg.root / transport;
  check(!fs::exists(fs::symlink_status(pkg.root / "bundle/providers/boxed_formula_transport.h")) &&
        fs::canonical(path) == path && pkg.pin(transport) == V5_BOXED_FORMULA_TRANSPORT_SHA256 &&
        binding_admission::file_pin(path) == V5_BOXED_FORMULA_TRANSPORT_SHA256,
        "The packaged boxed formula transport differs from the builder ABI");
}

Json verified_selection(const Package &pkg, const Json &rows, const Json &match, bool development) {
  const auto id = required_text(match, "logical_id");
  check(pin_text(id) && pin_text(required_text(match, "binding_sha256")) &&
            pin_text(required_text(match, "contract_sha256")) &&
            std::regex_match(required_text(match, "standard_anchor"), std::regex("[A-Za-z0-9_.:-]{1,160}")),
        "Malformed boxed formula descriptor identity");
  if (development) {
    const auto raw = binding_admission::exact_row(rows, "id", required_text(match, "development_binding"));
    check(digest(raw) == match["binding_sha256"].text(), "Development formula crosses its exact binding");
    return object({{"raw", raw}, {"descriptor", match}});
  }
  const auto inventory = pkg.json("qualified-bindings.json")["records"];
  Json entry;
  for (const auto &row : inventory.items())
    if (row["binding"]["logical_id"].text() == id) {
      check(entry.null(), "Duplicate boxed formula logical identity");
      entry = row;
    }
  const auto binding = entry["binding"], key = binding["key"];
  check(!entry.null() && same(binding["binding_sha256"], match["binding_sha256"]) &&
            same(binding["contract_sha256"], match["contract_sha256"]),
        "Boxed formula descriptor crosses its qualified binding");
  const PinnedDatabase db(pkg.root / "contracts.sqlite", pkg.pin("contracts.sqlite"));
  const binding_admission::QualifiedBindingView qualified(pkg);
  const auto selected = qualified.select(db.get(), rows, required_text(key, "binding_id"), ports_in, ports_out, {"postconditions"});
  check(!selected.null() && same(selected["record"], binding), "Boxed formula binding lacks exact qualification");
  const auto prefix = fs::path(required_text(entry, "manifest")).parent_path();
  const auto candidate = pkg.json((prefix / "scope.json").string())["candidate"];
  const auto declared = candidate["boxed"];
  check(candidate["profile"]["id"].text() == boxed_profile &&
            same(candidate["adapter_sha256"], binding["header_sha256"]) &&
            same(candidate["operation"], selected["raw"]["effect"]),
        "Boxed formula scope crosses the selected invocation");
  for (const auto *field : {"operation", "signature", "standard_sha256", "standard_anchor"})
    check(same(declared[field], match[field]), "Boxed formula qualification disagrees on " + std::string(field));
  return object({{"raw", selected["raw"]}, {"descriptor", match}, {"qualified", binding}});
}
} // namespace

void validate_boxed_goal(const Json &goal) {
  fields(goal, {"version", "operation", "standard_sha256", "signature"});
  check(goal["version"].text() == boxed_goal_version &&
            std::regex_match(required_text(goal, "operation"), std::regex("[A-Z][A-Z0-9_.]{0,63}")) &&
            pin_text(required_text(goal, "standard_sha256")), "Use a versioned standard formula name and exact standard pin");
  validate_signature(goal["signature"]);
}

std::string boxed_formula_shape(const Json &signature) {
  validate_signature(signature);
  auto has = [&](std::string_view kind) {
    if (signature["result"].text() == kind) return true;
    for (const auto &parameter : signature["parameters"].items())
      if (parameter.text() == kind) return true;
    return false;
  };
  for (const auto &parameter : signature["parameters"].items())
    if (parameter.text().ends_with("_range")) return "range";
  return has("text") ? "text" : has("number") ? "number" : "logical_or_other";
}

bool boxed_formula_equal(const Json &left, const Json &right, double relative_tolerance) {
  if (left.is_number() && right.is_number()) {
    const auto a = left.real(), z = right.real();
    return std::isfinite(a) && std::isfinite(z) &&
           std::abs(static_cast<long double>(a) - z) <= relative_tolerance * std::max({1.0, std::abs(a), std::abs(z)});
  }
  if (left.type() != right.type() || left.size() != right.size()) return false;
  if (left.is_array()) {
    for (std::size_t i = 0; i < left.size(); ++i)
      if (!boxed_formula_equal(left.at(i), right.at(i), relative_tolerance)) return false;
    return true;
  }
  if (left.is_object()) {
    for (const auto &[name, item] : left.members())
      if (!right.contains(name) || !boxed_formula_equal(item, right[name], relative_tolerance)) return false;
    return true;
  }
  return same(left, right);
}

double boxed_formula_tolerance(const Json &integration) {
  if (integration.null()) return 0;
  const auto compare = integration["numeric_comparator"];
  check(integration["schema"].text() == "unllm.boxed-miner-consumer-integration/1" &&
            integration["transport_sha256"].text() == V5_BOXED_FORMULA_TRANSPORT_SHA256 &&
            compare["version"].text() == "relative_binary64/1" &&
            compare["scale"].text() == "max(1,abs(actual),abs(expected))" &&
            compare["threshold"].is_number() && compare["threshold"].real() == 1e-12,
        "Unsupported or crossed boxed runtime comparison profile");
  return compare["threshold"].real();
}

Args boxed_formula_runtime(const fs::path &root, const std::string &pin, const Json &integration) {
  if (integration.null()) return {};
  (void)boxed_formula_tolerance(integration);
  constexpr auto relative = "bundle/runtime/boxed-formulas";
  check(integration["runtime_relative_dir"].text() == relative &&
            integration["runtime_mount"].text() == "/opt/brick-boxed" &&
            integration["runtime_environment"].size() == 1 &&
            integration["runtime_environment"]["GSETTINGS_BACKEND"].text() == "memory", "Unsupported boxed runtime mount");
  const Package package{root, pinned_json(root / "manifest.json", pin)};
  const auto runtime = root / relative;
  check(fs::is_directory(runtime) && fs::canonical(runtime) == runtime, "Missing exact boxed runtime directory");
  std::set<std::string> members;
  for (const auto &path : fs::recursive_directory_iterator(runtime)) {
    const auto status = path.symlink_status();
    if (fs::is_directory(status)) continue;
    const auto member = path.path().lexically_relative(root).generic_string();
    check(fs::is_regular_file(status) && members.insert(member).second &&
              binding_admission::file_pin(path.path()) == package.pin(member),
          "Missing or crossed boxed runtime member: " + member);
  }
  for (const auto &[member, _] : package.manifest["files"].members())
    if (member.starts_with(std::string(relative) + "/"))
      check(members.contains(member), "Pinned boxed runtime member is absent: " + member);
  check(!members.empty(), "Boxed runtime closure is empty");
  return {"--ro-bind", runtime.string(), "/opt/brick-boxed", "--setenv", "GSETTINGS_BACKEND", "memory"};
}

Json resolve_boxed_formula(const fs::path &root, const std::string &pin, const Json &goal, bool development) {
  validate_boxed_goal(goal);
  const Package pkg{root, pinned_json(root / "manifest.json", pin)};
  const auto schema = pkg.manifest["schema"].text();
  check(development ? schema == "unllm.boxed-formula-development/1" :
                      schema == "unllm.staged-acquisition/1" && pkg.manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Catalog is outside this boxed formula build mode");
  auto result = object({{"schema", text("unllm.boxed-formula-decision/1")}, {"catalog_sha256", text(pin)},
                        {"goal_sha256", text(digest(goal))}, {"operation", goal["operation"]},
                        {"development_only", Json::boolean(development)}, {"search_complete", Json::boolean(true)},
                        {"status", text("no_qualified_provider")}, {"considered", Json::array()}});
  const auto spec = pkg.manifest["interfaces"]["boxed_formulas"];
  if (spec.null()) return result;
  check(spec["version"].text() == boxed_bindings_version && spec["records"].text() == "boxed-formulas.json",
        "Unsupported boxed formula projection");
  const auto records = pkg.json("boxed-formulas.json");
  check(records["schema"].text() == boxed_bindings_version && records["bindings"].is_array() &&
            records["bindings"].size() <= 2500, "Invalid boxed formula projection");
  Json match;
  auto considered = Json::array();
  std::set<std::string> seen;
  for (const auto &record : records["bindings"].items()) {
    const auto identity = required_text(record, "logical_id");
    check(seen.insert(identity).second, "Duplicate boxed formula projection identity");
    if (!same(record["operation"], goal["operation"])) continue;
    validate_signature(record["signature"]);
    const bool hit = same(record["signature"], goal["signature"]) &&
                     same(record["standard_sha256"], goal["standard_sha256"]);
    considered.push(object({{"logical_id", record["logical_id"]}, {"signature", record["signature"]},
                            {"standard_sha256", record["standard_sha256"]}, {"matches", Json::boolean(hit)}}));
    if (!hit) continue;
    if (!match.null()) {
      result.set("status", text("ambiguous"));
      result.set("considered", considered);
      return result;
    }
    match = record;
  }
  result.set("considered", considered);
  if (match.null()) return result;
  exact_transport(pkg);
  const auto rows = pkg.json("bundle/providers/contracts.json")["providers"];
  const auto selected = verified_selection(pkg, rows, match, development);
  check(selected["raw"]["from"].text() == ports_in && selected["raw"]["to"].text() == ports_out &&
            selected["raw"]["args"].is_array() && selected["raw"]["args"].size() == 0,
        "Boxed formula provider must take one complete JSON file with no hidden options");
  auto eligible = Json::array();
  eligible.push(selected["raw"]);
  result.set("eligible", eligible);
  result.set("selected", selected);
  result.set("status", text("selected"));
  return result;
}

std::string boxed_formula_driver(const Json &signature) {
  validate_signature(signature);
  auto code = replace_once(transactional_file_driver, "#include \"component.hpp\"",
                           "#include \"component.hpp\"\n#include \"boxed_formula_transport.h\"");
  return replace_once(std::move(code), "    component_0(arguments[1], temporary.c_str());",
      "    const auto signature = unllm::boxed_formula::parse_signature("
      "QJsonDocument::fromJson(R\"BOX(" + canonical(signature) + ")BOX\").object());\n"
      "    const auto rows = unllm::boxed_formula::read_input(arguments[1], signature);\n"
      "    component_0(arguments[1], temporary.c_str());\n"
      "    unllm::boxed_formula::validate_output(temporary.c_str(), rows, signature);");
}

int build_boxed_formula(const fs::path &root, const std::string &pin, const Json &goal,
                        const fs::path &work, const fs::path &tools, bool development) {
  check(fs::create_directory(work), "Boxed formula build needs a fresh directory");
  const auto decision = resolve_boxed_formula(root, pin, goal, development);
  save(work / "decision.json", canonical(decision) + "\n");
  if (decision["status"].text() != "selected") return 2;
  verify_bundle(root, pin);
  const auto raw = decision["selected"]["raw"];
  const auto emitted = emit_requirements(root / "bundle", tools, work, "application/json", "application/json",
      object({{"outcome", raw["effect"]}, {"parameters", Json::object()}, {"uncovered", Json::array()}}),
      decision["eligible"], {}, {}, false, false)["providers"];
  check(emitted.size() == 1, "Ordinary planner did not emit the boxed formula");
  const auto plan = emitted.at(0), steps = plan["plan"]["steps"];
  check(plan["status"].text() == "complete" && plan["uncovered"].is_array() && plan["uncovered"].size() == 0 &&
            steps.size() == 1 && same(steps.at(0)["provider"], raw["id"]),
        "Ordinary emitter selected a different boxed formula binding");
  compile(root / "bundle", work, plan, boxed_formula_driver(goal["signature"]), {"Qt6Core"}, {"-DUNLLM_REQUIRE_DISTINCT_IO"});
  return 0;
}
} // namespace v5

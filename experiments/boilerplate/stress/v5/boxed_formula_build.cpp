#include "boxed_formula_build.h"
#include "boxed_file_projection_source.h"
#include "boxed_formula_transport.h"
#include "qualified_binding_view.h"
#include "standard_program_validation_source.h"
#include "transactional_file_driver.h"
#include <regex>

namespace v5 {
namespace {
using binding_admission::object;
using binding_admission::Package;
constexpr auto ports_in = "in:application/json", ports_out = "out:application/json";
constexpr auto transport = "bundle/headers/boxed_formula_transport.h";
constexpr auto runtime_relative = "bundle/runtime/boxed-formulas";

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

Json projected_signature(const Json &projection, const Json &formula) {
  fields(projection, {"arguments"});
  const auto rules = projection["arguments"], parameters = formula["parameters"];
  check(formula["result"].text() == "text" && rules.is_array() &&
            rules.size() >= static_cast<std::size_t>(formula["required"].integer()) &&
            rules.size() <= parameters.size(),
        "Boxed file projection must supply the formula's declared arity and text result");
  auto inputs = Json::array();
  std::size_t position = 0;
  for (const auto &rule : rules.items()) {
    const auto kind = parameters.at(position++).text();
    if (rule.contains("constant")) {
      fields(rule, {"constant"});
      const auto constant = rule["constant"];
      const auto qt_value = QJsonDocument::fromJson(
          QByteArray::fromStdString("[" + canonical(constant) + "]")).array().at(0);
      check((kind == "number" || kind == "text") &&
                unllm::boxed_formula::scalar_matches(qt_value,
                    kind == "text" ? unllm::boxed_formula::Shape::text : unllm::boxed_formula::Shape::number),
            "Boxed projection constant differs from its formula parameter type");
      continue;
    }
    const bool tagged = rule.contains("vector_field");
    if (tagged) {
      fields(rule, {"argument", "vector_field"});
      check(std::regex_match(required_text(rule, "vector_field"), std::regex("[A-Za-z0-9_.:-]{1,96}")),
            "Invalid projected field tag");
    } else fields(rule, {"argument"});
    check(kind == "text" && rule["argument"].is_integer() &&
              rule["argument"].integer() == static_cast<std::int64_t>(inputs.size()),
          "Boxed text projection must consume each input in ascending order without gaps");
    auto slot = Json::array();
    slot.push(text(tagged ? "vector" : "text"));
    inputs.push(slot);
  }
  check(inputs.size() != 0, "Boxed file projection must consume input");
  return object({{"arguments", inputs}, {"required", Json::number(static_cast<std::int64_t>(inputs.size()))},
                 {"values", Json::parse(R"([["text"]])")}, {"nonzero_arguments", Json::array()}});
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
  auto result = object({{"raw", selected["raw"]}, {"descriptor", match}, {"qualified", binding}});
  if (declared.contains("operand_modes")) result.set("operand_modes", declared["operand_modes"]);
  return result;
}

Json stage_projected_runtime(const Package &package, const Json &selected, const fs::path &work) {
  const auto pins = boxed_runtime_pins(package);
  const auto logical = required_text(selected["qualified"], "logical_id");
  const auto inventory = package.json("qualified-bindings.json")["records"];
  for (const auto &member : inventory.items()) {
    if (member["binding"]["logical_id"].text() != logical) continue;
    const auto directory = fs::path(required_text(member, "manifest")).parent_path();
    const auto formula = package.json((directory / "scope.json").generic_string())["candidate"]["boxed"];
    const auto module = required_text(formula, "module");
    check(pin_text(required_text(formula, "module_sha256")) && same(pins[module], formula["module_sha256"]),
          "Boxed runtime does not contain the qualified formula module");
  }
  const auto base = package.root / runtime_relative;
  for (const auto &[name, pin] : pins.members()) {
    const fs::path relative(name);
    const auto path = base / relative;
    const auto copy = work / "runtime" / relative;
    fs::create_directories(copy.parent_path());
    fs::copy_file(path, copy);
    check(binding_admission::file_pin(copy) == pin.text(), "Staged boxed runtime member changed");
  }
  return pins;
}

std::string projected_driver(const Json &goal, const Json &wire, const Json &runtime) {
  const auto settings = object({{"wire_signature", wire}, {"formula_signature", goal["signature"]},
                                {"projection", goal["projection"]["arguments"]}, {"runtime_pins", runtime}});
  const auto encoded = QByteArray::fromStdString(canonical(settings)).toBase64().toStdString();
  auto code = replace_once(transactional_file_driver, "#include <unistd.h>",
                           std::string("#include <unistd.h>\n#include \"boxed_formula_transport.h\"\n") +
                               boxed_file_projection_source);
  code = replace_once(std::move(code), "int main(int count, char **arguments) {",
      R"cpp(int main(int count, char **arguments) {
  if (count == 2 && std::string_view(arguments[1]) == "--boxed-provider") {
    try {
      component_0("/work/arguments.json", "/work/result.json");
      return 0;
    } catch (...) {
      return 1;
    }
  }
)cpp");
  code = replace_once(std::move(code), "    component_0(arguments[1], temporary.c_str());",
      "    boxed_projection::invoke(arguments[1], temporary.c_str(), boxed_projection::parameters(\"" +
          encoded + "\"));");
  return replace_once(std::move(code), "  } catch (...) {\n    return 1;\n  }\n}",
      R"cpp(  } catch (const std::exception &error) {
    std::fprintf(stderr, "Projected boxed file: %s\n", error.what());
    return 1;
  }
})cpp");
}
} // namespace

Json boxed_runtime_pins(const Package &package) {
  exact_transport(package);
  const auto runtime = package.json(std::string(runtime_relative) + "/runtime.json");
  const auto pins = runtime["files"];
  check(runtime["schema"].text() == "unllm.boxed-runtime/1" &&
            pins.is_object() && pins.size() > 0 && pins.size() <= 128,
        "Missing bounded boxed runtime inventory");
  for (const auto &[name, pin] : pins.members()) {
    const fs::path relative(name);
    const auto path = package.root / runtime_relative / relative;
    check(!relative.empty() && !relative.is_absolute() && relative.lexically_normal() == relative &&
              !relative.generic_string().starts_with("..") && pin_text(pin.text()),
          "Invalid boxed runtime member");
    check(fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path &&
              fs::file_size(path) <= 8 * 1024 * 1024 &&
              package.pin(std::string(runtime_relative) + "/" + name) == pin.text() &&
              binding_admission::file_pin(path) == pin.text(), "Boxed runtime member differs from the pinned bundle");
  }
  return pins;
}

Json verify_boxed_terminal_scope(const Json &descriptor, const Json &candidate, const Json &binding) {
  const auto boxed = candidate["boxed"], declaration = candidate["declaration"];
  const auto reference = declaration["independent_reference"], standard = reference["standard"];
  validate_signature(descriptor["signature"]);
  check(candidate["profile"]["id"].text() == boxed_profile && candidate["profile"]["from"].text() == "application/json" &&
            binding["key"]["from"].text() == ports_in && binding["key"]["to"].text() == ports_out,
        "Boxed terminal uses a different transport");
  for (const auto *field : {"logical_id", "binding_sha256", "contract_sha256"})
    check(same(descriptor[field], binding[field]), "Boxed descriptor crosses the exact terminal binding");
  for (const auto *field : {"operation", "signature", "standard_sha256", "standard_anchor"})
    check(same(descriptor[field], boxed[field]), "Boxed terminal scope crosses " + std::string(field));
  const auto registration = reference["registration"];
  check(!required_text(registration, "member").empty() && pin_text(required_text(registration, "sha256")) &&
            registration["line"].integer(0) > 0 &&
            !required_text(reference, "callback").empty() && same(reference["callback"], declaration["symbol"]) &&
            same(reference["registered_name"], boxed["registered_name"]) &&
            same(reference["descriptor_symbol"], boxed["descriptor"]) &&
            same(reference["argument_abi"], boxed["argument_abi"]) &&
            same(standard["operation"], descriptor["operation"]) &&
            same(standard["sha256"], descriptor["standard_sha256"]) &&
            same(standard["section"], descriptor["standard_anchor"]),
        "Boxed terminal disagrees with its signed registration or standard anchor");
  const auto abi = required_text(boxed, "argument_abi");
  const auto modes = boxed["operand_modes"];
  const auto parameters = descriptor["signature"]["parameters"];
  const auto required = descriptor["signature"]["required"];
  const auto optional = abi.find('|');
  check(static_cast<std::int64_t>(optional == abi.npos ? abi.size() : optional) == required.integer(-1) &&
            abi.size() - (optional != abi.npos) == parameters.size(),
        "Signed boxed ABI differs from the ordered signature");
  if (abi.find('r') != abi.npos || !modes.null()) {
    check(modes.is_array() && modes.size() == parameters.size() &&
              (!descriptor.contains("operand_modes") || same(modes, descriptor["operand_modes"])),
          "Boxed terminal lacks signed operand modes");
    std::size_t position = 0;
    for (const auto code : abi) {
      if (code == '|') continue;
      const auto mode = modes.at(position).text();
      const auto range = parameters.at(position).text().ends_with("_range");
      check(code == 'r' ? range && mode == "absolute_worksheet_rectangle"
                       : code == 'A' ? range && mode == "literal_array" : !range && mode == "scalar",
            "Boxed terminal crosses a signed operand mode");
      ++position;
    }
    if (abi.find('r') != abi.npos) {
      const auto witness = reference["typed_role_witness"], roles = witness["parameter_roles"];
      check(witness["schema"].text() == "unllm.boxed-role-witness/1" &&
                witness["route"].text() == "worksheet_roles" && roles.is_array() && roles.size() == modes.size(),
            "Boxed terminal lacks the signed worksheet roles");
      for (std::size_t i=0;i<modes.size();++i) {
        const auto kind = roles.at(i)["kind"].text();
        const bool rectangle = kind=="range" || kind=="database" || kind=="criteria_table";
        check((rectangle && modes.at(i).text()=="absolute_worksheet_rectangle") ||
                  ((kind=="field" || kind=="criterion") && modes.at(i).text()=="scalar"),
              "Boxed terminal crosses a signed worksheet role");
      }
    }
  } else {
    check(!descriptor.contains("operand_modes"), "Boxed descriptor invents an operand mode");
  }
  return object({{"registration", registration}, {"standard", standard}, {"argument_abi", boxed["argument_abi"]},
      {"operand_modes", modes}, {"parameter_roles", reference["typed_role_witness"]["parameter_roles"]},
      {"module", boxed["module"]}, {"module_sha256", boxed["module_sha256"]}});
}

void validate_boxed_goal(const Json &goal) {
  check(goal.is_object() && goal.contains("signature") &&
            goal.size() == 4 + static_cast<unsigned>(goal.contains("projection")) +
                goal.contains("standard_anchor") + goal.contains("operand_modes"),
        "Unexpected boxed formula fields");
  check(goal["version"].text() == boxed_goal_version &&
            std::regex_match(required_text(goal, "operation"), std::regex("[A-Z][A-Z0-9_.]{0,63}")) &&
            pin_text(required_text(goal, "standard_sha256")), "Use a versioned standard formula name and exact standard pin");
  validate_signature(goal["signature"]);
  if (goal.contains("projection")) (void)projected_signature(goal["projection"], goal["signature"]);
  if (goal.contains("standard_anchor"))
    check(std::regex_match(required_text(goal, "standard_anchor"), std::regex("[A-Za-z0-9_.:-]{1,160}")),
          "Invalid boxed standard anchor");
  if (goal.contains("operand_modes"))
    check(goal["operand_modes"].is_array() && goal["operand_modes"].size() == goal["signature"]["parameters"].size(),
          "Invalid boxed operand mode count");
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
  check(!development || !goal.contains("projection"), "Projected boxed files require an ordinary qualified binding");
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
                     (!goal.contains("standard_anchor") || same(record["standard_anchor"], goal["standard_anchor"])) &&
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
  if (goal.contains("operand_modes"))
    check(same(goal["operand_modes"], selected["operand_modes"]), "Boxed goal crosses the signed operand modes");
  check(selected["raw"]["from"].text() == ports_in && selected["raw"]["to"].text() == ports_out &&
            selected["raw"]["args"].is_array() && selected["raw"]["args"].size() == 0,
        "Boxed formula provider must take one complete JSON file with no hidden options");
  auto eligible = Json::array();
  eligible.push(selected["raw"]);
  result.set("eligible", eligible);
  result.set("selected", selected);
  if (goal.contains("projection"))
    result.set("wire_signature", projected_signature(goal["projection"], goal["signature"]));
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
  if (!goal.contains("projection")) {
    const auto runtime = development ? Json{} :
        stage_projected_runtime(Package{root, pinned_json(root / "manifest.json", pin)}, decision["selected"], work);
    compile(root / "bundle", work, plan, boxed_formula_driver(goal["signature"]), {"Qt6Core"}, {"-DUNLLM_REQUIRE_DISTINCT_IO"});
    if (!development) {
      const auto link = object({{"schema", text("unllm.boxed-file-link/1")}, {"catalog_sha256", text(pin)},
          {"binding", raw["id"]}, {"logical_id", decision["selected"]["qualified"]["logical_id"]},
          {"runtime", object({{"files", runtime}})}, {"program_sha256", text(binding_admission::file_pin(work / "program"))}});
      save(work / "runtime-link.json", canonical(link) + "\n");
    }
    return 0;
  }
  const Package package{root, pinned_json(root / "manifest.json", pin)};
  const auto runtime = stage_projected_runtime(package, decision["selected"], work);
  save(work / "standard_program_validation.h", standard_program_validation_source);
  compile(root / "bundle", work, plan, projected_driver(goal, decision["wire_signature"], runtime),
          {"Qt6Core"}, {"-DUNLLM_REQUIRE_DISTINCT_IO"});
  const auto link = object({{"schema", text("unllm.boxed-projection-link/1")}, {"catalog_sha256", text(pin)},
      {"binding", raw["id"]}, {"logical_id", decision["selected"]["qualified"]["logical_id"]},
      {"runtime", runtime}, {"program_sha256", text(binding_admission::file_pin(work / "program"))}});
  save(work / "runtime-link.json", canonical(link) + "\n");
  return 0;
}
} // namespace v5

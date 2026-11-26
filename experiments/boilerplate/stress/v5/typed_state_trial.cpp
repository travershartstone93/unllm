#include "assembly_build.h"
#include "package_record.h"
#include <iostream>
#include <map>
#include <set>

namespace {
using namespace v5;
const fs::path root = UNLLM_SOURCE_DIR;
const auto v5_source = root / "experiments/boilerplate/stress/v5";
const auto domain = v5_source / "structured_state";
constexpr const char *parent_pin =
    "e6b9040ab171c65862449a70d4e81ba2cd9dc5dc0a3a2d361faf95e071db6f6e";

std::string identifier(std::string result, const char *key) {
  constexpr std::string_view letters =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  check(!result.empty() && result.size() <= 64 &&
            letters.find(result.front()) != letters.npos &&
            result.find_first_not_of(std::string(letters) + "0123456789_") ==
                result.npos,
        std::string("Invalid binding identifier: ") + key);
  return result;
}

std::string name(const Json &value, const char *key) {
  return identifier(required_text(value, key), key);
}

struct Source {
  std::string header, driver, provider_pin;
  bool check_shapes = false, command_stream = false;
  std::map<std::string, std::string> dependencies;
  std::set<std::string> obligations;
};

Source lower(const Json &plan, std::string_view shape_assertions = {},
             std::string provider_pin = {}, const Json &protocol = {}) {
  fields_only(plan, {"header", "owner", "events"});
  Source source;
  source.header = name(plan, "header") + ".hpp";
  source.provider_pin = std::move(provider_pin);
  source.check_shapes = !shape_assertions.empty();
  source.command_stream = !protocol.null();
  std::ostringstream body;
  body << "#include \"" << source.header << "\"\n";
  if (source.check_shapes)
    body << "#include \"record_shape.hpp\"\n" << shape_assertions;
  if (source.command_stream)
    body << "#include \"command_stream.hpp\"\n";
  body << "using Owner = fixture::" << name(plan, "owner")
       << ";\nconstexpr structured_state::Binding<Owner> bindings[] = {\n";
  auto events = plan["events"];
  check(events.is_array() && events.size() > 0 && events.size() <= 64,
        "Invalid typed event count");
  std::set<std::string> seen;
  for (const auto &event : events.items()) {
    fields_only(event, {"event", "mode", "member", "request", "response",
                        "obligation"});
    const auto id = name(event, "event"), mode = name(event, "mode");
    check((mode == "edit" || mode == "observe") && seen.insert(id).second &&
              source.obligations.insert(name(event, "obligation")).second,
          "Invalid access or repeated binding");
    body << "  structured_state::" << mode
         << "<Owner, fixture::" << name(event, "request")
         << ", fixture::" << name(event, "response")
         << ", &Owner::" << name(event, "member") << ">(\"" << id << "\"),\n";
  }
  body << "};\n";
  if (source.command_stream)
    body << "int main(int argc, char **) {\n"
            "  return structured_state::run_commands(argc, bindings, "
            "R\"protocol("
         << canonical(protocol) << ")protocol\");\n}\n";
  else
    body << "int main(int argc, char **argv) {\n"
            "  return structured_state::run_file(argc, argv, bindings);\n}\n";
  source.driver = body.str();
  return source;
}

Json build(const fs::path &dir, const Source &source, const Json &plan,
           bool expect_compile, bool swap_children = false) {
  auto provider = read_file(domain / source.header);
  check(source.provider_pin.empty() || sha256(provider) == source.provider_pin,
        "Provider header digest differs");
  std::map<std::string, std::string> dependency_sources;
  for (const auto &[path, pin] : source.dependencies) {
    auto bytes = read_file(domain / path);
    check(sha256(bytes) == pin, "Provider dependency digest differs: " + path);
    dependency_sources.emplace(path, std::move(bytes));
  }
  check(fs::create_directory(dir), "Use a fresh typed state build directory");
  fs::create_directory(dir / "unllm");
  auto files = Json::object();
  auto stage = [&](const std::string &file, const std::string &data) {
    check(!files.contains(file), "Repeated staged source: " + file);
    save(dir / file, data);
    files.set(file, Json::string(sha256(data)));
  };
  stage("unllm/json.h", read_file(root / "include/unllm/json.h"));
  stage("state_io.h", read_file(v5_source / "state_io.h"));
  stage("wire.hpp", read_file(domain / "wire.hpp"));
  if (source.check_shapes)
    stage("record_shape.hpp", read_file(domain / "record_shape.hpp"));
  if (source.command_stream)
    stage("command_stream.hpp", read_file(domain / "command_stream.hpp"));
  for (const auto &[path, data] : dependency_sources)
    stage(path, data);
  if (swap_children) {
    const std::string anchor = "Branch{first, first + 1,";
    const auto at = provider.find(anchor);
    check(at != provider.npos && provider.find(anchor, at + 1) == provider.npos,
          "Swap mutation anchor changed");
    provider.replace(at, anchor.size(), "Branch{first + 1, first,");
  }
  stage(source.header, provider);
  stage("main.cpp", source.driver);
  save(dir / "binding.json", canonical(plan));
  Build builder{dir, {"json-c"}, {}};
  const auto compiled = builder.compile_unit(
      "main.cpp", "main.o", {"-std=c++20", "-Wall", "-Wextra", "-Werror"});
  auto result = Json::object();
  result.set("binding_sha256", Json::string(digest(plan)));
  result.set("sources", files);
  if (expect_compile) {
    compiler_check(dir / "compile.log", compiled);
    compiler_check(dir / "link.log", builder.link("program", {"main.o"}));
    result.set("program_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  } else {
    save(dir / "compile.log", compiled.out + compiled.err);
    check(compiled.exit_code == 1 &&
              compiled.err.find("error:") != std::string::npos &&
              !fs::exists(dir / "main.o") && !fs::exists(dir / "program"),
          "Mismatched ABI unexpectedly compiled");
  }
  result.set("compile_exit", Json::number(compiled.exit_code));
  save(dir / "manifest.json", canonical(result));
  return result;
}

Json integers(
    std::initializer_list<std::pair<const char *, std::int64_t>> parts) {
  auto result = Json::object();
  for (const auto &[name, value] : parts)
    result.set(name, Json::number(value));
  return result;
}

Json tiling_input(const std::string &line) {
  std::istringstream stream(line);
  std::string event, axis;
  stream >> event;
  Json args;
  std::int64_t a = 0, b = 0, c = 0, d = 0;
  if (event == "insert") {
    stream >> a;
    args = integers({{"window", a}});
  } else if (event == "split") {
    stream >> a >> b >> axis >> c;
    args = integers({{"target", a}, {"added", b}, {"ratio", c}});
    args.set("axis", Json::string(axis));
  } else if (event == "layout") {
    stream >> a >> b >> c >> d;
    args = integers({{"x", a}, {"y", b}, {"w", c}, {"h", d}});
  } else {
    return {};
  }
  check(stream && (stream >> std::ws).eof(), "Malformed frozen tiling request");
  auto item = Json::object();
  item.set("event", Json::string(event));
  item.set("args", args);
  return item;
}

Json tiling_result(const Json &lines) {
  const auto head = lines.at(0).text();
  auto result = Json::object(), value = Json::object();
  result.set("ok", Json::boolean(head == "ok" || head.starts_with("ok ")));
  if (head.starts_with("ok ")) {
    auto tiles = Json::array();
    for (std::size_t i = 1; i < lines.size(); ++i) {
      std::istringstream row(lines.at(i).text());
      std::int64_t id = 0, x = 0, y = 0, w = 0, h = 0;
      std::string label;
      check((row >> label >> id >> x >> y >> w >> h) && label == "tile" &&
                (row >> std::ws).eof(),
            "Malformed frozen tile");
      tiles.push(
          integers({{"window", id}, {"x", x}, {"y", y}, {"w", w}, {"h", h}}));
    }
    check(head == "ok " + std::to_string(tiles.size()),
          "Malformed frozen tile count");
    value.set("tiles", tiles);
  }
  if (result["ok"].flag())
    result.set("value", value);
  else {
    check(head.starts_with("error ") && lines.size() == 1,
          "Malformed frozen tiling error");
    result.set("error", Json::string(head.substr(6)));
  }
  return result;
}

Json judge(const fs::path &program, const fs::path &dir, const Json &input,
           const Json &expected) {
  check(fs::create_directory(dir), "Use a fresh typed state probe directory");
  save(dir / "expected.json", canonical(expected));
  const auto actual = Json::parse(execute(program, dir, canonical(input)));
  auto result = Json::object();
  result.set("events", Json::number(input.size()));
  result.set("matched",
             Json::boolean(canonical(actual) == canonical(expected)));
  result.set("actual_sha256", Json::string(digest(actual)));
  result.set("expected_sha256", Json::string(digest(expected)));
  return result;
}

Json score_prefixes(const fs::path &program, const fs::path &dir,
                    const Json &oracle, bool expect_all) {
  fs::create_directory(dir);
  auto verdicts = Json::object();
  for (const auto &scenario : oracle["cases"].items()) {
    auto input = Json::array(), expected = Json::array();
    const auto id = required_text(scenario, "name");
    check(id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") ==
                  id.npos &&
              !verdicts.contains(id),
          "Unsafe or repeated oracle scenario name");
    for (const auto &step : scenario["steps"].items()) {
      const auto item = tiling_input(required_text(step, "command"));
      if (item.null())
        break;
      input.push(item);
      expected.push(tiling_result(step["expect"]));
    }
    check(input.size() > 0, "No supported prefix for " + id);
    const auto result = judge(program, dir / id, input, expected);
    check(!expect_all || result["matched"].flag(),
          "Tiling prefix failed: " + id);
    verdicts.set(id, result);
  }
  return verdicts;
}

Json coverage(const Source &source) {
  const auto parent =
      pinned_json(v5_source / "tiling/transfer-goal.json", parent_pin);
  auto covered = Json::array(), uncovered = Json::array();
  std::set<std::string> known;
  for (const auto &requirement : parent["goal"]["behaviors"].items()) {
    const auto id = required_text(requirement, "id");
    known.insert(id);
    (source.obligations.contains(id) ? covered : uncovered)
        .push(Json::string(id));
  }
  check(covered.size() == source.obligations.size() && uncovered.size() > 0,
        "Invalid coverage for the frozen tree goal");
  auto result = Json::object();
  result.set("scope", Json::string("development_slice"));
  result.set("parent_goal_sha256", Json::string(parent_pin));
  result.set("exercised_behaviors", covered);
  result.set("uncovered_behaviors", uncovered);
  return result;
}

// The supplied record contracts are compared with the actual C++ field
// descriptors. Nominal method types are still checked by the adapter itself.
std::string shape_test(const Json &shape, const std::string &type,
                       unsigned depth = 0) {
  check(depth <= 6, "Typed record shape exceeds nesting limit");
  constexpr std::string_view abi = "structured_state::abi::";
  const auto nested = "Field" + std::to_string(depth);
  auto predicate = [&](const Json &value) {
    return "[]<class " + nested + ">() { return " +
           shape_test(value, nested, depth + 1) + "; }";
  };
  if (shape.is_string()) {
    const auto scalar = shape.text();
    check(scalar == "i32" || scalar == "text" || scalar == "bool",
          "Unsupported typed scalar");
    const std::string cpp = scalar == "i32"    ? "std::int32_t"
                            : scalar == "text" ? "std::string"
                                               : "bool";
    return "std::is_same_v<" + type + ", " + cpp + ">";
  }
  if (shape.is_array()) {
    check(shape.size() == 1, "List shape requires one element type");
    return std::string(abi) + "list<" + type + ">(" + predicate(shape.at(0)) +
           ")";
  }
  check(shape.is_object() && shape.size() <= 32, "Invalid record shape");
  std::string result = std::string(abi) + "member_count<" + type + ">(" +
                       std::to_string(shape.size()) + ")";
  for (const auto &[key, value] : shape.members())
    result += " && " + std::string(abi) + "member<" + type + ">(\"" +
              identifier(key, "record field") + "\", " + predicate(value) + ")";
  return result;
}

std::string signature_key(const Json &signature) {
  fields_only(signature, {"effect", "mode", "request", "response"});
  name(signature, "effect");
  const auto mode = name(signature, "mode");
  check(mode == "edit" || mode == "observe", "Unknown state access mode");
  for (const auto *role : {"request", "response"}) {
    check(signature[role].is_object(), "Expected a named record");
    shape_test(signature[role], "T");
  }
  return canonical(signature);
}

struct EventRequirement {
  std::string id, obligation, signature, effect;
};

struct Resolution {
  Json decision, plan;
  std::string assertions, header_pin;
  std::map<std::string, std::string> dependencies;
};

Resolution resolve(const Json &goal, const Json &catalog) {
  fields_only(goal, {"state", "lifetime", "events"});
  const auto state = name(goal, "state"), lifetime = name(goal, "lifetime");
  check(lifetime == "invocation", "Unsupported state lifetime");
  const auto events = goal["events"];
  check(events.is_array() && events.size() && events.size() <= 64 &&
            catalog.is_array() && catalog.size() <= 64,
        "Invalid typed requirements or provider count");
  std::vector<EventRequirement> required;
  std::set<std::string> ids, obligations;
  for (const auto &event : events.items()) {
    fields_only(event, {"event", "obligation", "signature"});
    auto id = name(event, "event"), obligation = name(event, "obligation");
    check(ids.insert(id).second && obligations.insert(obligation).second,
          "Repeated typed event or obligation");
    required.push_back({std::move(id), std::move(obligation),
                        signature_key(event["signature"]),
                        name(event["signature"], "effect")});
  }

  auto candidates = Json::object(), complete = Json::array();
  std::set<std::string> available, effects, provider_ids;
  Resolution result;
  for (const auto &provider : catalog.items()) {
    fields_only(provider, {"id", "state", "lifetime", "owner", "header",
                           "header_sha256", "methods", "dependencies"});
    const auto id = name(provider, "id");
    check(provider_ids.insert(id).second, "Repeated provider identity");
    if (name(provider, "state") != state ||
        name(provider, "lifetime") != lifetime)
      continue;
    const auto owner = name(provider, "owner"),
               header = name(provider, "header");
    const auto pin = required_text(provider, "header_sha256");
    check(pin.size() == 64 &&
              pin.find_first_not_of("0123456789abcdef") == pin.npos,
          "Invalid provider digest");
    std::map<std::string, std::string> dependencies;
    if (provider.contains("dependencies")) {
      const auto declared = provider["dependencies"];
      check(declared.is_object() && declared.size() <= 16,
            "Invalid provider dependencies");
      for (const auto &[basename, digest] : declared.members()) {
        const auto path = identifier(basename, "dependency") + ".hpp";
        const auto sha = digest.text();
        check(digest.is_string() && sha.size() == 64 &&
                  sha.find_first_not_of("0123456789abcdef") == sha.npos,
              "Invalid provider dependency digest");
        dependencies.emplace(path, sha);
      }
    }
    const auto advertised = provider["methods"];
    check(advertised.is_array() && advertised.size() <= 64,
          "Invalid provider methods");
    std::map<std::string, Json> methods;
    for (const auto &method : advertised.items()) {
      fields_only(method, {"member", "request", "response", "signature"});
      name(method, "member");
      name(method, "request");
      name(method, "response");
      check(methods.emplace(signature_key(method["signature"]), method).second,
            "Owner advertises the same signature twice");
      effects.insert(name(method["signature"], "effect"));
    }
    auto bindings = Json::array(), gaps = Json::array();
    std::string assertions;
    for (const auto &need : required) {
      const auto found = methods.find(need.signature);
      if (found == methods.end()) {
        gaps.push(Json::string(need.obligation));
        continue;
      }
      available.insert(need.obligation);
      const auto &method = found->second;
      auto binding = Json::object();
      binding.set("event", Json::string(need.id));
      binding.set("obligation", Json::string(need.obligation));
      binding.set("mode", method["signature"]["mode"]);
      binding.set("member", method["member"]);
      for (const auto *role : {"request", "response"}) {
        binding.set(role, method[role]);
        assertions += "static_assert(" +
                      shape_test(method["signature"][role],
                                 "fixture::" + name(method, role)) +
                      ", \"record shape differs for " + need.id + " " + role +
                      "\");\n";
      }
      bindings.push(binding);
    }
    candidates.set(id, gaps);
    if (gaps.size() == 0) {
      complete.push(Json::string(id));
      result.plan = Json::object();
      result.plan.set("owner", Json::string(owner));
      result.plan.set("header", Json::string(header));
      result.plan.set("events", bindings);
      result.assertions = std::move(assertions);
      result.header_pin = pin;
      result.dependencies = std::move(dependencies);
    }
  }

  auto missing = Json::array();
  for (const auto &need : required) {
    if (available.contains(need.obligation))
      continue;
    auto gap = Json::object();
    gap.set("event", Json::string(need.id));
    gap.set("obligation", Json::string(need.obligation));
    gap.set("effect", Json::string(need.effect));
    gap.set("reason", Json::string(effects.contains(need.effect)
                                       ? "incompatible_signature"
                                       : "missing_operation"));
    missing.push(gap);
  }
  const auto status = complete.size() == 1  ? "selected"
                      : complete.size() > 1 ? "ambiguous_provider"
                      : missing.size()      ? "missing_operations"
                                            : "split_ownership";
  result.decision = Json::object();
  result.decision.set("status", Json::string(status));
  result.decision.set("goal_sha256", Json::string(digest(goal)));
  result.decision.set("catalog_sha256", Json::string(digest(catalog)));
  result.decision.set("missing_operations", missing);
  result.decision.set("missing_by_owner", candidates);
  result.decision.set("complete_providers", complete);
  if (complete.size() == 1) {
    result.decision.set("selected", complete.at(0));
    result.decision.set("provider_header_sha256",
                        Json::string(result.header_pin));
    if (!result.dependencies.empty()) {
      auto pins = Json::object();
      for (const auto &[path, pin] : result.dependencies)
        pins.set(path, Json::string(pin));
      result.decision.set("provider_dependencies", pins);
    }
  } else {
    result.plan = {};
    result.assertions.clear();
    result.header_pin.clear();
    result.dependencies.clear();
  }
  return result;
}

Json slice_goal(const Json &goal, const Json &obligations) {
  check(obligations.is_array(), "Invalid slice scope");
  std::set<std::string> required;
  for (const auto &item : obligations.items())
    check(item.is_string() && required.insert(item.text()).second,
          "Repeated or invalid slice obligation");
  auto result = goal.clone(), events = Json::array();
  for (const auto &event : goal["events"].items())
    if (required.erase(event["obligation"].text()))
      events.push(event);
  check(required.empty(), "Slice references an unknown obligation");
  result.set("events", events);
  return result;
}

Resolution attempt(const fs::path &dir, const Json &goal, const Json &catalog,
                   std::string_view expected) {
  auto result = resolve(goal, catalog);
  check(result.decision["status"].text() == expected,
        "Unexpected typed resolution: " + canonical(result.decision));
  check(fs::create_directory(dir), "Use a fresh resolution directory");
  save(dir / "goal.json", canonical(goal));
  save(dir / "catalog.json", canonical(catalog));
  save(dir / "decision.json", canonical(result.decision));
  const bool selected = expected == "selected";
  check(selected ? result.plan.is_object() : result.plan.null(),
        "Resolution leaked or omitted a build plan");
  if (selected)
    save(dir / "binding.json", canonical(result.plan));
  return result;
}

Json obligations_of(const Json &decision) {
  auto result = Json::array();
  for (const auto &gap : decision["missing_operations"].items())
    result.push(gap["obligation"]);
  return result;
}

Json methods_except(const Json &provider, std::string_view omit) {
  auto result = Json::array();
  for (const auto &method : provider["methods"].items())
    if (method["member"].text() != omit)
      result.push(method);
  return result;
}

int selection_trial(const Json &input, const Json &trial, const Json &oracle,
                    const fs::path &work) {
  fields_only(input, {"schema", "providers", "tree", "tree_slice", "credits"});
  check(input["schema"].text() == "unllm.typed-state-selection-development/1" &&
            fs::create_directory(work),
        "Unsupported selection input or existing run directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.typed-state-selection-receipt/1"));
  receipt.set("input_sha256", Json::string(digest(input)));
  receipt.set("oracle_sha256", Json::string(digest(oracle)));
  const auto goal = input["tree"], catalog = input["providers"];
  const auto scope = slice_goal(goal, input["tree_slice"]);
  const auto full =
      attempt(work / "full-tree", goal, catalog, "missing_operations");
  const auto tree = attempt(work / "tree", scope, catalog, "selected");
  const auto credit =
      attempt(work / "credits", input["credits"], catalog, "selected");
  const auto tree_source = lower(tree.plan, tree.assertions, tree.header_pin);
  const auto credit_source =
      lower(credit.plan, credit.assertions, credit.header_pin);
  const auto covered = coverage(tree_source);
  check(canonical(covered["uncovered_behaviors"]) ==
            canonical(obligations_of(full.decision)),
        "Complete tree goal lost an outstanding obligation");
  auto decisions = Json::object();
  decisions.set("full-tree", full.decision);
  decisions.set("tree", tree.decision);
  decisions.set("credits", credit.decision);

  auto removed = catalog.clone(), mismatched = catalog.clone();
  removed.at(0).set("methods", methods_except(removed.at(0), "layout"));
  auto wrong_layout = mismatched.at(0)["methods"].at(2)["signature"];
  wrong_layout["response"]["tiles"].at(0).set("w", Json::string("text"));
  for (const auto &[id, providers] : {std::pair{"method-removed", removed},
                                      std::pair{"wrong-shape", mismatched}}) {
    const auto decision =
        attempt(work / id, scope, providers, "missing_operations").decision;
    check(canonical(obligations_of(decision)) == R"(["B8"])" &&
              decision["missing_operations"].at(0)["reason"].text() ==
                  (std::string_view(id) == "method-removed"
                       ? "missing_operation"
                       : "incompatible_signature"),
          "Wrong typed layout gap");
    decisions.set(id, decision);
  }

  auto duplicates = catalog.clone();
  auto alternative = duplicates.at(0).clone();
  alternative.set("id", Json::string("alternate_tree"));
  duplicates.push(alternative);
  decisions.set("ambiguous-provider",
                attempt(work / "ambiguous-provider", scope, duplicates,
                        "ambiguous_provider")
                    .decision);
  auto divided = removed.clone();
  auto read_only = Json::array();
  read_only.push(alternative["methods"].at(2));
  alternative.set("methods", read_only);
  divided.push(alternative);
  decisions.set("split-ownership", attempt(work / "split-ownership", scope,
                                           divided, "split_ownership")
                                       .decision);
  auto persistent = catalog.clone();
  persistent.at(0).set("lifetime", Json::string("persistent"));
  const auto wrong_lifetime =
      attempt(work / "wrong-lifetime", scope, persistent, "missing_operations")
          .decision;
  check(canonical(obligations_of(wrong_lifetime)) ==
            canonical(input["tree_slice"]),
        "Incompatible owner lifetime supplied a binding");
  decisions.set("wrong-lifetime", wrong_lifetime);

  auto dishonest = scope.clone();
  dishonest["events"].at(2).set("signature", wrong_layout);
  const auto dishonest_match =
      attempt(work / "false-metadata", dishonest, mismatched, "selected");
  const auto false_build =
      build(work / "false-metadata" / "build",
            lower(dishonest_match.plan, dishonest_match.assertions,
                  dishonest_match.header_pin),
            dishonest_match.plan, false);
  check(read_file(work / "false-metadata/build/compile.log")
                .find("record shape differs for layout response") !=
            std::string::npos,
        "False structural claim did not fail its C++ assertion");
  receipt.set("false_metadata_compile", false_build);

  auto stale = catalog.clone();
  stale.at(0).set("header_sha256", Json::string(std::string(64, '0')));
  const auto stale_match =
      attempt(work / "stale-header", scope, stale, "selected");
  bool refused = false;
  try {
    build(
        work / "stale-header/build",
        lower(stale_match.plan, stale_match.assertions, stale_match.header_pin),
        stale_match.plan, true);
  } catch (const std::runtime_error &error) {
    refused =
        std::string_view(error.what()) == "Provider header digest differs";
    if (!refused)
      throw;
  }
  check(refused && !fs::exists(work / "stale-header/build"),
        "Stale provider source reached emission");
  receipt.set("stale_header_refused", Json::boolean(true));

  receipt.set("coverage", covered);
  receipt.set("decisions", decisions);
  const auto tree_dir = work / "tree/build",
             credit_dir = work / "credits/build";
  receipt.set("tree_build", build(tree_dir, tree_source, tree.plan, true));
  receipt.set("credit_build",
              build(credit_dir, credit_source, credit.plan, true));
  receipt.set("tree_prefixes",
              score_prefixes(tree_dir / "program", work / "tree-prefixes",
                             oracle, true));
  for (const auto &[arm, dir] : {std::pair{"tree_wire_control", tree_dir},
                                 std::pair{"credit_control", credit_dir}}) {
    const auto verdict = judge(dir / "program", work / arm, trial[arm]["input"],
                               trial[arm]["expected"]);
    check(verdict["matched"].flag(),
          "Selected provider failed its wire control");
    receipt.set(arm, verdict);
  }
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Selected tree and ledger adapters passed. Typed provider gaps, "
               "ownership, ambiguity and tamper controls passed.\n";
  return 0;
}

std::vector<std::string> ordered_fields(const Json &fields, const Json &shape) {
  check(shape.is_object() && fields.is_array() && shape.size() == fields.size(),
        "Command fields do not cover the wire record");
  std::set<std::string> seen;
  std::vector<std::string> order;
  for (const auto &field : fields.items()) {
    check(field.is_string(), "Command field name must be textual");
    const auto key = identifier(field.text(), "command field");
    const auto type = shape[key].text();
    check((type == "i32" || type == "bool" || type == "text") &&
              seen.insert(key).second,
          "Duplicate or unsupported command field: " + key);
    order.push_back(key);
  }
  return order;
}

Json command_protocol(const Json &goal, const Json &commands) {
  auto result = Json::object();
  const auto events = goal["events"];
  check(commands.is_object() && commands.size() == events.size(),
        "Command protocol must cover every event");
  for (const auto &event : events.items()) {
    const auto id = name(event, "event");
    const auto command = commands[id], signature = event["signature"];
    fields_only(command, {"arguments", "saturate", "rows"});
    const auto request = signature["request"], response = signature["response"];
    const auto order = ordered_fields(command["arguments"], request);
    std::set<std::string> saturation;
    if (command.contains("saturate")) {
      check(command["saturate"].is_array(),
            "Invalid command saturation fields");
      for (const auto &key : command["saturate"].items())
        check(key.is_string() && request[key.text()].text() == "i32" &&
                  saturation.insert(key.text()).second,
              "Invalid saturated integer field");
    }
    auto syntax = Json::object(), input = Json::array();
    for (const auto &key : order) {
      auto field = Json::object();
      field.set("name", Json::string(key));
      field.set("type", request[key]);
      field.set("saturate", Json::boolean(saturation.contains(key)));
      input.push(field);
    }
    syntax.set("input", input);
    if (command.contains("rows")) {
      const auto rows = command["rows"];
      fields_only(rows, {"source", "tag", "fields"});
      const auto source = name(rows, "source");
      name(rows, "tag");
      check(response.size() == 1 && response[source].is_array() &&
                response[source].size() == 1,
            "Command output needs a single list result");
      const auto row_type = response[source].at(0);
      for (const auto &key : ordered_fields(rows["fields"], row_type))
        check(row_type[key].text() != "text",
              "Command row fields must be numeric or Boolean");
      syntax.set("rows", rows);
    } else {
      check(response.size() == 0,
            "Command protocol discards a response record");
    }
    result.set(id, syntax);
  }
  return result;
}

Source lower_commands(const Resolution &selection, const Json &goal,
                      const Json &commands) {
  auto source = lower(selection.plan, selection.assertions,
                      selection.header_pin, command_protocol(goal, commands));
  source.dependencies = selection.dependencies;
  return source;
}

int completion_trial(const Json &baseline, const Json &completion,
                     const fs::path &work) {
  fields_only(completion,
              {"schema", "command_contract_sha256", "provider", "commands"});
  const auto pin = required_text(completion, "command_contract_sha256");
  check(completion["schema"].text() ==
                "unllm.typed-tree-completion-development/1" &&
            sha256(read_file(v5_source / "tiling/CONTRACT.md")) == pin &&
            fs::create_directory(work),
        "Unsupported complete tree input, contract mismatch or existing run");
  const auto goal = baseline["tree"], commands = completion["commands"];
  const auto original = baseline["providers"];
  const auto absent =
      attempt(work / "provider-absent", goal, original, "missing_operations");
  const auto unbound = obligations_of(absent.decision);
  check(canonical(unbound) == R"(["B3","B4","B5","B6","B7"])" &&
            !fs::exists(work / "provider-absent/binding.json"),
        "Predecessor changed the frozen full-goal gap");
  auto catalog = original.clone();
  catalog.push(completion["provider"]);
  const auto selection = attempt(work / "tree", goal, catalog, "selected");
  const auto tree = lower_commands(selection, goal, commands);
  const auto parent =
      pinned_json(v5_source / "tiling/transfer-goal.json", parent_pin);
  std::set<std::string> expected;
  for (const auto &behavior : parent["goal"]["behaviors"].items())
    expected.insert(required_text(behavior, "id"));
  check(tree.obligations == expected, "Complete tree lost a parent obligation");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.complete-typed-tree-build/1"));
  receipt.set("goal_sha256", selection.decision["goal_sha256"]);
  receipt.set("parent_goal_sha256", Json::string(parent_pin));
  receipt.set("command_contract_sha256", Json::string(pin));
  receipt.set("selection", selection.decision);
  receipt.set("missing_without_provider", unbound);
  auto covered = Json::array();
  for (const auto &id : tree.obligations)
    covered.push(Json::string(id));
  receipt.set("bound_behaviors", covered);
  receipt.set("build", build(work / "tree/build", tree, selection.plan, true));

  auto mutant_commands = commands.clone();
  mutant_commands["split"].set(
      "arguments", Json::parse(R"(["added","target","axis","ratio"])"));
  save(work / "wrong-command-order.json", canonical(mutant_commands));
  receipt.set("wrong_command_order_build",
              build(work / "wrong-command-order",
                    lower_commands(selection, goal, mutant_commands),
                    selection.plan, true));

  auto stale_catalog = catalog.clone();
  stale_catalog.at(stale_catalog.size() - 1)["dependencies"].set(
      "tree", Json::string(std::string(64, '0')));
  const auto stale =
      attempt(work / "wrong-dependency", goal, stale_catalog, "selected");
  bool refused = false;
  try {
    build(work / "wrong-dependency/build",
          lower_commands(stale, goal, commands), stale.plan, true);
  } catch (const std::runtime_error &error) {
    refused = std::string_view(error.what()) ==
              "Provider dependency digest differs: tree.hpp";
    if (!refused)
      throw;
  }
  check(refused && !fs::exists(work / "wrong-dependency/build"),
        "Unpinned provider dependency reached emission");
  receipt.set("wrong_dependency_refused", Json::boolean(true));
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Selected and built all " << covered.size()
            << " tree bindings.\n";
  return 0;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 5 && std::string_view(argv[1]) == "--complete") {
    const auto selection = pinned_json(domain / "selection.json", argv[2]);
    const auto completion = pinned_json(domain / "completion.json", argv[3]);
    return completion_trial(selection, completion, fs::absolute(argv[4]));
  }
  if (argc == 6 && std::string_view(argv[1]) == "--select") {
    const auto input = pinned_json(domain / "selection.json", argv[2]);
    const auto trial = pinned_json(domain / "trial.json", argv[3]);
    const auto oracle = pinned_json(v5_source / "tiling/oracle.json", argv[4]);
    return selection_trial(input, trial, oracle, fs::absolute(argv[5]));
  }
  check(argc == 4,
        "Usage: v5-typed-state-trial FIXTURE_SHA ORACLE_SHA NEW_DIR or "
        "--select SELECTION_SHA FIXTURE_SHA ORACLE_SHA NEW_DIR or "
        "--complete SELECTION_SHA COMPLETION_SHA NEW_DIR");
  const auto trial = pinned_json(domain / "trial.json", argv[1]);
  const auto oracle = pinned_json(v5_source / "tiling/oracle.json", argv[2]);
  check(trial["schema"].text() == "unllm.typed-state-development/1" &&
            oracle["schema"].text() == "unllm.tiling-tree-development-oracle/1",
        "Wrong typed-state fixture or oracle");
  const auto work = fs::absolute(argv[3]);
  check(fs::create_directory(work),
        "Use a fresh typed-state experiment directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.typed-state-receipt/1"));
  receipt.set("trial_sha256", Json::string(argv[1]));
  receipt.set("oracle_sha256", Json::string(argv[2]));
  const auto tree = trial["tree"], credits = trial["credits"];
  const auto tree_source = lower(tree), credit_source = lower(credits);
  receipt.set("coverage", coverage(tree_source));
  const auto tree_dir = work / "tree", credit_dir = work / "credits";
  receipt.set("tree_build", build(tree_dir, tree_source, tree, true));
  receipt.set("credit_build", build(credit_dir, credit_source, credits, true));
  receipt.set("tree_prefixes",
              score_prefixes(tree_dir / "program", work / "tree-prefixes",
                             oracle, true));
  for (const auto &[arm, dir] : {std::pair{"tree_wire_control", tree_dir},
                                 std::pair{"credit_control", credit_dir}}) {
    const auto result = judge(dir / "program", work / arm, trial[arm]["input"],
                              trial[arm]["expected"]);
    check(result["matched"].flag(),
          std::string("Typed state control failed: ") + arm);
    receipt.set(arm, result);
  }
  auto wrong_output = tree.clone(), wrong_access = tree.clone();
  wrong_output["events"].at(2).set("response", Json::string("Ack"));
  wrong_access["events"].at(2).set("mode", Json::string("edit"));
  receipt.set(
      "wrong_result_abi",
      build(work / "wrong-result", lower(wrong_output), wrong_output, false));
  receipt.set(
      "wrong_const_abi",
      build(work / "wrong-const", lower(wrong_access), wrong_access, false));

  const auto mutant = work / "reversed-children";
  receipt.set("mutant_build", build(mutant, tree_source, tree, true, true));
  const auto verdicts = score_prefixes(mutant / "program",
                                       work / "mutant-prefixes", oracle, false);
  check(!verdicts["nested-split-swap-and-flip"]["matched"].flag(),
        "Swapped layout children survived the oracle");
  receipt.set("mutant_prefixes", verdicts);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Typed tree prefixes and credit controls passed. "
               "Two ABI mismatches and one behavioral mutant were rejected.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

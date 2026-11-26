#include "assembly_build.h"
#include "package_record.h"
#include <iostream>
#include <set>

namespace {
using namespace v5;
const fs::path root = UNLLM_SOURCE_DIR;
const auto v5_source = root / "experiments/boilerplate/stress/v5";
const auto domain = v5_source / "structured_state";
constexpr const char *parent_pin =
    "e6b9040ab171c65862449a70d4e81ba2cd9dc5dc0a3a2d361faf95e071db6f6e";

std::string name(const Json &value, const char *key) {
  const auto result = required_text(value, key);
  constexpr std::string_view letters =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  check(result.size() <= 64 && letters.find(result.front()) != letters.npos &&
            result.find_first_not_of(std::string(letters) + "0123456789_") ==
                result.npos,
        std::string("Invalid binding identifier: ") + key);
  return result;
}

struct Source {
  std::string header, driver;
  std::set<std::string> obligations;
};

Source lower(const Json &plan) {
  fields_only(plan, {"header", "owner", "events"});
  Source source;
  source.header = name(plan, "header") + ".hpp";
  std::ostringstream body;
  body << "#include \"" << source.header
       << "\"\nusing Owner = fixture::" << name(plan, "owner")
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
  body << "};\nint main(int argc, char **argv) {\n"
          "  return structured_state::run_file(argc, argv, bindings);\n}\n";
  source.driver = body.str();
  return source;
}

Json build(const fs::path &dir, const Source &source, const Json &plan,
           bool expect_compile, bool swap_children = false) {
  check(fs::create_directory(dir), "Use a fresh typed state build directory");
  fs::create_directory(dir / "unllm");
  auto files = Json::object();
  auto stage = [&](const std::string &file, const std::string &data) {
    save(dir / file, data);
    files.set(file, Json::string(sha256(data)));
  };
  stage("unllm/json.h", read_file(root / "include/unllm/json.h"));
  stage("state_io.h", read_file(v5_source / "state_io.h"));
  stage("wire.hpp", read_file(domain / "wire.hpp"));
  auto provider = read_file(domain / source.header);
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
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4,
        "Usage: v5-typed-state-trial FIXTURE_SHA ORACLE_SHA NEW_DIR");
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

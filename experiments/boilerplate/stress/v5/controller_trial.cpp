#include "assembly_build.h"
#include "package_record.h"
#include <array>
#include <iostream>
#include <set>

namespace {
using namespace v5;
const fs::path root = UNLLM_SOURCE_DIR;
const auto v5_source = root / "experiments/boilerplate/stress/v5";
const auto domain = v5_source / "controller";

struct Mutation {
  const char *name, *anchor, *replacement, *witness;
};
constexpr std::array mutations{
    Mutation{"desktop-only-key",
             "friend auto operator<=>(const Scope &, const Scope &) = default;",
             "friend auto operator<=>(const Scope &a, const Scope &b) { "
             "return a.desktop <=> b.desktop; }",
             "scope-and-focus"},
    Mutation{"unconsumed-feedback",
             "throw Failure{\"stale_geometry\"};\n    entry.pending.reset();",
             "throw Failure{\"stale_geometry\"};",
             "policy-feedback-and-rollback"}};

Json build(const fs::path &dir, const Mutation *mutation = nullptr) {
  const auto tree = read_file(v5_source / "structured_state/complete_tree.hpp");
  const auto records = read_file(v5_source / "structured_state/tree.hpp");
  check(sha256(tree) == "ac97eb183dc82177d9fb6435041be5f94ef05a53337cc88cf842cb"
                        "386388d54f" &&
            sha256(records) == "6639f601d53b556a3268bc2bdb01cbc4c1c22379061d123"
                               "ad1fa0bb9ee3f7c84",
        "Controller must use the pinned verified tree");
  check(fs::create_directory(dir), "Use a fresh controller build directory");
  fs::create_directory(dir / "unllm");
  auto files = Json::object();
  auto stage = [&](const std::string &name, const std::string &contents) {
    save(dir / name, contents);
    files.set(name, Json::string(sha256(contents)));
  };
  auto controller = read_file(domain / "controller.hpp");
  if (mutation) {
    const auto at = controller.find(mutation->anchor);
    check(at != controller.npos &&
              controller.find(mutation->anchor, at + 1) == controller.npos,
          "Controller mutation anchor missing or repeated");
    controller.replace(at, std::string_view(mutation->anchor).size(),
                       mutation->replacement);
  }
  stage("controller.hpp", controller);
  stage("mock.cpp", read_file(domain / "mock.cpp"));
  stage("complete_tree.hpp", tree);
  stage("tree.hpp", records);
  stage("wire.hpp", read_file(v5_source / "structured_state/wire.hpp"));
  stage("state_io.h", read_file(v5_source / "state_io.h"));
  stage("unllm/json.h", read_file(root / "include/unllm/json.h"));
  Build builder{dir, {"json-c"}, {}};
  compiler_check(
      dir / "compile.log",
      builder.compile_unit("mock.cpp", "mock.o",
                           {"-std=c++20", "-Wall", "-Wextra", "-Werror"}));
  compiler_check(dir / "link.log", builder.link("program", {"mock.o"}));
  auto manifest = Json::object();
  manifest.set("sources", files);
  manifest.set("program_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  save(dir / "manifest.json", canonical(manifest));
  return manifest;
}

bool satisfy(const Json &actual, const Json &expected) {
  if (!expected.is_object())
    return canonical(actual) == canonical(expected);
  if (!actual.is_object())
    return false;
  for (const auto &[name, value] : expected.members())
    if (!satisfy(actual[name], value))
      return false;
  return true;
}

template <std::size_t N> auto integers(const Json &row) {
  check(row.is_array() && row.size() == N, "Invalid integer tuple");
  std::array<std::int64_t, N> values{};
  for (std::size_t i = 0; i < N; ++i) {
    check(row.at(i).is_integer(), "Expected integer observation");
    values[i] = row.at(i).integer();
  }
  return values;
}

std::string scope_key(const Json &scope) {
  const auto [desktop, display] = integers<2>(scope);
  check(desktop > 0 && display > 0, "Nonpositive scope ID");
  return std::to_string(desktop) + ":" + std::to_string(display);
}

struct Rectangle {
  std::int64_t x, y, w, h;
};
Rectangle rect(std::int64_t x, std::int64_t y, std::int64_t w, std::int64_t h) {
  check(x >= -1000000 && x <= 2000000 && y >= -1000000 && y <= 2000000 &&
            w > 0 && w <= 1000000 && h > 0 && h <= 1000000,
        "Observed invalid rectangle");
  return {x, y, w, h};
}

void validate(const Json &step, const Json &previous) {
  const auto scopes = step["scopes"], windows = step["windows"],
             moves = step["placements"];
  check(scopes.is_object() && windows.is_object() && moves.is_array() &&
            step["status"].is_string() && step["last_token"].is_integer(),
        "Malformed controller observation");
  if (step["status"].text() != "ok")
    check(moves.size() == 0 &&
              canonical(scopes) == canonical(previous["scopes"]) &&
              canonical(windows) == canonical(previous["windows"]) &&
              canonical(step["last_token"]) ==
                  canonical(previous["last_token"]),
          "Rejected event changed state or emitted a placement");
  std::set<std::string> tiled;
  for (const auto &[key, scope] : scopes.members()) {
    check(key == scope_key(scope["scope"]) && scope["tiling"].is_boolean() &&
              scope["terminal_only"].is_boolean() && scope["tiles"].is_array(),
          "Wrong scope identity or policy");
    const auto active = scope["active"];
    if (!active.null()) {
      check(active.is_integer() &&
                scope_key(windows[std::to_string(active.integer())]["scope"]) ==
                    key,
            "Focus escaped its scope");
    }
    const auto [x, y, w, h] = integers<4>(scope["work"]);
    const auto work = rect(x, y, w, h);
    std::vector<Rectangle> seen;
    std::int64_t last = 0, area = 0;
    for (const auto &tile : scope["tiles"].items()) {
      const auto [id, tx, ty, tw, th] = integers<5>(tile);
      const auto r = rect(tx, ty, tw, th);
      const auto window = std::to_string(id);
      const auto entry = windows[window];
      check(id > last && tiled.insert(window).second &&
                scope_key(entry["scope"]) == key &&
                integers<4>(entry["geometry"]) == std::array{tx, ty, tw, th},
            "Duplicate tile, scope leak or geometry mismatch");
      last = id;
      check(r.x >= work.x && r.y >= work.y && r.x + r.w <= work.x + work.w &&
                r.y + r.h <= work.y + work.h,
            "Tile includes reserved or outside area");
      for (const auto &other : seen)
        check(r.x + r.w <= other.x || other.x + other.w <= r.x ||
                  r.y + r.h <= other.y || other.y + other.h <= r.y,
              "Tiles overlap");
      seen.push_back(r);
      area += r.w * r.h;
    }
    check(seen.empty() || area == w * h, "Tiled area leaves a gap");
  }
  for (const auto &[id, entry] : windows.members()) {
    const auto scope = scopes[scope_key(entry["scope"])];
    check(scope.is_object() && entry["tiled"].is_boolean() &&
              entry["terminal"].is_boolean() && entry["floating"].is_boolean(),
          "Window has no scope or policy state");
    const bool eligible =
        scope["tiling"].flag() && !entry["floating"].flag() &&
        (!scope["terminal_only"].flag() || entry["terminal"].flag());
    check(eligible == tiled.contains(id) &&
              tiled.contains(id) == entry["tiled"].flag() &&
              (eligible || entry["pending"].null()),
          "Tree membership disagrees with the registry and policy");
  }
  auto token = previous["last_token"].integer();
  for (const auto &move : moves.items()) {
    const auto [id, stamp, x, y, w, h] = integers<6>(move);
    const auto entry = windows[std::to_string(id)];
    check(stamp > 0 && stamp - 1 == token && entry["tiled"].flag() &&
              entry["pending"].is_integer() &&
              entry["pending"].integer() == stamp &&
              integers<4>(entry["geometry"]) == std::array{x, y, w, h},
          "Placement disagrees with committed geometry or token");
    token = stamp;
  }
  check(token == step["last_token"].integer(),
        "Placement tokens skipped or repeated");
}

Json score(const fs::path &dir, const fs::path &program, const Json &oracle,
           bool positive) {
  fs::create_directory(dir);
  auto verdicts = Json::object();
  for (const auto &test : oracle["cases"].items()) {
    const auto id = required_text(test, "name");
    check(id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") ==
                  id.npos &&
              !verdicts.contains(id),
          "Invalid or repeated controller scenario identity");
    const auto path = dir / id;
    fs::create_directory(path);
    const auto steps = test["steps"];
    check(steps.is_array() && steps.size() > 0, "Empty controller scenario");
    auto input = Json::array(), expected = Json::array();
    for (const auto &step : steps.items()) {
      check(step["event"].is_object() &&
                step["expect"]["placements"].is_array() &&
                step["expect"]["status"].is_string(),
            "Malformed frozen controller test");
      input.push(step["event"]);
      expected.push(step["expect"]);
    }
    save(path / "expected.json", canonical(expected));
    const auto actual = Json::parse(execute(program, path, canonical(input)));
    check(actual.is_array() && actual.size() == expected.size(),
          "Controller failed to return one observation per input");
    auto result = Json::object();
    result.set("events", Json::number(steps.size()));
    result.set("observed_sha256", Json::string(digest(actual)));
    auto previous = Json::parse(R"({"scopes":{},"windows":{},"last_token":0})");
    bool passed = true;
    for (std::size_t i = 0; i < actual.size(); ++i) {
      const auto current = actual.at(i);
      try {
        check(satisfy(current, expected.at(i)), "Frozen response disagrees");
        validate(current, previous);
      } catch (const std::runtime_error &error) {
        result.set("failure", Json::string(error.what()));
        result.set("first_failed_event", Json::number(i + 1));
        passed = false;
        break;
      }
      previous = current;
    }
    check(!positive || passed,
          "Controller oracle failed: " + id + " " + canonical(result));
    result.set("passed", Json::boolean(passed));
    verdicts.set(id, result);
  }
  return verdicts;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 3, "Usage: v5-controller-trial ORACLE_SHA NEW_DIRECTORY");
  const auto oracle = pinned_json(domain / "oracle.json", argv[1]);
  check(oracle["schema"].text() == "unllm.portable-controller-oracle/1" &&
            oracle["cases"].is_array() && oracle["cases"].size(),
        "Unsupported controller oracle");
  const auto work = fs::absolute(argv[2]);
  check(fs::create_directory(work), "Use a fresh controller trial directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.portable-controller-trial/1"));
  receipt.set("oracle_sha256", Json::string(argv[1]));
  receipt.set("contract_sha256",
              Json::string(sha256(read_file(domain / "CONTRACT.md"))));
  receipt.set("build", build(work / "controller"));
  receipt.set("checks", score(work / "checks", work / "controller/program",
                              oracle, true));
  auto controls = Json::object();
  fs::create_directory(work / "mutants");
  for (const auto &mutation : mutations) {
    const auto dir = work / "mutants" / mutation.name;
    auto result = Json::object();
    result.set("build", build(dir, &mutation));
    const auto checks = score(dir / "checks", dir / "program", oracle, false);
    check(checks[mutation.witness]["passed"].is_boolean() &&
              !checks[mutation.witness]["passed"].flag(),
          "Controller mutation survived: " + std::string(mutation.name));
    result.set("checks", checks);
    controls.set(mutation.name, result);
  }
  receipt.set("mutants", controls);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Portable controller traces passed. Both buildable controls "
               "were caught.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

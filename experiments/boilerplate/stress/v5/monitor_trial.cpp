#include "assembly_build.h"
#include "package_record.h"
#include <array>
#include <iostream>
#include <string_view>

namespace {
using namespace v5;
const fs::path domain =
    fs::path(UNLLM_SOURCE_DIR) / "experiments/boilerplate/stress/v5/monitor";
const fs::path dashboard_sources =
    fs::path(UNLLM_SOURCE_DIR) / "resources/targets/dashboard";

struct Configuration {
  std::int64_t cadence, capacity;
};

Configuration admit(const Json &goal) {
  fields_only(goal,
              {"metric", "unit", "source", "clock", "cadence_ms",
               "history_capacity", "late_tick", "invalid_sample", "shutdown"});
  if (goal["metric"].text() != "cpu_utilization" ||
      goal["unit"].text() != "percent_basis_points")
    throw Unsupported("Unsupported metric or unit");
  if (goal["source"].text() != "simulated" ||
      goal["clock"].text() != "monotonic_ms")
    throw Unsupported("Unsupported source or clock");
  if (goal["late_tick"].text() != "coalesce_keep_phase" ||
      goal["invalid_sample"].text() != "skip" ||
      goal["shutdown"].text() != "terminal")
    throw Unsupported("Unsupported or missing monitor policy");
  const auto cadence = goal["cadence_ms"], capacity = goal["history_capacity"];
  if (!cadence.is_integer() || cadence.integer() < 1 ||
      cadence.integer() > 60000)
    throw Unsupported("cadence_ms must be an integer in 1..60000");
  if (!capacity.is_integer() || capacity.integer() < 1 ||
      capacity.integer() > 1024)
    throw Unsupported("history_capacity must be an integer in 1..1024");
  return {cadence.integer(), capacity.integer()};
}

struct Mutant {
  const char *id, *file, *old_text, *replacement;
};
constexpr std::array mutants{
    Mutant{"repeat-slot", "core.h", "if (slot <= sampled_slot_)",
           "if (slot < sampled_slot_)"},
    Mutant{"shift-phase", "core.h", "sampled_slot_ = slot;",
           "start_ = now;\n    sampled_slot_ = 0;"},
    Mutant{"evict-newest", "core.h", "history_.pop_front();",
           "history_.pop_back();"},
    Mutant{"allow-over-range", "core.cpp", "reading.value <= 10000",
           "reading.value <= 10001"},
    Mutant{"ignore-regression", "core.h", "if (now < last_seen_)",
           "if (false)"},
    Mutant{"ignore-stop", "core.h", "if (stopped_)", "if (false)"}};

void seed_mutation(std::string &source, const Mutant &mutation) {
  const auto at = source.find(mutation.old_text);
  check(at != source.npos &&
            source.find(mutation.old_text, at + 1) == source.npos,
        "Mutation anchor is ambiguous or missing: " + std::string(mutation.id));
  source.replace(at, std::string_view(mutation.old_text).size(),
                 mutation.replacement);
}

struct Program {
  fs::path executable;
  Json manifest;
};

Program build_program(const fs::path &dir, const Json &goal,
                      const Mutant *mutation = nullptr) {
  const auto config = admit(goal);
  fs::create_directory(dir);
  auto manifest = Json::object();
  manifest.set("schema", Json::string("unllm.sampled-history-build/1"));
  manifest.set("goal_sha256", Json::string(digest(goal)));
  auto bindings = Json::parse(R"({
    "clock":{"input":"script","output":"monotonic_ms","provider":"ScriptedClock"},
    "source":{"input":"script","output":"optional_percent_basis_points","provider":"SimulatedCpu"},
    "controller":{"provider":"monitor::Monitor","owns":"bounded_history",
      "events":["poll","stop"],"output":"ordered_samples"}
  })");
  bindings.set("configuration", goal);
  save(dir / "construction.json", canonical(bindings));
  manifest.set("construction_sha256", Json::string(digest(bindings)));
  auto sources = Json::object();
  for (const std::string name :
       {"core.h", "core.cpp", "simulation.h", "simulation.cpp"}) {
    auto source = read_file((name == "core.h" || name == "core.cpp"
                                 ? dashboard_sources
                                 : domain) / name);
    if (mutation && name == mutation->file)
      seed_mutation(source, *mutation);
    save(dir / name, source);
    sources.set(name, Json::string(sha256(source)));
  }
  const auto driver = std::string("#include \"simulation.h\"\n\n") +
                      "int main(int argc, char **argv) {\n"
                      "  return monitor::simulate(argc, argv, "
                      "{monitor::Milliseconds{" +
                      std::to_string(config.cadence) + "}, " +
                      std::to_string(config.capacity) + "});\n}\n";
  save(dir / "main.cpp", driver);
  sources.set("main.cpp", Json::string(sha256(driver)));
  manifest.set("sources", sources);
  manifest.set(
      "generated_configuration",
      Json::parse(
          R"({"file":"main.cpp","line":4,"parameters":["cadence_ms","history_capacity"]})"));
  if (mutation)
    manifest.set("mutation", Json::string(mutation->id));
  Build build{dir, {}, {}};
  const Args flags{"-Wall", "-Wextra", "-Werror"};
  const auto compiler = build.compiler_command(flags);
  auto command = Json::array();
  for (const auto &part : compiler)
    command.push(Json::string(part));
  manifest.set("compiler_options", command);
  for (const std::string unit : {"core", "simulation", "main"}) {
    const auto object = unit + ".o";
    compiler_check(dir / (unit + ".log"),
                   build.compile_unit(unit + ".cpp", object, flags));
    build.objects.push_back(object);
  }
  compiler_check(dir / "link.log", build.link("program", build.objects));
  const auto exe = dir / "program";
  manifest.set("program_sha256", Json::string(sha256(read_file(exe))));
  save(dir / "manifest.json", canonical(manifest));
  return {exe, manifest};
}

Json observe(const Program &program, const fs::path &dir, const Json &cases,
             const std::string &goal, bool original) {
  fs::create_directory(dir);
  auto results = Json::object();
  for (auto reference : cases.items()) {
    if (reference["goal"].text() != goal)
      continue;
    const auto name = required_text(reference, "name");
    const auto path = dir / name;
    check(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") ==
                  name.npos &&
              fs::create_directory(path),
          "Invalid or duplicate oracle case");
    const auto expected = required_text(reference, "output");
    const auto actual =
        execute(program.executable, path, required_text(reference, "input"));
    const bool matched = actual == expected;
    if (original)
      check(matched, "Fixed monitor oracle failed on " + name);
    auto verdict = Json::object();
    verdict.set("matched", Json::boolean(matched));
    verdict.set("actual_sha256", Json::string(sha256(actual)));
    verdict.set("expected_sha256", Json::string(sha256(expected)));
    results.set(name, verdict);
  }
  check(results.size() > 0, "No cases for monitor goal " + goal);
  return results;
}

Json goal_refusals(const Json &goal) {
  auto result = Json::object();
  const auto reject = [&](const char *field, const Json &bad,
                          const char *reason) {
    auto choice = goal.clone();
    if (bad.null())
      choice.erase(field);
    else
      choice.set(field, bad);
    try {
      admit(choice);
    } catch (const Unsupported &error) {
      check(error.what() == std::string(reason),
            "Unexpected monitor rejection");
      result.set(field, Json::string(reason));
      return;
    }
    throw std::runtime_error("Invalid monitor goal admitted: " +
                             std::string(field));
  };
  reject("history_capacity", Json::number(0),
         "history_capacity must be an integer in 1..1024");
  reject("cadence_ms", Json::string("10"),
         "cadence_ms must be an integer in 1..60000");
  reject("unit", Json::string("bytes"), "Unsupported metric or unit");
  reject("clock", Json::string("wall_time"), "Unsupported source or clock");
  reject("invalid_sample", {}, "Unsupported or missing monitor policy");
  return result;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 3, "Usage: v5-monitor-trial ORACLE_SHA256 NEW_DIRECTORY");
  // Load the frozen oracle before building. Only the formal goal reaches the
  // emitter.
  const auto oracle = pinned_json(domain / "oracle.json", argv[1]);
  check(oracle["schema"].text() == "unllm.sampled-history-oracle/1",
        "Incompatible monitor oracle");
  const auto bytes = read_file(domain / "goals.json");
  const auto spec = Json::parse(bytes);
  check(spec["schema"].text() == "unllm.sampled-history-goals/1",
        "Incompatible monitor goals");
  const auto work = fs::absolute(argv[2]);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto cases = oracle["cases"], goals = spec["goals"];
  auto built = Json::object(), controlled = Json::object();
  std::size_t passed = 0;
  for (const auto &[name, goal] : goals.members()) {
    check(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == name.npos,
          "Invalid monitor goal name");
    const auto dir = work / name;
    const auto program = build_program(dir, goal);
    auto checks = observe(program, dir / "checks", cases, name, true);
    passed += checks.size();
    auto result = program.manifest.clone();
    result.set("checks", checks);
    built.set(name, result);
  }
  check(passed == cases.size(),
        "Oracle case coverage differs from goal inventory");
  fs::create_directory(work / "mutants");
  for (const auto &mutation : mutants) {
    const auto dir = work / "mutants" / mutation.id;
    const auto program = build_program(dir, goals["three_slots"], &mutation);
    const auto checks =
        observe(program, dir / "checks", cases, "three_slots", false);
    auto witnesses = Json::array();
    for (const auto &[name, result] : checks.members())
      if (!result["matched"].flag())
        witnesses.push(Json::string(name));
    check(witnesses.size() > 0,
          "Behavioral mutant survived: " + std::string(mutation.id));
    auto result = Json::object();
    result.set("checks", checks);
    result.set("witnesses", witnesses);
    result.set("program_sha256", program.manifest["program_sha256"]);
    controlled.set(mutation.id, result);
  }
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.sampled-history-trial/1"));
  receipt.set("goal_bundle_sha256", Json::string(sha256(bytes)));
  receipt.set("oracle_sha256", Json::string(argv[1]));
  receipt.set("compiler", Json::string(run({"c++", "--version"})));
  receipt.set("target", Json::string(run({"c++", "-dumpmachine"})));
  receipt.set("programs", built);
  receipt.set("mutants", controlled);
  receipt.set("refused", goal_refusals(goals["three_slots"]));
  receipt.set("passed", Json::number(passed));
  save(work / "receipt.json", canonical(receipt));
  std::cout << passed << " fixed traces passed, and all " << mutants.size()
            << " buildable mutants were detected\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

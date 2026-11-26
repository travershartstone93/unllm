#include "assembly_build.h"
#include "package_record.h"
#include <array>
#include <iostream>
#include <string_view>

namespace {
using namespace v5;
const fs::path domain =
    fs::path(UNLLM_SOURCE_DIR) / "experiments/boilerplate/stress/v5/monitor";

struct Config {
  std::int64_t cadence, timer, cpu_capacity, memory_capacity;
};

std::int64_t bounded(const Json &value, const std::string &name, int limit) {
  if (!value.is_integer() || value.integer() <= 0 || value.integer() > limit)
    throw Unsupported("Invalid dashboard " + name);
  return value.integer();
}

Config admit(const Json &goal) {
  fields_only(goal, {"schema", "cadence_ms", "timer_ms", "series", "source",
                     "clock", "invalid_sample", "shutdown"});
  check(goal["schema"].text() == "unllm.simulated-dashboard-goal/1" &&
            goal["source"].text() == "simulated" &&
            goal["clock"].text() == "scripted_monotonic_ms" &&
            goal["invalid_sample"].text() == "skip_per_series" &&
            goal["shutdown"].text() == "stop_on_close",
        "Unsupported dashboard goal");
  const auto series = goal["series"];
  fields_only(series, {"cpu_utilization", "used_memory"});
  const auto cpu = series["cpu_utilization"], memory = series["used_memory"];
  check(cpu["unit"].text() == "percent_basis_points" &&
            memory["unit"].text() == "bytes",
        "Expected separate typed CPU and memory displays");
  fields_only(cpu, {"unit", "capacity"});
  fields_only(memory, {"unit", "capacity"});
  return {bounded(goal["cadence_ms"], "cadence", 60000),
          bounded(goal["timer_ms"], "timer", 1000),
          bounded(cpu["capacity"], "CPU history", 1024),
          bounded(memory["capacity"], "memory history", 1024)};
}

struct Defect {
  const char *name, *file, *before, *after;
};
constexpr std::array defects{
    Defect{"wrong-series", "dashboard_simulation.cpp", "cpu.raw = frame.cpu;",
           "cpu.raw = frame.memory;"},
    Defect{"wrong-memory-unit", "dashboard.cpp", "\"Memory used\", \"bytes\"",
           "\"Memory used\", \"percent_basis_points\""},
    Defect{"drop-memory-display-update", "dashboard.cpp",
           "memory_plot_.set_history(memory_.history());", "(void)0;"},
    Defect{"admit-invalid-memory", "core.cpp", "return reading.value >= 0;",
           "return reading.value >= -1;"},
    Defect{"leave-timer-running", "dashboard.cpp", "timer_.stop();",
           "(void)0;"}};

void seed(std::string &text, const Defect &defect) {
  const auto at = text.find(defect.before);
  check(at != text.npos && text.find(defect.before, at + 1) == text.npos,
        "Dashboard mutation anchor missing or ambiguous: " +
            std::string(defect.name));
  text.replace(at, std::string_view(defect.before).size(), defect.after);
}

Json build_dashboard(const fs::path &dir, const Json &goal,
                     const Defect *defect) {
  const auto config = admit(goal);
  check(fs::create_directory(dir), "Use a fresh dashboard build directory");
  auto sources = Json::object();
  for (const std::string file : {"core.h", "core.cpp", "dashboard.h",
                                 "dashboard.cpp", "dashboard_simulation.cpp"}) {
    auto text = read_file(domain / file);
    if (defect && file == defect->file)
      seed(text, *defect);
    save(dir / file, text);
    sources.set(file, Json::string(sha256(text)));
  }
  const auto cadence =
      "monitor::Milliseconds{" + std::to_string(config.cadence) + "}";
  const auto driver = std::string("#include \"dashboard.h\"\n\n") +
                      "int main(int argc, char **argv) {\n"
                      "  return monitor::simulate_dashboard(argc, argv, {{" +
                      cadence + ", " + std::to_string(config.cpu_capacity) +
                      "}, {" + cadence + ", " +
                      std::to_string(config.memory_capacity) + "}, " +
                      std::to_string(config.timer) + "});\n}\n";
  save(dir / "main.cpp", driver);
  sources.set("main.cpp", Json::string(sha256(driver)));
  auto binding = Json::parse(R"({
    "timer":"QTimer::timeout",
    "routes":{
      "cpu_utilization":["Source<PercentBasisPoints>","Series<PercentBasisPoints>","TypedPlot<PercentBasisPoints>"],
      "used_memory":["Source<MemoryBytes>","Series<MemoryBytes>","TypedPlot<MemoryBytes>"]
    },
    "configuration_source":{"file":"main.cpp","line":4},
    "shutdown":"Dashboard::closeEvent"
  })");
  binding.set("goal", goal);
  save(dir / "construction.json", canonical(binding));
  Build build{dir, {"Qt6Widgets"}, {}};
  const Args flags{"-Wall", "-Wextra", "-Werror"};
  for (const std::string unit :
       {"core", "dashboard", "dashboard_simulation", "main"}) {
    const auto object = unit + ".o";
    compiler_check(dir / (unit + ".log"),
                   build.compile_unit(unit + ".cpp", object, flags));
    build.objects.push_back(object);
  }
  compiler_check(dir / "link.log", build.link("program", build.objects));
  auto manifest = Json::object();
  manifest.set("schema", Json::string("unllm.simulated-dashboard-build/1"));
  manifest.set("goal_sha256", Json::string(digest(goal)));
  manifest.set("construction_sha256", Json::string(digest(binding)));
  manifest.set("sources", sources);
  manifest.set("program_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  if (defect)
    manifest.set("defect", Json::string(defect->name));
  save(dir / "manifest.json", canonical(manifest));
  return manifest;
}

Json observe(const fs::path &program, const fs::path &dir, const Json &script) {
  fs::create_directories(dir / "output");
  save(dir / "input.json", canonical(script));
  const Args command{"bwrap",
                     "--unshare-all",
                     "--die-with-parent",
                     "--clearenv",
                     "--ro-bind",
                     "/usr",
                     "/usr",
                     "--symlink",
                     "usr/lib",
                     "/lib",
                     "--symlink",
                     "usr/lib",
                     "/lib64",
                     "--dev",
                     "/dev",
                     "--tmpfs",
                     "/tmp",
                     "--setenv",
                     "QT_QPA_PLATFORM",
                     "offscreen",
                     "--ro-bind",
                     program,
                     "/program",
                     "--ro-bind",
                     dir / "input.json",
                     "/input",
                     "--bind",
                     dir / "output",
                     "/out",
                     "--chdir",
                     "/out",
                     "/program",
                     "/input",
                     "/out/observed.json"};
  const auto run = Process(command).finish(after_ms(10000));
  save(dir / "stderr.log", run.err);
  check(run.exit_code == 0, "Offscreen dashboard failed: " + run.err);
  return Json::parse(read_file(dir / "output/observed.json"));
}

Json verify(const fs::path &dir, const Json &cases, bool positive) {
  auto verdicts = Json::object();
  for (auto test : cases.items()) {
    const auto name = required_text(test, "name");
    check(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") ==
              name.npos,
          "Invalid dashboard case identity");
    const auto actual =
        observe(dir / "program", dir / "checks" / name, test["input"]);
    const bool match = canonical(actual) == canonical(test["expected"]);
    if (positive)
      check(match,
            "Dashboard oracle mismatch: " + name + " " + canonical(actual));
    verdicts.set(name, Json::boolean(match));
  }
  return verdicts;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 3, "Usage: v5-dashboard-trial ORACLE_SHA256 NEW_DIRECTORY");
  const auto oracle = pinned_json(domain / "dashboard-oracle.json", argv[1]);
  check(oracle["schema"].text() == "unllm.simulated-dashboard-oracle/1",
        "Incompatible dashboard oracle");
  const auto raw = read_file(domain / "dashboard-goal.json");
  const auto goal = Json::parse(raw);
  const auto cases = oracle["cases"];
  check(cases.is_array() && cases.size() > 0, "Missing dashboard cases");
  const auto work = fs::absolute(argv[2]);
  check(fs::create_directory(work), "Use a fresh dashboard trial directory");
  const auto normal = work / "dashboard";
  const auto built = build_dashboard(normal, goal, nullptr);
  const auto checks = verify(normal, cases, true);
  fs::create_directory(work / "mutants");
  auto mutants = Json::object();
  for (const auto &defect : defects) {
    const auto dir = work / "mutants" / defect.name;
    const auto mutant = build_dashboard(dir, goal, &defect);
    const auto outcomes = verify(dir, cases, false);
    auto witnesses = Json::array();
    for (const auto &[name, verdict] : outcomes.members())
      if (!verdict.flag())
        witnesses.push(Json::string(name));
    check(witnesses.size() > 0,
          "Dashboard mutant survived: " + std::string(defect.name));
    auto result = Json::object();
    result.set("program_sha256", mutant["program_sha256"]);
    result.set("witnesses", witnesses);
    mutants.set(defect.name, result);
  }
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.simulated-dashboard-trial/1"));
  receipt.set("goal_sha256", Json::string(sha256(raw)));
  receipt.set("oracle_sha256", Json::string(argv[1]));
  receipt.set("qt_widgets",
              Json::string(run({"pkg-config", "--modversion", "Qt6Widgets"})));
  receipt.set("compiler", Json::string(run({"c++", "--version"})));
  receipt.set("build", built);
  receipt.set("checks", checks);
  receipt.set("mutants", mutants);
  save(work / "receipt.json", canonical(receipt));
  std::cout << checks.size() << " offscreen Qt traces passed. All "
            << mutants.size() << " buildable defects were detected.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

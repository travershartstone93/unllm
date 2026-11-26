#include "assembly_build.h"
#include "package_record.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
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

Config admit(const Json &goal, bool live) {
  fields_only(goal, {"schema", "cadence_ms", "timer_ms", "series", "source",
                     "clock", "invalid_sample", "shutdown"});
  check(goal["schema"].text() == (live ? "unllm.linux-dashboard-goal/1"
                                       : "unllm.simulated-dashboard-goal/1") &&
            goal["source"].text() == (live ? "linux_procfs" : "simulated") &&
            goal["clock"].text() ==
                (live ? "steady_monotonic_ms" : "scripted_monotonic_ms") &&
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
                     const Defect *defect, bool live = false) {
  const auto config = admit(goal, live);
  check(fs::create_directory(dir), "Use a fresh dashboard build directory");
  auto sources = Json::object();
  Args files{"core.h", "core.cpp", "dashboard.h", "dashboard.cpp"};
  if (live)
    files.insert(files.end(), {"linux_dashboard.h", "linux_dashboard.cpp",
                               "linux_metrics.h", "linux_metrics.cpp"});
  else
    files.push_back("dashboard_simulation.cpp");
  for (const auto &file : files) {
    auto text = read_file(domain / file);
    if (defect && file == defect->file)
      seed(text, *defect);
    save(dir / file, text);
    sources.set(file, Json::string(sha256(text)));
  }
  const auto cadence =
      "monitor::Milliseconds{" + std::to_string(config.cadence) + "}";
  const std::string entry = live ? "run_linux_dashboard" : "simulate_dashboard";
  const std::string header = live ? "linux_dashboard.h" : "dashboard.h";
  const auto driver = "#include \"" + header + "\"\n\n" +
                      "int main(int argc, char **argv) {\n"
                      "  return monitor::" +
                      entry + "(argc, argv, {{" + cadence + ", " +
                      std::to_string(config.cpu_capacity) + "}, {" + cadence +
                      ", " + std::to_string(config.memory_capacity) + "}, " +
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
  if (live)
    binding.set("linux_sources", Json::parse(R"({
      "cpu_utilization":{"provider":"LinuxCpu","path":"/proc/stat"},
      "used_memory":{"provider":"LinuxMemory","path":"/proc/meminfo"},
      "clock":"SteadyClock"
    })"));
  binding.set("goal", goal);
  save(dir / "construction.json", canonical(binding));
  Build build{dir, {"Qt6Widgets"}, {}};
  const Args flags{"-Wall", "-Wextra", "-Werror"};
  Args units{"core", "dashboard"};
  if (live)
    units.insert(units.end(), {"linux_metrics", "linux_dashboard"});
  else
    units.push_back("dashboard_simulation");
  units.push_back("main");
  for (const auto &unit : units) {
    const auto object = unit + ".o";
    compiler_check(dir / (unit + ".log"),
                   build.compile_unit(unit + ".cpp", object, flags));
    build.objects.push_back(object);
  }
  compiler_check(dir / "link.log", build.link("program", build.objects));
  auto manifest = Json::object();
  manifest.set("schema",
               Json::string(live ? "unllm.linux-dashboard-build/1"
                                 : "unllm.simulated-dashboard-build/1"));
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

Json observe_linux(const fs::path &program, const fs::path &dir,
                   const fs::path &stat, const fs::path &meminfo) {
  fs::create_directories(dir);
  Args command{"bwrap",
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
               "--dir",
               "/proc",
               "--ro-bind",
               stat,
               "/proc/stat",
               "--ro-bind",
               program,
               "/program",
               "--bind",
               dir,
               "/out"};
  if (!meminfo.empty())
    command.insert(command.end(), {"--ro-bind", meminfo, "/proc/meminfo"});
  command.insert(command.end(), {"--chdir", "/out", "/program", "--probe",
                                 "/out/observed.json"});
  const auto run = Process(command).finish(after_ms(12000));
  save(dir / "stderr.log", run.err);
  check(run.exit_code == 0, "Linux dashboard probe failed: " + run.err);
  return Json::parse(read_file(dir / "observed.json"));
}

struct SeriesObservation {
  int attempts = 0, plotted = 0;
  Json samples = Json::array();
};

void check_series(SeriesObservation &series, const Json &state,
                  const Json &history, std::int64_t capacity,
                  std::int64_t limit, const Json &exact) {
  check(history.is_array(), "Missing displayed history");
  const auto status = state.text();
  check(status == "sampled" || status == "invalid_sample" ||
            status == "waiting",
        "Unexpected live series state: " + status);
  if (status != "waiting")
    ++series.attempts;
  if (status == "sampled") {
    check(history.size() ==
              std::min<std::size_t>(series.samples.size() + 1, capacity),
          "History did not append one bounded entry");
    // Model the appended queue independently of widget and provider code.
    auto expected = Json::array();
    const auto first = series.samples.size() == std::size_t(capacity) ? 1 : 0;
    for (std::size_t i = first; i < series.samples.size(); ++i)
      expected.push(series.samples.at(i));
    const auto point = history.at(history.size() - 1);
    check(point.is_array() && point.size() == 2 && point.at(0).is_integer() &&
              point.at(1).is_integer() && point.at(0).integer() >= 0 &&
              point.at(1).integer() >= 0 && point.at(1).integer() <= limit,
          "Displayed reading is outside its typed domain");
    if (!exact.null())
      check(point.at(1).integer() == exact.integer(),
            "Frozen memory value changed on the graph");
    if (series.samples.size())
      check(point.at(0).integer() >
                series.samples.at(series.samples.size() - 1).at(0).integer(),
            "Displayed timestamps did not advance");
    expected.push(point);
    check(canonical(history) == canonical(expected),
          "Earlier graph points changed");
    ++series.plotted;
  } else {
    check(canonical(history) == canonical(series.samples),
          "An unavailable or early reading changed history");
  }
  series.samples = history;
}

Json check_linux(const Json &actual, Config config, bool live,
                 const Json &memory) {
  check(canonical(actual["units"]) == R"(["percent_basis_points","bytes"])",
        "Linux dashboard units changed");
  SeriesObservation cpu, ram;
  const auto ticks = actual["ticks"];
  check(ticks.is_array() && ticks.size() > 0 && ticks.size() <= 12,
        "Invalid Linux dashboard tick trace");
  for (auto tick : ticks.items()) {
    check(tick.is_array() && tick.size() == 4,
          "Malformed Linux dashboard tick");
    if (!cpu.attempts && tick.at(0).text() != "waiting")
      check(tick.at(0).text() == "invalid_sample" && tick.at(2).size() == 0,
            "CPU warm-up produced a plotted reading");
    check_series(cpu, tick.at(0), tick.at(2), config.cpu_capacity, 10000, {});
    check_series(ram, tick.at(1), tick.at(3), config.memory_capacity,
                 std::numeric_limits<std::int64_t>::max(), memory);
  }
  check(cpu.attempts >= 4 && ram.attempts >= 4, "Insufficient sampled ticks");
  check(live ? cpu.plotted >= 1 : cpu.plotted == 0,
        "Live or frozen CPU availability differed from the control");
  check(live || !memory.null() ? ram.plotted == ram.attempts : ram.plotted == 0,
        "Memory availability differed from the control");
  auto ink = Json::array();
  ink.push(Json::boolean(cpu.plotted > 0));
  ink.push(Json::boolean(ram.plotted > 0));
  check(canonical(actual["graph_ink"]) == canonical(ink),
        "Rendered graphs disagreed with available data");
  const auto closed = actual["closed"];
  auto reads = Json::array();
  reads.push(Json::number(cpu.attempts));
  reads.push(Json::number(ram.attempts));
  check(closed["timer_running"].is_boolean() &&
            !closed["timer_running"].flag() &&
            closed["post_close_callback"].is_boolean() &&
            !closed["post_close_callback"].flag() &&
            canonical(closed["reads_at_close"]) == canonical(reads) &&
            canonical(closed["reads_after_close"]) == canonical(reads),
        "Closing the window did not stop callbacks and reads");
  auto result = Json::object();
  result.set("cpu_plotted", Json::number(cpu.plotted));
  result.set("memory_plotted", Json::number(ram.plotted));
  result.set("reads", reads);
  result.set("rendered", ink);
  result.set("closed_cleanly", Json::boolean(true));
  return result;
}

void linux_trial(const fs::path &work, const Json &goal,
                 const std::string &goal_pin, const fs::path &capture,
                 const std::string &capture_pin) {
  check(sha256(read_file(capture / "SHA256SUMS")) == capture_pin,
        "Frozen procfs capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  const auto expected = Json::parse(read_file(capture / "expected-memory"));
  check(expected.is_integer() && expected.integer() > 0,
        "Invalid frozen memory reference");
  const auto config = admit(goal, true);
  check(fs::create_directory(work),
        "Use a fresh Linux dashboard trial directory");
  const auto built = build_dashboard(work / "dashboard", goal, nullptr, true);
  const auto program = work / "dashboard/program";
  auto probes = Json::object();
  probes.set("live", check_linux(observe_linux(program, work / "live",
                                               "/proc/stat", "/proc/meminfo"),
                                 config, true, {}));
  probes.set("frozen",
             check_linux(observe_linux(program, work / "frozen",
                                       capture / "stat-0", capture / "meminfo"),
                         config, false, expected));
  probes.set("missing_memory",
             check_linux(observe_linux(program, work / "missing-memory",
                                       capture / "stat-0", {}),
                         config, false, {}));
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.linux-dashboard-trial/1"));
  receipt.set("goal_sha256", Json::string(goal_pin));
  receipt.set("capture_sha256", Json::string(capture_pin));
  receipt.set("build", built);
  receipt.set("qt_widgets",
              Json::string(run({"pkg-config", "--modversion", "Qt6Widgets"})));
  receipt.set("probes", probes);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Live Qt graphs, frozen source controls and shutdown passed.\n";
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 6 && std::string_view(argv[1]) == "--linux-trial") {
    const auto goal =
        pinned_json(domain / "linux-dashboard-goal.json", argv[2]);
    linux_trial(fs::absolute(argv[5]), goal, argv[2], fs::canonical(argv[3]),
                argv[4]);
    return 0;
  }
  check(argc == 3,
        "Usage: v5-dashboard-trial ORACLE_SHA256 NEW_DIRECTORY or "
        "--linux-trial GOAL_SHA256 CAPTURE_DIR CAPTURE_SHA256 NEW_DIRECTORY");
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

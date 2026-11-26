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
  std::int64_t temperature_capacity = 0;
};

enum class Target { simulated, procfs, nvidia };

std::int64_t bounded(const Json &value, const std::string &name, int limit) {
  if (!value.is_integer() || value.integer() <= 0 || value.integer() > limit)
    throw Unsupported("Invalid dashboard " + name);
  return value.integer();
}

Config admit(const Json &goal, Target target) {
  fields_only(goal, {"schema", "cadence_ms", "timer_ms", "series", "source",
                     "clock", "invalid_sample", "shutdown"});
  const bool live = target != Target::simulated;
  const bool nvidia = target == Target::nvidia;
  const char *schema = nvidia ? "unllm.nvidia-dashboard-goal/1"
                       : live ? "unllm.linux-dashboard-goal/1"
                              : "unllm.simulated-dashboard-goal/1";
  const char *source = nvidia ? "linux_procfs_nvidia_smi"
                       : live ? "linux_procfs"
                              : "simulated";
  check(goal["schema"].text() == schema && goal["source"].text() == source &&
            goal["clock"].text() ==
                (live ? "steady_monotonic_ms" : "scripted_monotonic_ms") &&
            goal["invalid_sample"].text() == "skip_per_series" &&
            goal["shutdown"].text() == "stop_on_close",
        "Unsupported dashboard goal");
  const auto series = goal["series"];
  if (nvidia)
    fields_only(series, {"cpu_utilization", "used_memory", "gpu_temperature"});
  else
    fields_only(series, {"cpu_utilization", "used_memory"});
  const auto cpu = series["cpu_utilization"], memory = series["used_memory"];
  check(cpu["unit"].text() == "percent_basis_points" &&
            memory["unit"].text() == "bytes",
        "Expected separate typed CPU and memory displays");
  fields_only(cpu, {"unit", "capacity"});
  fields_only(memory, {"unit", "capacity"});
  Config config{bounded(goal["cadence_ms"], "cadence", 60000),
                bounded(goal["timer_ms"], "timer", 1000),
                bounded(cpu["capacity"], "CPU history", 1024),
                bounded(memory["capacity"], "memory history", 1024)};
  if (nvidia) {
    const auto gpu = series["gpu_temperature"];
    fields_only(gpu, {"unit", "capacity"});
    check(gpu["unit"].text() == "millicelsius",
          "Expected a typed GPU temperature display");
    config.temperature_capacity = bounded(gpu["capacity"], "GPU history", 1024);
  }
  return config;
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
                     const Defect *defect, Target target = Target::simulated) {
  const auto config = admit(goal, target);
  const bool live = target != Target::simulated;
  const bool nvidia = target == Target::nvidia;
  check(fs::create_directory(dir), "Use a fresh dashboard build directory");
  auto sources = Json::object();
  Args files{"core.h", "core.cpp", "dashboard.h", "dashboard.cpp"};
  if (live)
    files.insert(files.end(), {"linux_metrics.h", "linux_metrics.cpp"});
  else
    files.push_back("dashboard_simulation.cpp");
  if (nvidia)
    files.insert(files.end(),
                 {"nvidia_dashboard.h", "nvidia_dashboard.cpp",
                  "nvidia_temperature.h", "nvidia_temperature.cpp"});
  else if (live)
    files.insert(files.end(), {"linux_dashboard.h", "linux_dashboard.cpp"});
  for (const auto &file : files) {
    auto text = read_file(domain / file);
    if (defect && file == defect->file)
      seed(text, *defect);
    save(dir / file, text);
    sources.set(file, Json::string(sha256(text)));
  }
  const auto cadence =
      "monitor::Milliseconds{" + std::to_string(config.cadence) + "}";
  const std::string entry = nvidia ? "run_nvidia_dashboard"
                            : live ? "run_linux_dashboard"
                                   : "simulate_dashboard";
  const std::string header = nvidia ? "nvidia_dashboard.h"
                             : live ? "linux_dashboard.h"
                                    : "dashboard.h";
  const auto temperature_config =
      nvidia ? ", {" + cadence + ", " +
                   std::to_string(config.temperature_capacity) + "}"
             : "";
  const auto driver = "#include \"" + header + "\"\n\n" +
                      "int main(int argc, char **argv) {\n"
                      "  return monitor::" +
                      entry + "(argc, argv, {{" + cadence + ", " +
                      std::to_string(config.cpu_capacity) + "}, {" + cadence +
                      ", " + std::to_string(config.memory_capacity) + "}, " +
                      std::to_string(config.timer) + "}" + temperature_config +
                      ");\n}\n";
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
  if (nvidia) {
    auto routes = binding["routes"];
    routes.set(
        "gpu_temperature",
        Json::parse(
            R"(["NvidiaTemperatureReader","SamplePoint<GpuMilliCelsius>","TypedPlot<GpuMilliCelsius>"])"));
    binding.set("routes", routes);
    binding.set("gpu_source", Json::parse(R"({
      "program":"/usr/bin/nvidia-smi",
      "identity":"operator-selected GPU UUID",
      "scheduler":"QTimer::timeout",
      "timestamp":"query_start",
      "shutdown":"TemperatureDashboard::closeEvent"
    })"));
  }
  binding.set("goal", goal);
  save(dir / "construction.json", canonical(binding));
  Build build{dir, {"Qt6Widgets"}, {}};
  const Args flags{"-Wall", "-Wextra", "-Werror"};
  Args units{"core", "dashboard"};
  if (nvidia)
    units.insert(units.end(),
                 {"linux_metrics", "nvidia_temperature", "nvidia_dashboard"});
  else if (live)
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
               Json::string(nvidia ? "unllm.nvidia-dashboard-build/1"
                            : live ? "unllm.linux-dashboard-build/1"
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
                   const fs::path &stat, const fs::path &meminfo,
                   const fs::path &query_double = {}, const Args &options = {},
                   const char *probe = "--probe") {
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
  if (!query_double.empty())
    command.insert(command.end(),
                   {"--ro-bind", query_double, "/usr/bin/nvidia-smi"});
  command.insert(command.end(), {"--chdir", "/out", "/program"});
  command.insert(command.end(), options.begin(), options.end());
  command.insert(command.end(), {probe, "/out/observed.json"});
  const auto run = Process(command).finish(after_ms(14000));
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

std::pair<SeriesObservation, SeriesObservation>
check_procfs(const Json &ticks, Config config, bool live, const Json &memory,
             std::size_t max_ticks) {
  SeriesObservation cpu, ram;
  check(ticks.is_array() && ticks.size() > 0 && ticks.size() <= max_ticks,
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
  return {cpu, ram};
}

Json check_linux(const Json &actual, Config config, bool live,
                 const Json &memory) {
  check(canonical(actual["units"]) == R"(["percent_basis_points","bytes"])",
        "Linux dashboard units changed");
  const auto [cpu, ram] =
      check_procfs(actual["ticks"], config, live, memory, 12);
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
  const auto config = admit(goal, Target::procfs);
  check(fs::create_directory(work),
        "Use a fresh Linux dashboard trial directory");
  const auto built =
      build_dashboard(work / "dashboard", goal, nullptr, Target::procfs);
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

constexpr const char *test_uuid = "GPU-00000000-0000-0000-0000-000000000001";

Json displayed_values(const Json &history) {
  auto values = Json::array();
  for (const auto &point : history.items())
    values.push(point.at(1));
  return values;
}

enum class GpuProbe { sequence, unselected, cancel, live };

Json check_nvidia(const Json &trace, const Json &oracle, Config config,
                  GpuProbe mode, const Json &memory) {
  check(canonical(trace["units"]) == canonical(oracle["units"]),
        "Typed dashboard display units changed");
  const bool live = mode == GpuProbe::live;
  const auto [cpu, ram] =
      check_procfs(trace["ticks"], config, live, memory, 80);
  const auto events = trace["gpu"], expected = oracle["frozen_gpu"];
  check(events.is_array(), "Missing GPU completion observations");
  if (mode == GpuProbe::sequence)
    check(events.size() == expected.size(), "Missing fixed GPU observations");
  else if (live)
    check(events.size() >= expected.size(),
          "Insufficient live GPU observations");
  else
    check(events.size() == 0, "An unchecked GPU state fabricated a completion");

  SeriesObservation temperature;
  auto statuses = Json::array();
  for (std::size_t i = 0; i < events.size(); ++i) {
    const auto event = events.at(i);
    const auto status = required_text(event, "status");
    const auto history = event["history"];
    if (live)
      check(status == "reading", "Live GPU query failed: " + canonical(event));
    else {
      const auto reference = expected.at(i);
      check(status == required_text(reference, "status") &&
                event["label"].text() == reference["label"].text() &&
                canonical(displayed_values(history)) ==
                    canonical(reference["history"]),
            "GPU graph and status diverged at completion " + std::to_string(i));
    }
    check_series(
        temperature,
        Json::string(status == "reading" ? "sampled" : "invalid_sample"),
        history, config.temperature_capacity, 200000, {});
    statuses.push(Json::string(status));
  }
  check(canonical(trace["gpu_history"]) == canonical(temperature.samples),
        "Final GPU graph history changed without a completion");
  if (mode == GpuProbe::unselected)
    check(trace["gpu_label"].text() ==
              required_text(oracle, "unselected_label"),
          "Missing GPU selection was not diagnosed");
  auto ink = Json::array();
  for (const int count : {cpu.plotted, ram.plotted, temperature.plotted})
    ink.push(Json::boolean(count > 0));
  check(canonical(trace["graph_ink"]) == canonical(ink),
        "Graph rendering disagreed with the typed series");

  const auto closed = trace["closed"];
  for (const auto *flag :
       {"timer_running", "post_close_tick", "gpu_busy_after_close"})
    check(closed[flag].is_boolean() && !closed[flag].flag(),
          std::string("Shutdown did not clear ") + flag);
  const auto requests = closed["requests_at_close"];
  const auto completions = Json::number(events.size());
  check(requests.is_integer() &&
            canonical(requests) == canonical(closed["requests_after_close"]) &&
            canonical(completions) ==
                canonical(closed["completions_at_close"]) &&
            canonical(completions) ==
                canonical(closed["completions_after_close"]),
        "GPU sampling changed after close");
  const auto pending = closed["gpu_busy_at_close"];
  check(pending.is_boolean() &&
            requests.integer() == std::int64_t(events.size()) + pending.flag(),
        "GPU worker did not keep exactly one request in flight");
  if (mode == GpuProbe::cancel)
    check(pending.flag() &&
              cpu.attempts >= oracle["cancel_min_cpu_ticks"].integer(),
          "Close did not interrupt a query while CPU sampling continued");
  if (mode == GpuProbe::unselected)
    check(!pending.flag(), "Requested temperature without a selected GPU");

  auto result = Json::object();
  result.set("sampled", Json::number(temperature.plotted));
  result.set("gpu_statuses", statuses);
  result.set("gpu_history", displayed_values(temperature.samples));
  result.set("graph_ink", ink);
  result.set("cancelled_in_flight", Json::boolean(mode == GpuProbe::cancel));
  result.set("closed_cleanly", Json::boolean(true));
  return result;
}

Json frozen_gpu_case(const fs::path &program, const fs::path &dir,
                     const fs::path &capture, const fs::path &query,
                     const Json &oracle, Config config, const Json &memory,
                     GpuProbe probe) {
  check(fs::create_directory(dir), "Use a fresh probe directory");
  const bool cancel = probe == GpuProbe::cancel;
  const bool selected = probe != GpuProbe::unselected;
  if (selected)
    save(dir / "temperature-mode", cancel ? "slow\n" : "sequence\n");
  const auto trace =
      observe_linux(program, dir, capture / "stat-0", capture / "meminfo",
                    query, selected ? Args{"--gpu", test_uuid} : Args{},
                    cancel ? "--cancel-probe" : "--probe");
  if (cancel)
    check(read_file(dir / "child-started") == "ready\n" &&
              read_file(dir / "temperature-count") == "1\n" &&
              !fs::exists(dir / "child-completed"),
          "Cancellation control did not start one slow child");
  if (!selected)
    check(!fs::exists(dir / "temperature-count"),
          "Unselected GPU started a temperature process");
  return check_nvidia(trace, oracle, config, probe, memory);
}

void live_gpu_case(const fs::path &program, const fs::path &dir,
                   const fs::path &capture, const std::string &pin,
                   const Json &oracle, Config config) {
  check(sha256(read_file(capture / "SHA256SUMS")) == pin,
        "Frozen GPU capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  auto uuid = read_file(capture / "uuid");
  auto program_hash = read_file(capture / "program-sha256");
  check(uuid.size() == 41 && uuid.back() == '\n' && program_hash.size() == 65 &&
            program_hash.back() == '\n',
        "Invalid NVIDIA capture identity");
  uuid.pop_back();
  program_hash.pop_back();
  check(
      run({"sha256sum", "/usr/bin/nvidia-smi"}).starts_with(program_hash + " "),
      "Installed NVIDIA tool changed from qualification");
  check(fs::create_directory(dir), "Use a fresh live probe directory");
  // Vendor device files are available only to the live host probe.
  const auto observed =
      Process({"/usr/bin/env", "QT_QPA_PLATFORM=offscreen", program, "--gpu",
               uuid, "--probe", dir / "observed.json"},
              dir)
          .finish(after_ms(14000));
  save(dir / "stderr.log", observed.err);
  check(observed.exit_code == 0, "Live temperature dashboard failed");
  const auto trace = Json::parse(read_file(dir / "observed.json"));
  auto result = check_nvidia(trace, oracle, config, GpuProbe::live, {});
  result.set("capture_sha256", Json::string(pin));
  save(dir / "receipt.json", canonical(result));
}

void nvidia_trial(const fs::path &work, const Json &goal, const Json &oracle,
                  const std::string &oracle_pin, const fs::path &capture,
                  const std::string &capture_pin) {
  check(oracle["schema"].text() == "unllm.nvidia-dashboard-oracle/1" &&
            oracle["frozen_gpu"].is_array() && oracle["frozen_gpu"].size() == 7,
        "Incompatible temperature dashboard oracle");
  check(sha256(read_file(capture / "SHA256SUMS")) == capture_pin,
        "Frozen procfs capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  const auto memory = Json::parse(read_file(capture / "expected-memory"));
  check(memory.is_integer() && memory.integer() > 0,
        "Invalid frozen memory reference");
  const auto config = admit(goal, Target::nvidia);
  check(fs::create_directory(work),
        "Use a fresh temperature dashboard directory");

  const auto mock = work / "query-double";
  fs::create_directory(mock);
  const auto mock_source =
      read_file(domain / "nvidia-dashboard-query-double.cpp");
  save(mock / "query.cpp", mock_source);
  Build fixture{mock, {}, {}};
  compiler_check(mock / "compile.log",
                 fixture.compile_unit("query.cpp", "query.o",
                                      {"-Wall", "-Wextra", "-Werror"}));
  compiler_check(mock / "link.log", fixture.link("nvidia-smi", {"query.o"}));
  const auto query = mock / "nvidia-smi";

  const auto built =
      build_dashboard(work / "dashboard", goal, nullptr, Target::nvidia);
  const auto program = work / "dashboard/program";
  auto probes = Json::object();
  probes.set("sequence",
             frozen_gpu_case(program, work / "sequence", capture, query, oracle,
                             config, memory, GpuProbe::sequence));
  probes.set("unselected",
             frozen_gpu_case(program, work / "unselected", capture, query,
                             oracle, config, memory, GpuProbe::unselected));
  probes.set("cancel",
             frozen_gpu_case(program, work / "cancel", capture, query, oracle,
                             config, memory, GpuProbe::cancel));

  // Score mutant behavior with the same judge. A build or launch failure is
  // not a passing negative control.
  fs::create_directory(work / "mutants");
  constexpr std::array gpu_defects{
      Defect{"dropped-gpu-display", "nvidia_dashboard.cpp",
             "plot_.set_history(history_);", "(void)0;"},
      Defect{"abandoned-gpu-query", "nvidia_dashboard.cpp",
             "reader_->cancel();", "(void)0;"}};
  auto mutants = Json::object();
  for (const auto &defect : gpu_defects) {
    const auto dir = work / "mutants" / defect.name;
    const auto manifest = build_dashboard(dir, goal, &defect, Target::nvidia);
    const bool cancel = std::string_view(defect.name) == "abandoned-gpu-query";
    const auto witness = dir / "witness";
    fs::create_directory(witness);
    save(witness / "temperature-mode", cancel ? "slow\n" : "sequence\n");
    const auto trace = observe_linux(
        dir / "program", witness, capture / "stat-0", capture / "meminfo",
        query, {"--gpu", test_uuid}, cancel ? "--cancel-probe" : "--probe");
    const std::string expected =
        cancel ? "Shutdown did not clear gpu_busy_after_close"
               : "GPU graph and status diverged at completion 1";
    bool caught = false;
    try {
      check_nvidia(trace, oracle, config,
                   cancel ? GpuProbe::cancel : GpuProbe::sequence, memory);
    } catch (const std::runtime_error &error) {
      caught = error.what() == expected;
      if (!caught)
        throw;
    }
    check(caught, "Temperature dashboard mutant survived");
    auto result = Json::object();
    result.set("program_sha256", manifest["program_sha256"]);
    result.set("failure", Json::string(expected));
    mutants.set(defect.name, result);
  }

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.nvidia-dashboard-trial/1"));
  receipt.set("oracle_sha256", Json::string(oracle_pin));
  receipt.set("procfs_capture_sha256", Json::string(capture_pin));
  receipt.set("query_source_sha256", Json::string(sha256(mock_source)));
  receipt.set("query_program_sha256", Json::string(sha256(read_file(query))));
  receipt.set("qt_widgets",
              Json::string(run({"pkg-config", "--modversion", "Qt6Widgets"})));
  receipt.set("build", built);
  receipt.set("probes", probes);
  receipt.set("mutants", mutants);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Three offscreen GPU controls passed. Two buildable defects "
               "were detected.\n";
}
} // namespace

int main(int argc, char **argv) try {
  if ((argc == 7 || argc == 9) &&
      std::string_view(argv[1]) == "--nvidia-trial") {
    const auto goal =
        pinned_json(domain / "nvidia-dashboard-goal.json", argv[2]);
    const auto oracle =
        pinned_json(domain / "nvidia-dashboard-oracle.json", argv[3]);
    const auto work = fs::absolute(argv[6]);
    nvidia_trial(work, goal, oracle, argv[3], fs::canonical(argv[4]), argv[5]);
    if (argc == 9) {
      live_gpu_case(work / "dashboard/program", work / "live",
                    fs::canonical(argv[7]), argv[8], oracle,
                    admit(goal, Target::nvidia));
      std::cout << "Live offscreen CPU, memory and GPU graphs passed.\n";
    }
    return 0;
  }
  if (argc == 6 && std::string_view(argv[1]) == "--linux-trial") {
    const auto goal =
        pinned_json(domain / "linux-dashboard-goal.json", argv[2]);
    linux_trial(fs::absolute(argv[5]), goal, argv[2], fs::canonical(argv[3]),
                argv[4]);
    return 0;
  }
  check(argc == 3,
        "Usage: v5-dashboard-trial ORACLE_SHA256 NEW_DIRECTORY or "
        "--linux-trial GOAL_SHA256 CAPTURE_DIR CAPTURE_SHA256 NEW_DIRECTORY or "
        "--nvidia-trial GOAL_SHA256 ORACLE_SHA256 PROCFS_CAPTURE PROCFS_SHA "
        "NEW_DIRECTORY [NVIDIA_CAPTURE NVIDIA_SHA]");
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

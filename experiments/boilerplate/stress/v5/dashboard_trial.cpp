#include "assembly_build.h"
#include "package_record.h"
#include "project_revision.h"
#include <algorithm>
#include <array>
#include <csignal>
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

struct DashboardSources {
  Json files, construction;
  Args units;
};

DashboardSources materialize_dashboard(const fs::path &dir, const Json &goal,
                                       const Defect *defect, Target target) {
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
  Args units{"core", "dashboard"};
  if (nvidia)
    units.insert(units.end(),
                 {"linux_metrics", "nvidia_temperature", "nvidia_dashboard"});
  else if (live)
    units.insert(units.end(), {"linux_metrics", "linux_dashboard"});
  else
    units.push_back("dashboard_simulation");
  units.push_back("main");
  return {sources, binding, units};
}

Json dashboard_manifest(const fs::path &dir, const Json &goal,
                        const DashboardSources &source, const Defect *defect,
                        Target target) {
  auto manifest = Json::object();
  manifest.set("schema",
               Json::string(target == Target::nvidia
                                ? "unllm.nvidia-dashboard-build/1"
                            : target == Target::procfs
                                ? "unllm.linux-dashboard-build/1"
                                : "unllm.simulated-dashboard-build/1"));
  manifest.set("goal_sha256", Json::string(digest(goal)));
  manifest.set("construction_sha256",
               Json::string(digest(source.construction)));
  manifest.set("sources", source.files);
  manifest.set("program_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  if (defect)
    manifest.set("defect", Json::string(defect->name));
  save(dir / "manifest.json", canonical(manifest));
  return manifest;
}

Json build_dashboard(const fs::path &dir, const Json &goal,
                     const Defect *defect, Target target = Target::simulated) {
  const auto source = materialize_dashboard(dir, goal, defect, target);
  Build build{dir, {"Qt6Widgets"}, {}};
  const Args flags{"-Wall", "-Wextra", "-Werror"};
  for (const auto &unit : source.units) {
    const auto object = unit + ".o";
    compiler_check(dir / (unit + ".log"),
                   build.compile_unit(unit + ".cpp", object, flags));
    build.objects.push_back(object);
  }
  compiler_check(dir / "link.log", build.link("program", build.objects));
  return dashboard_manifest(dir, goal, source, defect, target);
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

Json apply_cadence_delta(const Json &accepted, const Json &delta) {
  fields_only(delta, {"cadence_ms"});
  const auto change = delta["cadence_ms"];
  fields_only(change, {"from", "to"});
  check(change["from"].is_integer() &&
            change["from"].integer() == accepted["cadence_ms"].integer(),
        "Cadence delta contradicts accepted value");
  const auto next = bounded(change["to"], "cadence", 60000);
  check(next != change["from"].integer(),
        "Cadence delta leaves goal unchanged");
  auto goal = accepted.clone();
  goal.set("cadence_ms", Json::number(next));
  admit(goal, Target::nvidia);
  return goal;
}

Json check_cadence(const Json &trace, const Json &timing) {
  auto within = [](std::int64_t elapsed, const Json &limits,
                   const char *diagnostic) {
    check(limits.is_array() && limits.size() == 2 &&
              limits.at(0).is_integer() && limits.at(1).is_integer(),
          "Invalid frozen timing interval");
    check(elapsed >= limits.at(0).integer() &&
              elapsed <= limits.at(1).integer(),
          diagnostic);
  };
  // A delayed first tick can coalesce startup slots. Measure settled
  // sampling after that initial observation while keeping the same bands.
  const auto indexes = timing["memory_sample_indexes"];
  check(indexes.is_array() && indexes.size() == 2 &&
            indexes.at(0).is_integer() && indexes.at(1).is_integer() &&
            indexes.at(0).integer() == 1 && indexes.at(1).integer() == 4,
        "Invalid memory cadence sample indexes");
  Json memory;
  for (const auto &tick : trace["ticks"].items()) {
    const auto samples = tick.at(3);
    if (samples.size() == 5) {
      memory = samples;
      break;
    }
  }
  check(memory.size() == 5, "Timing oracle needs five memory samples");
  const auto memory_span =
      memory.at(4).at(0).integer() - memory.at(1).at(0).integer();
  within(memory_span, timing["memory_span_ms"],
         "Memory plot cadence differs from the revision oracle");
  const auto gpu = trace["gpu"];
  const auto early = gpu.at(1)["history"], later = gpu.at(5)["history"];
  check(early.size() == 1 && later.size() > 0,
        "Timing oracle needs the selected GPU readings");
  const auto gpu_span =
      later.at(later.size() - 1).at(0).integer() - early.at(0).at(0).integer();
  within(gpu_span, timing["gpu_span_ms"],
         "GPU plot cadence differs from the revision oracle");
  auto measured = Json::object();
  measured.set("memory_span_ms", Json::number(memory_span));
  measured.set("gpu_span_ms", Json::number(gpu_span));
  return measured;
}

struct RevisionOracle {
  Json gpu;
  std::string oracle_pin, fixture_pin;
  fs::path capture, query;
  Json expected_memory;

  Json verify(const fs::path &program, const fs::path &observed,
              const Json &goal, const Json &timing) const {
    check(fs::create_directory(observed),
          "Use a fresh dashboard evidence directory");
    const auto config = admit(goal, Target::nvidia);
    auto checks = Json::object();
    for (const auto &[name, mode] :
         {std::pair{"sequence", GpuProbe::sequence},
          std::pair{"unselected", GpuProbe::unselected},
          std::pair{"cancel", GpuProbe::cancel}})
      checks.set(name, frozen_gpu_case(program, observed / name, capture, query,
                                       gpu, config, expected_memory, mode));
    const auto trace =
        Json::parse(read_file(observed / "sequence/observed.json"));
    save(observed / "timing.json", canonical(check_cadence(trace, timing)));
    auto verdict = Json::object();
    verdict.set("status", Json::string("passed"));
    verdict.set("binary_sha256", Json::string(sha256(read_file(program))));
    verdict.set("goal_sha256", Json::string(digest(goal)));
    verdict.set("oracle_sha256", Json::string(oracle_pin));
    verdict.set("timing_fixture_sha256", Json::string(fixture_pin));
    verdict.set("checks", checks);
    verdict.set("timing_bounds", timing);
    return verdict;
  }
};

struct RevisionBuild {
  Json actions, artifacts, verification, sources;
  std::int64_t build_ms;
};

RevisionBuild build_dashboard_revision(const fs::path &stage, const Json &goal,
                                       const Json &environment,
                                       const PriorObjects &prior,
                                       const RevisionOracle &oracle,
                                       const Json &timing,
                                       const fs::path &evidence) {
  using namespace std::chrono;
  const auto start = steady_clock::now();
  check(fs::create_directory(stage), "Use a fresh dashboard revision stage");
  const auto project = stage / "project";
  const auto source =
      materialize_dashboard(project, goal, nullptr, Target::nvidia);
  auto objects = Json::object(), actions = Json::object();
  Build build{project, {"Qt6Widgets"}, {}};
  for (const auto &stem : source.units) {
    auto action = Json::object();
    const ObjectUnit unit{
        stem + ".cpp", stem + ".o", {"-Wall", "-Wextra", "-Werror"}};
    objects.set(unit.object,
                materialize_object(build, unit, environment, prior, action));
    actions.set(unit.source, action);
    build.objects.push_back(unit.object);
  }
  compiler_check(project / "link.log", build.link("program", build.objects));
  auto ledger = Json::object();
  ledger.set("schema", Json::string("unllm.incremental-objects/1"));
  ledger.set("objects", objects);
  ledger.set("link_order", strings_json(build.objects));
  ledger.set("environment", environment);
  save(project / "objects.json", canonical(ledger));
  save(project / "source-map.json",
       canonical(source.construction["configuration_source"]));
  const auto emitted =
      dashboard_manifest(project, goal, source, nullptr, Target::nvidia);
  save(project / "materialization.json", canonical(emitted));
  save(stage / "requirements.json", canonical(goal));
  save(stage / "emission.json", canonical(source.construction));
  const auto build_ms =
      duration_cast<milliseconds>(steady_clock::now() - start).count();
  const auto verification =
      oracle.verify(project / "program", evidence, goal, timing);
  save(stage / "verification.json", canonical(verification));
  auto artifacts = Json::object();
  auto pin = [&](const std::string &file) {
    artifacts.set(file, Json::string(sha256(read_file(stage / file))));
  };
  for (const auto &[path, hash] : source.files.members())
    pin("project/" + path);
  for (const auto &object : build.objects)
    pin("project/" + object);
  for (const auto *path :
       {"project/materialization.json", "project/source-map.json",
        "project/objects.json", "project/program", "requirements.json",
        "emission.json", "verification.json"})
    pin(path);
  save(evidence / "actions.json", canonical(actions));
  return {actions, artifacts, verification, source.files, build_ms};
}

Json dashboard_revision_record(const std::string &project,
                               const std::string &parent, const Json &delta,
                               const Json &artifacts) {
  auto record = Json::object();
  record.set("schema", Json::string("unllm.project-revision/1"));
  record.set("project_sha256", Json::string(project));
  record.set("parent_revision_sha256",
             parent.empty() ? Json{} : Json::string(parent));
  record.set("goal_delta", delta);
  record.set("artifacts", artifacts);
  return record;
}

void refused(const std::function<void()> &attempt, const char *reason) {
  try {
    attempt();
  } catch (const std::runtime_error &error) {
    check(error.what() == std::string_view(reason),
          "Unexpected dashboard refusal: " + std::string(error.what()));
    return;
  }
  throw std::runtime_error("Dashboard revision control was admitted");
}

std::string publish_with_restart(const fs::path &root,
                                 ProjectRevisionStore &store,
                                 const std::string &parent,
                                 const Json &record) {
  const auto id = digest(record);
  save(root / "staged/ready/revision.json", canonical(record));
  const auto tool =
      fs::canonical("/proc/self/exe").parent_path() / "v5-publication-trial";
  Process publisher({tool, "--publish", root, parent, id, "hold"});
  const auto intent = publisher.line(after_ms(10000));
  check(intent.size() == 64 &&
            intent.find_first_not_of("0123456789abcdef") == std::string::npos &&
            store.current() == parent &&
            fs::exists(store.directory(id) / "revision.json"),
        "Dashboard publication did not stop at a sealed candidate");
  check(::kill(-publisher.pid(), SIGKILL) == 0,
        "Cannot stop owned dashboard publisher");
  check(publisher.finish(after_ms(5000)).exit_code == 128 + SIGKILL &&
            store.current() == parent,
        "Interrupted publication changed the active dashboard");
  check(run({tool, "--activate", root, intent}) == "activated\n" &&
            store.current() == id,
        "Dashboard recovery did not activate the sealed revision");
  return intent;
}

void nvidia_revision(const fs::path &work, const fs::path &archive,
                     const Json &fixture, const std::string &fixture_pin,
                     const Json &oracle, const std::string &oracle_pin,
                     const fs::path &capture, const std::string &capture_pin,
                     const fs::path &live_capture = {},
                     const std::string &live_pin = {}) {
  check(fixture["schema"].text() == "unllm.dashboard-revision-development/1",
        "Unsupported dashboard revision fixture");
  const auto goal = pinned_json(domain / "nvidia-dashboard-goal.json",
                                required_text(fixture, "parent_goal_sha256"));
  const auto reference_pin = required_text(fixture, "parent_trial_sha256");
  const auto reference = pinned_json(archive / "receipt.json", reference_pin);
  const auto parent_manifest = reference["build"];
  check(reference["schema"].text() == "unllm.nvidia-dashboard-trial/1" &&
            reference["oracle_sha256"].text() == oracle_pin &&
            reference["procfs_capture_sha256"].text() == capture_pin &&
            parent_manifest["goal_sha256"].text() == digest(goal),
        "Saved dashboard does not match the pinned parent goal and oracle");
  check(sha256(read_file(capture / "SHA256SUMS")) == capture_pin,
        "Frozen dashboard capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  for (const auto &[name, hash] : parent_manifest["sources"].members())
    check(sha256(read_file(archive / "dashboard" / name)) == hash.text(),
          "Saved dashboard source changed");
  check(sha256(read_file(archive / "dashboard/program")) ==
            required_text(parent_manifest, "program_sha256"),
        "Saved dashboard binary changed");
  const auto query = archive / "query-double/nvidia-smi";
  check(sha256(read_file(query)) ==
            required_text(reference, "query_program_sha256"),
        "Saved GPU query fixture changed");
  const RevisionOracle judge{
      oracle,  oracle_pin, fixture_pin,
      capture, query,      Json::parse(read_file(capture / "expected-memory"))};
  const auto before = fixture["timing"]["parent"],
             after = fixture["timing"]["revised"];
  const auto delta = fixture["delta"];
  const auto revised = apply_cadence_delta(goal, delta);
  check(fs::create_directory(work), "Use a fresh dashboard revision run");
  const auto root = fs::canonical(work) / "generated-project";
  ProjectRevisionStore store(root);
  const auto note = root / "user-notes.txt";
  const std::string annotation = "Local dashboard settings notes.\n";
  save(note, annotation);
  const auto project = sha256(reference_pin + ":dashboard");
  const auto environment = tool_environment({"Qt6Widgets"});
  const auto initial = root / "staged/initial";
  const auto original = build_dashboard_revision(
      initial, goal, environment, {}, judge, before, work / "parent-checks");
  check(read_file(initial / "project/materialization.json") ==
            canonical(parent_manifest),
        "Rebuilt baseline differs from the accepted dashboard build");
  const auto parent_record =
      dashboard_revision_record(project, {}, {}, original.artifacts);
  const auto parent = store.publish(initial, parent_record, {});
  const auto prev = store.directory(parent) / "project";
  const PriorObjects prior{prev, Json::parse(read_file(prev / "objects.json"))};
  refused([&] { apply_cadence_delta(goal, fixture["conflict"]); },
          "Cadence delta contradicts accepted value");
  const auto old_trace =
      Json::parse(read_file(work / "parent-checks/sequence/observed.json"));
  refused([&] { check_cadence(old_trace, after); },
          "Memory plot cadence differs from the revision oracle");
  check(store.current() == parent,
        "A refused revision changed the active dashboard");

  const auto ready = root / "staged/ready";
  const auto warm =
      build_dashboard_revision(ready, revised, environment, prior, judge, after,
                               work / "incremental-checks");
  const auto cold =
      build_dashboard_revision(work / "clean", revised, environment, {}, judge,
                               after, work / "clean-checks");
  check(warm.actions.size() == 6 &&
            warm.sources.size() == original.sources.size(),
        "Dashboard source or unit count changed");
  for (const auto &[file, action] : warm.actions.members())
    check(action["action"].text() ==
                  (file == "main.cpp" ? "compiled" : "reused") &&
              cold.actions[file]["action"].text() == "compiled",
          "Unexpected incremental or clean action: " + file);
  for (const auto &[file, pin] : original.sources.members())
    check((pin.text() == warm.sources[file].text()) == (file != "main.cpp"),
          "Unexpected source change: " + file);
  const auto record =
      dashboard_revision_record(project, parent, delta, warm.artifacts);
  check(canonical(record) == canonical(dashboard_revision_record(
                                 project, parent, delta, cold.artifacts)),
        "Clean and incremental dashboard revision records differ");
  const auto intent = publish_with_restart(root, store, parent, record);
  const auto child = store.current();
  check((canonical(store.open(child)) == canonical(record)),
        "Published revision differs");
  if (!live_capture.empty())
    live_gpu_case(store.directory(child) / "project/program",
                  work / "live-revised", live_capture, live_pin, oracle,
                  admit(revised, Target::nvidia));

  const auto edited_root = fs::canonical(work) / "manual-edit-control";
  ProjectRevisionStore edited(edited_root);
  fs::copy_file(root / "current.json", edited_root / "current.json");
  fs::copy(store.directory(child), edited.directory(child),
           fs::copy_options::recursive);
  const auto manual = edited.directory(child) / "project/main.cpp";
  const auto bytes = read_file(manual) + "\n// Local edit.\n";
  save(manual, bytes);
  refused([&] { edited.rollback(child); },
          "Revision artifact changed: project/main.cpp");
  check(read_file(manual) == bytes && edited.current() == child,
        "Refused rollback changed the manual edit");

  check(store.rollback(child) == parent && store.current() == parent &&
            read_file(note) == annotation &&
            canonical(store.open(parent)) == canonical(parent_record) &&
            canonical(store.open(child)) == canonical(record),
        "Rollback did not preserve the saved dashboard revisions");
  refused([&] { store.resume_publication(intent); },
          "Publication intent is stale");
  const auto restored_program =
      store.directory(store.current()) / "project/program";
  const auto restored =
      judge.verify(restored_program, work / "restored-checks", goal, before);
  check(canonical(restored) == canonical(original.verification),
        "Restored dashboard differs from the parent");
  if (!live_capture.empty())
    live_gpu_case(restored_program, work / "live-restored", live_capture,
                  live_pin, oracle, admit(goal, Target::nvidia));
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.dashboard-revision-trial/1"));
  receipt.set("reference_sha256", Json::string(reference_pin));
  receipt.set("delta", delta);
  receipt.set("parent_revision", Json::string(parent));
  receipt.set("revised_revision", Json::string(child));
  receipt.set("restored_revision", Json::string(store.current()));
  receipt.set("incremental_actions", warm.actions);
  receipt.set("clean_actions", cold.actions);
  receipt.set("parent_program_sha256", original.verification["binary_sha256"]);
  receipt.set("revised_program_sha256", warm.verification["binary_sha256"]);
  receipt.set("clean_match", Json::boolean(true));
  receipt.set("recovered_after_seal", Json::boolean(true));
  receipt.set(
      "refusals",
      Json::parse(
          R"(["conflicting_delta","old_cadence","manual_edit","stale_intent"])"));
  receipt.set("user_file_sha256", Json::string(sha256(read_file(note))));
  save(work / "receipt.json", canonical(receipt));
  auto timings = Json::object();
  timings.set("parent_build_ms", Json::number(original.build_ms));
  timings.set("incremental_build_ms", Json::number(warm.build_ms));
  timings.set("clean_build_ms", Json::number(cold.build_ms));
  save(work / "build-times.json", canonical(timings));
  std::cout << "Rebuilt one dashboard unit, reused five, recovered publication "
               "and verified rollback.\n";
}
} // namespace

int main(int argc, char **argv) try {
  if ((argc == 8 || argc == 10) &&
      std::string_view(argv[1]) == "--nvidia-revision") {
    const auto oracle =
        pinned_json(domain / "nvidia-dashboard-oracle.json", argv[2]);
    const auto fixture =
        pinned_json(domain / "dashboard-revision.json", argv[3]);
    nvidia_revision(fs::absolute(argv[7]), fs::canonical(argv[4]), fixture,
                    argv[3], oracle, argv[2], fs::canonical(argv[5]), argv[6],
                    argc == 10 ? fs::canonical(argv[8]) : fs::path{},
                    argc == 10 ? argv[9] : "");
    return 0;
  }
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
        "NEW_DIRECTORY [NVIDIA_CAPTURE NVIDIA_SHA] or "
        "--nvidia-revision ORACLE_SHA FIXTURE_SHA ARCHIVE PROCFS_CAPTURE "
        "PROCFS_SHA "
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

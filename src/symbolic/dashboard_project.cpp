#include "unllm/symbolic/dashboard_project.h"
#include "gui_json.h"
#include "unllm/symbolic/gui_target.h"

#include <algorithm>
#include <sstream>
#include <string_view>

namespace unllm::native {
namespace {
namespace fs = std::filesystem;
using Args = std::vector<std::string>;

void check(bool good, const std::string &message) {
  if (!good)
    throw Unsupported(message);
}

std::int64_t bounded(const Json &value, const std::string &name, int limit) {
  if (!value.is_integer() || value.integer() <= 0 || value.integer() > limit)
    throw Unsupported("Invalid dashboard " + name);
  return value.integer();
}

Args qt_flags(const char *selection, Deadline deadline) {
  const auto query = Process({"/usr/bin/pkg-config", selection, "Qt6Widgets"})
                         .finish(std::min(deadline, after_ms(15000)));
  check(query.exit_code == 0,
        "Cannot locate Qt6 Widgets for dashboard construction");
  std::istringstream stream(query.out);
  Args result;
  for (std::string flag; stream >> flag;)
    result.push_back(flag);
  return result;
}

void compile(const fs::path &dir, const std::string &log, const Args &args,
             Deadline deadline) {
  const auto result =
      Process(args, dir).finish(std::min(deadline, after_ms(60000)));
  gui::write(dir / log, result.out + result.err);
  if (result.exit_code)
    throw std::runtime_error("Dashboard build failed. See " +
                             (dir / log).string());
}
} // namespace

bool is_simulated_dashboard_goal(const Json &goal) {
  return goal["schema"].text().starts_with("unllm.simulated-dashboard-goal/");
}

DashboardProjectConfig admit_dashboard(const Json &goal,
                                       DashboardTarget target) {
  fields_only(goal, {"schema", "cadence_ms", "timer_ms", "series", "source",
                     "clock", "invalid_sample", "shutdown"});
  const bool live = target != DashboardTarget::simulated;
  const bool nvidia = target == DashboardTarget::nvidia;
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
  DashboardProjectConfig config{
      bounded(goal["cadence_ms"], "cadence", 60000),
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

DashboardSources materialize_dashboard_project(const fs::path &dir,
                                               const Json &goal,
                                               DashboardTarget target,
                                               const fs::path &resources,
                                               const fs::path &live_sources) {
  const auto config = admit_dashboard(goal, target);
  const bool live = target != DashboardTarget::simulated;
  const bool nvidia = target == DashboardTarget::nvidia;
  check(!live || !live_sources.empty(),
        "Missing live dashboard source directory");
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
    const bool shared = file == "core.h" || file == "core.cpp" ||
                        file == "dashboard.h" || file == "dashboard.cpp" ||
                        file == "dashboard_simulation.cpp";
    const auto root =
        shared ? resources / "resources/targets/dashboard" : live_sources;
    auto text = read_file(root / file);
    gui::write(dir / file, text);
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
  gui::write(dir / "main.cpp", driver);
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
  gui::write(dir / "construction.json", canonical(binding));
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

Json record_dashboard_project(const fs::path &dir, const Json &goal,
                              const DashboardSources &source,
                              DashboardTarget target,
                              const std::string &defect) {
  auto manifest = Json::object();
  manifest.set("schema",
               Json::string(target == DashboardTarget::nvidia
                                ? "unllm.nvidia-dashboard-build/1"
                            : target == DashboardTarget::procfs
                                ? "unllm.linux-dashboard-build/1"
                                : "unllm.simulated-dashboard-build/1"));
  manifest.set("goal_sha256", Json::string(digest(goal)));
  manifest.set("construction_sha256",
               Json::string(digest(source.construction)));
  manifest.set("sources", source.files);
  manifest.set("program_sha256",
               Json::string(sha256(read_file(dir / "program"))));
  if (!defect.empty())
    manifest.set("defect", Json::string(defect));
  gui::write(dir / "manifest.json", canonical(manifest));
  return manifest;
}

void compile_dashboard_project(const fs::path &dir,
                               const DashboardSources &source,
                               Deadline deadline) {
  Args compiler{"/usr/bin/c++", "-std=c++17", "-fPIC", "-Ibricks"};
  const auto cflags = qt_flags("--cflags", deadline);
  compiler.insert(compiler.end(), cflags.begin(), cflags.end());
  compiler.insert(compiler.end(), {"-Wall", "-Wextra", "-Werror"});
  Args link{"/usr/bin/c++", "-o", "program"};
  for (const auto &unit : source.units) {
    const auto object = unit + ".o";
    auto command = compiler;
    command.insert(command.end(), {"-c", unit + ".cpp", "-o", object});
    compile(dir, unit + ".log", command, deadline);
    link.push_back(object);
  }
  const auto libs = qt_flags("--libs", deadline);
  link.insert(link.end(), libs.begin(), libs.end());
  compile(dir, "link.log", link, deadline);
}

Json build_simulated_dashboard(const Json &goal, const fs::path &resources,
                               const fs::path &artifacts, Deadline deadline,
                               bool emit_only) {
  constexpr auto target = DashboardTarget::simulated;
  admit_dashboard(goal, target);
  const auto job = fresh_gui_directory(artifacts, "dashboard") / "project";
  const auto source =
      materialize_dashboard_project(job, goal, target, resources);

  auto report = gui::obj(
      {{"route", gui::str("simulated_dashboard")},
       {"language", gui::str("cpp")},
       {"status", gui::str(emit_only ? "emitted" : "built")},
       {"source", gui::str((job / "main.cpp").string())},
       {"job", gui::str(job.string())},
       {"specification", goal},
       {"construction", source.construction},
       {"source_sha256", source.files},
       {"text",
        gui::str((emit_only ? "Emitted dashboard sources: "
                            : "Built dashboard for behavioral verification: ") +
                 job.string())}});
  if (!emit_only) {
    compile_dashboard_project(job, source, deadline);
    report.set("program", gui::str((job / "program").string()));
    report.set("project_manifest",
               record_dashboard_project(job, goal, source, target));
  }
  gui::write(job / "report.json", canonical(report) + "\n");
  return report;
}
} // namespace unllm::native

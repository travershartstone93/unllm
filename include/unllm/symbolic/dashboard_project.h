#pragma once

#include "process.h"

namespace unllm::native {
enum class DashboardTarget { simulated, procfs, nvidia };

struct DashboardProjectConfig {
  std::int64_t cadence, timer, cpu_capacity, memory_capacity;
  std::int64_t temperature_capacity = 0;
};

struct DashboardSources {
  Json files, construction;
  std::vector<std::string> units;
};

bool is_simulated_dashboard_goal(const Json &goal);
DashboardProjectConfig admit_dashboard(const Json &goal,
                                       DashboardTarget target);
DashboardSources
materialize_dashboard_project(const std::filesystem::path &dir,
                              const Json &goal, DashboardTarget target,
                              const std::filesystem::path &resources,
                              const std::filesystem::path &live_sources = {});
void compile_dashboard_project(const std::filesystem::path &dir,
                               const DashboardSources &source,
                               Deadline deadline);
Json record_dashboard_project(const std::filesystem::path &dir,
                              const Json &goal, const DashboardSources &source,
                              DashboardTarget target,
                              const std::string &defect = {});
Json build_simulated_dashboard(const Json &goal,
                               const std::filesystem::path &resources,
                               const std::filesystem::path &artifacts,
                               Deadline deadline, bool emit_only);
} // namespace unllm::native

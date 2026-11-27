#pragma once

#include "dashboard_procfs_checks.h"

namespace v5 {

inline Json displayed_values(const Json &history) {
  auto values = Json::array();
  for (const auto &point : history.items())
    values.push(point.at(1));
  return values;
}

enum class GpuProbe { sequence, unselected, cancel, live };

inline Json check_nvidia(const Json &trace, const Json &oracle, DashboardProjectConfig config,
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
} // namespace v5

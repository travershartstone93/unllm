#pragma once

#include "transfer_support.h"
#include "unllm/symbolic/dashboard_project.h"
#include <algorithm>
#include <limits>

namespace v5 {

struct SeriesObservation {
  int attempts = 0, plotted = 0;
  Json samples = Json::array();
};

inline void check_series(SeriesObservation &series, const Json &state,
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

inline std::pair<SeriesObservation, SeriesObservation>
check_procfs(const Json &ticks, DashboardProjectConfig config, bool live, const Json &memory,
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

inline Json check_linux(const Json &actual, DashboardProjectConfig config, bool live,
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
} // namespace v5

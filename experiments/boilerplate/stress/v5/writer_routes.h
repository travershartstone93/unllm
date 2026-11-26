// A ranked terminal binding must still have a complete route from the input.
#pragma once
#include "port_reachability.h"
#include "transfer_support.h"
#include <algorithm>
namespace v5 {
template <class Plan>
Json plan_writers(const Json &providers, const std::string &output,
                  const std::string &preferred, const std::string &excluded,
                  size_t budget, Json &report, Plan plan_for,
                  const std::string &last_output = {}) {
  std::vector<Json> writers;
  std::vector<PortEdge> adapters;
  for (auto row : providers.items()) {
    if (row["effect"].null() && row["to"].text() == "out:" + output)
      writers.push_back(row);
    if (!last_output.empty() && row["effect"].null() &&
        row["id"].text() != excluded)
      adapters.push_back({required_text(row, "id"), required_text(row, "from"),
                          required_text(row, "to")});
  }
  auto first =
      std::find_if(writers.begin(), writers.end(), [&](const Json &row) {
        return required_text(row, "id") == preferred;
      });
  check(first != writers.end(),
        "Preferred writer is absent from this output format");
  std::rotate(writers.begin(), first, first + 1);
  auto tries = Json::array();
  report.set("writer_attempts", tries);
  Json last;
  for (const auto &row : writers) {
    const auto id = required_text(row, "id");
    if (id == excluded)
      continue;
    if (tries.size() == budget) {
      report.set("status", Json::string("writer_budget_exhausted"));
      return {};
    }
    auto trial = Json::object();
    trial.set("binding", row["id"]);
    trial.set("required_input", row["from"]);
    if (!last_output.empty()) {
      // After the final requested operation only effect-free adapters may run.
      // This is a necessary structural condition. The native planner still
      // checks the concrete route and all its obligations.
      auto ports = reachable_ports(adapters, required_text(row, "from"), true);
      if (!ports.contains(last_output)) {
        trial.set("status", Json::string("unreachable_writer_input"));
        trial.set("last_output", Json::string(last_output));
        tries.push(trial);
        continue;
      }
    }
    last = plan_for(tries.size(), id);
    trial.set("status", last["status"]);
    trial.set("steps", last["plan"]["steps"]);
    trial.set("typed_gaps", last["typed_gaps"]);
    tries.push(trial);
    if (last["status"].text() == "complete") {
      const auto steps = last["plan"]["steps"], gaps = last["typed_gaps"];
      check(
          steps.is_array() && steps.size() && gaps.is_array() && !gaps.size() &&
              steps.at(steps.size() - 1)["provider"].text() == id &&
              steps.at(steps.size() - 1)["from"].text() == row["from"].text() &&
              steps.at(steps.size() - 1)["to"].text() == row["to"].text(),
          "Wrong or incomplete terminal binding");
      return last;
    }
  }
  report.set("status", Json::string("wiring_incomplete"));
  if (!last.null())
    report.set("gaps", last["typed_gaps"]);
  return {};
}
} // namespace v5

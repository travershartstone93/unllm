#pragma once
#include "unllm/symbolic/common.h"
#include <set>

namespace unllm::native {
struct GoalGap : std::runtime_error {
  using runtime_error::runtime_error;
};
struct BoundReport {
  Json operations, trace;
  std::string reader_id;
};
BoundReport bind_report_goal(const Json &goal, const std::string &input,
                             const std::string &output,
                             const std::string &request, const Json &catalog,
                             const std::set<std::string> &available);
bool reader_accepts_fields(const Json &source, const std::string &selectors);
} // namespace unllm::native

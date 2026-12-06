#pragma once

#include "transfer_support.h"

namespace v5 {
inline constexpr auto standard_goal_version = "unllm.standard-program-goal/1";
Json resolve_standard_program(const fs::path &package, const std::string &pin,
                              const Json &goal, bool development = false);
int build_standard_program(const fs::path &package, const std::string &pin, const Json &goal,
                           const fs::path &directory, const fs::path &tools, bool development);
} // namespace v5

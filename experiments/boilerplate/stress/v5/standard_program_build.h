#pragma once

#include "transfer_support.h"
#include "unllm/reviewed_file_conversion.h"

namespace v5 {
inline constexpr auto standard_goal_version = "unllm.standard-program-goal/1";
inline constexpr auto max_standard_artifact_bytes = 64 * 1024 * 1024;
inline bool standard_file_goal(const std::string &version) {
  return version == standard_goal_version || version == unllm::file_conversion::version;
}
void validate_standard_goal(const Json &goal);
Json resolve_standard_program(const fs::path &package, const std::string &pin,
                              const Json &goal, bool development = false);
int build_standard_program(const fs::path &package, const std::string &pin, const Json &goal,
                           const fs::path &directory, const fs::path &tools, bool development,
                           std::string_view reviewed_identity = {});
} // namespace v5

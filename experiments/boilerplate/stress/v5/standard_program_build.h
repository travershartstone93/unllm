#pragma once

#include "transfer_support.h"
#include "unllm/catalog_search_choice.h"
#include "unllm/reviewed_file_conversion.h"

namespace v5 {
inline constexpr auto standard_goal_version = "unllm.standard-program-goal/1";
using unllm::ordered_filter_goal_version;
inline constexpr auto max_standard_artifact_bytes = 64 * 1024 * 1024;
inline bool standard_file_goal(const std::string &version) {
  return version == standard_goal_version || version == ordered_filter_goal_version ||
      version == unllm::signed_bitwise_goal_version || version == unllm::integer_polynomial_goal_version ||
      version == unllm::file_conversion::version;
}
Json standard_filter_projection(const Json &record, const Json &claims, std::string_view relation, bool count);
void validate_standard_goal(const Json &goal);
Json resolve_standard_program(const fs::path &package, const std::string &pin,
                              const Json &goal, bool development = false, bool stream_child = false);
int build_standard_program(const fs::path &package, const std::string &pin, const Json &goal,
                           const fs::path &directory, const fs::path &tools, bool development,
                           std::string_view reviewed_identity = {});
} // namespace v5

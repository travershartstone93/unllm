#pragma once

#include "unllm/symbolic/process.h"
#include <optional>

namespace unllm::native {
std::optional<std::string>
refine_search_composition(const Json &goal, const std::filesystem::path &repo,
                          const std::filesystem::path &source,
                          const std::string &original, Deadline deadline,
                          Json &evidence);
std::optional<std::string>
refine_search_recurrence(const Json &probe, const std::filesystem::path &repo,
                         const std::filesystem::path &source,
                         const std::string &original, Deadline deadline,
                         Json &evidence);
}

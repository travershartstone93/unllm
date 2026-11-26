#pragma once
#include "unllm/symbolic/process.h"
#include <optional>

namespace unllm::native {
bool dispatch_identifier(const std::string &value);
std::optional<std::string>
repair_missing_dispatch(const Json &probe, const std::filesystem::path &repo,
                        const std::filesystem::path &source,
                        const std::string &original, Deadline deadline,
                        Json &evidence);
}

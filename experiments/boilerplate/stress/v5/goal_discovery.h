#pragma once
#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
Json discover(const std::filesystem::path &package, const std::string &pin,
              const Json &selection);
} // namespace unllm::native::experiment

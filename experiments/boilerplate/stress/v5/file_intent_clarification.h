#pragma once

#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
Json clarify_file_request(const std::filesystem::path &registry,
                          const std::filesystem::path &request,
                          const std::filesystem::path &submissions, bool propose_formats);
} // namespace unllm::native::experiment

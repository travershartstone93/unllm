#pragma once
#include "unllm/symbolic/process.h"

namespace unllm::native {
Json build_repository_task(const Json &spec, const std::filesystem::path &artifacts,
                           Deadline deadline);
}

#pragma once
#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
Json review_draft(const Json &draft);
Json guide_draft(const Json &registry, const Json &draft, const char *answer);
} // namespace unllm::native::experiment

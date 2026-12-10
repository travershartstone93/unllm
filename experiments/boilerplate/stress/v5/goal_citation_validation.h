#pragma once
#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
inline constexpr std::size_t goal_request_byte_limit = 32768;
inline constexpr std::size_t goal_requirement_limit = 128;
Json check_citations(const Json &input);
} // namespace unllm::native::experiment

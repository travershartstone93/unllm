#pragma once
#include "unllm/symbolic/common.h"

namespace v5 {
unllm::native::Json check_semantic_refusal(const unllm::native::Json &task,
                                          const std::string &catalog,
                                          int exit_code,
                                          const unllm::native::Json &decision,
                                          const unllm::native::Json &gap,
                                          const unllm::native::Json &emission);
} // namespace v5

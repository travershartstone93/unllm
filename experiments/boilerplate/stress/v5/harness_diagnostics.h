#pragma once
#include "unllm/symbolic/common.h"

namespace v5 {
std::string diagnostic_artifact(const std::filesystem::path &work,
                                const std::filesystem::path &relative,
                                unllm::native::Json &artifacts);

unllm::native::Json check_semantic_refusal(const unllm::native::Json &task,
                                          const std::string &catalog,
                                          int exit_code,
                                          const unllm::native::Json &decision,
                                          const unllm::native::Json &gap,
                                          const unllm::native::Json &emission);

unllm::native::Json check_typed_compile_refusal(const std::filesystem::path &work,
                                               const unllm::native::Json &inputs,
                                               unllm::native::Json &artifacts);
} // namespace v5

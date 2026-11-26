#pragma once
#include "unllm/symbolic/common.h"
namespace hard_suite {
void verify_gold(const unllm::native::Json &tasks,
                 const unllm::native::Json &gold,
                 const unllm::native::Json &inputs);
}

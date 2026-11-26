#pragma once

#include "unllm/symbolic/common.h"

namespace unllm::native {
// Bind one representative-row choice to its evidence and expand all uses of
// that row in the report. Returns trace data for the provider receipt.
Json bind_row_choice(Json &report, const Json &goal, const std::string &request,
                     const Json &source_fields, const Json &evidence,
                     bool positional_columns);
} // namespace unllm::native

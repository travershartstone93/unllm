#pragma once
#include "row_semantics.h"
#include "unllm/symbolic/common.h"

namespace unllm::native {
// Translate the requested result into parameterized effects for the port
// planner.
Json plan_group_report(const Json &report, const std::string &input_type,
                       const std::string &output_type, Json &verified_rows);
Json plan_report_rows(const Json &report, const std::string &output_type,
                      std::optional<RepresentativeRows> *intent = nullptr);
Json check_projection(const Json &spec, const Json &requirements,
                      const Json &suite);
} // namespace unllm::native

#pragma once

#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
// A bounded reading of cited clauses. An empty result leaves other file goals
// on the ordinary clarification route.
Json read_file_positions(const Json &clauses, const Json &answers = {});
void check_file_position_review(const Json &draft, Json blockers);
} // namespace unllm::native::experiment

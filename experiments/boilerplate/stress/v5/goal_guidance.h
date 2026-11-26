#pragma once
#include "unllm/symbolic/common.h"
#include <string_view>

namespace unllm::native::experiment {
enum class Branch { pending, active, inactive };
Json field_parent(Json goal, const Json &path);
Branch branch_state(const Json &goal, const Json &condition);
void check_field_path(const Json &path);
Json review_draft(const Json &draft);
Json guide_draft(const Json &registry, const Json &draft, const char *answer,
                 std::string_view revise = {});
} // namespace unllm::native::experiment

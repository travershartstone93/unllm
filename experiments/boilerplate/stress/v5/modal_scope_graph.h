#pragma once
#include "unllm/symbolic/mrs.h"
#include <optional>
#include <string_view>

namespace unllm::native::experiment {
std::string_view scope_vote(const Mrs &mrs);
std::optional<Mrs> confirmed_creation(const Mrs &mrs);
} // namespace unllm::native::experiment

#pragma once
#include "source_words.h"
#include <optional>

namespace unllm::native {
// Locate a grouped ranking declaration when the only other occurrence names
// the same extremum in an independently cited tie clause.
std::optional<SourceSpan> repeated_rank(const Json &goal,
                                        const std::string &request,
                                        const SourceWords &words,
                                        const std::string &quote, Json &trace);
} // namespace unllm::native

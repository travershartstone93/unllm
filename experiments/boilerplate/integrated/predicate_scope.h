#pragma once
#include "source_words.h"

namespace unllm::native {
// Bind each source-backed predicate to the existing input or winner filter.
Json bind_predicate_scopes(const Json &goal, const std::string &request,
                           const SourceWords &words, const Json &evidence,
                           Json &members, Json &groups);
} // namespace unllm::native

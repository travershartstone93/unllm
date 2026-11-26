#pragma once
#include "source_words.h"
#include <set>

namespace unllm::native {
bool population_noun(const std::set<std::string> &population,
                     const std::string &word);
bool covered_rank_context(const Json &goal, const std::string &request,
                          const SourceWords &words,
                          const std::vector<SourceSpan> &outside,
                          SourceSpan primary, SourceSpan tie, SourceSpan echo,
                          const std::set<std::string> &population,
                          bool previous_pool, Json &required_scopes);
} // namespace unllm::native

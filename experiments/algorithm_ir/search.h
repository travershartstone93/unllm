#pragma once
#include "ir.h"
#include <chrono>
#include <functional>
#include <limits>
#include <string_view>
namespace unllm::algorithm {
// A successful search returns a typed candidate and its evidence on the
// supplied examples.
Json synthesize(const Json &contract, const Json &previous = {});
// A caller can share a visit ceiling and deadline across successive searches.
Json synthesize_bounded(const Json &contract, std::size_t visits,
                        std::chrono::steady_clock::time_point deadline,
                        std::size_t example_checks =
                            std::numeric_limits<std::size_t>::max());
// Development trials may propose a bounded shortlist of typed element
// expressions.
using FragmentSource = std::function<std::vector<Json>(const Json &)>;
// The scalar-state reply is [next_state] or [next_state, emitted_value].
Json synthesize_run_step_bounded(std::string_view comparison,
                                std::string_view threshold, std::size_t visits,
                                std::chrono::steady_clock::time_point deadline);
Json synthesize_fragments_bounded(const Json &contract, std::size_t visits,
                                  std::chrono::steady_clock::time_point deadline,
                                  const FragmentSource &source,
                                  std::size_t example_checks =
                                      std::numeric_limits<std::size_t>::max());
Json synthesize_recurrence_bounded(const Json &contract, std::size_t visits,
                                   std::chrono::steady_clock::time_point deadline,
                                   const Json &element_fragment);
// Try ordered element terms under one shared budget and one stock fallback.
Json synthesize_recurrences_bounded(
    const Json &contract, std::size_t visits,
    std::chrono::steady_clock::time_point deadline,
    const std::vector<Json> &element_fragments, std::size_t example_checks);
Json synthesize_with_fragments(const Json &contract,
                               const FragmentSource &source,
                               const std::vector<std::string> &operations = {});
} // namespace unllm::algorithm

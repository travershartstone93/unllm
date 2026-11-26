#pragma once
#include "ir.h"
#include <chrono>
#include <functional>
namespace unllm::algorithm {
// A successful search returns a typed candidate and its evidence on the
// supplied examples.
Json synthesize(const Json &contract, const Json &previous = {});
// A caller can share a visit ceiling and deadline across successive searches.
Json synthesize_bounded(const Json &contract, std::size_t visits,
                        std::chrono::steady_clock::time_point deadline);
// Development trials may propose a bounded shortlist of typed element
// expressions.
using FragmentSource = std::function<std::vector<Json>(const Json &)>;
Json synthesize_fragments_bounded(const Json &contract, std::size_t visits,
                                  std::chrono::steady_clock::time_point deadline,
                                  const FragmentSource &source);
Json synthesize_recurrence_bounded(const Json &contract, std::size_t visits,
                                   std::chrono::steady_clock::time_point deadline,
                                   const Json &element_fragment);
Json synthesize_with_fragments(const Json &contract,
                               const FragmentSource &source,
                               const std::vector<std::string> &operations = {});
} // namespace unllm::algorithm

#pragma once

#include "unllm/symbolic/common.h"

namespace v5 {
inline constexpr char aligned_group_sum[] = "aligned_group_sum";
inline constexpr char aligned_group_totals[] = "aligned_group_totals";
inline constexpr char group_reduce[] = "group_reduce";

inline void validate_aligned_group_reduction(const unllm::native::Json &contract) {
  using namespace unllm::native;
  fields_only(contract, {"key", "value", "reduce", "sum_domain", "final_range", "overflow",
                         "order", "empty_key", "zero_total", "empty_result"});
  if (contract["key"].text() != "transformed_records" || contract["value"].text() != "aligned_values" ||
      contract["reduce"].text() != "sum" || contract["sum_domain"].text() != "exact_signed_integers" ||
      contract["final_range"].text() != "signed_int64" || contract["overflow"].text() != "reject" ||
      contract["order"].text() != "first_seen" || contract["empty_key"].text() != "keep" ||
      contract["zero_total"].text() != "keep" || contract["empty_result"].text() != "empty_sequence")
    throw Unsupported("Aligned grouping needs exact signed sums, first-seen key order and final int64 bounds");
}
} // namespace v5

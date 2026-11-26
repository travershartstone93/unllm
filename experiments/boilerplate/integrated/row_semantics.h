#pragma once

#include "unllm/symbolic/common.h"
#include <optional>
#include <vector>

namespace unllm::native {
// Columns are stable field IDs from the bound input, independent of C++
// indices.
struct RowCondition {
  std::string field, comparison, domain, literal;
  bool operator==(const RowCondition &) const = default;
};
struct RowSort {
  std::string field, domain, direction;
  bool operator==(const RowSort &) const = default;
};
struct RowWinner {
  std::string which, by;
  bool last_on_tie = false;
  bool operator==(const RowWinner &) const = default;
};
struct RepresentativeRows {
  std::vector<std::string> keys, projection;
  std::vector<RowCondition> members, winners;
  std::vector<RowSort> order;
  RowWinner winner;
};

// The goal and the effects are interpreted separately. Throw on a mismatch or
// an unknown effect. Callers may use this for any candidate in this fragment.
Json verify_representative_rows(const RepresentativeRows &goal,
                                const Json &columns, const Json &operations,
                                std::size_t begin = 0);
} // namespace unllm::native

#pragma once

namespace v5 {
inline constexpr char group_reduce_runtime[] = R"cpp(
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

namespace typed_groups {
// Keys are indexed for lookup. State slots retain their insertion order,
// independently of the ordering chosen when the caller emits the groups.
template<class Key, class State>
struct Groups {
  std::map<Key, std::size_t> indices;
  std::vector<State> states;

  State &for_key(const Key &key) {
    const auto [it, inserted] = indices.try_emplace(key, states.size());
    if (inserted) states.emplace_back();
    return states[it->second];
  }
};

class ExactSignedSum {
  // At most SIZE_MAX signed int64 terms reach one group. Even their
  // uncancelled sum fits a signed 128-bit accumulator on this target.
  static_assert(std::numeric_limits<std::size_t>::digits <= 64);
  __int128 total_ = 0;

public:
  void add(std::int64_t value) { total_ += value; }

  std::int64_t int64_value() const {
    if (total_ < std::numeric_limits<std::int64_t>::min() ||
        total_ > std::numeric_limits<std::int64_t>::max())
      throw std::runtime_error("Group sum outside signed int64");
    return static_cast<std::int64_t>(total_);
  }
};
} // namespace typed_groups
)cpp";
} // namespace v5

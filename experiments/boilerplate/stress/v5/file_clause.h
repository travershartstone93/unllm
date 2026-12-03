#pragma once

#include <regex>
#include <string_view>

namespace unllm::native::experiment {
// Consume complete phrase atoms from a clause. The caller accounts for any
// remainder before the clause can supply an approved requirement.
class FileClause {
  std::string_view rest_;
  std::match_results<std::string_view::const_iterator> pieces_;

public:
  explicit FileClause(std::string_view text) : rest_(text) {}

  bool take(const std::regex &pattern) {
    if (!std::regex_search(rest_.begin(), rest_.end(), pieces_, pattern,
                           std::regex_constants::match_continuous)) return false;
    const auto length = static_cast<std::size_t>(pieces_.length());
    if (length < rest_.size() && rest_[length] != ' ' && rest_[length] != ',' &&
        rest_[length] != ';') return false;
    rest_.remove_prefix(length);
    if (const auto next = rest_.find_first_not_of(' '); next != rest_.npos)
      rest_.remove_prefix(next);
    else
      rest_ = {};
    return true;
  }

  bool join() {
    static const std::regex connector{R"((?:(?:, )?and(?: then)?|;))"};
    return take(connector);
  }

  std::string group(std::size_t index) const { return pieces_[index].str(); }
  bool empty() const { return rest_.empty(); }
  std::string remainder() const { return std::string(rest_); }
};
} // namespace unllm::native::experiment

#pragma once
#if PCRE2_CODE_UNIT_WIDTH != 8
#error "The 8-bit adapter requires PCRE2_CODE_UNIT_WIDTH=8"
#endif
#include "pcre_records.hpp"

namespace dependency_trial {
inline std::vector<std::string> digits8(const std::vector<std::string> &rows) {
  return pcre_records(rows, "[0-9]+");
}
} // namespace dependency_trial

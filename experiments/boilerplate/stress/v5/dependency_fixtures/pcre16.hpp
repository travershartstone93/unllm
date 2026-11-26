#pragma once
#if PCRE2_CODE_UNIT_WIDTH != 16
#error "The 16-bit adapter requires PCRE2_CODE_UNIT_WIDTH=16"
#endif
#include "pcre_records.hpp"

namespace dependency_trial {
inline std::vector<std::string> digits16(const std::vector<std::string> &rows) {
  return pcre_records(rows, "[0-9]+");
}
inline std::vector<std::string> triple16(const std::vector<std::string> &rows) {
  return pcre_records(rows, "[0-9]{3}");
}
} // namespace dependency_trial

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unicode/uchar.h>
#include "unllm/file_report_text.h"

namespace v5 {

using unllm::file_report::checksum_standards;
using unllm::file_report::folded_name;

inline std::string scalar_operation_name(bool checksum, const std::string &name) {
  if (name.empty() || name.size() > 80) return {};
  if (checksum) {
    const auto key = folded_name(name);
    const auto present = std::ranges::any_of(checksum_standards,
        [&](const auto &standard) { return standard.name == key; });
    return present ? key : std::string{};
  }
  const auto property = u_getPropertyEnum(name.c_str());
  if (property < UCHAR_BINARY_START || property >= UCHAR_BINARY_LIMIT) return {};
  const auto canonical = u_getPropertyName(property, U_LONG_PROPERTY_NAME);
  return canonical ? folded_name(canonical) : std::string{};
}

} // namespace v5

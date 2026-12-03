#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unicode/uchar.h>

namespace v5 {

inline std::string scalar_meaning(std::string_view name) {
  std::string key;
  for (char c : name) {
    if (c >= 'A' && c <= 'Z') key += static_cast<char>(c + ('a' - 'A'));
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) key += c;
  }
  return key;
}

struct ReviewedChecksumStandard {
  std::string_view name;
  std::string_view qualification_profile;
  std::uint32_t check;
};

// The reviewed profiles carry a reference observation over "123456789".
// A family name such as CRC-32 alone does not specify a standard.
inline constexpr std::array reviewed_checksum_standards{
    ReviewedChecksumStandard{"crc32isohdlc", "crc32", 3421780262U},
    ReviewedChecksumStandard{"adler32", "adler32", 152961502U}};

inline std::string scalar_operation_name(bool checksum, const std::string &name) {
  if (name.empty() || name.size() > 80) return {};
  if (checksum) {
    const auto key = scalar_meaning(name);
    const auto present = std::ranges::any_of(reviewed_checksum_standards,
        [&](const auto &standard) { return standard.name == key; });
    return present ? key : std::string{};
  }
  const auto property = u_getPropertyEnum(name.c_str());
  if (property < UCHAR_BINARY_START || property >= UCHAR_BINARY_LIMIT) return {};
  const auto canonical = u_getPropertyName(property, U_LONG_PROPERTY_NAME);
  return canonical ? scalar_meaning(canonical) : std::string{};
}

} // namespace v5

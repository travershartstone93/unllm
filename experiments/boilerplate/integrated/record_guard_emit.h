#pragma once

#include "unllm/symbolic/record_domain.h"

namespace unllm::native {
inline constexpr char record_guard_source[] = R"cpp(#ifndef UNLLM_GENERATED_ASCII_RECORD_GUARD
#define UNLLM_GENERATED_ASCII_RECORD_GUARD
#include <climits>
#include <stdexcept>
#include <string>
#include <vector>

namespace unllm_generated_records {
inline void require_ascii(const std::vector<std::string>& records) {
  static_assert(CHAR_BIT == 8, "The record guard requires byte strings");
  for (const auto& record : records)
    for (unsigned char byte : record)
      if (byte > 0x7f)
        throw std::runtime_error("Record contains a byte outside seven-bit ASCII");
}
} // namespace unllm_generated_records
#endif
)cpp";

inline constexpr char record_size_guard_source[] = R"cpp(#ifndef UNLLM_GENERATED_BYTE_SIZE_RECORD_GUARD
#define UNLLM_GENERATED_BYTE_SIZE_RECORD_GUARD
#include <climits>
#include <stdexcept>
#include <string>
#include <vector>

namespace unllm_generated_records {
inline void require_max_bytes(const std::vector<std::string>& records,
                              unsigned long long max_bytes) {
  static_assert(CHAR_BIT == 8, "The record guard requires byte strings");
  for (const auto& record : records)
    if (record.size() > max_bytes)
      throw std::runtime_error("Record exceeds the admitted byte limit");
}
} // namespace unllm_generated_records
#endif
)cpp";

inline const char *record_guard_definition(const Json &guard) {
  return record_guard_facts(guard).upper ? record_size_guard_source
                                         : record_guard_source;
}

inline std::string record_guard_call(const std::string &value, const Json &guard = {}) {
  if (const auto maximum = record_guard_facts(guard).upper)
    return "    unllm_generated_records::require_max_bytes(" + value + ", " +
           std::to_string(*maximum) + "ULL);\n";
  return "    unllm_generated_records::require_ascii(" + value + ");\n";
}
} // namespace unllm::native

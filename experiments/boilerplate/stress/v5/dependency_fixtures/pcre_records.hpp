#pragma once
#include <memory>
#include <pcre2.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace dependency_trial {
inline std::vector<std::string>
pcre_records(const std::vector<std::string> &input, const char *pattern) {
  using CodeString = std::basic_string<PCRE2_UCHAR>;
  const CodeString expression(
      pattern, pattern + std::char_traits<char>::length(pattern));
  int error_code;
  PCRE2_SIZE error_offset;
  std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)> code(
      pcre2_compile(expression.data(), expression.size(), 0, &error_code,
                    &error_offset, nullptr),
      pcre2_code_free);
  if (!code)
    throw std::runtime_error("PCRE2 compile failed");
  std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)> match(
      pcre2_match_data_create_from_pattern(code.get(), nullptr),
      pcre2_match_data_free);
  if (!match)
    throw std::runtime_error("PCRE2 match allocation failed");
  std::vector<std::string> output;
  for (const auto &record : input) {
    const CodeString subject(record.begin(), record.end());
    const auto status = pcre2_match(code.get(), subject.data(), subject.size(),
                                    0, 0, match.get(), nullptr);
    if (status == PCRE2_ERROR_NOMATCH) {
      output.emplace_back();
      continue;
    }
    if (status < 1)
      throw std::runtime_error("PCRE2 match failed");
    const auto offsets = pcre2_get_ovector_pointer(match.get());
    output.push_back(record.substr(offsets[0], offsets[1] - offsets[0]));
  }
  return output;
}
} // namespace dependency_trial

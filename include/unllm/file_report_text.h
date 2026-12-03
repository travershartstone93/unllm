#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace unllm::file_report {

inline std::string folded_name(std::string_view name) {
  std::string key;
  for (char c : name) {
    if (c >= 'A' && c <= 'Z') key += static_cast<char>(c + ('a' - 'A'));
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) key += c;
  }
  return key;
}

struct ChecksumStandard {
  std::string_view name;
  std::string_view qualification_profile;
  std::uint32_t check;
};

// Qualified checksum profiles carry an observation over "123456789".
inline constexpr std::array checksum_standards{
    ChecksumStandard{"crc32isohdlc", "crc32", 3421780262U},
    ChecksumStandard{"adler32", "adler32", 152961502U}};

struct IntegerOperation {
  std::string_view name;
  std::string_view alias;
};

// These are intent names. A provider must independently prove its meaning
// and the operand and result contract against the pinned catalog.
inline constexpr std::array integer_operations{
    IntegerOperation{"gcd", "greatestcommondivisor"},
    IntegerOperation{"lcm", "leastcommonmultiple"},
    IntegerOperation{"add", "sum"},
    IntegerOperation{"mul", "product"}};

inline std::string_view integer_operation(std::string_view name) {
  const auto key = folded_name(name);
  for (const auto &operation : integer_operations)
    if (key == operation.name || key == operation.alias) return operation.name;
  return {};
}

struct Word {
  std::size_t begin, end;
  std::string key;
};

inline std::vector<Word> words(std::string_view text) {
  const auto alnum = [](unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
  };
  std::vector<Word> result;
  for (std::size_t i = 0; i < text.size();) {
    if (!alnum(text[i])) {
      ++i;
      continue;
    }
    const auto begin = i++;
    while (i < text.size() && (alnum(text[i]) ||
        ((text[i] == '_' || text[i] == '-' || text[i] == '/') && i + 1 < text.size() && alnum(text[i + 1]))))
      ++i;
    result.push_back({begin, i, folded_name(text.substr(begin, i - begin))});
  }
  return result;
}

inline bool request_hint(std::string_view request) {
  const auto tokens = words(request);
  auto has = [&](std::string_view name) {
    return std::ranges::any_of(tokens, [&](const auto &word) { return word.key == name; });
  };
  if (!has("json") || !(has("file") || has("files") || has("path") || has("paths") ||
                        (has("input") && (has("source") || has("report") || has("output") || has("destination")))))
    return false;
  if (!(has("report") || has("output") || has("write") || has("save") || has("emit") || has("return")))
    return false;
  if (has("checksum") || has("checksums") ||
      (has("unicode") && (has("property") || has("properties") || has("scalar"))))
    return true;
  if ((has("array") || has("integers") || has("numbers")) &&
      std::ranges::any_of(integer_operations, [&](const auto &operation) {
        if (has(operation.name) || has(operation.alias)) return true;
        for (std::size_t i = 2; i < tokens.size(); ++i)
          if (folded_name(request.substr(tokens[i - 2].begin, tokens[i].end - tokens[i - 2].begin)) ==
              operation.alias) return true;
        return false;
      }))
    return true;
  return std::ranges::any_of(checksum_standards, [&](const auto &standard) {
    return has(standard.name) || has(standard.qualification_profile);
  });
}

} // namespace unllm::file_report

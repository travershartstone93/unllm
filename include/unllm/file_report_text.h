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
  std::string_view spelling;
};

// These are intent names. A provider must independently prove its meaning
// and the operand and result contract against the pinned catalog.
inline constexpr std::array integer_operations{
    IntegerOperation{"gcd", "greatestcommondivisor"},
    IntegerOperation{"gcd", "gcd"},
    IntegerOperation{"lcm", "leastcommonmultiple"},
    IntegerOperation{"lcm", "lcm"},
    IntegerOperation{"add", "sum"},
    IntegerOperation{"add", "addition"},
    IntegerOperation{"mul", "product"},
    IntegerOperation{"mul", "multiplication"},
    IntegerOperation{"sub", "difference"},
    IntegerOperation{"sub", "subtraction"},
    IntegerOperation{"and", "bitwiseand"},
    IntegerOperation{"and", "bitwiseconjunction"},
    IntegerOperation{"ior", "bitwiseor"},
    IntegerOperation{"ior", "bitwiseinclusiveor"},
    IntegerOperation{"xor", "bitwisexor"},
    IntegerOperation{"xor", "bitwiseexclusiveor"},
    IntegerOperation{"xor", "xor"}};

inline std::string_view integer_operation(std::string_view name) {
  const auto key = folded_name(name);
  for (const auto &operation : integer_operations)
    if (key == operation.spelling) return operation.name;
  return {};
}

inline bool integer_meaning(std::string_view meaning) {
  return !meaning.empty() && meaning.size() <= 64 && meaning.front() >= 'a' && meaning.front() <= 'z' &&
      meaning.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == meaning.npos;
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

inline bool ascii_count_report(const std::vector<Word> &tokens) {
  const auto has = [&](std::string_view word) {
    return std::ranges::any_of(tokens, [&](const auto &token) { return token.key == word; });
  };
  return has("ascii") && has("count") && (has("bytes") || has("byte")) && has("object");
}

inline bool guided_report_hint(std::string_view request) {
  if (request.size() > 8192) return false;
  const auto tokens = words(request);
  const auto has = [&](std::string_view word) {
    return std::ranges::any_of(tokens, [&](const auto &token) { return token.key == word; });
  };
  return has("json") && has("object") && !has("stdout") &&
      (has("file") || has("files") || has("filename") || has("filenames") || has("path") || has("paths")) &&
      (has("report") || has("destination") || has("result") || has("output")) &&
      ((has("bytes") && (has("ascii") || has("count") || has("counts"))) ||
       (has("array") && (has("integers") || has("integer") || has("operands"))));
}

inline bool request_hint(std::string_view request) {
  const auto tokens = words(request);
  auto has = [&](std::string_view name) {
    return std::ranges::any_of(tokens, [&](const auto &word) { return word.key == name; });
  };
  if (!has("json") || !(has("file") || has("files") || has("path") || has("paths") || has("filename") ||
                        has("filenames") ||
                        (has("input") && (has("source") || has("report") || has("output") || has("destination")))))
    return false;
  if (!(has("report") || has("output") || has("result") || has("write") || has("save") || has("emit") || has("return")))
    return false;
  if (has("checksum") || has("checksums") ||
      (has("unicode") && (has("property") || has("properties") || has("scalar"))) ||
      ascii_count_report(tokens))
    return true;
  if (has("array") && (has("integers") || has("integer") || has("numbers")) &&
      (has("object") || has("dictionary") || has("map")))
    return true;
  return std::ranges::any_of(checksum_standards, [&](const auto &standard) {
    return has(standard.name) || has(standard.qualification_profile);
  });
}

} // namespace unllm::file_report

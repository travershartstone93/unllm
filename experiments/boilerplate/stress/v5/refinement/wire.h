#pragma once

#include "unllm/json.h"
#include <charconv>
#include <cstdint>
#include <fstream>
#include <vector>

namespace refinement {
using Json = unllm::json::Value;

inline Json read_json(const char *path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream)
    throw std::runtime_error("Cannot open JSON input");
  constexpr std::streamsize max_bytes = 16384;
  std::string bytes(max_bytes + 1, '\0');
  stream.read(bytes.data(), bytes.size());
  if (stream.bad() || stream.gcount() > max_bytes)
    throw std::runtime_error("Cannot read bounded JSON input");
  bytes.resize(static_cast<std::size_t>(stream.gcount()));
  return Json::parse(bytes);
}

inline std::int64_t integer(const Json &value) {
  const auto text = value.text();
  std::int64_t n = 0;
  const auto [end, ec] =
      std::from_chars(text.data(), text.data() + text.size(), n);
  if (!value.is_string() || ec != std::errc{} ||
      end != text.data() + text.size() || std::to_string(n) != text)
    throw std::runtime_error("Expected a canonical signed decimal string");
  return n;
}

inline std::vector<std::int64_t> input_values(const Json &input) {
  if (!input.is_array() || input.size() > 64)
    throw std::runtime_error(
        "Expected an integer sequence of at most 64 items");
  std::vector<std::int64_t> values;
  for (auto item : input.items())
    values.push_back(integer(item));
  return values;
}
} // namespace refinement

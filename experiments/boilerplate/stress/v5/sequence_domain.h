#pragma once
#include "unllm/symbolic/common.h"
#include <algorithm>

namespace v5 {
using unllm::native::Json;
inline constexpr char family[] = "unllm.ascii-lines/1";
// Canonicalize an observation for comparison only. Keep repeated records.
inline Json comparison_rows(const Json &rows, bool unordered) {
  if (!unordered)
    return rows;
  auto items = rows.items();
  std::sort(items.begin(), items.end(),
            [](const Json &a, const Json &b) { return a.text() < b.text(); });
  auto out = Json::array();
  for (const auto &item : items)
    out.push(item);
  return out;
}
inline bool sequence_candidate(const Json &row) {
  return row["from"].text() == "strings" && row["to"].text() == "strings" &&
         row["args"].is_array() && !row["args"].size() && !row["effect"].null();
}

// LF terminates each record, including empty ones. The empty file has zero
// records.
inline bool in_domain(const Json &rows) {
  if (!rows.is_array() || rows.size() > 64)
    return false;
  for (const auto &row : rows.items()) {
    if (!row.is_string())
      return false;
    const auto bytes = row.text();
    if (bytes.size() > 256 ||
        !std::all_of(bytes.begin(), bytes.end(),
                     [](unsigned char c) { return 32 <= c && c <= 126; }))
      return false;
  }
  return true;
}
inline std::string encode(const Json &rows) {
  if (!in_domain(rows))
    throw std::runtime_error("Outside the ASCII line-list domain");
  std::string bytes;
  for (const auto &row : rows.items())
    bytes += row.text() + '\n';
  return bytes;
}
inline Json decode(const std::string &bytes) {
  auto rows = Json::array();
  for (size_t i = 0; i < bytes.size();) {
    const auto end = bytes.find('\n', i);
    if (end == std::string::npos)
      throw std::runtime_error("Unterminated output record");
    rows.push(Json::string(bytes.substr(i, end - i)));
    i = end + 1;
  }
  if (!in_domain(rows))
    throw std::runtime_error("Output outside probe domain");
  return rows;
}
} // namespace v5

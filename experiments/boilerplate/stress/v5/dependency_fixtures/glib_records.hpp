#pragma once
#include <glib.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace dependency_trial {
inline std::vector<std::string>
glib_records(const std::vector<std::string> &input, const char *pattern) {
  std::unique_ptr<GRegex, decltype(&g_regex_unref)> regex(
      g_regex_new(pattern, G_REGEX_RAW, G_REGEX_MATCH_DEFAULT, nullptr),
      g_regex_unref);
  if (!regex)
    throw std::runtime_error("GRegex compile failed");
  std::vector<std::string> output;
  for (const auto &record : input) {
    GMatchInfo *info = nullptr;
    GError *error = nullptr;
    const bool found =
        g_regex_match_full(regex.get(), record.data(), record.size(), 0,
                           G_REGEX_MATCH_DEFAULT, &info, &error);
    std::unique_ptr<GMatchInfo, decltype(&g_match_info_free)> match(
        info, g_match_info_free);
    if (error) {
      g_error_free(error);
      throw std::runtime_error("GRegex match failed");
    }
    if (!found) {
      output.emplace_back();
      continue;
    }
    int start, end;
    if (!g_match_info_fetch_pos(match.get(), 0, &start, &end))
      throw std::runtime_error("GRegex match offsets unavailable");
    output.push_back(record.substr(start, end - start));
  }
  return output;
}
inline std::vector<std::string>
digits_glib(const std::vector<std::string> &rows) {
  return glib_records(rows, "[0-9]+");
}
inline std::vector<std::string>
triple_glib(const std::vector<std::string> &rows) {
  return glib_records(rows, "[0-9]{3}");
}
} // namespace dependency_trial

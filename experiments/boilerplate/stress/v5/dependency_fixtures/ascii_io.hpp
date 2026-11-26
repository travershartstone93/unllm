#pragma once
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace dependency_trial {
inline std::vector<std::string> read(const char *path) {
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("Cannot read ASCII input");
  std::vector<std::string> records;
  for (std::string line; std::getline(input, line);)
    records.push_back(line);
  if (!input.eof() || input.bad())
    throw std::runtime_error("Cannot read ASCII record");
  return records;
}
inline void write(const std::vector<std::string> &records, const char *path) {
  std::ofstream output;
  output.exceptions(std::ios::failbit | std::ios::badbit);
  output.open(path, std::ios::binary);
  for (const auto &record : records)
    output << record << '\n';
  output.close();
}
} // namespace dependency_trial

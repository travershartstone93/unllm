#include "linux_metrics.h"
#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>
#include <utility>

namespace monitor {
namespace {
std::optional<std::uint64_t> natural(const std::string &word) {
  std::uint64_t value = 0;
  const auto end = word.data() + word.size();
  const auto parsed = std::from_chars(word.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end)
    return std::nullopt;
  return value;
}

std::optional<std::array<std::uint64_t, 8>>
read_ticks(const std::filesystem::path &path) {
  std::ifstream input(path);
  std::string line, word;
  if (!std::getline(input, line))
    return std::nullopt;
  std::istringstream row(line);
  if (!(row >> word) || word != "cpu")
    return std::nullopt;
  std::array<std::uint64_t, 8> ticks{};
  for (auto &tick : ticks) {
    if (!(row >> word))
      return std::nullopt;
    const auto value = natural(word);
    if (!value)
      return std::nullopt;
    tick = *value;
  }
  // Guest counters are already included in user and nice.
  int guest_columns = 0;
  while (row >> word)
    if (++guest_columns > 2 || !natural(word))
      return std::nullopt;
  return ticks;
}
} // namespace

LinuxCpu::LinuxCpu(std::filesystem::path stat) : stat_(std::move(stat)) {}

std::optional<PercentBasisPoints> LinuxCpu::read() {
  const auto old = std::exchange(previous_, read_ticks(stat_));
  if (!old || !previous_)
    return std::nullopt;
  // Widen before summing per-counter deltas or scaling the numerator.
  __uint128_t elapsed = 0, executed = 0;
  for (std::size_t i = 0; i < previous_->size(); ++i) {
    const auto current = previous_->at(i), before = old->at(i);
    if (current < before)
      return std::nullopt;
    const auto delta = current - before;
    elapsed += delta;
    if (i != 3 && i != 4 && i != 7) // idle, iowait and steal
      executed += delta;
  }
  if (elapsed == 0)
    return std::nullopt;
  return PercentBasisPoints{
      static_cast<std::int64_t>(10000 * executed / elapsed)};
}

LinuxMemory::LinuxMemory(std::filesystem::path meminfo)
    : meminfo_(std::move(meminfo)) {}

std::optional<MemoryBytes> LinuxMemory::read() {
  std::ifstream input(meminfo_);
  std::optional<std::uint64_t> total, available;
  for (std::string line; std::getline(input, line);) {
    std::istringstream row(line);
    std::string key, word, unit, extra;
    row >> key;
    if (key != "MemTotal:" && key != "MemAvailable:")
      continue;
    auto &field = key == "MemTotal:" ? total : available;
    if (field || !(row >> word >> unit) || unit != "kB" || row >> extra)
      return std::nullopt;
    field = natural(word);
    if (!field)
      return std::nullopt;
  }
  if (input.bad() || !total || !available || *total == 0 || *available > *total)
    return std::nullopt;
  constexpr std::uint64_t bytes_per_kib = 1024;
  const auto used = *total - *available;
  if (used >
      std::uint64_t(std::numeric_limits<std::int64_t>::max()) / bytes_per_kib)
    return std::nullopt;
  return MemoryBytes{static_cast<std::int64_t>(used * bytes_per_kib)};
}
} // namespace monitor

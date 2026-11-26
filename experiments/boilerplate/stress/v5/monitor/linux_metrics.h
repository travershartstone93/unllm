#pragma once
#include "core.h"
#include <array>
#include <filesystem>

namespace monitor {
class LinuxCpu final : public CpuSource {
public:
  explicit LinuxCpu(std::filesystem::path stat = "/proc/stat");
  std::optional<PercentBasisPoints> read() override;

private:
  std::filesystem::path stat_;
  std::optional<std::array<std::uint64_t, 8>> previous_;
};

class LinuxMemory final : public MemorySource {
public:
  explicit LinuxMemory(std::filesystem::path meminfo = "/proc/meminfo");
  std::optional<MemoryBytes> read() override;

private:
  std::filesystem::path meminfo_;
};
} // namespace monitor

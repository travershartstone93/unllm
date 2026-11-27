#pragma once
#include "transfer_support.h"
#include <map>

namespace v5 {
struct RsiReplay {
  fs::path archive, catalog;
  std::map<std::string, std::string> files, toolchain;
  int arm_wall_seconds = 0;
};

struct RsiReplayMismatch : std::runtime_error {
  using std::runtime_error::runtime_error;
};

Json replay_rsi(const RsiReplay &replay, const Json &pins, const Json &audit, const fs::path &source,
                const fs::path &work, Deadline deadline, int output_bytes, Json &inputs, Json &artifacts);
} // namespace v5

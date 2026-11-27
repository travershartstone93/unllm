#pragma once
#include "transfer_support.h"

namespace v5 {
inline fs::path miner_run(const fs::path &corpus, const Json &input, std::string_view prefix) {
  const auto name = required_text(input, "run");
  check(name.starts_with(prefix) && name.size() > prefix.size() && name.size() < 64 &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == name.npos,
        "Invalid miner archive run name");
  return corpus / "unllm/experiments/brick-miner" / name;
}
} // namespace v5

#pragma once
#include "transfer_support.h"

namespace v5 {
Json check_miner_handoff(const fs::path &package, const Json &pins, const Json &fixture);
Json verify_miner_transfer(const fs::path &work, const Json &inputs, const Json &fixture, Json &artifacts);
} // namespace v5

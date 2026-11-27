#pragma once
#include "transfer_support.h"

namespace v5 {
inline constexpr auto rsi_baseline = "docs/evidence/rsi/donor-recurrence-causal.json";
Json audit_rsi(const Json &test, const fs::path &source, const fs::path &corpus, const fs::path &work,
               const fs::path &package, int wall_ms, int output_bytes);
} // namespace v5

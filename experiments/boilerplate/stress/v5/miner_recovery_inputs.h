#pragma once
#include "transfer_support.h"
#include <set>

namespace v5 {
inline bool projection_derives_additions(const Json &inputs) {
  if (!inputs.contains("mode")) return false;
  check(inputs["mode"].text() == "implementation_additions" &&
            !inputs.contains("enriched_provider") &&
            !inputs.contains("enriched_providers"),
        "Implementation additions derive provider identities from both packages");
  return true;
}

inline std::set<std::string> projection_additions(const Json &inputs) {
  const bool batch = inputs.contains("enriched_providers");
  check(batch != inputs.contains("enriched_provider"), "Declare one projection enrichment form");
  if (!batch) return {required_text(inputs, "enriched_provider")};
  const auto list = inputs["enriched_providers"];
  check(list.is_array() && list.size() != 0, "Expected a nonempty enrichment batch");
  std::set<std::string> providers;
  for (const auto &value : list.items())
    check(value.is_string() && !value.text().empty() && providers.insert(value.text()).second,
          "Invalid or duplicate enrichment provider");
  return providers;
}

inline fs::path miner_run(const fs::path &corpus, const Json &input, std::string_view prefix) {
  const auto name = required_text(input, "run");
  check(name.starts_with(prefix) && name.size() > prefix.size() && name.size() < 64 &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == name.npos,
        "Invalid miner archive run name");
  return corpus / "unllm/experiments/brick-miner" / name;
}
} // namespace v5

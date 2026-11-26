#pragma once
#include "sequence_domain.h"
#include "transfer_support.h"
#include <functional>
#include <map>
#include <optional>
#include <tuple>

namespace v5 {
// Only terminal mismatches may skip an evaluation. An incomplete prefix still
// supplies concrete intermediate values to all of its descendants.
class SequenceEvidence {
  using Key = std::pair<std::string, std::string>; // binding, exact input
  using Failure =
      std::tuple<std::string, std::string, std::string, std::string>;
  using Evaluate = std::function<Json(const Json &, bool)>;
  std::map<Key, Json> observations;
  struct Witness {
    Json observed, confirmed;
  };
  std::map<Failure, Witness> reproduced; // goal, binding, exact input, expected
  std::string arm, goal;
  Json context;
  size_t probes = 0, cases = 0, confirmations = 0, exact_hits = 0,
         length_rejections = 0, negative_rejections = 0;
  std::string prior_status = "cold";

public:
  SequenceEvidence(std::string mode, std::string goal_hash, Json scope);
  std::optional<Json> evaluate(const std::string &binding, const Json &inputs,
                               const Json &expected, bool terminal,
                               const Evaluate &run, bool unordered = false);
  void import_snapshot(const fs::path &file, const std::string &hash,
                       const fs::path &dir);
  std::string publish(const fs::path &dir) const;
  Json metrics() const;
};
Json sequence_context(const fs::path &probe, const std::string &catalog,
                      const Json &manifest, const Json &bindings,
                      const Json &witnesses);
} // namespace v5

#pragma once
#include "sequence_distinct.h"

namespace v5 {
enum class RequiredKeys { none, grouped, unique };

// Every obligation also requires the same set of input keys.
struct DistinctNeed {
  RequiredKeys keys = RequiredKeys::unique;
  bool first = false;
  std::optional<Order> order;
  bool supplied_by_source() const {
    return keys == RequiredKeys::none && !order;
  }
};

inline std::optional<DistinctNeed>
prerequisite(DistinctNeed need, KeyEffect effect, OrderLaw law) {
  if (effect == KeyEffect::unknown ||
      (need.first && effect == KeyEffect::permutation))
    return {};
  if (law == OrderLaw::sort_ascending_bytes) {
    if (need.order && need.order != ascending_bytes)
      return {};
    need.order.reset();
    if (need.keys == RequiredKeys::grouped)
      need.keys = RequiredKeys::none;
  } else if (need.order) {
    if (law == OrderLaw::unknown)
      return {};
    if (law == OrderLaw::reverse)
      need.order = need.order->opposite();
  }
  if (effect == KeyEffect::stable_global)
    need.keys = RequiredKeys::none;
  else if (effect == KeyEffect::stable_runs && need.keys != RequiredKeys::none)
    need.keys = RequiredKeys::grouped;
  else if (effect == KeyEffect::permutation &&
           need.keys == RequiredKeys::grouped && law != OrderLaw::reverse)
    need.keys = RequiredKeys::unique;
  return need;
}

inline Json need_json(const DistinctNeed &need) {
  auto result = Json::object();
  result.set("keys",
             Json::string(need.keys == RequiredKeys::unique    ? "unique"
                          : need.keys == RequiredKeys::grouped ? "grouped"
                                                               : "same-set"));
  result.set("first_occurrence", Json::boolean(need.first));
  result.set("order", need.order ? order_json(*need.order) : Json());
  return result;
}

struct PrerequisitePaths {
  std::set<std::string> prefixes;
  std::set<std::string> bindings;
  Json trials = Json::array();
  size_t completed = 0;
  bool exhausted = false;
};

inline PrerequisitePaths
find_prerequisites(const Json &catalog, const Json &visible,
                   const KeyRules &keys, const OrderRules &order,
                   DistinctOrder policy, size_t depth, size_t budget) {
  std::set<std::string> initial;
  for (auto row : visible.items())
    initial.insert(row["id"].text());
  std::vector<std::string> candidates;
  for (auto row : visible.items())
    candidates.push_back(row["id"].text());
  for (auto row : catalog.items())
    if (auto id = row["id"].text(); !initial.contains(id))
      candidates.push_back(id);

  PrerequisitePaths result;
  std::vector<std::string> suffix; // Latest operation first.
  auto visit = [&](auto &&visit, const DistinctNeed &need) -> void {
    for (const auto &id : candidates) {
      if (result.trials.size() == budget) {
        result.exhausted = true;
        return;
      }
      auto law = order.find(id);
      auto before =
          prerequisite(need, key_effect(keys, id),
                       law == order.end() ? OrderLaw::unknown : law->second);
      auto trial = Json::object(), after = Json::array();
      for (auto it = suffix.rbegin(); it != suffix.rend(); ++it)
        after.push(Json::string(*it));
      trial.set("suffix", after);
      trial.set("required_output", need_json(need));
      trial.set("binding", Json::string(id));
      trial.set("outside_initial_pool", Json::boolean(!initial.contains(id)));
      trial.set("required_input", before ? need_json(*before) : Json());
      result.trials.push(trial);
      if (!before)
        continue;
      suffix.push_back(id);
      if (before->supplied_by_source()) {
        ++result.completed;
        auto prefix = Json::array();
        for (auto it = suffix.rbegin(); it != suffix.rend(); ++it) {
          prefix.push(Json::string(*it));
          result.prefixes.insert(canonical(prefix));
          result.bindings.insert(*it);
        }
      }
      if (suffix.size() < depth)
        visit(visit, *before);
      suffix.pop_back();
      if (result.exhausted)
        return;
    }
  };
  DistinctNeed target;
  target.first = policy == DistinctOrder::first;
  if (policy == DistinctOrder::ascending)
    target.order = ascending_bytes;
  visit(visit, target);
  return result;
}
} // namespace v5

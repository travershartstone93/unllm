#pragma once
#include "sequence_domain.h"
#include "sequence_order.h"
#include <set>

namespace v5 {
enum class DistinctOrder { any, first, ascending };
inline DistinctOrder read_distinct(const Json &spec) {
  fields_only(spec, {"equality", "order"});
  if (required_text(spec, "equality") != "bytewise")
    throw Unsupported(
        "Only exact byte equality is qualified for distinct records");
  const auto order = required_text(spec, "order");
  if (order == "any")
    return DistinctOrder::any;
  if (order == "first-occurrence")
    return DistinctOrder::first;
  if (order == "ascending")
    return DistinctOrder::ascending;
  throw Unsupported("Unknown distinct-record ordering");
}

inline bool valid_distinct_example(const Json &input, const Json &output,
                                   DistinctOrder order) {
  std::set<std::string> seen;
  auto first = Json::array();
  for (auto item : input.items())
    if (seen.insert(item.text()).second)
      first.push(item);
  return canonical(comparison_rows(first, order != DistinctOrder::first)) ==
         canonical(comparison_rows(output, order == DistinctOrder::any));
}

enum class KeyEffect { unknown, permutation, stable_global, stable_runs };
using KeyRules = std::map<std::string, KeyEffect>;
inline KeyEffect key_effect(const KeyRules &rules, const std::string &id) {
  auto it = rules.find(id);
  return it == rules.end() ? KeyEffect::unknown : it->second;
}
struct KeyFacts {
  size_t value = 0;
  bool same_keys = true, first_order = true, grouped = false, unique = false;
  std::optional<OrderedValue> order;
  size_t general_filters = 0;
};
inline KeyFacts after_keys(const KeyFacts &in, OrderCall call,
                           KeyEffect effect) {
  KeyFacts out = in;
  out.value = call.output;
  out.order = after_call(call, in.order);
  if (call.input != in.value || effect == KeyEffect::unknown) {
    out.same_keys = out.first_order = out.grouped = out.unique = false;
  } else if (effect == KeyEffect::permutation) {
    out.first_order = false;
    out.grouped = in.unique || (in.grouped && call.law == OrderLaw::reverse);
  } else {
    out.unique = in.unique || in.grouped || effect == KeyEffect::stable_global;
    out.grouped |= out.unique;
    out.general_filters += effect == KeyEffect::stable_global;
  }
  // Equal lengths do not group equal records. Bytewise ordering does.
  if (out.order && out.order->order.comparator == Comparator::bytewise)
    out.grouped = true;
  return out;
}
inline bool meets_distinct(const KeyFacts &facts, DistinctOrder goal) {
  if (!facts.same_keys || !facts.unique)
    return false;
  if (goal == DistinctOrder::first)
    return facts.first_order;
  if (goal == DistinctOrder::ascending)
    return facts.order == OrderedValue{facts.value, ascending_bytes};
  return true;
}
inline Json key_trace(const KeyFacts &facts) {
  auto rec = Json::object();
  rec.set("value", Json::number(facts.value));
  rec.set("preserves_keys", Json::boolean(facts.same_keys));
  rec.set("preserves_first_order", Json::boolean(facts.first_order));
  rec.set("equal_records_grouped", Json::boolean(facts.grouped));
  rec.set("unique", Json::boolean(facts.unique));
  return rec;
}
} // namespace v5

#pragma once
#include "transfer_support.h"
#include <algorithm>
#include <map>
#include <optional>

namespace v5 {
enum class Comparator { bytewise, length };
struct Order {
  Comparator comparator;
  bool descending;
  bool operator==(const Order &) const = default;
  Order opposite() const { return {comparator, !descending}; }
};
inline Order read_order(const Json &v) {
  fields_only(v, {"comparator", "direction"});
  const auto comparator = required_text(v, "comparator");
  const auto direction = required_text(v, "direction");
  if ((comparator != "ascii-bytewise" && comparator != "ascii-length") ||
      (direction != "ascending" && direction != "descending"))
    throw Unsupported("Unrecognized output comparator or direction");
  return {comparator == "ascii-bytewise" ? Comparator::bytewise
                                         : Comparator::length,
          direction == "descending"};
}
inline Json order_json(Order order) {
  auto v = Json::object();
  v.set("comparator", Json::string(order.comparator == Comparator::bytewise
                                       ? "ascii-bytewise"
                                       : "ascii-length"));
  v.set("direction",
        Json::string(order.descending ? "descending" : "ascending"));
  return v;
}
inline bool ordered_records(const Json &records, Order order) {
  auto rows = records.items();
  return std::is_sorted(rows.begin(), rows.end(),
                        [&](const Json &a, const Json &b) {
                          auto left = a.text(), right = b.text();
                          if (order.descending)
                            left.swap(right);
                          return order.comparator == Comparator::bytewise
                                     ? left < right
                                     : left.size() < right.size();
                        });
}

enum class OrderLaw { unknown, sort_ascending_bytes, reverse, subsequence };
struct OrderCall {
  size_t input, output;
  OrderLaw law;
};
struct OrderedValue {
  size_t value;
  Order order;
  bool operator==(const OrderedValue &) const = default;
};
using OrderRules = std::map<std::string, OrderLaw>;
inline constexpr Order ascending_bytes{Comparator::bytewise, false};

// Facts follow the returned value. Replacing its bytes, or using a fact from
// another value, cannot discharge the next precondition.
inline std::optional<OrderedValue>
after_call(const OrderCall &call, std::optional<OrderedValue> previous) {
  if (call.law == OrderLaw::sort_ascending_bytes)
    return OrderedValue{call.output, ascending_bytes};
  if (!previous || previous->value != call.input ||
      call.law == OrderLaw::unknown)
    return {};
  return OrderedValue{call.output, call.law == OrderLaw::reverse
                                       ? previous->order.opposite()
                                       : previous->order};
}
inline bool proves_backward(const std::vector<OrderCall> &calls,
                            OrderedValue need) {
  for (auto it = calls.rbegin(); it != calls.rend(); ++it) {
    if (it->output != need.value || it->law == OrderLaw::unknown)
      return false;
    if (it->law == OrderLaw::sort_ascending_bytes)
      return need.order == ascending_bytes;
    if (it->law == OrderLaw::reverse)
      need.order = need.order.opposite();
    need.value = it->input;
  }
  return false; // Input files have no admitted ordering.
}
inline std::vector<OrderCall> order_calls(const Json &path,
                                          const OrderRules &rules) {
  std::vector<OrderCall> calls;
  for (auto id : path.items()) {
    auto found = rules.find(id.text());
    size_t input = calls.size();
    calls.push_back({input, input + 1,
                     found == rules.end() ? OrderLaw::unknown : found->second});
  }
  return calls;
}
inline std::optional<OrderedValue>
forward_order(const std::vector<OrderCall> &calls) {
  std::optional<OrderedValue> fact;
  for (const auto &call : calls)
    fact = after_call(call, fact);
  return fact;
}
inline OrderLaw reviewed_order_law(const Json &review, const Json &binding,
                                   const std::string &contract_sha,
                                   const std::string &header_sha) {
  if (!review.is_object() ||
      review["binding_sha256"].text() != digest(binding) ||
      review["contract_sha256"].text() != contract_sha ||
      review["implementation_sha256"].text() != header_sha)
    return OrderLaw::unknown;
  const auto law = required_text(review, "law");
  if (law == "sort-ascending-bytewise")
    return OrderLaw::sort_ascending_bytes;
  if (law == "subsequence")
    return OrderLaw::subsequence;
  if (law == "reverse-sequence")
    return OrderLaw::reverse;
  throw Unsupported("Unrecognized reviewed order law");
}
} // namespace v5

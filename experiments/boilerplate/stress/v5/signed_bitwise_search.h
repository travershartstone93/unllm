#pragma once

#include "binding_qualification.h"
#include "standard_program_sql.h"
#include <array>
#include <optional>
#include <tuple>

namespace v5::signed_bitwise {
using binding_admission::object;
namespace sql = unllm::standard_program::sql;

inline constexpr unsigned call_limit = 4;
inline constexpr unsigned visit_limit = 12000;
inline constexpr int complement_origin = -1;

struct Range {
  std::int64_t lower, upper;
  bool covers(const Range &inner) const { return lower <= inner.lower && inner.upper <= upper; }
};

inline Json range_json(Range range) {
  return object({{"minimum", Json::number(range.lower)}, {"maximum", Json::number(range.upper)}});
}

struct Goal {
  std::array<Range, 2> operands;
  unsigned truth = 0;
};

inline Goal read_goal(const Json &goal) {
  const auto operands = goal["operands"], truth = goal["truth_table"];
  check(goal.is_object() && goal.size() == 5 && operands.is_array() && operands.size() == 2 &&
            truth.is_array() && truth.size() == 4 && goal["result"].text() == "signed_integer" &&
            goal["publication"].text() == "atomic_ordered_rows", "Invalid signed bitwise file goal");
  Goal parsed{};
  std::set<std::string> roles;
  for (std::size_t index = 0; index < 2; ++index) {
    const auto operand = operands.at(index);
    const auto role = operand["role"].text();
    const auto lower = operand["minimum"], upper = operand["maximum"];
    check(operand.is_object() && operand.size() == 3 && !role.empty() && role.size() <= 64 &&
              role.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == role.npos &&
              roles.insert(role).second && lower.is_integer() && upper.is_integer() &&
              lower.integer() >= -sql::postgres_magnitude && lower.integer() <= upper.integer() &&
              upper.integer() <= sql::postgres_magnitude, "Invalid signed bitwise operand role or bounds");
    parsed.operands[index] = {lower.integer(), upper.integer()};
  }
  // Index 2 * first_bit + second_bit includes the sign bit.
  for (unsigned index = 0; index < 4; ++index) {
    check(truth.at(index).is_boolean(), "Signed bitwise truth table requires four Booleans");
    if (truth.at(index).flag()) parsed.truth |= 1u << index;
  }
  return parsed;
}

enum class Law { and_bits, or_bits, xor_bits, subtract };

struct Provider {
  Json selection;
  Law law;
  std::array<Range, 2> input;
  Range output;
};

inline std::optional<Range> signed_type(std::string_view type) {
  if (type == "int2") return Range{INT16_MIN, INT16_MAX};
  if (type == "int4") return Range{INT32_MIN, INT32_MAX};
  if (type == "int8") return Range{INT64_MIN, INT64_MAX};
  return std::nullopt;
}

inline bool ordered_scalar(const Json &descriptor) {
  const auto signature = descriptor["signature"], arguments = signature["arguments"];
  return signature["schema"].text() == sql::schema && signature["kind"].text() == "scalar" &&
      signature["domain"]["basis"].text() == "ordered_signed_scalar_signature_and_bounded_reference" &&
      arguments.is_array() && arguments.size() == 2 && arguments.at(0)["role"].text() == "left" &&
      arguments.at(1)["role"].text() == "right" && signature["result"]["role"].text() == "result" &&
      signed_type(arguments.at(0)["type"].text()) && signed_type(arguments.at(1)["type"].text()) &&
      signed_type(signature["result"]["type"].text());
}

inline std::optional<Law> law_from(const Json &claims) {
  if (claims["effects"]["status"].text() != "observed" ||
      claims["postconditions"]["status"].text() != "observed") return std::nullopt;
  const auto detail = claims["postconditions"]["detail"].text();
  if (detail == "bitwise and") return Law::and_bits;
  if (detail == "bitwise or") return Law::or_bits;
  if (detail == "bitwise xor" || detail == "bitwise exclusive or") return Law::xor_bits;
  if (detail == "subtract") return Law::subtract;
  return std::nullopt;
}

inline std::pair<std::array<Range, 2>, Range> scalar_domains(const Json &selection) {
  const auto signature = selection["descriptor"]["signature"];
  const auto shape = sql::signature_from(
      QJsonDocument::fromJson(QByteArray::fromStdString(canonical(signature))).object());
  check(shape.domain == sql::Domain::postgres_strict, "Component lacks a bounded signed scalar wire");
  const auto arguments = signature["arguments"];
  std::array<Range, 2> domains;
  for (std::size_t index = 0; index < domains.size(); ++index) {
    const auto wire = *signed_type(arguments.at(index)["type"].text());
    domains[index] = {std::max(wire.lower, -std::int64_t{shape.magnitude}),
                      std::min(wire.upper, std::int64_t{shape.magnitude})};
  }
  return {domains, *signed_type(signature["result"]["type"].text())};
}

inline Provider provider_from(const Json &selection, Law law) {
  const auto [inputs, output] = scalar_domains(selection);
  return {selection, law, inputs, output};
}

struct Value {
  unsigned truth;
  Range range;
  std::size_t provider = 0;
  std::array<std::size_t, 2> inputs{};
};

inline Range bitwise_range(Range left, Range right) {
  // Sign extension above this width is uniform for each operand. A pointwise
  // Boolean law preserves that uniform prefix, including the sign bit.
  const Range hull{std::min(left.lower, right.lower), std::max(left.upper, right.upper)};
  std::int64_t magnitude = 1;
  while (!Range{-magnitude, magnitude - 1}.covers(hull)) magnitude *= 2;
  return {-magnitude, magnitude - 1};
}

inline std::optional<Value> apply(const Provider &provider, const Value &left, const Value &right) {
  if (!provider.input[0].covers(left.range) || !provider.input[1].covers(right.range))
    return std::nullopt;
  unsigned truth = 0;
  auto range = bitwise_range(left.range, right.range);
  switch (provider.law) {
  case Law::and_bits: truth = left.truth & right.truth; break;
  case Law::or_bits: truth = left.truth | right.truth; break;
  case Law::xor_bits: truth = left.truth ^ right.truth; break;
  case Law::subtract:
    // In two's-complement arithmetic, -1 - x complements every bit. General
    // subtraction can carry between bit positions and has no four-bit model.
    if (left.truth != 15 || left.range.lower != complement_origin ||
        left.range.upper != complement_origin) return std::nullopt;
    truth = 15u ^ right.truth;
    range = {complement_origin - right.range.upper, complement_origin - right.range.lower};
    break;
  }
  if (!provider.output.covers(range)) return std::nullopt;
  return Value{truth, range};
}

inline Json native_plan(const Goal &goal, const std::vector<Provider> &providers) {
  std::vector<Value> values{{12, goal.operands[0]}, {10, goal.operands[1]},
                            {15, {complement_origin, complement_origin}}};
  std::array<std::vector<std::size_t>, call_limit + 1> levels;
  levels[0] = {0, 1, 2};
  std::set<std::tuple<unsigned, std::int64_t, std::int64_t>> seen;
  for (const auto &value : values) seen.emplace(value.truth, value.range.lower, value.range.upper);

  // Enumerate typed straight-line terms in increasing native-call cost. The
  // truth table and output interval suffice to substitute equal values in this
  // effect-free search. Cost counts repeated subterms before DAG sharing.
  unsigned visited = 0, refused = 0;
  std::optional<std::size_t> root;
  for (unsigned cost = 1; cost <= call_limit && !root && visited < visit_limit; ++cost)
    for (unsigned first = 0; first < cost && !root && visited < visit_limit; ++first)
      for (const auto left : levels[first]) {
        if (root || visited == visit_limit) break;
        for (const auto right : levels[cost - first - 1]) {
          if (root || visited == visit_limit) break;
          for (std::size_t slot = 0; slot < providers.size() && visited < visit_limit && !root; ++slot) {
            ++visited;
            auto value = apply(providers[slot], values[left], values[right]);
            if (!value) {
              ++refused;
              continue;
            }
            if (!seen.emplace(value->truth, value->range.lower, value->range.upper).second) continue;
            value->provider = slot;
            value->inputs = {left, right};
            if (value->truth == goal.truth) root = values.size();
            levels[cost].push_back(values.size());
            values.push_back(*value);
          }
        }
      }

  auto steps = Json::array();
  std::map<std::size_t, std::size_t> references{{0, 0}, {1, 1}, {2, 2}};
  auto lower = [&](auto &&self, std::size_t index) -> std::size_t {
    if (references.contains(index)) return references.at(index);
    const auto &value = values.at(index);
    const auto &provider = providers.at(value.provider);
    auto inputs = Json::array(), admitted_inputs = Json::array();
    for (const auto child : value.inputs) inputs.push(Json::number(self(self, child)));
    for (const auto interval : provider.input) admitted_inputs.push(range_json(interval));
    const auto target = steps.size() + 3;
    steps.push(object({{"result", Json::number(target)}, {"inputs", inputs},
        {"admitted_inputs", admitted_inputs},
        {"output_interval", range_json(value.range)}, {"truth_table_mask", Json::number(value.truth)},
        {"selected", provider.selection}}));
    references.emplace(index, target);
    return target;
  };
  const auto result = root ? Json::number(lower(lower, *root)) : Json{};
  return object({{"schema", Json::string("unllm.signed-bitwise-plan/1")},
      {"max_term_calls", Json::number(call_limit)}, {"visit_limit", Json::number(visit_limit)},
      {"visited", Json::number(visited)}, {"inapplicable_calls", Json::number(refused)},
      {"literal", object({{"reference", Json::number(2)}, {"value", Json::number(complement_origin)}})},
      {"search_complete", Json::boolean(visited < visit_limit || root.has_value())},
      {"steps", steps}, {"result", result}});
}
} // namespace v5::signed_bitwise

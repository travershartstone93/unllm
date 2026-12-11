#pragma once

#include "signed_bitwise_search.h"
#include <numeric>

namespace v5::integer_polynomial {
using binding_admission::object;
using signed_bitwise::Range;
using signed_bitwise::range_json;
namespace sql = unllm::standard_program::sql;
constexpr unsigned max_calls = 24;

struct Term {
  std::int64_t coefficient;
  std::vector<unsigned> powers;
};

struct Goal {
  std::vector<Range> operands;
  std::vector<Term> terms;
};

// The minimum exponent of each variable across every term is a common
// monomial factor. This exact algebraic transformation is independent of
// provider identities, sample values and the spelling of the input roles.
inline std::vector<unsigned> common_powers(const Goal &goal) {
  std::vector<unsigned> powers(goal.operands.size(), 0);
  if (goal.terms.size() < 2) return powers;
  powers = goal.terms.front().powers;
  for (const auto &term : goal.terms)
    for (std::size_t i = 0; i < powers.size(); ++i)
      powers[i] = std::min(powers[i], term.powers[i]);
  return powers;
}

inline Goal read_goal(const Json &goal) {
  const auto operands = goal["operands"], terms = goal["terms"];
  check(goal.is_object() && goal.size() == 5 && operands.is_array() && operands.size() > 0 && operands.size() <= 4 &&
      terms.is_array() && terms.size() > 0 && terms.size() <= 12 && goal["result"].text() == "signed_integer" &&
      goal["publication"].text() == "atomic_ordered_rows", "Invalid integer polynomial goal");
  Goal checked;
  std::set<std::string> roles;
  for (const auto &operand : operands.items()) {
    const auto low = operand["minimum"], high = operand["maximum"], role = operand["role"];
    check(operand.size() == 3 && role.is_string() && !role.text().empty() && role.text().size() <= 64 &&
        role.text().find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos &&
        roles.insert(role.text()).second && low.is_integer() && high.is_integer() &&
        low.integer() >= -sql::postgres_magnitude && low.integer() <= high.integer() &&
        high.integer() <= sql::postgres_magnitude, "Invalid polynomial operand role or bounds");
    checked.operands.push_back({low.integer(), high.integer()});
  }
  std::set<std::vector<unsigned>> powers_seen;
  for (const auto &term : terms.items()) {
    const auto coefficient = term["coefficient"], powers = term["powers"];
    check(term.size() == 2 && coefficient.is_integer() && coefficient.integer() >= -4096 &&
        coefficient.integer() <= 4096 && coefficient.integer() != 0 &&
        powers.is_array() && powers.size() == operands.size(), "Invalid polynomial term");
    Term parsed{coefficient.integer(), {}};
    for (const auto &power : powers.items()) {
      check(power.is_integer() && power.integer() >= 0 && power.integer() <= 6, "Invalid polynomial power");
      parsed.powers.push_back(power.integer());
    }
    check(std::accumulate(parsed.powers.begin(), parsed.powers.end(), 0u) <= 6 &&
        powers_seen.insert(parsed.powers).second, "Duplicate or out-of-scope polynomial power vector");
    checked.terms.push_back(std::move(parsed));
  }
  std::ranges::sort(checked.terms, {}, &Term::powers);
  return checked;
}

enum class Law { add, subtract, multiply };
struct Provider {
  Json selection;
  Law law;
  std::array<Range, 2> inputs;
  Range output;
};

inline std::optional<Law> law_from(const Json &claims) {
  if (claims["effects"]["status"].text() != "observed" ||
      claims["postconditions"]["status"].text() != "observed") return {};
  const auto detail = claims["postconditions"]["detail"].text();
  if (detail == "add") return Law::add;
  if (detail == "subtract") return Law::subtract;
  if (detail == "multiply") return Law::multiply;
  return {};
}

inline Range interval(Law law, Range a, Range b) {
  // The input contracts cap absolute values at 1000000 before this operation.
  if (law == Law::add) return {a.lower + b.lower, a.upper + b.upper};
  if (law == Law::subtract) return {a.lower - b.upper, a.upper - b.lower};
  const auto values = {a.lower*b.lower, a.lower*b.upper, a.upper*b.lower, a.upper*b.upper};
  const auto bounds = std::minmax_element(values.begin(), values.end());
  return {*bounds.first, *bounds.second};
}

struct Call {
  std::size_t provider, left, right;
};
struct Value {
  Range range;
  std::optional<Call> call;
};

class Planner {
  const Goal &goal;
  const std::vector<Provider> &providers;
  std::vector<Value> values;
  std::map<std::int64_t, std::size_t> constants;
  std::map<std::tuple<Law, std::size_t, std::size_t>, std::size_t> built;
  unsigned visits = 0;

  std::size_t literal(std::int64_t value) {
    const auto [at, fresh] = constants.emplace(value, values.size());
    if (fresh) values.push_back({{value,value}, {}});
    return at->second;
  }

  std::optional<std::size_t> direct(Law law, std::size_t a, std::size_t b) {
    if (law != Law::subtract && b < a) std::swap(a,b);
    const auto key = std::tuple{law,a,b};
    if (built.contains(key)) return built.at(key);
    if (built.size() >= max_calls) return {};
    for (std::size_t index = 0; index < providers.size(); ++index) {
      const auto &provider = providers[index];
      if (provider.law != law) continue;
      for (const auto &[left,right] : {std::pair{a,b}, std::pair{b,a}}) {
        if (law == Law::subtract && left != a) break;
        ++visits;
        const auto l = values[left].range, r = values[right].range;
        if (!provider.inputs[0].covers(l) || !provider.inputs[1].covers(r)) continue;
        const auto output = interval(law,l,r);
        if (!provider.output.covers(output)) continue;
        const auto result = values.size();
        values.push_back({output, Call{index,left,right}});
        built.emplace(key,result);
        return result;
      }
    }
    return {};
  }

  std::optional<std::size_t> add(std::size_t a, std::size_t b) {
    if (const auto exact = direct(Law::add,a,b)) return exact;
    // Subtract the negated operand when the exact addition edge is unavailable.
    if (const auto negative = direct(Law::subtract,literal(0),b)) return direct(Law::subtract,a,*negative);
    return {};
  }

  std::optional<std::size_t> term(const Term &term, std::int64_t divisor) {
    std::optional<std::size_t> product;
    for (std::size_t operand = 0; operand < term.powers.size(); ++operand)
      for (unsigned factor = 0; factor < term.powers[operand]; ++factor) {
        product = product ? direct(Law::multiply, *product, operand) : std::optional(operand);
        if (!product) return {};
      }
    const auto scale = term.coefficient / divisor;
    if (!product) return literal(scale);
    if (scale == 1) return product;
    if (scale == -1)
      if (const auto negative = direct(Law::subtract,literal(0),*product)) return negative;
    return direct(Law::multiply, *product, literal(scale));
  }

public:
  Planner(const Goal &goal, const std::vector<Provider> &providers) : goal(goal), providers(providers) {
    for (const auto range : goal.operands) values.push_back({range, {}});
  }

  Json plan(bool factor, bool factor_variables = false) {
    const auto common = factor_variables ? common_powers(goal) :
        std::vector<unsigned>(goal.operands.size(), 0);
    std::int64_t scale = 1;
    if (factor && goal.terms.size() > 1) {
      scale = 0;
      for (const auto &term : goal.terms) scale = std::gcd(scale, term.coefficient);
    }
    std::optional<std::size_t> sum;
    for (auto piece : goal.terms) {
      for (std::size_t i = 0; i < common.size(); ++i)
        piece.powers[i] -= common[i];
      const auto product = term(piece, scale);
      if (!product) {
        sum.reset();
        break;
      }
      sum = sum ? add(*sum, *product) : product;
      if (!sum) break;
    }
    if (sum && scale != 1) sum = direct(Law::multiply, *sum, literal(scale));
    if (sum && std::ranges::any_of(common, [](unsigned p) { return p != 0; })) {
      // Lower both factors through the original typed provider search, not
      // through native arithmetic or a shortcut around interval checks.
      const auto multiplier = term(Term{1, common}, 1);
      sum = multiplier ? direct(Law::multiply, *multiplier, *sum) : std::nullopt;
    }
    auto steps = Json::array(), literals = Json::array();
    std::map<std::size_t,std::size_t> references;
    for (std::size_t i=0; i<goal.operands.size(); ++i) references.emplace(i,i);
    for (const auto &[number, index] : constants) {
      references.emplace(index, goal.operands.size() + literals.size());
      literals.push(Json::number(number));
    }
    auto lower = [&](auto &&self, std::size_t index) -> std::size_t {
      if (references.contains(index)) return references.at(index);
      const auto &value = values.at(index);
      const auto &call = *value.call;
      const auto &provider = providers.at(call.provider);
      auto args = Json::array(), admissible = Json::array();
      args.push(Json::number(self(self,call.left)));
      args.push(Json::number(self(self,call.right)));
      for (const auto range : provider.inputs) admissible.push(range_json(range));
      const auto node = goal.operands.size() + literals.size() + steps.size();
      steps.push(object({{"result",Json::number(node)},{"inputs",args},{"admitted_inputs",admissible},
          {"output_interval",range_json(value.range)},{"selected",provider.selection}}));
      references.emplace(index,node);
      return node;
    };
    // This construction requires a qualified call. Pure literal/identity goals
    // stay separate from the claim of ordinary catalog-backed execution.
    const auto result = sum && values.at(*sum).call ? Json::number(lower(lower,*sum)) : Json{};
    return object({{"schema",Json::string("unllm.integer-polynomial-plan/1")},
        {"max_native_calls",Json::number(max_calls)},{"visited",Json::number(visits)},
        {"search_complete",Json::boolean(built.size()<max_calls || !result.null())},
        {"steps",steps},{"literals",literals},{"result",result}});
  }
};

inline Json native_plan(const Goal &goal, const std::vector<Provider> &providers) {
  auto factored = Planner(goal,providers).plan(true);
  const auto expanded = Planner(goal,providers).plan(false);
  if (factored["result"].null() || (!expanded["result"].null() &&
      expanded["steps"].size() < factored["steps"].size())) factored = expanded;
  // Preserve the exact previously selected plan when either original
  // representation succeeds. Only a failed construction earns the new
  // bounded alternatives. This is not a complete algebraic search.
  if (!factored["result"].null()) return factored;
  const auto common = common_powers(goal);
  if (!std::ranges::any_of(common, [](unsigned p) { return p != 0; })) return factored;
  auto reduced = Planner(goal,providers).plan(true, true);
  const auto unscaled = Planner(goal,providers).plan(false, true);
  if (reduced["result"].null() || (!unscaled["result"].null() &&
      unscaled["steps"].size() < reduced["steps"].size())) reduced = unscaled;
  if (!reduced["result"].null()) {
    reduced.set("representation", Json::string("common_monomial_factor"));
    return reduced;
  }
  // Retain the legacy refusal protocol. Exhausting these bounded forms
  // does not prove that the goal has no possible implementation.
  factored.set("representation", Json::string("bounded_forms_exhausted"));
  return factored;
}
} // namespace v5::integer_polynomial

// E1 development validation of the unchanged integer-polynomial planner.
// Synthetic contracts exercise the planner, not qualified provider execution.
// Optional catalog probes use the ordinary standard-program resolver read-only.
#include <QJsonDocument>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
#include "integer_polynomial_plan.h"
#include "standard_program_build.h"

namespace {
using namespace v5;
namespace poly = v5::integer_polynomial;
using poly::Goal;
using poly::Law;
using poly::Provider;
using poly::Range;
using poly::Term;
using v5::binding_admission::object;
using Clock = std::chrono::steady_clock;
using I = std::int64_t;
const auto n = [](I x) { return Json::number(x); };
const auto s = [](const std::string &x) { return Json::string(x); };
void require(bool ok, const std::string &message) {
  if (!ok) throw std::runtime_error(message);
}
I integer(const Json &value) {
  require(value.is_integer(), "Expected integer in plan");
  return value.integer();
}
Range range(const Json &value) {
  Range r{integer(value["minimum"]), integer(value["maximum"])};
  require(r.lower <= r.upper, "Inverted interval in plan");
  return r;
}
bool inside(Range r, I x) { return r.lower <= x && x <= r.upper; }
std::string law_name(Law law) {
  switch (law) {
    case Law::add: return "add";
    case Law::subtract: return "subtract";
    case Law::multiply: return "multiply";
  }
  throw std::runtime_error("Unrecognized test law");
}
I narrow(__int128 value) {
  require(value >= std::numeric_limits<I>::min() &&
          value <= std::numeric_limits<I>::max(), "Reference arithmetic overflow");
  return static_cast<I>(value);
}
I arithmetic(const std::string &law, I a, I b) {
  if (law == "add") return narrow(static_cast<__int128>(a) + b);
  if (law == "subtract") return narrow(static_cast<__int128>(a) - b);
  if (law == "multiply") return narrow(static_cast<__int128>(a) * b);
  throw std::runtime_error("Unexpected selected law: " + law);
}
// Reference evaluates the input polynomial directly; it does not call the
// planner's interval, factorization, term or provider selection functions.
I expected(const Goal &g, const std::vector<I> &args) {
  I result = 0;
  for (const auto &term : g.terms) {
    I value = term.coefficient;
    for (std::size_t i = 0; i < args.size(); ++i)
      for (unsigned power = 0; power < term.powers.at(i); ++power)
        value = arithmetic("multiply", value, args.at(i));
    result = arithmetic("add", result, value);
  }
  return result;
}
Json goal_json(const Goal &g) {
  auto operands = Json::array(), terms = Json::array();
  for (std::size_t i = 0; i < g.operands.size(); ++i)
    operands.push(object({{"role", s("argument_" + std::to_string(i))},
                          {"minimum", n(g.operands[i].lower)},
                          {"maximum", n(g.operands[i].upper)}}));
  for (const auto &t : g.terms) {
    auto powers = Json::array();
    for (const auto power : t.powers) powers.push(n(power));
    terms.push(object({{"coefficient", n(t.coefficient)}, {"powers", powers}}));
  }
  return object({{"version", s(unllm::integer_polynomial_goal_version)},
                 {"operands", operands}, {"terms", terms},
                 {"result", s("signed_integer")}, {"publication", s("atomic_ordered_rows")}});
}
Provider provider(Law law, Range in = {-1000000, 1000000},
                  Range out = {-1000000000000LL, 1000000000000LL}) {
  return {object({{"test_law", s(law_name(law))}}), law, {in, in}, out};
}
std::vector<Provider> full() {
  return {provider(Law::add), provider(Law::subtract), provider(Law::multiply)};
}
const Range small{-3, 3};
const Goal sum{{small, small}, {{1, {1, 0}}, {1, {0, 1}}}};
const Goal product{{small, small}, {{1, {1, 1}}}};
const Goal difference{{small, small}, {{1, {1, 0}}, {-1, {0, 1}}}};
const Goal reuse{{small}, {{1, {2}}, {1, {3}}}};
const Goal surface{{{1, 5}, {1, 5}, {1, 5}},
                   {{2, {1, 1, 0}}, {2, {1, 0, 1}}, {2, {0, 1, 1}}}};
const Goal mixed{{small, small, small, small},
                 {{1, {1, 1, 0, 0}}, {1, {0, 0, 1, 1}}, {-3, {0, 0, 0, 0}}}};
const Goal signed_terms{{small, small},
                         {{-2, {2, 0}}, {3, {0, 1}}, {5, {0, 0}}}};

std::string selected_law(const Json &selection) {
  if (selection.contains("test_law")) return selection["test_law"].text();
  const auto claims = selection["checked_claims"];
  require(claims["effects"]["status"].text() == "observed" &&
          claims["postconditions"]["status"].text() == "observed",
          "Selected catalog operation lacks observed claims");
  return claims["postconditions"]["detail"].text();
}
std::size_t index(const Json &j, std::size_t limit) {
  const auto v = integer(j);
  require(v >= 0 && static_cast<std::uint64_t>(v) < limit, "Invalid or forward DAG reference");
  return static_cast<std::size_t>(v);
}
Json compact_plan(const Json &plan) {
  auto steps = Json::array();
  for (const auto &step : plan["steps"].items()) {
    auto selected = step["selected"];
    steps.push(object({{"result", step["result"]}, {"inputs", step["inputs"]},
      {"admitted_inputs", step["admitted_inputs"]}, {"output_interval", step["output_interval"]},
      {"law", s(selected_law(selected))}, {"logical_id", selected["qualified"]["logical_id"]}}));
  }
  return object({{"steps", steps}, {"result", plan["result"]}, {"literals", plan["literals"]},
    {"visited", plan["visited"]}, {"search_complete", plan["search_complete"]}});
}
unsigned replay(const Goal &g, const Json &plan) {
  require(plan["schema"].text() == "unllm.integer-polynomial-plan/1", "Wrong plan schema");
  require(!plan["result"].null(), "Expected selected plan");
  require(plan["steps"].is_array() && plan["steps"].size() > 0 &&
          plan["steps"].size() <= poly::max_calls && plan["literals"].is_array(),
          "Plan exceeds bounds or has no native call");
  std::vector<I> args;
  unsigned checked = 0;
  std::function<void(std::size_t)> visit = [&](std::size_t axis) {
    if (axis < g.operands.size()) {
      const auto r = g.operands[axis];
      std::set<I> samples{r.lower, r.upper, r.lower + (r.upper - r.lower) / 2};
      if (inside(r, 0)) samples.insert(0);
      for (auto x : samples) {
        args.push_back(x);
        visit(axis + 1);
        args.pop_back();
      }
      return;
    }
    std::vector<I> values = args;
    for (const auto &literal : plan["literals"].items()) values.push_back(integer(literal));
    const auto first_call = values.size();
    for (const auto &step : plan["steps"].items()) {
      require(integer(step["result"]) == static_cast<I>(values.size()), "Non-sequential result slot");
      const auto inputs = step["inputs"], admitted = step["admitted_inputs"];
      require(inputs.size() == 2 && admitted.size() == 2, "Wrong call arity");
      const auto a = values[index(inputs.at(0), values.size())];
      const auto b = values[index(inputs.at(1), values.size())];
      require(inside(range(admitted.at(0)), a) && inside(range(admitted.at(1)), b),
              "Call input outside admitted interval");
      const auto result = arithmetic(selected_law(step["selected"]), a, b);
      require(inside(range(step["output_interval"]), result), "Call result outside predicted interval");
      values.push_back(result);
    }
    const auto root = index(plan["result"], values.size());
    require(root >= first_call && values[root] == expected(g, args),
            "Planned arithmetic differs from direct polynomial oracle");
    ++checked;
  };
  visit(0);
  return checked;
}
struct Suite {
  Json cases = Json::array();
  unsigned passed = 0, failed = 0;
  void test(const std::string &id, const std::function<void(Json &)> &body) {
    auto row = object({{"id", s(id)}});
    const auto start = Clock::now();
    try {
      body(row);
      row.set("status", s("passed")); ++passed;
    } catch (const std::exception &e) {
      row.set("status", s("failed"));
      row.set("diagnostic", s(e.what())); ++failed;
    }
    row.set("elapsed_ms", n(std::chrono::duration_cast<std::chrono::milliseconds>(
                               Clock::now() - start).count()));
    cases.push(row);
  }
  void positive(const std::string &id, const Goal &g,
                const std::vector<Provider> &providers, unsigned max_steps = poly::max_calls) {
    test(id, [&](Json &row) {
      const auto request = goal_json(g);
      row.set("goal", request);
      validate_standard_goal(request);
      const auto parsed = poly::read_goal(request);
      const auto plan = poly::native_plan(parsed, providers);
      row.set("plan", compact_plan(plan));
      require(plan["steps"].size() <= max_steps, "Expected bounded reuse/factorization");
      row.set("sampled_vectors", n(replay(g, plan)));
      require(canonical(plan) == canonical(poly::native_plan(parsed, providers)),
              "Identical input produced different plans");
    });
  }
  void negative(const std::string &id, const Goal &g, const std::vector<Provider> &providers) {
    test(id, [&](Json &row) {
      const auto request = goal_json(g);
      row.set("goal", request);
      const auto plan = poly::native_plan(poly::read_goal(request), providers);
      row.set("plan", compact_plan(plan));
      require(plan["result"].null() && plan["steps"].size() == 0,
              "Planner supplied a call without a permitted provider/domain");
    });
  }
  void malformed(const std::string &id, const Json &request) {
    test(id, [&](Json &row) {
      row.set("goal", request);
      bool refused = false;
      try { validate_standard_goal(request); }
      catch (const std::exception &e) { refused = true; row.set("refusal", s(e.what())); }
      require(refused, "Malformed typed goal was accepted");
    });
  }
};
Json catalog_probe(const std::string &id, const Goal &g,
                   const fs::path &package, const std::string &pin) {
  const auto goal = goal_json(g);
  auto row = object({{"id", s(id)}, {"goal", goal}});
  const auto start = Clock::now();
  try {
    const auto decision = resolve_standard_program(package, pin, goal, false);
    row.set("resolver_status", decision["status"]);
    row.set("considered", decision["considered"]);
    require(decision["catalog_sha256"].text() == pin &&
            decision["development_only"].is_boolean() && !decision["development_only"].flag(),
            "Resolver did not use the pinned ordinary catalog");
    if (decision["status"].text() == "selected") {
      const auto plan = decision["composition"];
      row.set("plan", compact_plan(plan));
      for (const auto &step : plan["steps"].items())
        require(!step["selected"]["qualified"]["logical_id"].text().empty(),
                "Ordinary composition lacks qualified binding identity");
      row.set("sampled_vectors", n(replay(g, plan)));
      row.set("status", s("selected_plan_replayed"));
    } else {
      row.set("status", s("not_selected"));
    }
  } catch (const std::exception &e) {
    row.set("status", s("error"));
    row.set("diagnostic", s(e.what()));
  }
  row.set("elapsed_ms", n(std::chrono::duration_cast<std::chrono::milliseconds>(
                             Clock::now() - start).count()));
  return row;
}
} // namespace

int main(int argc, char **argv) try {
  require(argc == 1 || (argc == 4 && std::string(argv[1]) == "--catalog"),
          "Usage: v5-composition-e1 [--catalog PACKAGE MANIFEST_SHA256]");
  Suite suite;
  suite.positive("addition", sum, full(), 1);
  suite.positive("multiplication", product, full(), 1);
  suite.positive("ordered_difference", difference, full());
  suite.positive("shared_power", reuse, full(), 3);
  suite.positive("factored_surface_area", surface, full(), 6);
  suite.positive("four_variable_mixed", mixed, full());
  suite.positive("negative_coefficients_and_constant", signed_terms, full());
  suite.positive("addition_via_subtraction", sum, {provider(Law::subtract)}, 2);
  suite.negative("no_multiply_provider", product, {provider(Law::add)});
  suite.negative("no_providers", sum, {});
  suite.negative("narrow_input_domain", sum, {provider(Law::add, {-2, 2})});
  suite.negative("narrow_result_domain", sum, {provider(Law::add, {-10, 10}, {-2, 2})});
  suite.negative("constant_no_native_call", Goal{{small}, {{7, {0}}}}, full());
  suite.negative("identity_no_native_call", Goal{{small}, {{1, {1}}}}, full());

  auto duplicate = goal_json(sum);
  duplicate["operands"].at(1).set("role", duplicate["operands"].at(0)["role"]);
  suite.malformed("duplicate_operand_role", duplicate);
  auto degree = goal_json(product);
  degree["terms"].at(0).set("powers", Json::parse("[6,1]"));
  suite.malformed("excessive_total_degree", degree);
  auto zero = goal_json(product);
  zero["terms"].at(0).set("coefficient", n(0));
  suite.malformed("zero_coefficient", zero);
  auto inverted = goal_json(product);
  inverted["operands"].at(0).set("minimum", n(4));
  suite.malformed("inverted_operand_bounds", inverted);
  auto repeated = goal_json(sum);
  repeated["terms"].push(repeated["terms"].at(0).clone());
  suite.malformed("duplicate_term", repeated);
  suite.test("unobserved_law_refused", [](Json &) {
    const auto claims = Json::parse(R"({"effects":{"status":"observed"},"postconditions":{"status":"unknown","detail":"multiply"}})");
    require(!poly::law_from(claims), "Unobserved law incorrectly eligible");
  });

  auto report = object({{"schema", s("unllm.v5-composition-e1/1")},
    {"scope", s("development; synthetic planner replay and optional ordinary catalog resolution; no generated program execution")},
    {"synthetic_passed", n(suite.passed)}, {"synthetic_failed", n(suite.failed)},
    {"synthetic_cases", suite.cases}});
  unsigned errors = 0;
  if (argc == 4) {
    const auto pkg = fs::canonical(argv[2]);
    const std::string pin = argv[3];
    require(pin.size() == 64 && binding_admission::file_pin(pkg / "manifest.json") == pin,
            "Catalog manifest does not match supplied pin");
    auto rows = Json::array();
    for (const auto &[id, g] : std::vector<std::pair<std::string, Goal>>{
             {"addition", sum}, {"multiplication", product}, {"shared_power", reuse},
             {"factored_surface_area", surface}, {"four_variable_mixed", mixed}}) {
      const auto row = catalog_probe(id, g, pkg, pin);
      errors += row["status"].text() == "error";
      rows.push(row);
    }
    report.set("catalog", object({{"path", s(pkg.string())}, {"sha256", s(pin)}}));
    report.set("catalog_cases", rows);
    report.set("catalog_errors", n(errors));
  }
  std::cout << canonical(report) << '\n';
  return suite.failed || errors ? 1 : 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}

// E1 development validation of the unchanged integer-polynomial planner.
// Synthetic contracts exercise the planner, not qualified provider execution.
// Optional catalog probes use the ordinary standard-program resolver read-only.
#include <QJsonDocument>
#include <QCryptographicHash>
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
#include "unllm/symbolic/grounding.h"
#include "unllm/symbolic/partial_requirements.h"
#include "reviewed_archive_intake.h"

namespace {
using namespace v5;
namespace poly = v5::integer_polynomial;
using PolynomialGoal = poly::Goal;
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
I expected(const PolynomialGoal &g, const std::vector<I> &args) {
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
Json goal_json(const PolynomialGoal &g) {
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
const PolynomialGoal sum{{small, small}, {{1, {1, 0}}, {1, {0, 1}}}};
const PolynomialGoal product{{small, small}, {{1, {1, 1}}}};
const PolynomialGoal difference{{small, small}, {{1, {1, 0}}, {-1, {0, 1}}}};
const PolynomialGoal reuse{{small}, {{1, {2}}, {1, {3}}}};
const PolynomialGoal surface{{{1, 5}, {1, 5}, {1, 5}},
                   {{2, {1, 1, 0}}, {2, {1, 0, 1}}, {2, {0, 1, 1}}}};
const PolynomialGoal mixed{{small, small, small, small},
                 {{1, {1, 1, 0, 0}}, {1, {0, 0, 1, 1}}, {-3, {0, 0, 0, 0}}}};
const PolynomialGoal signed_terms{{small, small},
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
    {"visited", plan["visited"]}, {"search_complete", plan["search_complete"]},
    {"representation", plan["representation"]}});
}
unsigned replay(const PolynomialGoal &g, const Json &plan) {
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
  void positive(const std::string &id, const PolynomialGoal &g,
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
  void negative(const std::string &id, const PolynomialGoal &g, const std::vector<Provider> &providers) {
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
Json catalog_probe(const std::string &id, const PolynomialGoal &g,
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
// E1c: same formal goals, same ordinary worker, different pinned catalogs.
// Every test artifact is written beneath a fresh experiment directory.
std::vector<std::pair<std::string, PolynomialGoal>> matched_goals() {
  return {{"addition", sum}, {"multiplication", product}, {"shared_power", reuse},
          {"factored_surface_area", surface}, {"four_variable_mixed", mixed}};
}
struct CatalogRef {
  fs::path path;
  std::string pin;
};
void verify_pin(const CatalogRef &catalog) {
  require(catalog.pin.size() == 64 &&
          binding_admission::file_pin(catalog.path / "manifest.json") == catalog.pin,
          "Catalog manifest pin mismatch");
}
Json read_json(const fs::path &path) {
  return Json::parse(read_file(path, 64 * 1024 * 1024));
}
void make_directory(const fs::path &path) {
  require(fs::create_directory(path), "Experiment directory must be fresh: " + path.string());
}
bool is_under(const fs::path &path, const fs::path &root) {
  return path == root || path.string().starts_with(root.string() + "/");
}
Json argument_row(const std::string &id, const std::vector<I> &values) {
  auto args = Json::array();
  for (auto value : values) args.push(n(value));
  return object({{"id", s(id)}, {"arguments", args}});
}
Json arguments(const Json &rows) {
  return object({{"schema", s("unllm.standard-arguments/1")}, {"rows", rows}});
}
std::vector<std::vector<I>> samples(const PolynomialGoal &goal) {
  std::vector<std::vector<I>> all;
  std::vector<I> values;
  auto visit = [&](auto &&self, std::size_t axis) -> void {
    if (axis == goal.operands.size()) {
      all.push_back(values);
      return;
    }
    const auto r = goal.operands.at(axis);
    std::set<I> points{r.lower, r.upper, r.lower + (r.upper - r.lower)/2};
    if (inside(r, 0)) points.insert(0);
    for (const auto value : points) {
      values.push_back(value);
      self(self, axis + 1);
      values.pop_back();
    }
  };
  visit(visit, 0);
  return all;
}
Json execute_case(const fs::path &build, const fs::path &where,
                  const std::string &input, const std::optional<Json> &wanted) {
  make_directory(where);
  make_directory(where / "published");
  const auto output = where / "published" / "output.json";
  constexpr auto sentinel = "E1c-existing-destination-must-survive\n";
  save(where / "input.json", input);
  save(output, sentinel);
  auto result = object({{"id", s(where.filename().string())},
                        {"input_sha256", s(sha256(input))},
                        {"expected_refusal", Json::boolean(!wanted)}});
  const auto started = Clock::now();
  try {
    // This mirrors the existing network-isolated runtime sandbox, with the
    // full emitted directory mounted so /proc/self/exe resolves its runtime.
    Args command{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent",
      "--clearenv", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
      "--symlink", "usr/lib", "/lib64", "--dev", "/dev", "--proc", "/proc",
      "--tmpfs", "/tmp", "--ro-bind", build.string(), "/app",
      "--ro-bind", (where / "input.json").string(), "/input",
      "--bind", (where / "published").string(), "/out", "--chdir", "/out",
      "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8",
      "--setenv", "TMPDIR", "/tmp", "--", "/usr/bin/prlimit",
      "--core=0:0", "--cpu=15:15", "--fsize=1048576:1048576",
      "--as=2147483648:2147483648", "--",
      "/app/program", "/input", "/out/output.json"};
    const auto run_result = Process(command, "", 1024 * 1024).finish(after_ms(30000));
    result.set("exit_code", n(run_result.exit_code));
    save(where / "stdout.txt", run_result.out);
    save(where / "stderr.txt", run_result.err);
    require(fs::is_regular_file(fs::symlink_status(output)), "Output is not a regular file");
    require(read_file(where / "input.json", 1048576) == input, "Input bytes changed during execution");
    const auto actual = read_file(output, 1048576);
    result.set("output_sha256", s(sha256(actual)));
    if (wanted) {
      save(where / "expected.json", canonical(*wanted) + "\n");
      require(run_result.exit_code == 0, "Generated program failed: " + run_result.err.substr(0, 2048));
      require(canonical(Json::parse(actual)) == canonical(*wanted),
              "Output differs from the direct polynomial reference");
      result.set("checked_rows", n((*wanted)["rows"].size()));
    } else {
      require(run_result.exit_code == 1 &&
              run_result.err.find("Standard file:") != std::string::npos,
              "Not a confirmed application refusal: " + run_result.err.substr(0, 2048));
      require(actual == sentinel, "Refusal changed the existing destination");
      result.set("destination_preserved", Json::boolean(true));
    }
    result.set("status", s("passed"));
  } catch (const std::exception &e) {
    result.set("status", s("failed"));
    result.set("diagnostic", s(e.what()));
  }
  result.set("elapsed_ms", n(std::chrono::duration_cast<std::chrono::milliseconds>(
                              Clock::now()-started).count()));
  return result;
}
void verify_link(const fs::path &build, const CatalogRef &catalog,
                 const Json &decision, const Json &link) {
  const auto plan = decision["composition"];
  require(link["schema"].text() == "unllm.standard-composition-link/1" &&
          link["catalog_sha256"].text() == catalog.pin &&
          link["composition_sha256"].text() == digest(plan) &&
          link["program_sha256"].text() == binding_admission::file_pin(build / "program"),
          "Program/link/catalog identity mismatch");
  std::map<std::string, Json> selections;
  for (const auto &step : plan["steps"].items()) {
    const auto chosen = step["selected"];
    const auto logical = required_text(chosen["descriptor"], "logical_id");
    require(chosen["qualified"]["logical_id"].text() == logical,
            "Selected descriptor differs from qualified identity");
    selections.emplace(logical, chosen);
  }
  const auto calls = link["calls"];
  require(calls.is_array() && calls.size() == selections.size() && calls.size() > 0,
          "Runtime call inventory differs from selected providers");
  for (std::size_t slot = 0; slot < calls.size(); ++slot) {
    const auto call = calls.at(slot);
    const auto logical = required_text(call, "logical_id");
    const auto selected = selections.at(logical);
    require(integer(call["slot"]) == static_cast<I>(slot) &&
            call["binding"].text() == selected["raw"]["id"].text() &&
            canonical(call["runtime"]) == canonical(selected["descriptor"]["runtime"]) &&
            call["emission_sha256"].text() ==
              binding_admission::file_pin(build / "calls" / std::to_string(slot) / "emission.json"),
            "Emitted call differs from selected qualified binding");
    selections.erase(logical);
    const auto dir = build / "runtime" / std::to_string(slot);
    const auto files = call["runtime"]["files"];
    require(files.is_object() && files.size() > 0, "Empty runtime closure");
    std::size_t count = 0;
    for (const auto &member : fs::directory_iterator(dir)) {
      const auto name = member.path().filename().string();
      require(files.contains(name) && fs::is_regular_file(member.symlink_status()) &&
              binding_admission::file_pin(member.path()) == files[name].text(),
              "Crossed emitted runtime member");
      ++count;
    }
    require(count == files.size(), "Incomplete emitted runtime closure");
  }
  require(selections.empty(), "Not every selected binding was emitted");
}
Json build_arm(const fs::path &worker, const CatalogRef &catalog, const PolynomialGoal &goal,
               const fs::path &where, bool expect_refusal,
               const Json &exact_goal = {}, bool exploratory = false) {
  make_directory(where);
  const auto build = where / "program-build";
  const auto spec = where / "goal.json";
  const auto request = exact_goal.null() ? goal_json(goal) : exact_goal;
  save(spec, canonical(request) + "\n");
  auto row = object({{"goal", request}, {"catalog_sha256", s(catalog.pin)},
                    {"expected_refusal", exploratory ? Json{} : Json::boolean(expect_refusal)}});
  const auto started = Clock::now();
  std::string phase = "build";
  try {
    verify_pin(catalog);
    make_directory(where / "home");
    // Read-only host/toolchain and catalog; only the fresh arm directory and
    // scratch /tmp are writable. No network or model service is available.
    const Args cmd{"/usr/bin/bwrap", "--unshare-net", "--die-with-parent",
      "--ro-bind", "/", "/", "--dev-bind", "/dev", "/dev", "--proc", "/proc",
      "--tmpfs", "/tmp", "--bind", where.string(), where.string(),
      "--chdir", where.string(), "--clearenv", "--setenv", "PATH", "/usr/bin",
      "--setenv", "LANG", "C.UTF-8", "--setenv", "HOME", (where / "home").string(),
      "--setenv", "TMPDIR", "/tmp", "--setenv", "UNLLM_MODEL", "off",
      "--setenv", "UNLLM_NO_SERVER", "1", "--",
      worker.string(), "build", catalog.path.string(), catalog.pin, spec.string(), build.string()};
    const auto built = Process(cmd, "", 4 * 1024 * 1024).finish(after_ms(180000));
    row.set("build_exit", n(built.exit_code));
    save(where / "build.stdout", built.out);
    save(where / "build.stderr", built.err);
    if (!built.err.empty()) row.set("build_stderr", s(built.err.substr(0, 4096)));
    require(fs::is_regular_file(build / "decision.json"), "Worker produced no decision");
    const auto decision = read_json(build / "decision.json");
    row.set("resolver_status", decision["status"]);
    require(decision["catalog_sha256"].text() == catalog.pin &&
            decision["goal_sha256"].text() == digest(request) &&
            decision["development_only"].is_boolean() && !decision["development_only"].flag(),
            "Ordinary decision pin mismatch");
    if (exploratory && built.exit_code == 2) {
      const auto status = decision["status"].text();
      require((status == "no_qualified_provider" || status == "search_budget_exhausted") &&
              !fs::exists(build / "program") && !fs::exists(build / "emission.json"),
              "Unclassified or post-emission refusal");
      row.set("status", s(status));
      row.set("first_blocker", s("planning_or_provider_availability"));
      row.set("considered", decision["considered"]);
      if (!decision["composition"].null())
        row.set("composition", compact_plan(decision["composition"]));
    } else if (expect_refusal) {
      require(built.exit_code == 2 && decision["status"].text() == "no_qualified_provider" &&
              !fs::exists(build / "program") && !fs::exists(build / "emission.json"),
              "Baseline did not reproduce the expected pre-emission refusal");
      row.set("status", s("expected_refusal"));
    } else {
      require(built.exit_code == 0 && decision["status"].text() == "selected",
              "Staged ordinary construction did not build");
      phase = "link_verification";
      const auto link = read_json(build / "runtime-link.json");
      verify_link(build, catalog, decision, link);
      row.set("program_sha256", link["program_sha256"]);
      row.set("runtime_link_sha256", s(binding_admission::file_pin(build / "runtime-link.json")));
      row.set("composition", compact_plan(decision["composition"]));
      phase = "execution";
      auto tests = Json::array();
      unsigned pass = 0, fail = 0, checked = 0;
      const auto record = [&](const Json &test) {
        tests.push(test);
        row.set("tests", tests);
        if (test["status"].text() == "passed") {
          ++pass;
          checked += test["checked_rows"].integer();
        } else ++fail;
      };
      const auto vectors = samples(goal);
      for (std::size_t offset = 0; offset < vectors.size(); offset += 32) {
        auto inputs = Json::array(), outputs = Json::array();
        for (std::size_t i = offset; i < std::min(offset + 32, vectors.size()); ++i) {
          const auto id = "row_" + std::to_string(i);
          inputs.push(argument_row(id, vectors[i]));
          auto values = Json::array();
          values.push(n(expected(goal, vectors[i])));
          outputs.push(object({{"id", s(id)}, {"values", values}}));
        }
        const auto wanted = object({{"schema", s("unllm.standard-results/1")}, {"rows", outputs}});
        record(execute_case(build, where / ("valid_" + std::to_string(offset)),
                            canonical(arguments(inputs)), wanted));
      }
      // Negative controls run only after observing at least one valid batch.
      // A sandbox/setup failure cannot earn refusal credit.
      if (pass > 0) {
        record(execute_case(build, where / "malformed", "{", std::nullopt));
        auto invalid = vectors.front();
        invalid[0] = goal.operands[0].upper + 1;
        auto rows = Json::array();
        rows.push(argument_row("valid_first", vectors.front()));
        rows.push(argument_row("out_of_domain_last", invalid));
        record(execute_case(build, where / "late_out_of_domain",
                            canonical(arguments(rows)), std::nullopt));
        rows = Json::array();
        rows.push(argument_row("duplicate", vectors.front()));
        rows.push(argument_row("duplicate", vectors.back()));
        record(execute_case(build, where / "duplicate_id",
                            canonical(arguments(rows)), std::nullopt));
        auto short_row = vectors.front();
        short_row.pop_back();
        rows = Json::array();
        rows.push(argument_row("wrong_arity", short_row));
        record(execute_case(build, where / "wrong_arity",
                            canonical(arguments(rows)), std::nullopt));
      }
      row.set("checked_rows", n(checked));
      row.set("passed_invocations", n(pass));
      row.set("failed_invocations", n(fail));
      row.set("status", s(fail == 0 && checked == vectors.size() ?
                           "verified_program" : "execution_failed"));
    }
    verify_pin(catalog);
  } catch (const std::exception &e) {
    row.set("status", s("error"));
    row.set("first_blocker", s(phase));
    row.set("diagnostic", s(e.what()));
  }
  row.set("elapsed_ms", n(std::chrono::duration_cast<std::chrono::milliseconds>(
                          Clock::now()-started).count()));
  return row;
}
int execute_matched(const CatalogRef &baseline, const CatalogRef &stage,
                    const fs::path &requested_work) {
  verify_pin(baseline);
  verify_pin(stage);
  require(baseline.pin != stage.pin, "Both arms identify the same catalog");
  const auto work = fs::canonical(requested_work.parent_path()) / requested_work.filename();
  require(!is_under(work, baseline.path) && !is_under(work, stage.path),
          "Experiment output must be outside both catalogs");
  make_directory(work);
  const auto worker = fs::canonical("/proc/self/exe").parent_path() / "v5-semantic-build";
  require(fs::is_regular_file(worker), "Build v5-semantic-build before E1c");
  const auto worker_pin = binding_admission::file_pin(worker);
  auto report = object({{"schema", s("unllm.v5-composition-e1c/1")},
    {"scope", s("matched development test; fixed formal goals; ordinary semantic worker; no English or independent held-out credit")},
    {"worker_sha256", s(worker_pin)},
    {"baseline", object({{"path", s(baseline.path.string())}, {"sha256", s(baseline.pin)}})},
    {"stage", object({{"path", s(stage.path.string())}, {"sha256", s(stage.pin)}})}});
  auto cases = Json::array();
  unsigned baseline_refusals = 0, stage_verified = 0, checked = 0;
  for (const auto &[id, goal] : matched_goals()) {
    const auto dir = work / id;
    make_directory(dir);
    auto old = build_arm(worker, baseline, goal, dir / "baseline", true);
    auto next = build_arm(worker, stage, goal, dir / "stage", false);
    baseline_refusals += old["status"].text() == "expected_refusal";
    stage_verified += next["status"].text() == "verified_program";
    checked += next["checked_rows"].integer();
    cases.push(object({{"id", s(id)}, {"baseline", old}, {"stage", next}}));
    report.set("cases", cases);
    report.set("baseline_expected_refusals", n(baseline_refusals));
    report.set("stage_verified_programs", n(stage_verified));
    report.set("stage_verified_rows", n(checked));
    // Save after each pair so a later failed build does not erase evidence.
    save(work / "e1c-results.json", canonical(report) + "\n");
  }
  verify_pin(baseline);
  verify_pin(stage);
  require(binding_admission::file_pin(worker) == worker_pin, "Worker changed during comparison");
  report.set("pins_preserved", Json::boolean(true));
  save(work / "e1c-results.json", canonical(report) + "\n");
  std::cout << canonical(report) << '\n';
  return baseline_refusals == matched_goals().size() && stage_verified == matched_goals().size() ? 0 : 1;
}
// E2: freeze the externally supplied formal goals before executing either arm.
// No provider names, physical plans, expected outputs or acceptance labels
// are accepted in this cohort envelope. Missing plans remain measured outcomes.
int execute_cohort(const CatalogRef &baseline, const CatalogRef &stage,
                   const fs::path &cohort_path, const std::string &cohort_pin,
                   const fs::path &requested_work) {
  verify_pin(baseline);
  verify_pin(stage);
  require(baseline.pin != stage.pin, "Both arms identify the same catalog");
  const auto bytes = read_file(cohort_path, 64 * 1024);
  require(cohort_pin.size() == 64 && sha256(bytes) == cohort_pin,
          "Frozen cohort hash mismatch");
  const auto cohort = Json::parse(bytes);
  const auto goals = cohort["cases"];
  require(cohort.is_object() && cohort.size() == 2 &&
          cohort["schema"].text() == "unllm.v5-polynomial-cohort/1" &&
          goals.is_array() && goals.size() >= 1 && goals.size() <= 12,
          "Invalid cohort envelope (1 to 12 formal goals)");
  std::set<std::string> ids;
  for (const auto &item : goals.items()) {
    const auto id = item["id"].text();
    const auto goal = item["goal"];
    require(item.is_object() && item.size() == 2 && !id.empty() && id.size() <= 64 &&
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == id.npos &&
            ids.insert(id).second &&
            goal["version"].text() == unllm::integer_polynomial_goal_version,
            "Invalid or duplicate cohort identity or goal version");
    validate_standard_goal(goal);
    const auto parsed = poly::read_goal(goal);
    for (const auto &args : samples(parsed)) (void)expected(parsed, args);
  }
  const auto work = fs::canonical(requested_work.parent_path()) / requested_work.filename();
  require(!is_under(work, baseline.path) && !is_under(work, stage.path),
          "Experiment output must be outside both catalogs");
  make_directory(work);
  save(work / "frozen-cohort.json", bytes);
  const auto worker = fs::canonical("/proc/self/exe").parent_path() / "v5-semantic-build";
  require(fs::is_regular_file(worker), "Build v5-semantic-build before E2");
  const auto worker_pin = binding_admission::file_pin(worker);
  auto report = object({{"schema", s("unllm.v5-composition-e2/1")},
    {"scope", s("frozen formal goal cohort; paired ordinary semantic builds; sampled arithmetic oracle; external authorship not established by runner")},
    {"cohort_sha256", s(cohort_pin)}, {"case_denominator", n(goals.size())},
    {"worker_sha256", s(worker_pin)},
    {"runner_sha256", s(binding_admission::file_pin(fs::canonical("/proc/self/exe")))},
    {"baseline", object({{"path", s(baseline.path.string())}, {"sha256", s(baseline.pin)}})},
    {"stage", object({{"path", s(stage.path.string())}, {"sha256", s(stage.pin)}})}});
  auto rows = Json::array();
  unsigned old_verified = 0, next_verified = 0, newly_enabled = 0,
      regressions = 0, no_plan = 0, errors = 0, checked = 0;
  const auto is_refusal = [](const Json &row) {
    const auto status = row["status"].text();
    return status == "no_qualified_provider" || status == "search_budget_exhausted";
  };
  const auto is_verified = [](const Json &row) {
    return row["status"].text() == "verified_program";
  };
  for (const auto &item : goals.items()) {
    const auto id = item["id"].text();
    const auto exact = item["goal"];
    const auto goal = poly::read_goal(exact);
    const auto dir = work / id;
    make_directory(dir);
    auto old = build_arm(worker, baseline, goal, dir / "baseline", false, exact, true);
    auto next = build_arm(worker, stage, goal, dir / "stage", false, exact, true);
    old_verified += is_verified(old);
    next_verified += is_verified(next);
    newly_enabled += is_refusal(old) && is_verified(next);
    regressions += is_verified(old) && !is_verified(next);
    no_plan += is_refusal(next);
    errors += !is_verified(old) && !is_refusal(old);
    errors += !is_verified(next) && !is_refusal(next);
    checked += next["checked_rows"].integer();
    rows.push(object({{"id", s(id)}, {"goal_sha256", s(digest(exact))},
                      {"baseline", old}, {"stage", next}}));
    report.set("cases", rows);
    report.set("baseline_verified_programs", n(old_verified));
    report.set("stage_verified_programs", n(next_verified));
    report.set("newly_enabled_programs", n(newly_enabled));
    report.set("regressions", n(regressions));
    report.set("stage_no_plan", n(no_plan));
    report.set("arm_errors_or_execution_failures", n(errors));
    report.set("stage_verified_rows", n(checked));
    save(work / "e2-results.json", canonical(report) + "\n");
  }
  verify_pin(baseline);
  verify_pin(stage);
  require(binding_admission::file_pin(worker) == worker_pin &&
          sha256(read_file(cohort_path, 64 * 1024)) == cohort_pin,
          "Worker or frozen cohort changed during comparison");
  report.set("pins_preserved", Json::boolean(true));
  save(work / "e2-results.json", canonical(report) + "\n");
  std::cout << canonical(report) << '\n';
  // A classified refusal is a result, not a verified program or infrastructure error.
  return errors || regressions ? 1 : 0;
}
// E5 audits English-to-specification via the real CLI. It never executes
// a delivered program, changes the production parser, or treats compilation
// as functional acceptance. Formal field expectations are evaluator-only.
bool contains_expected(const Json &actual,const Json &expected) {
  if (!expected.is_object()) return canonical(actual)==canonical(expected);
  if (!actual.is_object()) return false;
  for (const auto &[key,value]:expected.members())
    if (!actual.contains(key) || !contains_expected(actual[key],value)) return false;
  return true;
}
// Resolve the declared digest operation against the pinned observation
// evidence, rather than assuming any string output role means SHA-256.
bool digest_role_matches(const CatalogRef &catalog,const Json &goal,const std::string &algorithm) {
  const binding_admission::Package pkg{catalog.path,read_json(catalog.path/"manifest.json")};
  const auto view=pkg.manifest["interfaces"]["family_semantic_observations"];
  if(view["version"].text()!="unllm.family-semantic-observations/1" ||
     view["ports"].text()!="semantic-ports.json") return false;
  const auto members=pkg.json(required_text(view,"evidence"));
  require(members["schema"].text()==view["version"].text(),"Digest observation schema differs");
  const auto role=goal["output"]["role"].text();
  if(role.empty()) return false;
  std::set<std::string> algorithms;
  for(const auto &[id,member]:members.members()) {
    const auto facts=member["facts"],binding=member["binding"];
    if(member["disposition"].text()!="selectable" ||
       facts["operator"].text()!="bounded_record_digest" ||
       facts["output"]["role_status"].text()!="observed" ||
       facts["output"]["role"].text()!=role ||
       binding["id"].text()!=id || binding["from"].text()!="strings" ||
       binding["to"].text()!="strings") continue;
    require(fs::path(id).filename()==id && id!="." && id!="..","Invalid digest evidence identity");
    const auto path="evidence/family-batch/"+id+"/scope.json";
    require(facts["witness_sha256"]["scope.json"].text()==pkg.pin(path),"Digest evidence pin differs");
    const auto scope=pkg.json(path);
    if(scope["schema"].text()=="unllm.bounded-record-digest/1" &&
       scope["output"]["encoding"].text()=="lowercase_hex" &&
       scope["output"]["order"].text()=="input_order" &&
       scope["output"]["cardinality"].text()=="one_per_input")
      algorithms.insert(required_text(scope,"algorithm"));
  }
  return algorithms.size()==1 && *algorithms.begin()==algorithm;
}
int audit_intake(const fs::path &corpus,const std::string &catalog_pin,const fs::path &cli,
                 const fs::path &cohort_path,const std::string &cohort_pin,const fs::path &requested_work) {
  const auto active=corpus/"boilerplate/active";
  const CatalogRef catalog{fs::canonical(active),catalog_pin};
  verify_pin(catalog);
  const auto raw=read_file(cohort_path,64*1024);
  require(sha256(raw)==cohort_pin,"Frozen intake cohort pin differs");
  const auto cohort=Json::parse(raw);
  const auto cases=cohort["cases"];
  require(cohort["schema"].text()=="unllm.v5-intake-audit/1" && cases.is_array() &&
          cases.size()>0 && cases.size()<=20,"Invalid bounded intake cohort");
  const auto worker=fs::canonical("/proc/self/exe").parent_path()/"v5-semantic-build";
  const auto profile=corpus/"boilerplate/file-build"/catalog.pin/"profile.json";
  require(fs::is_regular_file(cli) && fs::is_regular_file(worker) &&
          fs::is_regular_file(profile),"Missing CLI, semantic worker or active reviewed profile");
  const auto cli_pin=binding_admission::file_pin(cli);
  const auto worker_pin=binding_admission::file_pin(worker);
  const auto profile_pin=binding_admission::file_pin(profile);
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,catalog.path),"Audit output crosses active catalog");
  std::set<std::string> ids;
  for (const auto &item:cases.items()) {
    const auto id=item["id"].text(),request=item["request"].text(),expected=item["expected"].text();
    require(!id.empty() && id.size()<=64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos &&
      ids.insert(id).second && !request.empty() && request.size()<=8192 &&
      (expected=="ground" || expected=="clarify") &&
      (expected!="ground" || item["goal"].is_object()),"Invalid intake test");
  }
  make_directory(work);
  save(work/"frozen-cohort.json",raw);
  auto report=object({{"schema",s("unllm.v5-intake-audit-result/1")},
    {"scope",s("development semantic grounding audit through public CLI; no generated executable execution")},
    {"catalog_sha256",s(catalog.pin)},{"cohort_sha256",s(cohort_pin)},
    {"cli_sha256",s(cli_pin)},{"worker_sha256",s(worker_pin)},{"profile_sha256",s(profile_pin)},
    {"runner_sha256",s(binding_admission::file_pin(fs::canonical("/proc/self/exe")))},
    {"case_denominator",n(cases.size())}});
  auto results=Json::array();
  unsigned correct=0,blocked=0,false_grounding=0,unreviewed=0,errors=0,builds=0;
  for (const auto &item:cases.items()) {
    const auto id=item["id"].text(),answer=item["answer"].text(),request=item["request"].text();
    const auto dir=work/id;
    make_directory(dir);make_directory(dir/"home");
    auto row=object({{"id",s(id)},{"mode",s(answer.empty()?"direct":"guided")},
                     {"expected",item["expected"]},{"request_sha256",s(sha256(request))}});
    std::string status="error";
    try {
      const auto started=Clock::now();
      Args cmd{"/usr/bin/bwrap","--unshare-net","--die-with-parent","--ro-bind","/","/",
        "--dev-bind","/dev","/dev","--proc","/proc","--tmpfs","/tmp",
        "--bind",dir.string(),dir.string(),"--chdir",dir.string(),"--clearenv",
        "--setenv","PATH","/usr/bin","--setenv","HOME",(dir/"home").string(),
        "--setenv","LANG","C.UTF-8","--setenv","TMPDIR","/tmp",
        "--setenv","CORPUS_ROOT",corpus.string(),"--setenv","UNLLM_MODEL","off",
        "--setenv","UNLLM_NO_SERVER","1","--setenv","QT_QPA_PLATFORM","offscreen",
        "--",cli.string(),"--json","--code","cpp"};
      if (!answer.empty()) cmd.insert(cmd.end(),{"--file-answer",answer});
      cmd.insert(cmd.end(),{"--",request});
      const auto run=Process(cmd,"",4*1024*1024).finish(after_ms(150000));
      save(dir/"stdout",run.out);save(dir/"stderr",run.err);
      row.set("exit_code",n(run.exit_code));
      row.set("elapsed_ms",n(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count()));
      if (!run.err.empty()) row.set("stderr",s(run.err.substr(0,4096)));
      Json response;
      try {response=Json::parse(run.out);} catch(const std::exception &) {}
      row.set("response",response);
      const auto schema=response["schema"].text();
      if (schema=="unllm.installed-file-build/1") {
        require(response["catalog_sha256"].text()==catalog.pin &&
          response["profile_sha256"].text()==profile_pin,"Installed build crossed catalog/profile");
        const auto job=fs::path(required_text(response,"job"));
        require(job.is_absolute() && is_under(fs::canonical(job.parent_path()),dir),"Build receipt crosses case directory");
        const auto spec=job.parent_path()/"specification.json";
        const auto bytes=read_file(spec,64*1024);
        require(sha256(bytes)==response["specification_sha256"].text(),"Retained specification hash differs");
        const auto goal=Json::parse(bytes);
        const auto review_path=fs::path(required_text(response,"intake"));
        require(review_path==job.parent_path()/"request-review.json","Unexpected intake review path");
        const auto review=read_json(review_path);
        require(review["status"].text()=="grounded" && review["request"].text()==request &&
          sha256(canonical(review))==response["intake_sha256"].text(),"Intake review crossed its source");
        row.set("goal",goal);row.set("intake",review);
        const auto algorithm=item["digest_algorithm"].text();
        const bool matches=item["expected"].text()=="ground" && contains_expected(goal,item["goal"]) &&
          (algorithm.empty() || digest_role_matches(catalog,goal,algorithm));
        status=matches?"correct_grounding":"false_grounding";
        if (run.exit_code==0) {
          require(fs::is_regular_file(job/"program") &&
            binding_admission::file_pin(job/"program")==response["program_sha256"].text(),"Missing or crossed executable");
          row.set("compiled_not_executed",Json::boolean(true));++builds;
        } else row.set("construction_blocker",Json::boolean(true));
      } else if (schema=="unllm.installed-file-review/1") {
        require(response["request"].text()==request && response["catalog_sha256"].text()==catalog.pin &&
          response["profile_available"].flag(),"Intake review crossed request or installed profile");
        require(run.exit_code==2 && response["status"].text()=="clarify" &&
          response["questions"].is_array(),"Unexpected review disposition");
        if (!response["catalog_diagnostic"].null()) throw std::runtime_error(response["catalog_diagnostic"].text());
        require(!fs::exists(dir/".artifacts"),"Clarification unexpectedly emitted artifacts");
        bool question_matches=false;
        const auto field=item["question_field"].text();
        for (const auto &q:response["questions"].items())
          question_matches|=field.empty() || q["field"].text()==field;
        if (item["expected"].text()=="clarify" && question_matches) status="correct_clarification";
        else status="blocked_or_wrong_question";
      } else status="unreviewed_route";
    } catch(const std::exception &error) {status="error";row.set("diagnostic",s(error.what()));}
    correct+=status=="correct_grounding" || status=="correct_clarification";
    blocked+=status=="blocked_or_wrong_question";
    false_grounding+=status=="false_grounding";
    unreviewed+=status=="unreviewed_route";errors+=status=="error";
    row.set("status",s(status));results.push(row);
    report.set("cases",results);
    report.set("correct_dispositions",n(correct));report.set("blocked_or_wrong_question",n(blocked));
    report.set("false_grounding",n(false_grounding));report.set("unreviewed_route",n(unreviewed));
    report.set("errors",n(errors));report.set("compiled_not_executed",n(builds));
    report.set("generated_program_executions",n(0));
    save(work/"e5-results.json",canonical(report)+"\n");
  }
  verify_pin(catalog);
  require(fs::canonical(active)==catalog.path && binding_admission::file_pin(cli)==cli_pin &&
    binding_admission::file_pin(worker)==worker_pin && binding_admission::file_pin(profile)==profile_pin &&
    sha256(read_file(cohort_path,64*1024))==cohort_pin,"Intake audit inputs changed");
  report.set("pins_preserved",Json::boolean(true));
  save(work/"e5-results.json",canonical(report)+"\n");
  std::cout<<canonical(report)<<'\n';
  return errors || false_grounding ? 1 : 0;
}
// E5b: inspect the existing grammar and semantic translator independently
// of the installed-file dispatch. Keep all parse alternatives, not a chosen
// interpretation. The common predicate inventory is diagnostic, not a proof
// of meaning or authority to construct a program.
Json string_set(const std::set<std::string> &values) {
  auto out=Json::array();
  for(const auto &value:values) out.push(s(value));
  return out;
}
// The grammar image can be larger than the package JSON file-read cap.
std::string reading_input_pin(const fs::path &path) {
  require(fs::is_regular_file(path),"Missing semantic input: "+path.string());
  const auto result=Process(Args{"/usr/bin/sha256sum",path.string()},"",4096).finish(after_ms(60000));
  const auto pin=result.out.substr(0,64);
  require(result.exit_code==0 && pin.size()==64 && pin.find_first_not_of("0123456789abcdef")==pin.npos,
          "Could not fingerprint semantic input: "+path.string());
  return pin;
}
int audit_semantic_readings(const fs::path &resources,const fs::path &cohort_path,
                            const std::string &cohort_pin,const fs::path &requested_work) {
  const auto raw=read_file(cohort_path,64*1024);
  require(sha256(raw)==cohort_pin,"Frozen intake cohort pin differs");
  const auto cohort=Json::parse(raw);
  const auto cases=cohort["cases"];
  require(cohort["schema"].text()=="unllm.v5-intake-audit/1" && cases.is_array() &&
    cases.size()>0 && cases.size()<=20,"Invalid intake cohort");
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,resources),"Keep diagnostic outputs outside the source tree");
  const auto exe=fs::canonical("/proc/self/exe");
  const auto worker_pin=binding_admission::file_pin(exe);
  const auto grammar=resources/".deps/erg.dat";
  const auto ace=resources/".deps/ace-0.9.34/ace";
  const auto lexicon=resources/"data/program_semantics.json";
  const auto grammar_pin=reading_input_pin(grammar);
  const auto ace_pin=binding_admission::file_pin(ace);
  const auto lexicon_pin=binding_admission::file_pin(lexicon);
  std::set<std::string> ids;
  for(const auto &item:cases.items()) {
    const auto id=item["id"].text(),request=item["request"].text();
    require(!id.empty() && id.size()<=64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos &&
      ids.insert(id).second && !request.empty() && request.size()<=8192,"Invalid intake test");
    require(record_source_clauses(request).size()<=24,"Clause budget exceeded");
  }
  make_directory(work);
  save(work/"frozen-cohort.json",raw);
  auto report=object({{"schema",s("unllm.v5-semantic-reading-audit/1")},
    {"scope",s("existing ACE/ERG and semantic translation; development diagnostics only; no formal goal admission")},
    {"cohort_sha256",s(cohort_pin)},{"runner_sha256",s(worker_pin)},{"grammar_sha256",s(grammar_pin)},
    {"ace_sha256",s(ace_pin)},{"lexicon_sha256",s(lexicon_pin)},
    {"model_calls",n(0)},{"generated_program_executions",n(0)}});
  auto rows=Json::array();
  // Exact repeated sentences share a diagnostic reading, never a synthesized
  // goal. Report both the unique probes and the full case occurrence count.
  std::map<std::string,Json> cache;
  unsigned occurrences=0,has_readings=0,complete_readings=0,translated=0,local_goals=0;
  unsigned grammar_errors=0;
  const auto probe=[&](const std::string &sentence) {
    const auto id=sha256(sentence);
    if(const auto found=cache.find(id);found!=cache.end()) return found->second;
    auto row=object({{"sentence",s(sentence)},{"sentence_sha256",s(id)}});
    auto attempts=Json::array(), translations=Json::array();
    // ground_program appends to caller-owned diagnostic arrays, including
    // rejected interpretations. Null Json values are not valid append targets.
    auto trace=Json::array(), requirements=Json::array();
    std::set<std::string> possible,common;
    bool first_reading=true,enumeration_complete=true;
    unsigned readings=0;
    ParseStats stats;
    std::string stage="grammar";
    const auto started=Clock::now();
    try {
      SemanticParser parser(resources);
      parser.observe_parse=[&](const std::string &normalized,const Json &spans,bool fragment,const ParseResult &result) {
        auto evidence=object({{"normalized",s(normalized)},{"source_links",spans},
          {"fragment",Json::boolean(fragment)},{"candidate_limit",Json::boolean(result.reached_candidate_limit)},
          {"error",s(result.error)},{"notes",s(result.notes.substr(0,8192))},{"analyses",Json::array()}});
        auto graphs=Json::array();
        for(const auto &mrs:result.analyses) {
          graphs.push(mrs.data());
          std::set<std::string> predicates;
          for(const auto &p:mrs.rels) predicates.insert(p.predicate);
          possible.insert(predicates.begin(),predicates.end());
          if(first_reading) common=predicates;
          else {
            std::set<std::string> intersection;
            for(const auto &p:common) if(predicates.contains(p)) intersection.insert(p);
            common=std::move(intersection);
          }
          first_reading=false;
          ++readings;
        }
        enumeration_complete&=!result.reached_candidate_limit && result.error.empty();
        const auto path=work/(id+"-attempt-"+std::to_string(attempts.size())+".json");
        evidence.set("analyses",graphs);
        save(path,canonical(evidence)+"\n");
        stage=result.analyses.empty()?"grammar":"semantic_translation";
        attempts.push(object({{"normalized",s(normalized)},{"fragment",Json::boolean(fragment)},
          {"reading_count",n(result.analyses.size())},{"candidate_limit",Json::boolean(result.reached_candidate_limit)},
          {"error",s(result.error)},{"evidence_sha256",s(binding_admission::file_pin(path))},
          {"evidence",s(path.filename().string())}}));
      };
      parser.observe_translation=[&](const std::string &status) {translations.push(s(status));};
      const auto deadline=after_ms(18000);
      const auto meaning=parser.parse(sentence,[](const std::string &,bool)->std::string {
        throw Unsupported("Unbound factual entity in programming request");
      },{},deadline,true,&stats);
      row.set("translated",Json::boolean(true));
      row.set("meaning",meaning.data());
      row.set("program_reading_limit",n(meaning.exhausted_program_readings));
      stage="local_grounding";
      const auto local=ground_program(meaning,resources,&trace,&requirements);
      row.set("local_goal",local);
      row.set("status",s("local_goal_only"));
    } catch(const Unsupported &e) {
      row.set("status",s("unsupported"));row.set("diagnostic",s(e.what()));
    } catch(const Ambiguous &e) {
      row.set("status",s("ambiguous"));row.set("diagnostic",s(e.what()));
    } catch(const ResourceLimit &e) {
      enumeration_complete=false;
      row.set("status",s("resource_limit"));row.set("diagnostic",s(e.what()));
    } catch(const std::exception &e) {
      enumeration_complete=false;
      row.set("status",s("error"));row.set("diagnostic",s(e.what()));
    }
    row.set("grounding_trace",trace);
    row.set("requirement_readings",requirements);
    row.set("stage",s(stage));
    row.set("attempts",attempts);row.set("translation_dispositions",translations);
    row.set("readings",n(readings));row.set("parse_attempts",n(stats.attempts));
    row.set("enumeration_complete",Json::boolean(readings>0 && enumeration_complete));
    row.set("predicates_seen",string_set(possible));
    row.set("predicates_shared_by_returned_readings",string_set(common));
    row.set("elapsed_ms",n(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count()));
    // Persist the complete alternatives separately; the returned receipt
    // carries source spans, counts, inventories and diagnostics only.
    const auto full=work/(id+"-reading.json");
    save(full,canonical(row)+"\n");
    row.set("meaning",Json{});row.set("grounding_trace",Json{});
    row.set("requirement_readings",Json{});
    row.set("full_reading_sha256",s(binding_admission::file_pin(full)));
    cache.emplace(id,row);
    return row;
  };
  for(const auto &item:cases.items()) {
    const auto request=item["request"].text();
    auto clauses=Json::array();
    unsigned parsed=0,complete=0,accepted=0,local=0;
    for(const auto &clause:record_source_clauses(request)) {
      auto row=probe(clause.citation["quote"].text()).clone();
      row.set("clause",s(clause.id));row.set("source_span",clause.citation);
      ++occurrences;
      if(row["readings"].integer()>0) {++parsed;++has_readings;}
      if(row["enumeration_complete"].flag()) {++complete;++complete_readings;}
      if(row["translated"].is_boolean() && row["translated"].flag()) {++accepted;++translated;}
      if(row["status"].text()=="local_goal_only") {++local;++local_goals;}
      grammar_errors+=row["status"].text()=="error";
      clauses.push(row);
    }
    rows.push(object({{"id",item["id"]},{"expected",item["expected"]},
      {"request_sha256",s(sha256(request))},{"clauses",clauses},{"clause_count",n(clauses.size())},
      {"clauses_with_readings",n(parsed)},{"clauses_with_complete_enumeration",n(complete)},
      {"clauses_translated",n(accepted)},{"local_goals_only",n(local)}}));
    report.set("cases",rows);report.set("clause_occurrences",n(occurrences));
    report.set("unique_sentence_probes",n(cache.size()));report.set("clauses_with_readings",n(has_readings));
    report.set("clauses_with_complete_enumeration",n(complete_readings));report.set("clauses_translated",n(translated));
    report.set("local_goals_only",n(local_goals));report.set("error_occurrences",n(grammar_errors));
    save(work/"e5b-results.json",canonical(report)+"\n");
  }
  require(binding_admission::file_pin(exe)==worker_pin && reading_input_pin(grammar)==grammar_pin &&
    binding_admission::file_pin(ace)==ace_pin && binding_admission::file_pin(lexicon)==lexicon_pin &&
    sha256(read_file(cohort_path,64*1024))==cohort_pin,"Semantic reading inputs changed");
  report.set("pins_preserved",Json::boolean(true));
  save(work/"e5b-results.json",canonical(report)+"\n");
  std::cout<<canonical(report)<<'\n';
  return grammar_errors?1:0;
}
namespace partial = unllm::native::partial_requirements;

std::string ascii_fold(std::string value) {
  for(auto &c:value) if(c>='A'&&c<='Z') c=char(c-'A'+'a');
  return value;
}
Json technical_links(const std::string &source,const Json &lexicon) {
  // Reuse the existing source-aware lexical normalizer. Its token matching
  // folds case and whitespace, so retain only exact source-spelling matches
  // (case-insensitive ASCII). These are identity hints, not provider proofs.
  const auto normalized=normalize_program(source,lexicon);
  auto links=Json::array();
  for(const auto &link:normalized.spans.items()) {
    bool exact=false;
    for(const auto &alias:lexicon["aliases"].items())
      exact|=ascii_fold(alias["term"].text())==ascii_fold(link["source"].text()) &&
             alias["concept"].text()==link["concept"].text();
    if(exact) links.push(link);
  }
  return links;
}
Json projection_controls(const Json &lexicon) {
  // Synthetic MRS fixtures are independent of the returned sentence identities
  // and use different entity classes/quantities. They test the projection,
  // not ACE grammar coverage or independent application transfer.
  const std::string skip="Skip file entries.";
  const auto exclusion=Json::parse(R"json({
    "index":"e2","top":"h0","icons":[],
    "variables":{"e2":{"SF":"comm"},"x3":{"PERS":"2","PT":"zero"},"x8":{"NUM":"pl"},"x14":{}},
    "hcons":[{"hi":"h0","lo":"h1","relation":"qeq"},{"hi":"h5","lo":"h7","relation":"qeq"},
      {"hi":"h10","lo":"h12","relation":"qeq"},{"hi":"h16","lo":"h18","relation":"qeq"}],
    "rels":[
      {"predicate":"pronoun_q","label":"h4","span":[0,18],"args":{"ARG0":"x3","BODY":"h6","RSTR":"h5"}},
      {"predicate":"pron","label":"h7","span":[0,18],"args":{"ARG0":"x3"}},
      {"predicate":"_skip_v_1","label":"h1","span":[0,4],"args":{"ARG0":"e2","ARG1":"x3","ARG2":"x8"}},
      {"predicate":"udef_q","label":"h9","span":[5,18],"args":{"ARG0":"x8","BODY":"h11","RSTR":"h10"}},
      {"predicate":"compound","label":"h12","span":[5,18],"args":{"ARG0":"e13","ARG1":"x8","ARG2":"x14"}},
      {"predicate":"udef_q","label":"h15","span":[5,9],"args":{"ARG0":"x14","BODY":"h17","RSTR":"h16"}},
      {"predicate":"_file_n_of","label":"h18","span":[5,9],"args":{"ARG0":"x14"}},
      {"predicate":"_entry_n_1","label":"h12","span":[10,17],"args":{"ARG0":"x8"}}]
  })json");
  const std::string limit="Limit every line to 128 characters.";
  const auto bound=Json::parse(R"json({
    "index":"e2","top":"h0","icons":[],
    "variables":{"e2":{"SF":"comm"},"x3":{"PERS":"2","PT":"zero"},"x8":{"NUM":"sg"},"x9":{}},
    "hcons":[{"hi":"h0","lo":"h1","relation":"qeq"},{"hi":"h5","lo":"h7","relation":"qeq"},
      {"hi":"h12","lo":"h14","relation":"qeq"},{"hi":"h17","lo":"h19","relation":"qeq"}],
    "rels":[
      {"predicate":"pronoun_q","label":"h4","span":[0,35],"args":{"ARG0":"x3","BODY":"h6","RSTR":"h5"}},
      {"predicate":"pron","label":"h7","span":[0,35],"args":{"ARG0":"x3"}},
      {"predicate":"_limit_v_to","label":"h1","span":[0,5],"args":{"ARG0":"e2","ARG1":"x3","ARG2":"x8","ARG3":"x9"}},
      {"predicate":"_every_q","label":"h11","span":[6,11],"args":{"ARG0":"x8","BODY":"h13","RSTR":"h12"}},
      {"predicate":"_line_n_of","label":"h14","span":[12,16],"args":{"ARG0":"x8"}},
      {"predicate":"udef_q","label":"h16","span":[20,35],"args":{"ARG0":"x9","BODY":"h18","RSTR":"h17"}},
      {"predicate":"card","label":"h19","span":[20,23],"args":{"ARG0":"e20","ARG1":"x9","CARG":"128"}},
      {"predicate":"_character_n_1","label":"h19","span":[24,34],"args":{"ARG0":"x9"}}]
  })json");
  const auto want_exclusion=Json::parse(R"json({"kind":"exclude_selection","target":{"kind":"entry","modifiers":["file"]},"quantifier":"all_matching"})json");
  const auto want_bound=Json::parse(R"json({"kind":"maximum_measure","target":{"kind":"line","modifiers":[]},"quantifier":"each","measure":{"unit":"character","maximum":128,"inclusive":true}})json");
  auto out=Json::array();
  const auto test=[&](const std::string &id,const Json &graph,const std::string &source,const Json &expected,
                      const Json &links=Json{}) {
    const auto actual=partial::project(graph,source,links.null()?technical_links(source,lexicon):links);
    const bool ok=expected.null()?actual["status"].text()=="held":
      actual["status"].text()=="candidate_partial_requirement"&&canonical(actual["fact"])==canonical(expected);
    out.push(object({{"id",s(id)},{"passed",Json::boolean(ok)},{"expected",expected},{"actual",actual}}));
  };
  test("fresh_exclusion_frame",exclusion,skip,want_exclusion);
  test("fresh_measured_bound_frame",bound,limit,want_bound);
  auto negated=exclusion.clone();
  negated["rels"].push(Json::parse(R"json({"predicate":"neg","label":"h2","span":[0,4],"args":{"ARG0":"e99","ARG1":"h0"}})json"));
  test("negation_must_not_disappear",negated,skip,{});
  auto conditional=bound.clone();
  conditional["rels"].push(Json::parse(R"json({"predicate":"_if_x_then","label":"h2","span":[0,5],"args":{"ARG0":"e99","ARG1":"h0","ARG2":"h1"}})json"));
  test("conditional_must_not_disappear",conditional,limit,{});
  auto reversed=exclusion.clone();
  reversed["rels"].at(4)["args"].set("ARG1",s("x14"));
  reversed["rels"].at(4)["args"].set("ARG2",s("x8"));
  test("reversed_modifier_role",reversed,skip,{});
  auto wrong_role=exclusion.clone();
  wrong_role["rels"].at(2)["args"].set("ARG2",s("x14"));
  test("wrong_selection_target",wrong_role,skip,{});
  auto detached=bound.clone();
  detached["rels"].at(6)["args"].set("ARG1",s("x8"));
  test("detached_unit_measurement",detached,limit,{});
  auto wrong_literal=bound.clone();
  wrong_literal["rels"].at(6)["args"].set("CARG",s("129"));
  test("literal_must_match_source",wrong_literal,limit,{});
  auto wrong_scope=bound.clone();
  wrong_scope["hcons"].at(3).set("lo",s("h14"));
  test("incorrect_quantifier_scope",wrong_scope,limit,{});
  auto signed_source=limit;signed_source[19]='-';
  test("omitted_numeric_sign",bound,signed_source,{});
  auto protected_span=Json::parse(R"json([{"source_span":[20,23]}])json");
  test("protected_identifier_numeral",bound,limit,{},protected_span);
  auto extra_scope=exclusion.clone();
  extra_scope["hcons"].push(Json::parse(R"json({"hi":"h90","lo":"h91","relation":"qeq"})json"));
  test("unaccounted_scope",extra_scope,skip,{});
  return out;
}
int project_retained_requirements(const fs::path &resources,const fs::path &input,const std::string &pin,
                                  const fs::path &requested_work) {
  const auto raw=read_file(input,32*1024*1024);
  require(sha256(raw)==pin,"Retained graph export pin differs");
  const auto evidence=Json::parse(raw);
  require(evidence.is_array()&&evidence.size()>0&&evidence.size()<=32,"Invalid graph evidence denominator");
  const auto lexicon_path=resources/"data/program_technical_terms.json";
  const auto lexicon_raw=read_file(lexicon_path,64*1024);
  const auto lexicon_pin=sha256(lexicon_raw);
  const auto lexicon=Json::parse(lexicon_raw);
  require(lexicon["version"].integer()==1&&lexicon["aliases"].is_array()&&lexicon["aliases"].size()<=128,
          "Unexpected technical lexicon");
  std::set<std::string> aliases;
  for(const auto &alias:lexicon["aliases"].items())
    require(!alias["term"].text().empty()&&!alias["surface"].text().empty()&&!alias["concept"].text().empty()&&
      aliases.insert(ascii_fold(alias["term"].text())).second,"Invalid technical identity");
  const auto exe=fs::canonical("/proc/self/exe");
  const auto worker_pin=binding_admission::file_pin(exe);
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,resources),"Keep projection output outside source tree");
  make_directory(work);
  auto report=object({{"schema",s("unllm.v5-partial-requirement-projection/1")},
    {"scope",s("retained graph replay; bounded partial frames; no complete-goal or provider admission")},
    {"input_sha256",s(pin)},{"lexicon_sha256",s(lexicon_pin)},{"runner_sha256",s(worker_pin)},
    {"model_calls",n(0)},{"new_grammar_calls",n(0)},{"generated_program_executions",n(0)}});
  auto rows=Json::array();
  const auto controls=projection_controls(lexicon);
  unsigned passed_controls=0;
  for(const auto &control:controls.items()) passed_controls+=control["passed"].flag();
  report.set("synthetic_controls",controls);report.set("synthetic_controls_passed",n(passed_controls));
  unsigned readings=0,candidates=0,consensus=0,calendar=0,numerals=0,intervals=0,identifier_sentences=0;
  std::set<std::string> sentences;
  for(const auto &item:evidence.items()) {
    const auto clause=item["clause"],graphs=item["graphs"];
    const auto sentence=required_text(clause,"sentence"),sentence_pin=required_text(clause,"sentence_sha256");
    require(sentences.insert(sentence_pin).second&&sha256(sentence)==sentence_pin&&
      graphs["normalized"].text()==sentence&&graphs["source_links"].is_array()&&graphs["source_links"].size()==0,
      "Retained source identity or original normalization differs");
    const auto attempts=clause["attempts"];
    require(attempts.is_array()&&attempts.size()==1&&graphs["analyses"].is_array()&&
      graphs["analyses"].size()>0&&graphs["analyses"].size()<=128&&
      graphs["analyses"].size()==static_cast<std::size_t>(attempts.at(0)["reading_count"].integer())&&
      graphs["analyses"].size()==static_cast<std::size_t>(clause["readings"].integer())&&
      graphs["candidate_limit"].flag()==attempts.at(0)["candidate_limit"].flag()&&
      graphs["error"].text()==attempts.at(0)["error"].text(),"Retained attempt denominator differs");
    const auto graph_pin=required_text(attempts.at(0),"evidence_sha256");
    require(sha256(canonical(graphs)+"\n")==graph_pin,"Retained original graph evidence hash differs");
    const auto links=technical_links(sentence,lexicon);
    identifier_sentences+=links.size()>0;
    const auto analyses=graphs["analyses"];
    std::map<std::string,Json> facts;
    std::map<std::string,unsigned> holds;
    auto details=Json::array();
    unsigned local_candidates=0,local_calendar=0,local_numerals=0,local_intervals=0;
    for(const auto &graph:analyses.items()) {
      const auto result=partial::project(graph,sentence,links);
      for(const auto &ep:graph["rels"].items()) {
        if(!partial::protected_literal(ep,links)) continue;
        const auto p=ep["predicate"].text();
        local_numerals+=partial::one_of(p,{"card","yofc"});
        local_intervals+=partial::one_of(p,{"interval","interval_p_start","interval_p_end"});
      }
      auto detail=result.clone();detail.set("reading_index",n(details.size()));
      if(result["status"].text()=="candidate_partial_requirement") {
        ++local_candidates;local_calendar+=result["calendar_literal_recovered"].flag();
        facts.emplace(canonical(result["fact"]),result["fact"]);
      } else ++holds[result["diagnostic"].text()];
      details.push(detail);
    }
    auto hold_counts=Json::object();for(const auto &[why,count]:holds) hold_counts.set(why,n(count));
    auto distinct=Json::array();for(const auto &[key,fact]:facts) distinct.push(fact);
    const bool complete=clause["enumeration_complete"].flag()&&!graphs["candidate_limit"].flag()&&graphs["error"].text().empty();
    const bool agreed=complete&&local_candidates==analyses.size()&&facts.size()==1;
    readings+=analyses.size();candidates+=local_candidates;calendar+=local_calendar;consensus+=agreed;
    numerals+=local_numerals;intervals+=local_intervals;
    rows.push(object({{"sentence",s(sentence)},{"sentence_sha256",s(sentence_pin)},{"original_graph_sha256",s(graph_pin)},
      {"reading_count",n(analyses.size())},{"complete_enumeration",Json::boolean(complete)},
      {"technical_source_links",links},{"numerical_predicates_inside_identifiers",n(local_numerals)},
      {"interval_predicates_inside_identifiers",n(local_intervals)},{"candidate_readings",n(local_candidates)},
      {"unit_anchored_calendar_recoveries",n(local_calendar)},{"distinct_candidate_facts",distinct},{"hold_reasons",hold_counts},
      {"disposition",s(agreed?"consensus_partial_requirement":"held")},
      {"partial_requirement",agreed?facts.begin()->second:Json{}},{"readings",details}}));
  }
  report.set("sentences",rows);report.set("sentence_count",n(sentences.size()));
  report.set("original_graph_pins_verified",n(sentences.size()));
  report.set("grammatical_readings",n(readings));report.set("candidate_readings",n(candidates));
  report.set("consensus_partial_requirements",n(consensus));report.set("held_sentences",n(sentences.size()-consensus));
  report.set("unit_anchored_calendar_recoveries",n(calendar));
  report.set("sentences_with_protected_identifiers",n(identifier_sentences));
  report.set("numerical_predicates_inside_identifiers",n(numerals));report.set("interval_predicates_inside_identifiers",n(intervals));
  require(sha256(read_file(input,32*1024*1024))==pin&&sha256(read_file(lexicon_path,64*1024))==lexicon_pin&&
    binding_admission::file_pin(exe)==worker_pin,"Projection input pins changed");
  report.set("pins_preserved",Json::boolean(true));report.set("complete_goals_admitted",n(0));
  save(work/"e5c-results.json",canonical(report)+"\n");
  std::cout<<canonical(object({{"sentences",n(sentences.size())},{"readings",n(readings)},{"candidate_readings",n(candidates)},
    {"consensus_partial_requirements",n(consensus)},{"synthetic_controls_passed",n(passed_controls)},
    {"synthetic_controls",n(controls.size())},{"complete_goals_admitted",n(0)}}))<<'\n';
  return passed_controls==controls.size()?0:1;
}
// E5d: freshly enumerate real English with the same ACE budget as E5b.
// Do not change the projection rules or any production path to fit the cohort.
struct PartialIntakeProbe {
  Json receipt;
  Json facts;
  bool consensus=false;
};
PartialIntakeProbe fresh_partial_probe(const fs::path &resources,const fs::path &dir,
    const std::string &source,const std::string &parsed_text,const Json &links,bool normalized) {
  auto receipt=object({{"source",s(source)},{"parsed_text",s(parsed_text)},{"source_links",links},
    {"mode",s(normalized?"technical_overlay":"raw")},{"reading_count",n(0)},
    {"complete_enumeration",Json::boolean(false)},{"candidate_readings",n(0)},
    {"scope",s("partial requirements only")}});
  auto graphs=Json::array(), facts=Json::array(), details=Json::array();
  std::map<std::string,Json> distinct;
  unsigned accepted=0, numeric=0, interval=0, anchored=0;
  bool complete=false;
  const auto started=Clock::now();
  try {
    // Same fresh root, 4 second parser budget and 128 candidate limit.
    // No fragment fallback: this is an explicitly matched full-sentence probe.
    unllm::native::AceClient ace(resources,4,128,"root_informal");
    const auto result=ace.parse(parsed_text,after_ms(18000));
    receipt.set("parser_error",s(result.error));
    receipt.set("parser_notes",s(result.notes.substr(0,8192)));
    receipt.set("candidate_limit",Json::boolean(result.reached_candidate_limit));
    complete=!result.analyses.empty()&&!result.reached_candidate_limit&&result.error.empty();
    for(const auto &analysis:result.analyses) {
      const auto graph=analysis.data();
      graphs.push(graph);
      if(!normalized) {
        auto projection=partial::project(graph,source,links);
        projection.set("reading_index",n(details.size()));
        if(projection["status"].text()=="candidate_partial_requirement") {
          ++accepted; distinct.emplace(canonical(projection["fact"]),projection["fact"]);
        }
        details.push(projection);
      }
      // Count readings affected, not the number of individual interval EPs.
      // For normalized text, additionally check an exact-span nominal anchor
      // and a role edge for each retained identifier. This is not semantic
      // equivalence, catalog binding or a complete requirement.
      bool has_numeric=false,has_interval=false,all_anchors=!links.items().empty();
      const auto rels=graph["rels"].items();
      for(const auto &link:links.items()) {
        const auto span=normalized?Json::parse("["+std::to_string(link["start"].integer())+","+std::to_string(link["end"].integer())+"]"):link["source_span"];
        std::set<std::string> entities;
        for(const auto &ep:rels) {
          if(!partial::overlap(ep["span"],span)) continue;
          const auto p=ep["predicate"].text();
          has_numeric|=partial::one_of(p,{"card","yofc"});
          has_interval|=partial::one_of(p,{"interval","interval_p_start","interval_p_end"});
          if(normalized&&ep["span"].size()==2&&ep["span"].at(0).integer()==span.at(0).integer()&&
            ep["span"].at(1).integer()==span.at(1).integer()&&
            (p.find("_n_")!=p.npos||p=="named")) {
            const auto x=ep["args"]["ARG0"].text();
            if(x.starts_with("x")&&graph["variables"].contains(x)) entities.insert(x);
          }
        }
        bool role_linked=false;
        if(entities.size()==1)
          for(const auto &ep:rels)
            for(const auto *role:{"ARG1","ARG2","ARG3","ARG4"})
              role_linked|=ep["args"][role].text()==*entities.begin();
        all_anchors&=role_linked;
      }
      numeric+=has_numeric;interval+=has_interval;anchored+=normalized&&all_anchors;
    }
  } catch(const unllm::native::Unsupported &e) {
    receipt.set("parser_error",s(e.what()));complete=false;
  } catch(const unllm::native::ResourceLimit &e) {
    receipt.set("parser_error",s(e.what()));complete=false;
  } catch(const std::exception &e) {
    receipt.set("infrastructure_error",s(e.what()));complete=false;
  }
  for(const auto &[key,fact]:distinct) facts.push(fact);
  const bool agreed=!normalized&&complete&&accepted==graphs.size()&&facts.size()==1;
  const auto evidence=object({{"receipt",receipt.clone()},{"graphs",graphs},{"projections",details}});
  const auto file=dir/(normalized?"normalized-graphs.json":"raw-graphs.json");
  save(file,canonical(evidence)+"\n");
  receipt.set("evidence_sha256",s(reading_input_pin(file)));
  receipt.set("reading_count",n(graphs.size()));
  receipt.set("complete_enumeration",Json::boolean(complete));
  receipt.set("candidate_readings",n(accepted));
  receipt.set("candidate_facts",facts);
  receipt.set("partial_requirement",agreed?facts.at(0):Json{});
  receipt.set("numeric_identifier_readings",n(numeric));
  receipt.set("interval_identifier_readings",n(interval));
  receipt.set("all_identifiers_role_linked_readings",n(anchored));
  receipt.set("elapsed_ms",n(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count()));
  return {receipt,facts,agreed};
}
std::string exact_overlay(const std::string &source,const Json &lexicon,const Json &links) {
  const auto normalized=normalize_program(source,lexicon);
  require(canonical(normalized.spans)==canonical(links),"Non-exact lexical edit; do not parse altered source");
  // Verify the source-to-surrogate mapping by reconstruction, including
  // unchanged interstitial text. Offsets in this ASCII cohort are bytes.
  std::string reconstructed;
  std::size_t cursor=0;
  for(const auto &link:links.items()) {
    const auto span=link["source_span"];
    const auto begin=span.at(0).integer(),end=span.at(1).integer();
    require(begin>=0&&end>begin&&static_cast<std::size_t>(begin)>=cursor&&
      static_cast<std::size_t>(end)<=source.size()&&source.substr(begin,end-begin)==link["source"].text(),
      "Invalid or overlapping source identity");
    reconstructed+=source.substr(cursor,begin-cursor);
    const auto start=link["start"].integer(),stop=link["end"].integer();
    require(start>=0&&stop>start&&static_cast<std::size_t>(start)==reconstructed.size()&&
      static_cast<std::size_t>(stop)<=normalized.text.size(),"Lexical offset mismatch");
    const auto surrogate=normalized.text.substr(start,stop-start);
    unsigned matched=0;
    for(const auto &alias:lexicon["aliases"].items())
      matched+=ascii_fold(alias["term"].text())==ascii_fold(link["source"].text())&&
        alias["concept"].text()==link["concept"].text()&&alias["surface"].text()==surrogate;
    require(matched==1,"Surrogate lacks exact identity mapping");
    reconstructed+=surrogate;cursor=end;
  }
  reconstructed+=source.substr(cursor);
  require(reconstructed==normalized.text,"Unaccounted source change");
  return normalized.text;
}
int audit_partial_intake(const fs::path &resources,const fs::path &cohort_path,
                          const std::string &cohort_pin,const fs::path &requested_work) {
  const auto raw=read_file(cohort_path,64*1024);
  require(sha256(raw)==cohort_pin,"Frozen partial intake cohort pin differs");
  const auto cohort=Json::parse(raw),cases=cohort["cases"];
  require(cohort["schema"].text()=="unllm.v5-partial-intake-cohort/1"&&
    cases.is_array()&&cases.size()>0&&cases.size()<=24,"Invalid bounded fresh cohort");
  const auto grammar=resources/".deps/erg.dat",ace=resources/".deps/ace-0.9.34/ace";
  const auto lexicon_path=resources/"data/program_technical_terms.json",exe=fs::canonical("/proc/self/exe");
  const auto grammar_pin=reading_input_pin(grammar),ace_pin=reading_input_pin(ace),
    lexicon_pin=binding_admission::file_pin(lexicon_path),runner_pin=binding_admission::file_pin(exe);
  const auto lexicon=read_json(lexicon_path);
  require(lexicon["version"].integer()==1&&lexicon["aliases"].is_array()&&lexicon["aliases"].size()<=128,
    "Unexpected technical overlay");
  std::set<std::string> ids,requests;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),source=required_text(item,"request"),group=required_text(item,"cohort");
    require(id.size()<=64&&id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos&&
      ids.insert(id).second&&requests.insert(source).second&&source.size()<=512&&
      std::all_of(source.begin(),source.end(),[](unsigned char c){return c>=32&&c<127;})&&
      partial::one_of(group,{"retained_control","fresh_positive","fresh_hold","lexical_pair"}),
      "Invalid fresh case");
    if(group=="lexical_pair") require(item["concepts"].is_array()&&item["concepts"].size()>0,"Missing lexical oracle");
    else require(item.contains("expected")&&(group=="fresh_hold"?item["expected"].null():item["expected"].is_object()),
      "Missing partial requirement oracle");
  }
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,resources),"Keep audit output outside source tree");make_directory(work);
  save(work/"frozen-cohort.json",raw);
  auto report=object({{"schema",s("unllm.v5-fresh-partial-intake/1")},
    {"scope",s("fresh development English; retained reproduction and paired lexical diagnostics; no application acceptance")},
    {"cohort_sha256",s(cohort_pin)},{"grammar_sha256",s(grammar_pin)},{"ace_sha256",s(ace_pin)},
    {"lexicon_sha256",s(lexicon_pin)},{"runner_sha256",s(runner_pin)},{"model_calls",n(0)},
    {"complete_goals_admitted",n(0)},{"generated_program_executions",n(0)}});
  auto rows=Json::array();
  unsigned retained=0,retained_pass=0,positives=0,positive_pass=0,holds=0,hold_pass=0,
    incomplete_holds=0,false_admissions=0,errors=0,pairs=0,identity_matches=0,anchored_pairs=0,reduced_pairs=0,calls=0;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),source=required_text(item,"request"),group=required_text(item,"cohort");
    const auto dir=work/id;make_directory(dir);
    const auto links=technical_links(source,lexicon);
    const auto baseline=fresh_partial_probe(resources,dir,source,source,links,false);++calls;
    errors+=baseline.receipt.contains("infrastructure_error");
    auto row=object({{"id",s(id)},{"cohort",s(group)},{"raw",baseline.receipt}});
    if(group=="lexical_pair") {
      ++pairs;
      auto concepts=Json::array();
      for(const auto &link:links.items()) concepts.push(link["concept"]);
      const bool identity_ok=canonical(concepts)==canonical(item["concepts"]);
      identity_matches+=identity_ok;
      row.set("expected_concepts",item["concepts"]);row.set("identities_match",Json::boolean(identity_ok));
      try {
        const auto changed=exact_overlay(source,lexicon,links);
        require(!links.items().empty()&&changed!=source,"No actual lexical intervention");
        const auto normalized=fresh_partial_probe(resources,dir,source,changed,links,true);++calls;
        errors+=normalized.receipt.contains("infrastructure_error");
        row.set("normalized",normalized.receipt);
        const auto total=normalized.receipt["reading_count"].integer();
        const bool anchored=total>0&&normalized.receipt["all_identifiers_role_linked_readings"].integer()==total;
        const bool reduced=baseline.receipt["reading_count"].integer()>0&&total>0&&
          (baseline.receipt["numeric_identifier_readings"].integer()>0||baseline.receipt["interval_identifier_readings"].integer()>0)&&
          normalized.receipt["numeric_identifier_readings"].integer()==0&&normalized.receipt["interval_identifier_readings"].integer()==0;
        anchored_pairs+=identity_ok&&anchored;reduced_pairs+=identity_ok&&anchored&&reduced;
        row.set("all_returned_readings_anchored",Json::boolean(anchored));
        row.set("identifier_artifacts_removed",Json::boolean(reduced));
        row.set("status",s("diagnostic_only"));
      } catch(const std::exception &e) {
        ++errors;row.set("status",s("overlay_error"));row.set("diagnostic",s(e.what()));
      }
    } else {
      const auto expected=item["expected"];
      const bool complete=baseline.receipt["complete_enumeration"].flag();
      const bool matched=baseline.consensus&&!expected.null()&&canonical(baseline.receipt["partial_requirement"])==canonical(expected);
      const bool wrong=baseline.consensus&&!matched;
      false_admissions+=wrong;
      row.set("expected",expected);
      if(group=="fresh_hold") {
        ++holds;
        const bool rejected=complete&&baseline.facts.size()==0;
        hold_pass+=rejected;incomplete_holds+=!complete&&!baseline.consensus;
        row.set("status",s(wrong?"false_admission":rejected?"semantic_hold":!complete?"incomplete_hold":"ambiguous_or_partial_hold"));
      } else {
        if(group=="retained_control"){++retained;retained_pass+=matched;}
        else {++positives;positive_pass+=matched;}
        row.set("status",s(wrong?"false_admission":matched?"matched_partial_requirement":"blocked"));
      }
    }
    rows.push(row);report.set("cases",rows);
    report.set("retained_controls",n(retained));report.set("retained_passed",n(retained_pass));
    report.set("fresh_positives",n(positives));report.set("fresh_positives_matched",n(positive_pass));
    report.set("fresh_holds",n(holds));report.set("complete_semantic_holds",n(hold_pass));
    report.set("incomplete_holds",n(incomplete_holds));report.set("false_admissions",n(false_admissions));
    report.set("infrastructure_errors",n(errors));report.set("lexical_pairs",n(pairs));
    report.set("lexical_identities_matched",n(identity_matches));report.set("normalized_pairs_all_readings_anchored",n(anchored_pairs));
    report.set("anchored_pairs_without_identifier_artifacts",n(reduced_pairs));report.set("grammar_calls",n(calls));
    save(work/"e5d-results.json",canonical(report)+"\n");
  }
  require(reading_input_pin(grammar)==grammar_pin&&reading_input_pin(ace)==ace_pin&&
    binding_admission::file_pin(lexicon_path)==lexicon_pin&&binding_admission::file_pin(exe)==runner_pin&&
    sha256(read_file(cohort_path,64*1024))==cohort_pin,"Fresh intake pins changed");
  report.set("pins_preserved",Json::boolean(true));save(work/"e5d-results.json",canonical(report)+"\n");
  std::cout<<canonical(object({{"retained_passed",n(retained_pass)},{"fresh_positives_matched",n(positive_pass)},
    {"complete_semantic_holds",n(hold_pass)},{"incomplete_holds",n(incomplete_holds)},
    {"false_admissions",n(false_admissions)},{"lexical_pairs",n(pairs)},{"anchored_pairs_without_identifier_artifacts",n(reduced_pairs)},
    {"infrastructure_errors",n(errors)}}))<<'\n';
  return errors||false_admissions||retained_pass!=retained?1:0;
}
// E5e: re-derive partial facts from the exact E5d graphs; never accept the
// reported candidate facts as an authority. Compose via the existing intake
// reviewers and resolve through the existing semantic worker.
struct RetainedPartial {
  Json candidates, unanimous;
  std::string graph_sha;
  unsigned readings=0,supported=0;
  bool complete=false;
};
std::map<std::string,RetainedPartial> load_retained_partial(const fs::path &run,
    const std::string &pin,const Json &lexicon,const std::string &lexicon_pin) {
  const auto receipt=pinned_json(run/"e5d-results.json",pin);
  require(receipt["schema"].text()=="unllm.v5-fresh-partial-intake/1"&&
    receipt["pins_preserved"].flag()&&receipt["lexicon_sha256"].text()==lexicon_pin&&
    receipt["infrastructure_errors"].integer()==0&&receipt["false_admissions"].integer()==0&&
    receipt["cases"].is_array()&&receipt["cases"].size()<=24,"Unexpected prior experiment");
  std::map<std::string,RetainedPartial> out;
  std::set<std::string> ids;
  for(const auto &row:receipt["cases"].items()) {
    const auto id=required_text(row,"id");
    require(id.size()<=64&&id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos&&
      ids.insert(id).second,"Invalid retained graph identity");
    const auto raw=row["raw"];
    const auto source=required_text(raw,"source"),graph_pin=required_text(raw,"evidence_sha256");
    const auto path=run/id/"raw-graphs.json";
    require(fs::canonical(path)==path,"Retained graph path crossed run");
    const auto evidence=pinned_json(path,graph_pin);
    const auto header=evidence["receipt"],graphs=evidence["graphs"],projections=evidence["projections"];
    const auto links=technical_links(source,lexicon);
    require(header["source"].text()==source&&header["parsed_text"].text()==source&&
      header["mode"].text()=="raw"&&raw["parsed_text"].text()==source&&
      canonical(header["source_links"])==canonical(links)&&canonical(raw["source_links"])==canonical(links)&&
      header["candidate_limit"].flag()==raw["candidate_limit"].flag()&&
      header["parser_error"].text()==raw["parser_error"].text()&&
      !header.contains("infrastructure_error")&&graphs.is_array()&&graphs.size()<=128&&
      graphs.size()==static_cast<std::size_t>(raw["reading_count"].integer())&&
      projections.is_array()&&projections.size()==graphs.size(),"Retained graph envelope crossed source");
    RetainedPartial proof;
    proof.graph_sha=graph_pin;proof.readings=graphs.size();
    proof.complete=proof.readings>0&&!raw["candidate_limit"].flag()&&raw["parser_error"].text().empty();
    require(proof.complete==raw["complete_enumeration"].flag(),"Retained completeness differs");
    std::map<std::string,Json> distinct;
    for(std::size_t i=0;i<graphs.size();++i) {
      auto result=partial::project(graphs.at(i),source,links);
      result.set("reading_index",n(i));
      require(canonical(result)==canonical(projections.at(i)),"Projection rule or retained verdict changed");
      if(result["status"].text()=="candidate_partial_requirement") {
        ++proof.supported;distinct.emplace(canonical(result["fact"]),result["fact"]);
      }
    }
    proof.candidates=Json::array();
    for(const auto &[key,fact]:distinct) proof.candidates.push(fact);
    if(proof.complete&&proof.supported==proof.readings&&distinct.size()==1)
      proof.unanimous=distinct.begin()->second;
    require(proof.supported==static_cast<unsigned>(raw["candidate_readings"].integer())&&
      canonical(proof.candidates)==canonical(raw["candidate_facts"])&&
      canonical(proof.unanimous)==canonical(raw["partial_requirement"]),"Retained candidate summary differs");
    require(out.emplace(source,std::move(proof)).second,"Repeated retained source");
  }
  return out;
}
RecordIntake compose_review(const std::string &route,const std::string &request,
    const binding_admission::Package &package,const PartialClauseReview &projector={}) {
  if(route=="archive") return ground_archive_record_intake(request,"",projector);
  require(route=="record","Unknown development intake route");
  return ground_record_intake(request,"",package,projector);
}
bool grounded_review(const RecordIntake &review) {
  require(review.questions.is_array(),"Invalid review question envelope");
  require(review.task.null()||review.questions.size()==0,"Grounding suppressed unresolved questions");
  return !review.task.null();
}
Json review_data(const RecordIntake &review) {
  return object({{"task",review.task},{"review",review.review},{"questions",review.questions},
    {"status",s(grounded_review(review)?"ground":"hold")}});
}
Json without_admission(const Json &task) {
  auto result=Json::object();
  for(const auto &[key,value]:task.members()) if(key!="admission") result.set(key,value);
  return result;
}
Json resolve_reviewed_task(const fs::path &worker,const CatalogRef &catalog,const Json &task,const fs::path &where) {
  make_directory(where);make_directory(where/"home");
  const auto spec=where/"goal.json";
  save(spec,canonical(task)+"\n");
  const Args command{"/usr/bin/bwrap","--unshare-net","--die-with-parent","--ro-bind","/","/",
    "--dev-bind","/dev","/dev","--proc","/proc","--tmpfs","/tmp","--bind",where.string(),where.string(),
    "--chdir",where.string(),"--clearenv","--setenv","PATH","/usr/bin","--setenv","HOME",(where/"home").string(),
    "--setenv","LANG","C.UTF-8","--setenv","TMPDIR","/tmp","--setenv","UNLLM_MODEL","off","--setenv","UNLLM_NO_SERVER","1",
    "--",worker.string(),"resolve",catalog.path.string(),catalog.pin,spec.string()};
  const auto run=Process(command,"",4*1024*1024).finish(after_ms(120000));
  save(where/"stdout",run.out);save(where/"stderr",run.err);
  require(run.exit_code==0,"Ordinary resolution error: "+run.err.substr(0,4096));
  const auto decision=Json::parse(run.out);
  require(decision["package"].text()==catalog.pin&&decision["task_sha256"].is_string()&&
    !decision["status"].text().empty(),"Ordinary resolver receipt crossed catalog");
  return decision;
}
int audit_partial_composition(const fs::path &resources,const CatalogRef &catalog,
    const fs::path &prior,const std::string &prior_pin,const fs::path &cohort_path,
    const std::string &cohort_pin,const fs::path &requested_work) {
  verify_pin(catalog);
  const binding_admission::Package package{catalog.path,pinned_json(catalog.path/"manifest.json",catalog.pin)};
  const auto lexicon_path=resources/"data/program_technical_terms.json";
  const auto lexicon_pin=binding_admission::file_pin(lexicon_path);
  const auto proofs=load_retained_partial(prior,prior_pin,pinned_json(lexicon_path,lexicon_pin),lexicon_pin);
  const auto raw=read_file(cohort_path,64*1024);
  require(sha256(raw)==cohort_pin,"Frozen composition cohort differs");
  const auto cohort=Json::parse(raw),cases=cohort["cases"];
  require(cohort["schema"].text()=="unllm.v5-partial-composition-cohort/1"&&
    cases.is_array()&&cases.size()>0&&cases.size()<=24,"Invalid composition cohort");
  const auto exe=fs::canonical("/proc/self/exe"),worker=exe.parent_path()/"v5-semantic-build";
  const auto runner_pin=binding_admission::file_pin(exe),worker_pin=binding_admission::file_pin(worker);
  require(worker_pin=="676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36",
    "Use the original E5 semantic worker, not a rebuilt resolver");
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,resources)&&!is_under(work,catalog.path)&&!is_under(work,prior),
    "Composition output crosses retained inputs");
  std::set<std::string> ids;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),request=required_text(item,"request"),route=required_text(item,"route");
    require(id.size()<=64&&id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos&&ids.insert(id).second&&
      request.size()<=8192&&partial::one_of(route,{"record","archive"})&&
      partial::one_of(item["baseline"].text(),{"ground","hold"})&&
      partial::one_of(item["enhanced"].text(),{"ground","hold","confirmation_rejected"})&&
      item["used_facts"].is_integer()&&item["used_facts"].integer()>=0&&
      (item["enhanced"].text()!="ground"||item["oracle_request"].is_string()),"Invalid composition case");
  }
  make_directory(work);save(work/"frozen-cohort.json",raw);
  auto report=object({{"schema",s("unllm.v5-partial-composition-result/1")},
    {"scope",s("development integration; retained graph evidence and simulated explicit confirmations; existing reviewer and ordinary resolver")},
    {"cohort_sha256",s(cohort_pin)},{"prior_receipt_sha256",s(prior_pin)},{"catalog_sha256",s(catalog.pin)},
    {"lexicon_sha256",s(lexicon_pin)},{"runner_sha256",s(runner_pin)},{"semantic_worker_sha256",s(worker_pin)},
    {"replayed_graph_documents",n(proofs.size())},{"grammar_calls",n(0)},{"model_calls",n(0)},
    {"compiled_programs",n(0)},{"generated_program_executions",n(0)}});
  auto rows=Json::array();
  unsigned passes=0,errors=0,false_admissions=0,direct_gains=0,guided_gains=0,selected=0,grounded=0;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),request=required_text(item,"request"),route=required_text(item,"route");
    const auto dir=work/id;make_directory(dir);
    auto row=object({{"id",s(id)},{"route",s(route)},{"request",s(request)},{"expected_baseline",item["baseline"]},
      {"expected_enhanced",item["enhanced"]}});
    bool passed=false;
    try {
      const auto baseline=compose_review(route,request,package);
      const bool base_ok=grounded_review(baseline);
      row.set("baseline",review_data(baseline));
      const auto confirmation=item["confirmation"];
      std::string confirmed_source;Json confirmed_fact;
      bool rejected=false;
      if(!confirmation.null()) {
        // The fixture is explicit review input, not a score or an inferred
        // approval. Require an exact source occurrence and a retained candidate.
        confirmed_source=confirmation["source"].text();
        unsigned occurrences=0;
        for(const auto &clause:record_source_clauses(request))
          occurrences+=clause.citation["quote"].text()==confirmed_source;
        const auto it=proofs.find(confirmed_source);
        rejected=confirmation["scope"].text()!="entire_clause"||occurrences!=1||
          it==proofs.end()||!it->second.complete||it->second.candidates.size()!=1||
          canonical(it->second.candidates.at(0))!=canonical(confirmation["fact"]);
        if(!rejected) confirmed_fact=confirmation["fact"];
        row.set("simulated_confirmation",confirmation);
      }
      if(rejected) {
        row.set("enhanced_status",s("confirmation_rejected"));
        passed=item["enhanced"].text()=="confirmation_rejected"&&
          item["baseline"].text()==(base_ok?"ground":"hold")&&item["used_facts"].integer()==0;
      } else {
        const PartialClauseReview projection=[&](const RecordSourceClause &clause)->Json {
          const auto quote=clause.citation["quote"].text();
          const auto it=proofs.find(quote);
          if(it==proofs.end()) return {};
          const auto &proof=it->second;
          const bool explicit_review=!confirmed_fact.null()&&quote==confirmed_source;
          const auto fact=explicit_review?confirmed_fact:proof.unanimous;
          if(fact.null()) return {};
          auto result=object({{"fact",fact},{"source_sha256",s(sha256(quote))},{"graph_sha256",s(proof.graph_sha)},
            {"mode",s(explicit_review?"explicit_whole_clause_confirmation":"unanimous")},
            {"supported_readings",n(proof.supported)},{"total_readings",n(proof.readings)}});
          if(explicit_review) result.set("confirmation",confirmation);
          return result;
        };
        const auto enhanced=compose_review(route,request,package,projection);
        const bool enhanced_ok=grounded_review(enhanced);
        const auto actual=enhanced_ok?"ground":"hold";
        row.set("enhanced",review_data(enhanced));row.set("enhanced_status",s(actual));
        const auto used=enhanced.review["partial_requirement_evidence"];
        require(used.is_object(),"Missing partial evidence ledger");
        row.set("used_facts",n(used.size()));
        passed=item["baseline"].text()==(base_ok?"ground":"hold")&&
          item["enhanced"].text()==actual&&used.size()==static_cast<std::size_t>(item["used_facts"].integer());
        if(enhanced_ok) {
          ++grounded;
          false_admissions+=item["enhanced"].text()!="ground";
          // Every consumed partial fact must identify an actual source clause;
          // retain all other obligations through the unmodified task admission.
          const auto clauses=record_source_clauses(request);
          const auto obligations=enhanced.task["admission"]["obligation_ids"];
          require(obligations.size()==clauses.size()&&
            enhanced.task["admission"]["goal_id"].text()=="file."+sha256(request),"Goal lost source obligations");
          for(std::size_t i=0;i<clauses.size();++i) {
            const auto &clause=clauses[i];
            require(obligations.at(i).text()==clause.id&&
              canonical(enhanced.review["citations"][clause.id])==canonical(clause.citation),"Source coverage differs");
            if(used.contains(clause.id)) verify_partial_clause_review(used[clause.id],clause);
          }
          (void)validate_bounded_file_task(enhanced.task);
          if(item["enhanced"].text()=="ground") {
            // The equivalent canonical request is evaluator-only and must
            // never be passed to the enhanced reviewer or its projector.
            const auto oracle=compose_review(route,required_text(item,"oracle_request"),package);
            require(grounded_review(oracle),"Evaluator canonical request is not groundable");
            const bool equal=canonical(without_admission(enhanced.task))==canonical(without_admission(oracle.task));
            row.set("matches_canonical_semantics",Json::boolean(equal));
            if(!equal) ++false_admissions;
            passed&=equal;
            if(equal&&passed) {
              const auto decision=resolve_reviewed_task(worker,catalog,enhanced.task,dir/"resolve");
              row.set("resolver",decision);selected+=decision["status"].text()=="selected";
              if(!base_ok) {
                if(confirmed_fact.null()) ++direct_gains;else ++guided_gains;
              }
            }
          }
        }
      }
    } catch(const std::exception &e) {++errors;passed=false;row.set("diagnostic",s(e.what()));}
    passes+=passed;row.set("passed",Json::boolean(passed));rows.push(row);
    report.set("cases",rows);report.set("passed",n(passes));report.set("total",n(cases.size()));
    report.set("errors",n(errors));report.set("false_admissions",n(false_admissions));
    report.set("grounded_tasks",n(grounded));report.set("ordinary_resolver_selected",n(selected));
    report.set("direct_grounding_gains",n(direct_gains));report.set("guided_grounding_gains",n(guided_gains));
    save(work/"e5e-results.json",canonical(report)+"\n");
  }
  verify_pin(catalog);
  require(binding_admission::file_pin(prior/"e5d-results.json")==prior_pin&&
    binding_admission::file_pin(lexicon_path)==lexicon_pin&&binding_admission::file_pin(worker)==worker_pin&&
    binding_admission::file_pin(exe)==runner_pin&&sha256(read_file(cohort_path,64*1024))==cohort_pin,
    "Composition input pin changed");
  (void)load_retained_partial(prior,prior_pin,pinned_json(lexicon_path,lexicon_pin),lexicon_pin);
  report.set("pins_preserved",Json::boolean(true));save(work/"e5e-results.json",canonical(report)+"\n");
  std::cout<<canonical(object({{"passed",n(passes)},{"total",n(cases.size())},{"direct_grounding_gains",n(direct_gains)},
    {"guided_grounding_gains",n(guided_gains)},{"grounded_tasks",n(grounded)},{"ordinary_resolver_selected",n(selected)},
    {"false_admissions",n(false_admissions)},{"errors",n(errors)}}))<<'\n';
  return passes==cases.size()&&!errors&&!false_admissions?0:1;
}
// E5f: live hybrid intake, with no retained graph or candidate input.
// The old reviewer identifies unresolved source clauses; only those clauses
// receive the same bounded partial projection as E5d. The ordinary installed
// builder, not the experiment, still owns the selected executable.
struct LiveReview {
  RecordIntake baseline,enhanced;
  Json probes=Json::object();
  unsigned grammar_calls=0;
  bool confirmation_valid=true;
};
LiveReview live_review(const fs::path &resources,const fs::path &dir,const Json &lexicon,
    const binding_admission::Package &package,const std::string &route,const std::string &request,
    const Json &confirmation) {
  LiveReview result;
  result.baseline=compose_review(route,request,package);
  std::set<std::string> unresolved;
  for(const auto &question:result.baseline.questions.items()) {
    const auto field=question["field"].text();
    if(field.ends_with(".source")) unresolved.insert(field.substr(0,field.size()-7));
  }
  std::map<std::string,PartialIntakeProbe> readings;
  unsigned matches=0;
  for(const auto &clause:record_source_clauses(request)) {
    if(!unresolved.contains(clause.id)) continue;
    const auto text=clause.citation["quote"].text();
    const auto path=dir/("probe-"+clause.id);make_directory(path);
    auto probe=fresh_partial_probe(resources,path,text,text,technical_links(text,lexicon),false);
    ++result.grammar_calls;
    require(!probe.receipt.contains("infrastructure_error"),"Live grammar infrastructure error");
    result.probes.set(clause.id,probe.receipt);
    if(!confirmation.null()&&confirmation["source"].text()==text) {
      ++matches;
      result.confirmation_valid=confirmation["scope"].text()=="entire_clause"&&
        probe.receipt["complete_enumeration"].flag()&&probe.facts.size()==1&&
        canonical(probe.facts.at(0))==canonical(confirmation["fact"]);
    }
    readings.emplace(clause.id,std::move(probe));
  }
  if(!confirmation.null()&&matches!=1) result.confirmation_valid=false;
  if(!result.confirmation_valid) return result;
  const PartialClauseReview projector=[&](const RecordSourceClause &clause)->Json {
    const auto it=readings.find(clause.id);
    if(it==readings.end()) return {};
    const auto &probe=it->second;
    const auto quote=clause.citation["quote"].text();
    const bool guided=!confirmation.null()&&confirmation["source"].text()==quote;
    const auto fact=guided?confirmation["fact"]:probe.receipt["partial_requirement"];
    if(fact.null()) return {};
    auto evidence=object({{"fact",fact},{"source_sha256",s(sha256(quote))},
      {"graph_sha256",probe.receipt["evidence_sha256"]},{"mode",s(guided?"explicit_whole_clause_confirmation":"unanimous")},
      {"supported_readings",probe.receipt["candidate_readings"]},{"total_readings",probe.receipt["reading_count"]}});
    if(guided) evidence.set("confirmation",confirmation);
    return evidence;
  };
  result.enhanced=compose_review(route,request,package,projector);
  return result;
}
std::string independent_digest(const std::string &algorithm,const std::string &bytes) {
  const std::map<std::string,QCryptographicHash::Algorithm> algorithms{
    {"sha224",QCryptographicHash::Sha224},{"sha256",QCryptographicHash::Sha256},
    {"sha384",QCryptographicHash::Sha384},{"sha512",QCryptographicHash::Sha512}};
  require(algorithms.contains(algorithm),"Unsupported independent digest oracle");
  return QCryptographicHash::hash(QByteArray(bytes.data(),bytes.size()),algorithms.at(algorithm)).toHex().toStdString();
}
Json independent_records(const std::string &algorithm,const std::vector<std::string> &records,bool ordinal) {
  auto output=Json::array();
  std::string best;std::size_t first=0;
  for(std::size_t i=0;i<records.size();++i) {
    const auto hash=independent_digest(algorithm,records[i]);
    if(ordinal) {
      if(i==0||hash>best){best=hash;first=i;}
    } else output.push(s(hash));
  }
  if(ordinal) output.push(n(first));
  return output;
}
// Minimal independent stored-ZIP fixture writer. It is test input production,
// not a program implementation or a use of the selected archive reader.
std::string stored_zip(const std::vector<std::pair<std::string,bool>> &entries) {
  require(entries.size()<=64,"ZIP fixture bound");
  std::string bytes,central;
  const auto le=[](std::string &out,std::uint32_t value,unsigned count) {
    for(unsigned i=0;i<count;++i) out.push_back(static_cast<char>((value>>(8*i))&255u));
  };
  const auto crc=[](const std::string &data) {
    std::uint32_t v=0xffffffffu;
    for(unsigned char c:data) {
      v^=c;for(unsigned i=0;i<8;++i)v=(v>>1)^(0xedb88320u & (0u-(v&1u)));
    }
    return v^0xffffffffu;
  };
  for(const auto &[name,directory]:entries) {
    require(!name.empty()&&name.size()<=8192&&directory==name.ends_with('/'),"Invalid ZIP fixture entry");
    const std::string data=directory?"":"fixture";
    const auto checksum=crc(data),size=static_cast<std::uint32_t>(data.size()),
      offset=static_cast<std::uint32_t>(bytes.size()),length=static_cast<std::uint32_t>(name.size());
    le(bytes,0x04034b50,4);le(bytes,20,2);le(bytes,0x800,2);le(bytes,0,2);
    le(bytes,0,2);le(bytes,33,2);le(bytes,checksum,4);le(bytes,size,4);le(bytes,size,4);
    le(bytes,length,2);le(bytes,0,2);bytes+=name;bytes+=data;
    le(central,0x02014b50,4);le(central,0x314,2);le(central,20,2);le(central,0x800,2);le(central,0,2);
    le(central,0,2);le(central,33,2);le(central,checksum,4);le(central,size,4);le(central,size,4);
    le(central,length,2);le(central,0,2);le(central,0,2);le(central,0,2);le(central,0,2);
    le(central,(std::uint32_t(directory?0040755:0100644)<<16)|(directory?0x10u:0u),4);
    le(central,offset,4);central+=name;
  }
  const auto offset=bytes.size();bytes+=central;
  le(bytes,0x06054b50,4);le(bytes,0,2);le(bytes,0,2);le(bytes,entries.size(),2);le(bytes,entries.size(),2);
  le(bytes,central.size(),4);le(bytes,offset,4);le(bytes,0,2);return bytes;
}
Json live_file_case(const fs::path &build,const fs::path &where,const std::string &data,
    const std::optional<Json> &expected,bool existing) {
  make_directory(where);make_directory(where/"published");
  const auto input=where/"input",output=where/"published/output.json";
  const std::string sentinel="E5f destination must survive refusal\n";
  save(input,data);if(existing) save(output,sentinel);
  auto row=object({{"id",s(where.filename().string())},{"input_sha256",s(sha256(data))},
    {"expected_refusal",Json::boolean(!expected)},{"existing_destination",Json::boolean(existing)}});
  try {
    const Args cmd{"/usr/bin/bwrap","--unshare-all","--die-with-parent","--clearenv","--ro-bind","/usr","/usr",
      "--symlink","usr/lib","/lib","--symlink","usr/lib","/lib64","--proc","/proc","--dev","/dev","--tmpfs","/tmp",
      "--ro-bind",build.string(),"/app","--ro-bind",input.string(),"/input","--bind",(where/"published").string(),"/out",
      "--chdir","/out","--setenv","PATH","/usr/bin","--setenv","LANG","C.UTF-8","--setenv","TMPDIR","/tmp",
      "--","/usr/bin/prlimit","--core=0:0","--cpu=15:15","--fsize=1048576:1048576","--as=2147483648:2147483648",
      "--","/app/program","/input","/out/output.json"};
    const auto run=Process(cmd,"",1024*1024).finish(after_ms(30000));
    save(where/"stdout",run.out);save(where/"stderr",run.err);row.set("exit_code",n(run.exit_code));
    require(read_file(input,1024*1024)==data,"Input changed");
    if(expected) {
      save(where/"expected.json",canonical(*expected)+"\n");
      require(run.exit_code==0&&fs::is_regular_file(fs::symlink_status(output)),"File program did not deliver: "+run.err.substr(0,2048));
      const auto actual=read_file(output,1024*1024);
      require(canonical(Json::parse(actual))==canonical(*expected),"Independent file oracle mismatch");
      row.set("output_sha256",s(sha256(actual)));row.set("checked_values",n(expected->size()));
    } else {
      require(run.exit_code==1&&!run.err.starts_with("bwrap:")&&!run.err.starts_with("prlimit:"),
        "Not an application exit with transactional refusal: "+run.err.substr(0,2048));
      require(existing?(fs::is_regular_file(fs::symlink_status(output))&&read_file(output)==sentinel):
        !fs::exists(fs::symlink_status(output)),"Refusal changed destination");
      row.set("destination_preserved",Json::boolean(true));
    }
    unsigned published=0;
    for(const auto &file:fs::directory_iterator(where/"published")) {
      require(file.path()==output,"Unexpected published or temporary file");++published;
    }
    require(published==unsigned(expected.has_value()||existing),"Publication count mismatch");
    row.set("status",s("passed"));
  } catch(const std::exception &e) {row.set("status",s("failed"));row.set("diagnostic",s(e.what()));}
  return row;
}
Json live_file_build(const fs::path &worker,const fs::path &resources,const fs::path &corpus,
    const CatalogRef &catalog,const std::string &profile_pin,const Json &task,const fs::path &where) {
  make_directory(where);make_directory(where/"home");
  const auto spec=where/"goal.json";const auto bytes=canonical(task)+"\n";
  save(spec,bytes);
  const Args cmd{"/usr/bin/bwrap","--unshare-net","--die-with-parent","--ro-bind","/","/",
    "--dev-bind","/dev","/dev","--proc","/proc","--tmpfs","/tmp","--bind",where.string(),where.string(),
    "--chdir",where.string(),"--clearenv","--setenv","PATH","/usr/bin","--setenv","HOME",(where/"home").string(),
    "--setenv","LANG","C.UTF-8","--setenv","TMPDIR","/tmp","--setenv","CORPUS_ROOT",corpus.string(),
    "--setenv","UNLLM_MODEL","off","--setenv","UNLLM_NO_SERVER","1","--setenv","QT_QPA_PLATFORM","offscreen",
    "--",worker.string(),"--installed",spec.string(),resources.string()};
  const auto run=Process(cmd,"",4*1024*1024).finish(after_ms(150000));
  save(where/"stdout",run.out);save(where/"stderr",run.err);
  auto receipt=Json::parse(run.out);
  require(receipt["schema"].text()=="unllm.installed-file-build/1"&&
    receipt["catalog_sha256"].text()==catalog.pin&&receipt["profile_sha256"].text()==profile_pin&&
    receipt["specification_sha256"].text()==sha256(bytes)&&receipt["exit"].integer()==run.exit_code,
    "Installed builder crossed request or profile");
  const auto job=fs::path(required_text(receipt,"job"));
  require(job.is_absolute()&&is_under(fs::canonical(job.parent_path()),where)&&job.filename()=="build"&&
    read_file(job.parent_path()/"specification.json",64*1024)==bytes,"Retained build specification mismatch");
  if(run.exit_code==0) {
    require(fs::is_regular_file(job/"program")&&binding_admission::file_pin(job/"program")==receipt["program_sha256"].text(),
      "Installed builder returned no pinned program");
    const auto decision=read_json(job/"decision.json"),proof=read_json(job/"record-size-proof.json");
    require(decision["package"].text()==catalog.pin&&decision["status"].text()=="selected"&&
      proof["catalog_sha256"].text()==catalog.pin&&proof["task_sha256"].text()==decision["task_sha256"].text(),
      "Ordinary file plan lost guard or selection evidence");
    receipt.set("decision_evidence",decision);receipt.set("record_size_proof",proof);
  }
  return receipt;
}
int audit_live_delivery(const fs::path &resources,const fs::path &corpus,const std::string &catalog_pin,
    const fs::path &cohort_path,const std::string &cohort_pin,const fs::path &requested_work) {
  const auto active=corpus/"boilerplate/active";
  const CatalogRef catalog{fs::canonical(active),catalog_pin};verify_pin(catalog);
  const binding_admission::Package package{catalog.path,pinned_json(catalog.path/"manifest.json",catalog.pin)};
  const auto profile=corpus/"boilerplate/file-build"/catalog.pin/"profile.json";
  const auto exe=fs::canonical("/proc/self/exe"),worker=exe.parent_path()/"v5-semantic-build";
  const auto lexicon_path=resources/"data/program_technical_terms.json",grammar=resources/".deps/erg.dat",
    ace=resources/".deps/ace-0.9.34/ace";
  const auto profile_pin=binding_admission::file_pin(profile),worker_pin=binding_admission::file_pin(worker),
    runner_pin=binding_admission::file_pin(exe),lexicon_pin=binding_admission::file_pin(lexicon_path),
    grammar_pin=reading_input_pin(grammar),ace_pin=reading_input_pin(ace);
  require(worker_pin=="676fefaef2310ce09d84757a0b641722ba1018e46fbcd56ddda3db9a62648f36"&&
    profile_pin=="38ab38d5a102de24d818cb395264196563bbdc22ffce9277750d11c907ddf0fe"&&
    lexicon_pin=="a599d59ef4e8d6bc501ec80832df8d3a61852ac8de3b8ff00ba9e6886a201ab7"&&
    grammar_pin=="2968621bf88d50cffa9ec52c5edead7b16aabff573421f2f97c113e056ff5c82"&&
    ace_pin=="4e3726a9e017d1e3eaa99fb89b873dfeaac3c0c0bd1989927cef6c42421f57ca","Original E5 toolchain or profile differs");
  const auto lexicon=pinned_json(lexicon_path,lexicon_pin);
  const auto raw=read_file(cohort_path,64*1024);
  require(sha256(raw)==cohort_pin,"Frozen live delivery cohort differs");
  const auto cohort=Json::parse(raw),cases=cohort["cases"];
  require(cohort["schema"].text()=="unllm.v5-live-partial-delivery/1"&&cases.is_array()&&cases.size()>0&&cases.size()<=16,
    "Invalid live delivery cohort");
  std::set<std::string> ids;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),request=required_text(item,"request"),mode=required_text(item,"mode"),
      route=required_text(item,"route"),expected=required_text(item,"expected");
    require(id.size()<=64&&id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos&&ids.insert(id).second&&
      request.size()<=8192&&record_source_clauses(request).size()<=16&&partial::one_of(route,{"archive","record"})&&
      partial::one_of(mode,{"direct","guided"})&&partial::one_of(expected,{"ground","hold"})&&
      (mode=="guided")==!item["confirmation"].null(),"Invalid live case");
    if(expected=="ground") require(item["oracle_request"].is_string()&&item["algorithm"].is_string()&&
      item["maximum"].is_integer()&&item["maximum"].integer()>=16&&item["maximum"].integer()<=4096,"Invalid frozen runtime oracle");
  }
  const auto work=fs::canonical(requested_work.parent_path())/requested_work.filename();
  require(!is_under(work,resources)&&!is_under(work,catalog.path),"Output crosses inputs");
  make_directory(work);save(work/"frozen-cohort.json",raw);
  auto report=object({{"schema",s("unllm.v5-live-partial-delivery-result/1")},
    {"scope",s("live hybrid development intake with explicit family route and simulated guided confirmations; fixed ordinary builder")},
    {"catalog_sha256",s(catalog.pin)},{"profile_sha256",s(profile_pin)},{"worker_sha256",s(worker_pin)},
    {"runner_sha256",s(runner_pin)},{"lexicon_sha256",s(lexicon_pin)},{"grammar_sha256",s(grammar_pin)},{"ace_sha256",s(ace_pin)},
    {"cohort_sha256",s(cohort_pin)},{"model_calls",n(0)},{"retained_graph_inputs",n(0)}});
  auto rows=Json::array();
  unsigned passed=0,errors=0,false_admissions=0,positive_count=0,negative_count=0,grounded=0,compiled=0,delivered=0,
    direct_gains=0,guided_gains=0,negative_pass=0,grammar_calls=0,invocations=0,positive_pass=0,refusal_pass=0;
  for(const auto &item:cases.items()) {
    const auto id=required_text(item,"id"),route=required_text(item,"route"),request=required_text(item,"request"),
      mode=required_text(item,"mode"),expected=required_text(item,"expected");
    const bool positive=expected=="ground";
    positive_count+=positive;negative_count+=!positive;
    const auto dir=work/id;make_directory(dir);
    auto row=object({{"id",s(id)},{"route",s(route)},{"mode",s(mode)},{"expected",s(expected)},{"request",s(request)}});
    bool ok=false;
    try {
      const auto review=live_review(resources,dir,lexicon,package,route,request,item["confirmation"]);
      grammar_calls+=review.grammar_calls;
      const bool base_ok=grounded_review(review.baseline);
      row.set("baseline",review_data(review.baseline));row.set("live_probes",review.probes);
      row.set("confirmation_valid",Json::boolean(review.confirmation_valid));
      if(!item["confirmation"].null()) row.set("simulated_confirmation",item["confirmation"]);
      if(!review.confirmation_valid) row.set("status",s("confirmation_unresolved"));
      else {
        row.set("enhanced",review_data(review.enhanced));
        const bool enhanced_ok=grounded_review(review.enhanced);
        if(!enhanced_ok) {
          row.set("status",s("held"));ok=!positive;
          // Scope controls involving a guided fact must exercise its actual
          // binding, not pass only because the confirmation failed.
          const auto used=review.enhanced.review["partial_requirement_evidence"];
          if(!item["confirmation"].null()&&used.size()==0) ok=false;
          const auto expected_question=item["required_question"].text();
          if(!expected_question.empty()) {
            bool found=false;
            for(const auto &question:review.enhanced.questions.items()) found|=question["field"].text()==expected_question;
            ok&=found;
          }
          if(item.contains("minimum_bound_facts")) ok&=used.size()>=static_cast<std::size_t>(item["minimum_bound_facts"].integer());
          bool incomplete=false;
          for(const auto &[id,probe]:review.probes.members()) incomplete|=!probe["complete_enumeration"].flag();
          row.set("has_incomplete_grammar",Json::boolean(incomplete));
          row.set("bound_facts",n(used.size()));
          negative_pass+=ok;
        } else {
          ++grounded;false_admissions+=!positive;
          row.set("status",s("grounded"));
          if(positive) {
            const auto task=review.enhanced.task;
            const auto clauses=record_source_clauses(request);
            const auto obligations=task["admission"]["obligation_ids"];
            require(obligations.size()==clauses.size()&&task["admission"]["goal_id"].text()=="file."+sha256(request),
              "Live admission lost source clauses");
            for(std::size_t i=0;i<clauses.size();++i)
              require(obligations.at(i).text()==clauses[i].id&&canonical(review.enhanced.review["citations"][clauses[i].id])==canonical(clauses[i].citation),
                "Live citation mismatch");
            const auto oracle=compose_review(route,required_text(item,"oracle_request"),package);
            require(grounded_review(oracle),"Frozen canonical control is not groundable");
            const bool same=canonical(without_admission(task))==canonical(without_admission(oracle.task));
            row.set("matches_canonical_semantics",Json::boolean(same));
            if(!same) {++false_admissions;row.set("status",s("wrong_goal"));}
            else {
              const auto maximum=static_cast<std::size_t>(item["maximum"].integer());
              const auto algorithm=required_text(item,"algorithm");
              require(validate_bounded_file_task(task)["max_bytes"].integer()==static_cast<I>(maximum),
                "Frozen guard oracle differs");
              require(route=="archive"?task["composition"]["map"]["algorithm"].text()==algorithm:
                digest_role_matches(catalog,task,algorithm),"Frozen digest oracle differs");
              const auto built=live_file_build(worker,resources,corpus,catalog,profile_pin,task,dir/"construction");
              row.set("build",built);
              if(built["exit"].integer()!=0) row.set("status",s("construction_blocker"));
              else {
                ++compiled;const auto build=fs::path(required_text(built,"job"));
                auto tests=Json::array();bool all=true;
                const auto test=[&](const std::string &name,const std::string &data,const std::optional<Json> &output,bool existing) {
                  const auto verdict=live_file_case(build,dir/name,data,output,existing);
                  const bool success=verdict["status"].text()=="passed";
                  ++invocations;positive_pass+=success&&output.has_value();refusal_pass+=success&&!output.has_value();
                  tests.push(verdict);row.set("tests",tests);all&=success;
                };
                const auto wanted=[&](const std::vector<std::string> &records) {
                  return independent_records(algorithm,records,route=="archive");
                };
                const std::string edge(maximum,'x'),over(maximum+1,'y');
                if(route=="record") {
                  test("ordered_blank_duplicate","alpha\n\nomega\nalpha\n",wanted({"alpha","","omega","alpha"}),true);
                  test("exact_bound_unterminated",edge+"\ntail",wanted({edge,"tail"}),false);
                  test("empty_input","",wanted({}),true);
                  test("utf8_bytes","caf\xc3\xa9\n",wanted({"caf\xc3\xa9"}),false);
                  for(bool exists:{true,false}) test(exists?"late_oversize_existing":"late_oversize_absent","ok\n"+over+"\n",{},exists);
                } else {
                  test("mixed_zip",stored_zip({{"dir/",true},{"dir/a",false},{"b",false},{".hidden",false},{edge,false},{"dir/a",false}}),
                    wanted({"dir/a","b",".hidden",edge,"dir/a"}),true);
                  test("duplicate_tie",stored_zip({{"same",false},{"same",false}}),wanted({"same","same"}),false);
                  test("empty_zip",stored_zip({}),wanted({}),true);
                  test("directories_only",stored_zip({{"one/",true},{"two/",true}}),wanted({}),false);
                  for(bool exists:{true,false}) {
                    test(exists?"late_oversize_existing":"late_oversize_absent",stored_zip({{"ok",false},{over,false}}),{},exists);
                    test(exists?"invalid_zip_existing":"invalid_zip_absent","not a ZIP file",{},exists);
                  }
                }
                require(binding_admission::file_pin(build/"program")==built["program_sha256"].text(),"Program changed during execution");
                ok=all;row.set("status",s(ok?"delivered":"runtime_failure"));
                if(ok) {++delivered;if(!base_ok){if(mode=="guided")++guided_gains;else ++direct_gains;}}
              }
            }
          } else row.set("status",s("false_admission"));
        }
      }
    } catch(const std::exception &e) {++errors;row.set("status",s("error"));row.set("diagnostic",s(e.what()));}
    passed+=ok;row.set("passed",Json::boolean(ok));rows.push(row);report.set("cases",rows);
    report.set("passed",n(passed));report.set("total",n(cases.size()));report.set("positive_cases_seen",n(positive_count));
    report.set("negative_cases_seen",n(negative_count));report.set("negative_holds_passed",n(negative_pass));
    report.set("grounded",n(grounded));report.set("compiled",n(compiled));report.set("delivered",n(delivered));
    report.set("direct_delivery_gains",n(direct_gains));report.set("guided_delivery_gains",n(guided_gains));
    report.set("grammar_calls",n(grammar_calls));report.set("generated_program_invocations",n(invocations));
    report.set("positive_invocations_passed",n(positive_pass));report.set("refusal_invocations_passed",n(refusal_pass));
    report.set("false_admissions",n(false_admissions));report.set("errors",n(errors));
    save(work/"e5f-results.json",canonical(report)+"\n");
  }
  verify_pin(catalog);
  require(fs::canonical(active)==catalog.path&&binding_admission::file_pin(profile)==profile_pin&&
    binding_admission::file_pin(worker)==worker_pin&&binding_admission::file_pin(exe)==runner_pin&&
    binding_admission::file_pin(lexicon_path)==lexicon_pin&&reading_input_pin(grammar)==grammar_pin&&reading_input_pin(ace)==ace_pin&&
    sha256(read_file(cohort_path,64*1024))==cohort_pin,"Live delivery pins changed");
  report.set("pins_preserved",Json::boolean(true));save(work/"e5f-results.json",canonical(report)+"\n");
  std::cout<<canonical(object({{"passed",n(passed)},{"total",n(cases.size())},{"delivered",n(delivered)},
    {"negative_holds_passed",n(negative_pass)},{"direct_delivery_gains",n(direct_gains)},{"guided_delivery_gains",n(guided_gains)},
    {"invocations",n(invocations)},{"false_admissions",n(false_admissions)},{"errors",n(errors)}}))<<'\n';
  return passed==cases.size()&&!errors&&!false_admissions?0:1;
}
} // namespace

int main(int argc, char **argv) try {
  if(argc==8 && std::string(argv[1])=="--audit-live-delivery")
    return audit_live_delivery(fs::canonical(argv[2]),fs::canonical(argv[3]),argv[4],fs::canonical(argv[5]),argv[6],fs::absolute(argv[7]));
  if(argc==10 && std::string(argv[1])=="--audit-partial-composition")
    return audit_partial_composition(fs::canonical(argv[2]),{fs::canonical(argv[3]),argv[4]},
      fs::canonical(argv[5]),argv[6],fs::canonical(argv[7]),argv[8],fs::absolute(argv[9]));
  if(argc==6 && std::string(argv[1])=="--audit-partial-intake")
    return audit_partial_intake(fs::canonical(argv[2]),fs::canonical(argv[3]),argv[4],fs::absolute(argv[5]));
  if(argc==6 && std::string(argv[1])=="--project-requirements")
    return project_retained_requirements(fs::canonical(argv[2]),fs::canonical(argv[3]),argv[4],fs::absolute(argv[5]));
  if(argc==6 && std::string(argv[1])=="--audit-semantic-readings")
    return audit_semantic_readings(fs::canonical(argv[2]),fs::canonical(argv[3]),argv[4],fs::absolute(argv[5]));
  if (argc==8 && std::string(argv[1])=="--audit-intake")
    return audit_intake(fs::canonical(argv[2]),argv[3],fs::canonical(argv[4]),fs::canonical(argv[5]),argv[6],fs::absolute(argv[7]));
  if (argc == 7 && std::string(argv[1]) == "--execute")
    return execute_matched({fs::canonical(argv[2]), argv[3]},
                           {fs::canonical(argv[4]), argv[5]}, fs::absolute(argv[6]));
  if (argc == 9 && std::string(argv[1]) == "--execute-cohort")
    return execute_cohort({fs::canonical(argv[2]), argv[3]},
                          {fs::canonical(argv[4]), argv[5]}, fs::canonical(argv[6]),
                          argv[7], fs::absolute(argv[8]));
  require(argc == 1 || (argc == 4 && std::string(argv[1]) == "--catalog"),
          "Usage: v5-composition-e1 [--catalog PACKAGE MANIFEST_SHA256 | --execute BASELINE PIN STAGE PIN NEW_WORKDIR | --execute-cohort BASELINE PIN STAGE PIN COHORT COHORT_SHA NEW_WORKDIR | --audit-intake CORPUS PIN CLI COHORT COHORT_SHA NEW_WORKDIR | --audit-semantic-readings RESOURCES COHORT COHORT_SHA NEW_WORKDIR | --project-requirements RESOURCES GRAPH_EVIDENCE SHA256 NEW_WORKDIR | --audit-partial-intake RESOURCES COHORT SHA256 NEW_WORKDIR | --audit-partial-composition RESOURCES PACKAGE PIN E5D_RUN RECEIPT_SHA256 COHORT SHA256 NEW_WORKDIR | --audit-live-delivery RESOURCES CORPUS PIN COHORT SHA256 NEW_WORKDIR]");
  Suite suite;
  suite.positive("addition", sum, full(), 1);
  suite.positive("multiplication", product, full(), 1);
  suite.positive("ordered_difference", difference, full());
  suite.positive("shared_power", reuse, full(), 3);
  suite.positive("factored_surface_area", surface, full(), 6);
  suite.positive("four_variable_mixed", mixed, full());
  suite.positive("negative_coefficients_and_constant", signed_terms, full());
  suite.positive("addition_via_subtraction", sum, {provider(Law::subtract)}, 2);
  // Exact common-monomial fallback: the expanded form exceeds the
  // intermediate domain, while the factored form has a safe terminal result.
  const PolynomialGoal common_power{{{999, 1000}}, {{-1, {2}}, {1, {3}}}};
  const PolynomialGoal common_product{{{900, 1000}, {900, 1000}, {2, 3}},
                            {{-1, {1, 1, 0}}, {1, {1, 1, 1}}}};
  suite.positive("recover_common_power", common_power, full(), 3);
  suite.positive("recover_common_product", common_product, full(), 3);
  suite.negative("factoring_does_not_widen_result_domain", common_power,
      {provider(Law::add), provider(Law::subtract),
       provider(Law::multiply, {-1000000, 1000000}, {-1000000, 1000000})});
  suite.negative("no_multiply_provider", product, {provider(Law::add)});
  suite.negative("no_providers", sum, {});
  suite.negative("narrow_input_domain", sum, {provider(Law::add, {-2, 2})});
  suite.negative("narrow_result_domain", sum, {provider(Law::add, {-10, 10}, {-2, 2})});
  suite.negative("constant_no_native_call", PolynomialGoal{{small}, {{7, {0}}}}, full());
  suite.negative("identity_no_native_call", PolynomialGoal{{small}, {{1, {1}}}}, full());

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
    for (const auto &[id, g] : std::vector<std::pair<std::string, PolynomialGoal>>{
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

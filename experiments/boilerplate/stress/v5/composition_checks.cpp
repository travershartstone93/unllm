// USB-independent tests of composition, ambiguity and bounded-search reporting.
#include "unllm/json.h"

#include "composition_probe.h"
#include "composition_search.h"
#include "sequence_prerequisites.h"
#include "writer_routes.h"
#include <algorithm>
#include <iostream>
using namespace v5;
namespace {
Records reverse_records(const Records &input) {
  return Records(input.rbegin(), input.rend());
}
Records unique_records(const Records &input) {
  Records out;
  for (const auto &s : input)
    if (std::find(out.begin(), out.end(), s) == out.end())
      out.push_back(s);
  return out;
}
Json decide(const Json &examples, size_t budget) {
  const auto pool = Json::parse(R"([{"id":"a"},{"id":"b"}])");
  const auto witness =
      Json::parse(R"([["a","b","c","a","b"],["c","a","a","b"]])");
  auto goal =
      Json::parse(R"({"version":1,"input":"strings","output":"strings"})");
  goal.set("examples", examples);
  Process probe({fs::canonical("/proc/self/exe"), "--probe"});
  SearchOptions opts;
  opts.budget = budget;
  opts.depth = 2;
  auto decision = discover(probe, pool, read_examples(goal), witness, opts);
  check(!probe.finish(after_ms(2000)).exit_code, "Probe failed");
  return decision;
}
void check_writer_choices() {
  const auto providers = Json::parse(R"([
    {"id":"text","from":"strings","to":"out:format"},
    {"id":"other","from":"numbers","to":"out:different"},
    {"id":"numeric","from":"numbers","to":"out:format"}])");
  const auto complete = Json::parse(R"({"status":"complete","typed_gaps":[],
    "plan":{"steps":[{"provider":"text","from":"strings","to":"out:format"}]}})");
  const auto partial = Json::parse(
      R"({"status":"partial","typed_gaps":[{"from":"strings","to":"numbers"}],
    "plan":{"steps":[]}})");
  auto report = Json::object();
  auto solve = [&](size_t, const std::string &id) {
    check(id != "other", "Writer from another format was tried");
    return id == "numeric" ? partial : complete;
  };
  auto attempt = [&](size_t budget, const std::string &removed) {
    report = Json::object();
    return plan_writers(providers, "format", "numeric", removed, budget, report,
                        solve);
  };
  check(attempt(2, "")["status"].text() == "complete" &&
            report["writer_attempts"].at(0)["required_input"].text() ==
                "numbers" &&
            report["writer_attempts"].size() == 2,
        "Failed to recover after missing prerequisite");
  check(attempt(1, "").null() &&
            report["status"].text() == "writer_budget_exhausted",
        "Budget exhaustion reported as a missing capability");
  check(attempt(2, "text").null() &&
            report["status"].text() == "wiring_incomplete",
        "Missing required writer was accepted");
  bool rejected = false;
  try {
    plan_writers(providers, "format", "numeric", "", 2, report,
                 [&](size_t, const std::string &) { return complete; });
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  check(rejected, "Accepted a complete plan terminating at another writer");
}
void check_backward_writer_choices() {
  const auto providers = Json::parse(R"([
    {"id":"numeric","from":"numbers","to":"out:format"},
    {"id":"save","from":"bytes","to":"out:format"},
    {"id":"finish","from":"chunks","to":"bytes"},
    {"id":"cycle","from":"bytes","to":"chunks"},
    {"id":"start","from":"records","to":"chunks"},
    {"id":"count","from":"records","to":"numbers","effect":"count"}])");
  const auto full = Json::parse(R"({"status":"complete","typed_gaps":[],
    "plan":{"steps":[{"provider":"save","from":"bytes","to":"out:format"}]}})");
  auto test = [&](size_t budget, const std::string &exclude, bool allow_build,
                  std::string expected_status, size_t expected_calls) {
    auto report = Json::object();
    size_t calls = 0;
    auto plan = plan_writers(
        providers, "format", "numeric", exclude, budget, report,
        [&](size_t, const std::string &id) {
          ++calls;
          check(id == "save", "Unrequested effect treated as an adapter");
          if (allow_build)
            return full;
          return Json::parse(R"({"status":"partial","typed_gaps":[{}]})");
        },
        "records");
    check(calls == expected_calls &&
              report["writer_attempts"].at(0)["status"].text() ==
                  "unreachable_writer_input" &&
              (plan.null() ? report["status"].text() : plan["status"].text()) ==
                  expected_status,
          "Unexpected backward writer decision");
  };
  test(1, "", true, "writer_budget_exhausted", 0);
  test(2, "", true, "complete", 1);
  test(2, "start", true, "wiring_incomplete", 0);
  test(2, "", false, "wiring_incomplete", 1);
  auto alternatives = providers.clone();
  alternatives.push(
      Json::parse(R"({"id":"other_save","from":"bytes","to":"out:format"})"));
  auto report = Json::object();
  auto plan = plan_writers(
      alternatives, "format", "numeric", "", 3, report,
      [&](size_t, const std::string &id) {
        if (id == "save")
          return Json::parse(R"({"status":"partial","typed_gaps":[{}]})");
        check(id == "other_save", "Wrong alternative writer");
        auto result = full.clone();
        result["plan"]["steps"].at(0).set("provider", Json::string(id));
        return result;
      },
      "records");
  check(plan["status"].text() == "complete" &&
            report["writer_attempts"].size() == 3,
        "A failed concrete writer excluded its same-port alternative");
}
void check_small_port_graphs() {
  constexpr int n = 4;
  const std::string ports[n]{"a", "b", "c", "d"};
  // Every directed graph on four ports without self-loops. The separate
  // all-pairs reference includes the zero-hop route at every port.
  for (unsigned mask = 0; mask < (1u << (n * (n - 1))); ++mask) {
    std::vector<PortEdge> edges;
    bool path[n][n]{};
    unsigned bit = 1;
    for (int from = 0; from < n; ++from) {
      path[from][from] = true;
      for (int to = 0; to < n; ++to) {
        if (from == to)
          continue;
        if (mask & bit) {
          edges.push_back({"", ports[from], ports[to]});
          path[from][to] = true;
        }
        bit <<= 1;
      }
    }
    for (int via = 0; via < n; ++via)
      for (int from = 0; from < n; ++from)
        for (int to = 0; to < n; ++to)
          path[from][to] |= path[from][via] && path[via][to];
    for (int to = 0; to < n; ++to) {
      const auto predecessors = reachable_ports(edges, ports[to], true);
      for (int from = 0; from < n; ++from)
        check(predecessors.contains(ports[from]) == path[from][to],
              "Backward port search disagrees with all-pairs reference");
    }
  }
}
void check_order_obligations() {
  const Order desc = ascending_bytes.opposite();
  const Order length{Comparator::length, false};
  const OrderCall sorted{0, 1, OrderLaw::sort_ascending_bytes};
  const OrderCall reversed{1, 2, OrderLaw::reverse};
  const OrderCall changed{1, 2, OrderLaw::unknown};
  const OrderCall kept{1, 2, OrderLaw::subsequence};
  const OrderCall sibling{0, 2, OrderLaw::subsequence};
  auto check_both = [&](const std::vector<OrderCall> &calls, OrderedValue want,
                        bool yes) {
    check((forward_order(calls) == want) == yes &&
              proves_backward(calls, want) == yes,
          "Intermediate fact crossed a wrong comparator, value or version");
  };
  check_both({sorted, reversed}, {2, desc}, true);
  check_both({sorted, kept}, {2, ascending_bytes}, true);
  check_both({sorted, changed}, {2, ascending_bytes}, false);
  check_both({sorted, reversed}, {2, ascending_bytes}, false);
  check_both({sorted, kept}, {2, length}, false);
  check_both({sorted, sibling}, {2, ascending_bytes}, false);
  check_both({sorted, kept}, {1, ascending_bytes}, false);
  check_both({changed, {2, 3, OrderLaw::sort_ascending_bytes}},
             {3, ascending_bytes}, true);

  const auto binding = Json::parse(R"({"id":"example"})");
  auto review = Json::parse(
      R"({"law":"subsequence","contract_sha256":"c","implementation_sha256":"h"})");
  review.set("binding_sha256", Json::string(digest(binding)));
  check(reviewed_order_law(review, binding, "c", "h") ==
                OrderLaw::subsequence &&
            reviewed_order_law(review, binding, "other", "h") ==
                OrderLaw::unknown &&
            reviewed_order_law(review, binding, "c", "other") ==
                OrderLaw::unknown &&
            reviewed_order_law(review, Json::object(), "c", "h") ==
                OrderLaw::unknown,
        "Order review survived an identity change");
}
void check_distinct_obligations() {
  const KeyFacts initial;
  auto sorted = after_keys(initial, {0, 1, OrderLaw::sort_ascending_bytes},
                           KeyEffect::permutation);
  auto runs = after_keys(initial, {0, 1, OrderLaw::subsequence},
                         KeyEffect::stable_runs);
  auto global = after_keys(initial, {0, 1, OrderLaw::subsequence},
                           KeyEffect::stable_global);
  auto substitute =
      after_keys(sorted, {1, 2, OrderLaw::subsequence}, KeyEffect::stable_runs);
  check(!meets_distinct(runs, DistinctOrder::any) &&
            meets_distinct(global, DistinctOrder::first) &&
            meets_distinct(substitute, DistinctOrder::ascending) &&
            !meets_distinct(substitute, DistinctOrder::first),
        "Global distinctness, grouping or encounter order was lost");
  check(!meets_distinct(after_keys(sorted, {0, 2, OrderLaw::subsequence},
                                   KeyEffect::stable_runs),
                        DistinctOrder::any),
        "Used the grouping of a different intermediate value");
  auto by_length = initial;
  by_length.order = OrderedValue{0, {Comparator::length, false}};
  auto wrong_comparator = after_keys(by_length, {0, 1, OrderLaw::subsequence},
                                     KeyEffect::stable_runs);
  check(!wrong_comparator.grouped &&
            !meets_distinct(wrong_comparator, DistinctOrder::any),
        "Grouped equal records using a length comparator");
  auto lost =
      after_keys(initial, {0, 1, OrderLaw::subsequence}, KeyEffect::unknown);
  auto filtered =
      after_keys(lost, {1, 2, OrderLaw::subsequence}, KeyEffect::stable_global);
  check(filtered.unique && !meets_distinct(filtered, DistinctOrder::any),
        "Dropping an input key counted as successful deduplication");
  auto input = Json::parse(R"(["b","a","b"])"),
       permutation = Json::parse(R"(["a","b"])");
  check(valid_distinct_example(input, permutation, DistinctOrder::any) &&
            !valid_distinct_example(input, permutation, DistinctOrder::first) &&
            !valid_distinct_example(input, input, DistinctOrder::any),
        "Invalid example semantics");
  SequenceEvidence memory("ledger", "distinct-test", Json::object());
  const auto samples = Json::parse(R"([["b","a"]])"),
             expected = Json::parse(R"([["a","b"]])");
  auto identity = [](const Json &batch, bool) { return batch; };
  for (int i = 0; i < 2; ++i)
    check(memory.evaluate("binding", samples, expected, true, identity, true)
              .has_value(),
          "A permissible permutation became a counterexample");
  check(!memory.metrics()["confirmation_cases"].integer(),
        "Confirmed a permissible permutation as wrong");
}
void check_evidence_scope() {
  auto input = Json::parse(R"([["x","x"]])");
  auto expected = Json::parse(R"([["x"]])");
  auto identity = [](const Json &x, bool) { return x; };
  auto scope = Json::object();
  SequenceEvidence memory("ledger", "g", scope);
  check(memory.evaluate("a", input, expected, true, identity).has_value(),
        "Cold ledger skipped unknown binding");
  check(!memory.evaluate("a", input, expected, true, identity) &&
            memory.evaluate("b", input, expected, true, identity) &&
            memory.evaluate("a", input, expected, false, identity) &&
            memory.evaluate("a", input, input, true, identity),
        "Counterexample escaped its binding, obligation or terminal scope");
  for (bool timeout : {false, true}) {
    SequenceEvidence failed("ledger", "g", scope);
    bool rejected = false;
    try {
      failed.evaluate("a", input, expected, true,
                      [&](const Json &x, bool confirm) {
                        if (confirm && timeout) {
                          Process slow({"/bin/sleep", "1"});
                          slow.line(after_ms(1));
                        }
                        return confirm ? expected : x;
                      });
    } catch (const std::exception &) {
      rejected = true;
    }
    check(rejected && failed.evaluate("a", input, expected, true, identity) &&
              !failed.metrics()["ledger_rejections"].integer(),
          "Failed confirmation or timeout became a rejection");
  }
  SequenceEvidence properties("property", "g", scope);
  properties.evaluate("a", input, expected, false, identity);
  check(!properties.evaluate("a", input, expected, true, identity) &&
            properties.evaluate("a", expected, expected, true, identity),
        "Observed size was generalized to an unseen input");
}

void check_prerequisites() {
  const auto qualified = Json::parse(R"([
    {"id":"a"},{"id":"b"},{"id":"c"},{"id":"d"},{"id":"e"},{"id":"f"}])");
  const auto shortlist = Json::parse(R"([{"id":"a"}])");
  const KeyRules keys{{"a", KeyEffect::stable_runs},
                      {"b", KeyEffect::permutation},
                      {"c", KeyEffect::permutation},
                      {"d", KeyEffect::stable_global}};
  const OrderRules order{{"a", OrderLaw::subsequence},
                         {"b", OrderLaw::sort_ascending_bytes},
                         {"c", OrderLaw::reverse},
                         {"d", OrderLaw::subsequence},
                         {"e", OrderLaw::subsequence}};
  // Compare the prefix set and count against a forward reference over every
  // ordered path. Include a same-port subsequence that may drop input keys.
  for (auto policy :
       {DistinctOrder::any, DistinctOrder::ascending, DistinctOrder::first}) {
    for (size_t depth = 1; depth <= 3; ++depth) {
      auto proof =
          find_prerequisites(qualified, shortlist, keys, order, policy, depth,
                             default_sequence_budget(qualified.size(), depth));
      size_t count = 0;
      std::set<std::string> prefixes;
      std::vector<std::string> ancestors;
      auto enumerate = [&](auto &&enumerate, const Json &path,
                           const KeyFacts &input) -> void {
        for (auto row : qualified.items()) {
          auto next = path.clone(), id = row["id"];
          auto law = order.find(id.text());
          auto output =
              after_keys(input,
                         {path.size(), path.size() + 1,
                          law == order.end() ? OrderLaw::unknown : law->second},
                         key_effect(keys, id.text()));
          next.push(id);
          ancestors.push_back(canonical(next));
          if (meets_distinct(output, policy)) {
            ++count;
            prefixes.insert(ancestors.begin(), ancestors.end());
          }
          if (next.size() < depth)
            enumerate(enumerate, next, output);
          ancestors.pop_back();
        }
      };
      enumerate(enumerate, Json::array(), KeyFacts{});
      check(!proof.exhausted && proof.completed == count &&
                proof.prefixes == prefixes,
            "Backward prerequisite search disagreed with forward proof paths");
    }
  }
  auto limited = find_prerequisites(qualified, shortlist, keys, order,
                                    DistinctOrder::any, 2, 3);
  check(limited.exhausted && limited.trials.size() == 3 &&
            limited.completed == 1,
        "Budget was replenished after widening or partial completion was lost");
}
} // namespace
int main(int argc, char **argv) try {
  if (argc == 2 && std::string_view(argv[1]) == "--probe")
    return serve_operations({reverse_records, unique_records});
  check_writer_choices();
  check_backward_writer_choices();
  check_small_port_graphs();
  check_order_obligations();
  check_distinct_obligations();
  check_evidence_scope();
  check_prerequisites();
  check(default_sequence_budget(5, 3) == 256 &&
            default_sequence_budget(6, 2) == 256 &&
            default_sequence_budget(6, 3) == 258 &&
            default_sequence_budget(8, 3) == 584 &&
            default_sequence_budget(10000, 3) == 584,
        "Default search budget changed the old frontier or exceeded the pilot "
        "cap");
  const auto first = Json::parse(
      R"([{"input":["a","b","c","a","b"],"output":["c","b","a"]}])");
  auto a = decide(first, 6);
  check(a["status"].text() == "selected" &&
            canonical(a["selected"]) == R"(["b","a"])" &&
            a["attempts"].size() == 6,
        "Missing composed dependency");
  auto other = first.clone();
  other.at(0).set("output", Json::parse(R"(["b","a","c"])"));
  auto b = decide(other, 6);
  check(b["status"].text() == "selected" &&
            canonical(b["selected"]) == R"(["a","b"])",
        "Lost opposite order");
  auto empty =
      decide(Json::parse(R"([{"input":["a","a"],"output":["a"]}])"), 6);
  check(empty["status"].text() == "ambiguous" && !empty.contains("selected"),
        "Underdetermined goal was admitted");
  auto cut = decide(other, 4);
  check(cut["status"].text() == "search_budget_exhausted" &&
            cut["matched_paths"].size() && !cut.contains("selected"),
        "Incomplete search committed its first plausible match");
  std::cout
      << "Both operation orders, ambiguity and post-match exhaustion passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

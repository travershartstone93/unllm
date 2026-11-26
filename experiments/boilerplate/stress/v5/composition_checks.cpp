// USB-independent tests of composition, ambiguity and bounded-search reporting.
#include "unllm/json.h"

#include "composition_probe.h"
#include "composition_search.h"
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
} // namespace
int main(int argc, char **argv) try {
  if (argc == 2 && std::string_view(argv[1]) == "--probe")
    return serve_operations({reverse_records, unique_records});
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

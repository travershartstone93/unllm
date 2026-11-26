#include "state_search.h"
#include "unique_fifo.hpp"
#include <iostream>

using namespace state_synthesis;
int main() try {
  using Queue = unllm::UniqueFifo<std::string>;
  const Calls<Queue> methods{{{"add", "remove"}, {"take"}},
                             {&Queue::push, &Queue::cancel},
                             {&Queue::pop}};
  const auto data = J::parse(R"({
    "version":1,
    "events":[{"id":"put","signature":"value_bool"},{"id":"cancel","signature":"value_bool"},
              {"id":"next","signature":"unit_optional"},{"id":"pause","signature":"unit_ack"},
              {"id":"resume","signature":"unit_ack"}],
    "traces":[[],[["A","put","backup",true],["B","put","backup",true],["A","cancel","backup",true],
                  ["B","pause",null,null],["B","next",null,null],["A","put","local",true],
                  ["A","next",null,"local"],["B","resume",null,null],["B","next",null,"backup"]]]})");
  const auto g = goal_from(data);
  const auto physical =
      J::parse(R"({"collection_scope":"owner","flag_scope":"owner","handlers":{
    "put":{"call":"add","guard":"always"},"cancel":{"call":"remove","guard":"always"},
    "next":{"call":"take","guard":"if_clear"},"pause":{"flag":"set"},"resume":{"flag":"clear"}}})");
  const auto correct = policy_from(physical, g.events, methods.names);
  auto matches = [&](const Policy &p) {
    Store<Queue> s;
    for (const auto &event : g.traces[1])
      if (advance(s, event.input, g.events, p, methods).dump() !=
          event.expected.dump())
        return false;
    return true;
  };
  require(matches(correct),
          "Qualified historical collection failed the two-receiver trace");
  auto mutant = correct;
  mutant.collection_per_owner = false;
  require(!matches(mutant), "Shared collection escaped detection");
  mutant = correct;
  mutant.flag_per_owner = false;
  require(!matches(mutant), "Shared guard escaped detection");
  mutant = correct;
  mutant.handlers[2].guard = Guard::if_set;
  require(!matches(mutant), "Inverted condition escaped detection");
  require(policy_json(correct, g.events, methods.names).dump() ==
              physical.dump(),
          "Policy round-trip changed meaning");
  auto short_goal = g;
  short_goal.traces.resize(1);
  auto incomplete = search(short_goal, methods, 1);
  require(incomplete["status"].text() == "search_budget_exhausted" &&
              incomplete["matching"].integer() == 1 &&
              !incomplete.contains("policy"),
          "Premature selection on budget exhaustion");
  auto ambiguous = search(short_goal, methods, 16384);
  require(ambiguous["status"].text() == "ambiguous" &&
              ambiguous["visited"].integer() == 3888,
          "Missing exhaustive ambiguity result");
  const auto witness = ambiguous["witness"];
  Store<Queue> a, b;
  auto left = policy_from(witness["first_policy"], g.events, methods.names),
       right = policy_from(witness["second_policy"], g.events, methods.names);
  J u, v;
  for (auto entry : witness["input"].items()) {
    auto event = parse_step(entry, g.events, false);
    u = advance(a, event, g.events, left, methods);
    v = advance(b, event, g.events, right, methods);
  }
  require(u.dump() != v.dump() && u.dump() == witness["first"].dump() &&
              v.dump() == witness["second"].dump(),
          "Invalid counterexample");
  for (size_t omit = 0; omit + 1 < witness["input"].size(); ++omit) {
    Store<Queue> x, y;
    for (size_t i = 0; i < witness["input"].size(); ++i) {
      if (i == omit)
        continue;
      auto step = parse_step(witness["input"].at(i), g.events, false);
      u = advance(x, step, g.events, left, methods);
      v = advance(y, step, g.events, right, methods);
    }
    require(u.dump() == v.dump(), "Redundant event in clarification");
  }
  append_answer(short_goal,
                J::parse(R"([["A","put","job"],["A","next",null]])"),
                J::string("job"));
  require(!short_goal.traces.back().front().observed &&
              short_goal.traces.back().back().observed,
          "Incorrect observed outputs");
  auto guided = search(short_goal, methods, 16384);
  require(guided["matching"].integer() > 0 &&
              guided["matching"].integer() < ambiguous["matching"].integer(),
          "Final-only answer failed to constrain the search");
  std::cout << "Two-owner behavior, guard mutations, budget and executable "
               "ambiguity witness passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

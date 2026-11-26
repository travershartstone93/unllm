// The sandbox instantiates this search with the ordinary emitter's actual
// class.
#pragma once
#include "state_policy.h"
#include <cstdint>
#include <optional>
#include <random>

namespace state_synthesis {
template <class Q> struct Calls {
  Methods names;
  std::vector<bool (Q::*)(const std::string &)> boolean;
  std::vector<std::optional<std::string> (Q::*)()> optional;
};
template <class Q> struct Store {
  std::map<std::string, Q> collections;
  std::map<std::string, bool> flags;
};
template <class Q>
J advance(Store<Q> &store, const Step &s, const Interface &events,
          const Policy &p, const Calls<Q> &calls) {
  const auto sig = events[s.event].signature;
  const auto &h = p.handlers[s.event];
  auto &flag = store.flags[p.flag_per_owner ? s.owner : ""];
  if (sig == Signature::unit_ack) {
    if (h.write != Write::keep)
      flag = h.write == Write::set;
    return J();
  }
  if ((h.guard == Guard::if_clear && flag) ||
      (h.guard == Guard::if_set && !flag))
    return sig == Signature::value_bool ? J::boolean(false) : J();
  auto &q = store.collections[p.collection_per_owner ? s.owner : ""];
  if (sig == Signature::value_bool)
    return J::boolean((q.*calls.boolean.at(h.method))(s.value));
  auto item = (q.*calls.optional.at(h.method))();
  return item ? J::string(*item) : J();
}

template <class Visit>
bool enumerate(const Interface &events, const Methods &m, Policy &p, size_t i,
               Visit &visit) {
  if (i == events.size())
    return visit(p);
  auto &h = p.handlers[i];
  auto sig = events[i].signature;
  if (sig == Signature::unit_ack) {
    for (auto w : {Write::keep, Write::clear, Write::set}) {
      h.write = w;
      if (!enumerate(events, m, p, i + 1, visit))
        return false;
    }
  } else {
    for (size_t method = 0; method < choices(m, sig).size(); ++method) {
      h.method = method;
      for (auto g : {Guard::always, Guard::if_clear, Guard::if_set}) {
        h.guard = g;
        if (!enumerate(events, m, p, i + 1, visit))
          return false;
      }
    }
  }
  return true;
}
inline J event_json(const Step &s, const Interface &events) {
  auto row = J::array();
  row.push(J::string(s.owner));
  row.push(J::string(events[s.event].id));
  row.push(events[s.event].signature == Signature::value_bool
               ? J::string(s.value)
               : J());
  return row;
}
template <class Q>
J distinguish(const Interface &events, const Calls<Q> &calls,
              const std::vector<Policy> &plans) {
  // A witness is an actually executed prefix. Failure to find one is
  // inconclusive.
  std::minstd_rand rng(950329);
  size_t comparisons = 0;
  for (int trial = 0; trial < 32; ++trial) {
    std::vector<Step> steps;
    for (size_t n = 0; n < 100; ++n) {
      auto owner = "receiver" + std::to_string(rng() % 3);
      size_t event = rng() % events.size();
      steps.push_back({owner, event, "v" + std::to_string(rng() % 3)});
    }
    Store<Q> control;
    std::vector<J> reference;
    for (const auto &s : steps)
      reference.push_back(advance(control, s, events, plans[0], calls));
    for (size_t i = 1; i < plans.size(); ++i) {
      if (++comparisons > 8192)
        return J();
      Store<Q> alternative;
      for (size_t n = 0; n < steps.size(); ++n) {
        auto output = advance(alternative, steps[n], events, plans[i], calls);
        if (output.dump() == reference[n].dump())
          continue;
        auto witness = J::object(), prefix = J::array();
        std::vector<Step> question(steps.begin(), steps.begin() + n + 1);
        auto last = [&](const Policy &p, const std::vector<Step> &seq) {
          Store<Q> store;
          J value;
          for (const auto &s : seq)
            value = advance(store, s, events, p, calls);
          return value;
        };
        // Keep the final event fixed and delete dispensable setup events.
        for (size_t j = 0; j + 1 < question.size();) {
          auto shorter = question;
          shorter.erase(shorter.begin() + j);
          if (last(plans[0], shorter).dump() !=
              last(plans[i], shorter).dump()) {
            question = std::move(shorter);
            j = 0;
          } else
            ++j;
        }
        for (const auto &s : question)
          prefix.push(event_json(s, events));
        witness.set("input", prefix);
        witness.set("first", last(plans[0], question));
        witness.set("second", last(plans[i], question));
        witness.set("first_policy", policy_json(plans[0], events, calls.names));
        witness.set("second_policy",
                    policy_json(plans[i], events, calls.names));
        return witness;
      }
    }
  }
  return J();
}
template <class Q>
J search(const Goal &g, const Calls<Q> &calls, size_t budget) {
  size_t visited = 0, first_match = 0;
  std::vector<Policy> matched;
  std::vector<size_t> rejected(g.traces.size());
  auto visit = [&](const Policy &p) {
    if (visited == budget)
      return false;
    ++visited;
    for (size_t i = 0; i < g.traces.size(); ++i) {
      Store<Q> store;
      for (const auto &o : g.traces[i]) {
        const auto actual = advance(store, o.input, g.events, p, calls);
        if (o.observed && actual.dump() != o.expected.dump()) {
          ++rejected[i];
          return true;
        }
      }
    }
    if (matched.empty())
      first_match = visited;
    matched.push_back(p);
    return true;
  };
  bool finished = true;
  for (bool collection : {false, true})
    for (bool flag : {false, true}) {
      if (!finished)
        break;
      Policy p{collection, flag, std::vector<Handler>(g.events.size())};
      finished = enumerate(g.events, calls.names, p, 0, visit);
    }
  auto result = J::object(), losses = J::array();
  for (auto n : rejected)
    losses.push(J::number(n));
  result.set("rejected_by_first_failing_trace", losses);
  result.set("visited", J::number(visited));
  result.set("matching", J::number(matched.size()));
  result.set("first_match_visit", J::number(first_match));
  std::string status;
  if (!finished)
    status = "search_budget_exhausted";
  else if (matched.empty())
    status = "no_match_within_scope";
  else if (matched.size() == 1) {
    status = "selected";
    result.set("policy", policy_json(matched[0], g.events, calls.names));
  } else {
    auto witness = distinguish(g.events, calls, matched);
    status = witness.null() ? "equivalence_unresolved" : "ambiguous";
    if (!witness.null())
      result.set("witness", witness);
  }
  result.set("status", J::string(status));
  return result;
}
template <class Q>
int run_search(int argc, char **argv, const Calls<Q> &calls) {
  if (argc != 3)
    return 2;
  try {
    auto input = input_file(argv[1]);
    auto g = goal_from(input["goal"]);
    if (input.contains("clarification")) {
      const auto c = input["clarification"];
      keys(c, {"input", "answer"});
      append_answer(g, c["input"], c["answer"]);
    }
    auto budget = input["budget"].integer();
    require(budget > 0 && budget <= 16384, "Invalid search budget");
    output_file(argv[2], search(g, calls, static_cast<size_t>(budget)));
    return 0;
  } catch (const std::exception &) {
    return 1;
  }
}
} // namespace state_synthesis

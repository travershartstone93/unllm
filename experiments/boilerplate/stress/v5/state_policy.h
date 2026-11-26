// A bounded IR for unary methods, guarded calls, and boolean assignment.
#pragma once
#include "state_io.h"
#include <array>
#include <map>
#include <set>

namespace state_synthesis {
using namespace state_io;
inline void keys(const J &j, std::initializer_list<std::string> allowed) {
  require(j.is_object(), "Expected an object");
  std::set<std::string> wanted(allowed);
  require(j.size() == wanted.size(), "Missing or extra fields");
  for (const auto &[name, v] : j.members())
    require(wanted.count(name), "Unexpected field " + name);
}
struct Observation {
  Step input;
  J expected;
  bool observed = true;
};
using Trace = std::vector<Observation>;
struct Goal {
  Interface events;
  std::vector<Trace> traces;
};
inline void validate_output(Signature kind, const J &value) {
  if (kind == Signature::value_bool)
    require(value.is_boolean(), "Expected a boolean observation");
  else if (kind == Signature::unit_ack)
    require(value.null(), "Expected a null acknowledgement");
  else if (!value.null())
    word(value, true);
}
// A clarification supplies only the last result; preceding events still
// execute.
inline void append_answer(Goal &g, const J &input, const J &answer) {
  require(input.is_array() && input.size() && input.size() <= 100,
          "Invalid clarification input");
  Trace t;
  for (auto s : input.items())
    t.push_back({parse_step(s, g.events, false), J(), false});
  validate_output(g.events[t.back().input.event].signature, answer);
  t.back().observed = true;
  t.back().expected = answer;
  g.traces.push_back(std::move(t));
}
inline Goal goal_from(const J &j) {
  keys(j, {"version", "events", "traces"});
  require(j["version"].is_integer() && j["version"].dump() == "1",
          "Unknown goal version");
  Goal g;
  auto events = j["events"], traces = j["traces"];
  require(events.is_array() && events.size() == 5,
          "Expected five typed events");
  std::map<std::string, Signature> kinds{
      {"value_bool", Signature::value_bool},
      {"unit_optional", Signature::unit_optional},
      {"unit_ack", Signature::unit_ack}};
  std::map<Signature, int> counts;
  std::set<std::string> ids;
  for (auto e : events.items()) {
    keys(e, {"id", "signature"});
    auto id = word(e["id"]);
    auto kind = kinds.find(word(e["signature"]));
    require(ids.insert(id).second && kind != kinds.end(),
            "Unknown signature or duplicate event ID");
    g.events.push_back({id, kind->second});
    ++counts[kind->second];
  }
  require(counts[Signature::value_bool] == 2 &&
              counts[Signature::unit_optional] == 1 &&
              counts[Signature::unit_ack] == 2,
          "Unsupported event signature inventory");
  require(traces.is_array() && traces.size() && traces.size() <= 16,
          "Expected one to sixteen traces");
  for (auto t : traces.items()) {
    require(t.is_array() && t.size() <= 100, "Invalid goal trace length");
    Trace trace;
    for (auto row : t.items()) {
      auto step = parse_step(row, g.events, true);
      const auto value = row.at(3);
      validate_output(g.events[step.event].signature, value);
      trace.push_back({step, value});
    }
    g.traces.push_back(std::move(trace));
  }
  return g;
}
enum class Guard { always, if_clear, if_set };
enum class Write { keep, clear, set };
inline constexpr std::array<const char *, 3> guards{"always", "if_clear",
                                                    "if_set"},
    writes{"keep", "clear", "set"};
struct Handler {
  size_t method = 0;
  Guard guard = Guard::always;
  Write write = Write::keep;
};
struct Policy {
  bool collection_per_owner = false, flag_per_owner = false;
  std::vector<Handler> handlers;
};
struct Methods {
  std::vector<std::string> boolean, optional;
};
inline const std::vector<std::string> &choices(const Methods &m,
                                               Signature kind) {
  return kind == Signature::value_bool ? m.boolean : m.optional;
}
inline bool per_owner(const J &s) {
  require(s.text() == "owner" || s.text() == "shared", "Unknown storage scope");
  return s.text() == "owner";
}
inline Policy policy_from(const J &j, const Interface &events,
                          const Methods &methods) {
  keys(j, {"collection_scope", "flag_scope", "handlers"});
  Policy p{per_owner(j["collection_scope"]), per_owner(j["flag_scope"]), {}};
  auto h = j["handlers"];
  require(h.is_object() && h.size() == events.size(),
          "Missing or extra event handler");
  for (const auto &e : events) {
    const auto item = h[e.id];
    Handler rule;
    if (e.signature == Signature::unit_ack) {
      keys(item, {"flag"});
      auto i = std::find(writes.begin(), writes.end(), item["flag"].text());
      require(i != writes.end(), "Unknown flag assignment");
      rule.write = Write(i - writes.begin());
    } else {
      keys(item, {"call", "guard"});
      const auto &ops = choices(methods, e.signature);
      auto m = std::find(ops.begin(), ops.end(), item["call"].text());
      auto g = std::find(guards.begin(), guards.end(), item["guard"].text());
      require(m != ops.end() && g != guards.end(),
              "Unknown method, incompatible return type or guard");
      rule.method = m - ops.begin();
      rule.guard = Guard(g - guards.begin());
    }
    p.handlers.push_back(rule);
  }
  return p;
}
inline J policy_json(const Policy &p, const Interface &events,
                     const Methods &m) {
  auto j = J::object(), handlers = J::object();
  j.set("collection_scope",
        J::string(p.collection_per_owner ? "owner" : "shared"));
  j.set("flag_scope", J::string(p.flag_per_owner ? "owner" : "shared"));
  for (size_t i = 0; i < events.size(); ++i) {
    auto h = J::object();
    const auto &rule = p.handlers.at(i);
    auto sig = events[i].signature;
    if (sig == Signature::unit_ack)
      h.set("flag", J::string(writes.at(size_t(rule.write))));
    else {
      h.set("call", J::string(choices(m, sig).at(rule.method)));
      h.set("guard", J::string(guards.at(size_t(rule.guard))));
    }
    handlers.set(events[i].id, h);
  }
  j.set("handlers", handlers);
  return j;
}
} // namespace state_synthesis

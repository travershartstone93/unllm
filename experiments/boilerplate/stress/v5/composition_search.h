#pragma once
#include "sequence_distinct.h"
#include "sequence_domain.h"
#include "sequence_evidence.h"
#include "sequence_order.h"
#include "transfer_support.h"
#include <map>

namespace v5 {
inline constexpr size_t shortlist_limit = 8;
// One-, two- and three-operation paths in the supported small shortlist.
inline constexpr size_t sequence_budget_limit =
    shortlist_limit + shortlist_limit * shortlist_limit +
    shortlist_limit * shortlist_limit * shortlist_limit;
struct SearchOptions {
  size_t depth = 3, budget = 256;
  std::string exclude;
};
enum class DistinctSearch { forward, screened, deferred };
inline size_t default_sequence_budget(size_t fanout, size_t depth) {
  size_t total = 0, width = 1;
  for (size_t level = 0; level < depth && fanout; ++level) {
    if (width > (sequence_budget_limit - total) / fanout)
      return sequence_budget_limit;
    width *= fanout;
    total += width;
  }
  return std::max(SearchOptions{}.budget, total);
}
struct Examples {
  Json inputs, outputs;
  std::optional<Order> required_order;
  std::optional<DistinctOrder> distinct;
  bool refined() const { return required_order || distinct; }
  bool unordered() const { return distinct == DistinctOrder::any; }
};
inline Examples read_examples(const Json &goal) {
  Examples result{Json::array(), Json::array(), {}, {}};
  if (canonical(goal["version"]) == "3") {
    fields_only(goal, {"version", "input", "output", "examples", "distinct"});
    result.distinct = read_distinct(goal["distinct"]);
  } else if (canonical(goal["version"]) == "2") {
    fields_only(goal,
                {"version", "input", "output", "examples", "output_order"});
    result.required_order = read_order(goal["output_order"]);
  } else {
    fields_only(goal, {"version", "input", "output", "examples"});
    if (canonical(goal["version"]) != "1")
      throw Unsupported("Unsupported sequence goal version");
  }
  if (goal["input"].text() != "strings" || goal["output"].text() != "strings")
    throw Unsupported("Only strings-to-strings goals are supported");
  auto examples = goal["examples"];
  if (!examples.is_array() || !examples.size() || examples.size() > 16)
    throw Unsupported("Expected one to sixteen examples");
  std::map<std::string, std::string> observed;
  for (const auto &item : examples.items()) {
    fields_only(item, {"input", "output"});
    if (!in_domain(item["input"]) || !in_domain(item["output"]))
      throw Unsupported("Example outside the bounded ASCII record domain");
    if (result.required_order &&
        !ordered_records(item["output"], *result.required_order))
      throw Unsupported("Expected output contradicts the required ordering");
    if (result.distinct && !valid_distinct_example(
                               item["input"], item["output"], *result.distinct))
      throw Unsupported("Example contradicts the distinct-record requirement");
    auto expected =
        canonical(comparison_rows(item["output"], result.unordered()));
    auto [it, inserted] = observed.emplace(canonical(item["input"]), expected);
    if (!inserted && it->second != expected)
      throw Unsupported("Conflicting outputs for the same input");
    if (inserted) {
      result.inputs.push(item["input"]);
      result.outputs.push(item["output"]);
    }
  }
  return result;
}

inline Json apply_operation(Process &probe, size_t index, const Json &samples,
                            Deadline deadline) {
  auto request = Json::object();
  request.set("index", Json::number(index));
  request.set("samples", samples);
  probe.reset_output_budget();
  probe.write(request.dump() + "\n", deadline);
  auto result = Json::parse(probe.line(deadline));
  check(result.is_array() && result.size() == samples.size(),
        "Invalid probe response");
  for (auto rows : result.items())
    check(in_domain(rows), "Provider left the evaluation domain");
  return result;
}

// Enumerate all ordered paths, including repeated operations. A finite witness
// bank can disprove equivalence between matching plans, but cannot prove it.
inline Json discover(Process &probe, const Json &pool, const Examples &goal,
                     const Json &witnesses, const SearchOptions &options,
                     SequenceEvidence *evidence = nullptr,
                     Process *verifier = nullptr, const OrderRules &rules = {},
                     bool backward_order = false,
                     const KeyRules &key_rules = {},
                     DistinctSearch distinct_search = DistinctSearch::forward,
                     const std::set<std::string> *needed_prefixes = nullptr) {
  const bool deferred = distinct_search == DistinctSearch::deferred;
  auto samples = goal.inputs.clone();
  for (auto input : witnesses.items()) {
    check(in_domain(input), "Invalid ambiguity witness");
    samples.push(input);
  }
  struct Node {
    Json path, values;
    KeyFacts keys;
  };
  std::vector<Node> frontier{{Json::array(), samples, {}}};
  auto attempts = Json::array(), matches = Json::array(),
       chosen = Json::array();
  std::map<std::string, size_t> behaviors;
  // The identity competes as an explanation even though the emitter requires
  // at least one observable transformation.
  const bool identity_possible =
      !goal.refined() && canonical(goal.inputs) == canonical(goal.outputs);
  if (identity_possible)
    behaviors.emplace(digest(samples), 0);
  const auto deadline = after_ms(30000);
  bool exhausted = false;
  size_t probe_batches = 0, skipped = 0, shared = 0, chosen_general_filters = 0;
  for (size_t depth = 1; depth <= options.depth && !exhausted; ++depth) {
    std::vector<Node> next;
    for (const auto &node : frontier) {
      // These alternatives agree byte for byte on this particular parent's
      // grouped value. Discard the observation before visiting another parent.
      Json grouped_observation;
      for (size_t i = 0; i < pool.size(); ++i) {
        if ((evidence || goal.refined()) &&
            std::chrono::steady_clock::now() >= deadline)
          throw ResourceLimit("Sequence search deadline exceeded");
        auto path = node.path.clone();
        path.push(pool.at(i)["id"]);
        if (needed_prefixes && !needed_prefixes->contains(canonical(path)))
          continue;
        if (attempts.size() >= options.budget) {
          exhausted = true;
          break;
        }
        bool discharged = true;
        KeyFacts next_keys;
        bool equivalent = false;
        if (goal.distinct) {
          auto id = pool.at(i)["id"].text();
          const auto effect = key_effect(key_rules, id);
          const auto law = rules.find(id);
          next_keys =
              after_keys(node.keys,
                         {depth - 1, depth,
                          law == rules.end() ? OrderLaw::unknown : law->second},
                         effect);
          discharged = meets_distinct(next_keys, *goal.distinct);
          equivalent = deferred && node.keys.grouped &&
                       (effect == KeyEffect::stable_global ||
                        effect == KeyEffect::stable_runs);
        }
        if (goal.required_order) {
          const OrderedValue need{depth, *goal.required_order};
          const auto calls = order_calls(path, rules);
          discharged = backward_order ? proves_backward(calls, need)
                                      : forward_order(calls) == need;
        }
        auto apply = [&](const Json &batch, bool confirm) {
          check(!confirm || verifier,
                "Independent confirmation probe unavailable");
          ++probe_batches;
          return apply_operation(confirm ? *verifier : probe, i, batch,
                                 deadline);
        };
        std::optional<Json> evaluated;
        if ((backward_order || distinct_search != DistinctSearch::forward) &&
            !discharged && depth == options.depth)
          ++skipped;
        else if (equivalent && grouped_observation.is_array()) {
          evaluated = grouped_observation;
          ++shared;
        } else if (evidence)
          evaluated = evidence->evaluate(pool.at(i)["id"].text(), node.values,
                                         goal.outputs, depth == options.depth,
                                         apply, goal.unordered());
        else
          evaluated = apply(node.values, false);
        if (equivalent && evaluated)
          grouped_observation = *evaluated;
        bool match = discharged && evaluated.has_value();
        for (size_t j = 0; match && j < goal.outputs.size(); ++j)
          if (canonical(comparison_rows(evaluated->at(j), goal.unordered())) !=
              canonical(
                  comparison_rows(goal.outputs.at(j), goal.unordered()))) {
            match = false;
            break;
          }
        auto attempt = Json::object();
        attempt.set("bindings", path);
        attempt.set("matches_goal", Json::boolean(match));
        if (goal.required_order)
          attempt.set("order_discharged", Json::boolean(discharged));
        if (goal.distinct)
          attempt.set("distinct_discharged", Json::boolean(discharged));
        if (match) {
          auto observations = *evaluated;
          if (goal.unordered()) {
            observations = Json::array();
            for (auto rows : evaluated->items())
              observations.push(comparison_rows(rows, true));
          }
          const auto signature = digest(observations);
          attempt.set("observation_sha256", Json::string(signature));
          behaviors.emplace(signature, depth);
          matches.push(path);
          if (!chosen.size() ||
              (deferred && path.size() == chosen.size() &&
               next_keys.general_filters < chosen_general_filters)) {
            chosen = path;
            chosen_general_filters = next_keys.general_filters;
          }
        }
        attempts.push(attempt);
        if (depth < options.depth)
          next.push_back({path, evaluated.value(), next_keys});
      }
      if (exhausted)
        break;
    }
    frontier = std::move(next);
  }
  auto report = Json::object();
  std::string status = "selected";
  if (exhausted)
    status = "search_budget_exhausted";
  else if (behaviors.size() > 1)
    status = "ambiguous";
  else if (identity_possible)
    status = "identity_requires_clarification";
  else if (!matches.size())
    status = goal.refined() ? "no_certified_match_within_scope"
                            : "no_match_within_scope";
  if (goal.required_order) {
    report.set("order_probe_batches", Json::number(probe_batches));
    report.set("order_terminal_skips", Json::number(skipped));
  }
  if (goal.distinct) {
    report.set("distinct_probe_batches", Json::number(probe_batches));
    report.set("distinct_terminal_skips", Json::number(skipped));
    report.set("grouped_observations_shared", Json::number(shared));
  }
  report.set("status", Json::string(status));
  report.set("attempts", attempts);
  report.set("matched_paths", matches);
  report.set("observed_behaviors", Json::number(behaviors.size()));
  if (status == "selected")
    report.set("selected", chosen);
  return report;
}
} // namespace v5

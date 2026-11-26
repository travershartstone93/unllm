#pragma once
#include "sequence_domain.h"
#include "sequence_evidence.h"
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
};
inline Examples read_examples(const Json &goal) {
  fields_only(goal, {"version", "input", "output", "examples"});
  if (canonical(goal["version"]) != "1" || goal["input"].text() != "strings" ||
      goal["output"].text() != "strings")
    throw Unsupported("Only version 1 strings-to-strings goals are supported");
  auto examples = goal["examples"];
  if (!examples.is_array() || !examples.size() || examples.size() > 16)
    throw Unsupported("Expected one to sixteen examples");
  std::map<std::string, std::string> observed;
  Examples result{Json::array(), Json::array()};
  for (const auto &item : examples.items()) {
    fields_only(item, {"input", "output"});
    if (!in_domain(item["input"]) || !in_domain(item["output"]))
      throw Unsupported("Example outside the bounded ASCII record domain");
    auto [it, inserted] =
        observed.emplace(canonical(item["input"]), canonical(item["output"]));
    if (!inserted && it->second != canonical(item["output"]))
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
                     Process *verifier = nullptr) {
  auto samples = goal.inputs.clone();
  for (auto input : witnesses.items()) {
    check(in_domain(input), "Invalid ambiguity witness");
    samples.push(input);
  }
  struct Node {
    Json path, values;
  };
  std::vector<Node> frontier{{Json::array(), samples}};
  auto attempts = Json::array(), matches = Json::array(),
       chosen = Json::array();
  std::map<std::string, size_t> behaviors;
  // The identity competes as an explanation even though the emitter requires
  // at least one observable transformation.
  if (canonical(goal.inputs) == canonical(goal.outputs))
    behaviors.emplace(digest(samples), 0);
  const auto deadline = after_ms(30000);
  bool exhausted = false;
  for (size_t depth = 1; depth <= options.depth && !exhausted; ++depth) {
    std::vector<Node> next;
    for (const auto &node : frontier) {
      for (size_t i = 0; i < pool.size(); ++i) {
        if (evidence && std::chrono::steady_clock::now() >= deadline)
          throw ResourceLimit("Sequence search deadline exceeded");
        if (attempts.size() >= options.budget) {
          exhausted = true;
          break;
        }
        auto path = node.path.clone();
        path.push(pool.at(i)["id"]);
        auto apply = [&](const Json &batch, bool confirm) {
          check(!confirm || verifier,
                "Independent confirmation probe unavailable");
          return apply_operation(confirm ? *verifier : probe, i, batch,
                                 deadline);
        };
        std::optional<Json> evaluated;
        if (evidence)
          evaluated =
              evidence->evaluate(pool.at(i)["id"].text(), node.values,
                                 goal.outputs, depth == options.depth, apply);
        else
          evaluated = apply(node.values, false);
        bool match = evaluated.has_value();
        for (size_t j = 0; match && j < goal.outputs.size(); ++j)
          if (canonical(evaluated->at(j)) != canonical(goal.outputs.at(j))) {
            match = false;
            break;
          }
        auto attempt = Json::object();
        attempt.set("bindings", path);
        attempt.set("matches_goal", Json::boolean(match));
        if (match) {
          const auto signature = digest(*evaluated);
          attempt.set("observation_sha256", Json::string(signature));
          behaviors.emplace(signature, depth);
          matches.push(path);
          if (!chosen.size())
            chosen = path;
        }
        attempts.push(attempt);
        if (depth < options.depth)
          next.push_back({path, evaluated.value()});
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
  else if (canonical(goal.inputs) == canonical(goal.outputs))
    status = "identity_requires_clarification";
  else if (!matches.size())
    status = "no_match_within_scope";
  report.set("status", Json::string(status));
  report.set("attempts", attempts);
  report.set("matched_paths", matches);
  report.set("observed_behaviors", Json::number(behaviors.size()));
  if (status == "selected")
    report.set("selected", chosen);
  return report;
}
} // namespace v5

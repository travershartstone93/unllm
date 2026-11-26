// Independent staged check. Compile against the pinned implementation headers.
// Read the planner's claims and test them by calling the actual functions.
#include "miner_reverse_record_bytes.hpp"
#include "text_ops.hpp"
#include "unllm/json.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>

using Json = unllm::json::Value;
using Rows = std::vector<std::string>;
using Op = Rows (*)(const Rows &);
namespace {
const std::map<std::string, Op> operations{
    {"sort_lines", [](const Rows &r) { return bricks::sorted(r); }},
    {"reverse_order", [](const Rows &r) { return bricks::reversed(r); }},
    {"adjacent_unique", [](const Rows &r) { return bricks::consecutive(r); }},
    {"unique_lines", bricks::unique},
    {"nonempty_lines", [](const Rows &r) { return bricks::nonempty(r); }},
    {"reverse_record_bytes",
     [](const Rows &r) { return brick_miner::reverse_record_bytes(r); }}};
Json read(const char *file) {
  std::ifstream input(file);
  if (!input)
    throw std::runtime_error("Cannot open receipt");
  return Json::parse(std::string(std::istreambuf_iterator<char>(input), {}));
}
bool correct_distinct(const Rows &input, Rows output,
                      const std::string &order) {
  Rows reference;
  for (const auto &s : input)
    if (std::find(reference.begin(), reference.end(), s) == reference.end())
      reference.push_back(s);
  if (order != "first-occurrence")
    std::sort(reference.begin(), reference.end());
  if (order == "any")
    std::sort(output.begin(), output.end());
  return reference == output;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 3)
    throw std::runtime_error("Usage: order-verifier GOAL DECISION");
  const auto goal = read(argv[1]), decision = read(argv[2]);
  const auto requirement = goal["output_order"];
  auto comparator = requirement["comparator"].text(),
       direction = requirement["direction"].text();
  const bool distinct = goal.contains("distinct");
  const auto policy = goal["distinct"]["order"].text();
  if (distinct && (goal["distinct"]["equality"].text() != "bytewise" ||
                   (policy != "any" && policy != "ascending" &&
                    policy != "first-occurrence")))
    throw std::runtime_error("Unknown distinct contract in test goal");
  if (!distinct &&
      ((comparator != "ascii-bytewise" && comparator != "ascii-length") ||
       (direction != "ascending" && direction != "descending")))
    throw std::runtime_error("Unknown order in test goal");
  std::vector<Rows> inputs{{}}, layer{{}};
  for (int length = 1; length <= 4; ++length) {
    std::vector<Rows> next;
    for (const auto &prefix : layer)
      for (auto word : {"", "x", "ba", "ab", "A"}) {
        auto records = prefix;
        records.emplace_back(word);
        next.push_back(std::move(records));
      }
    inputs.insert(inputs.end(), next.begin(), next.end());
    layer = std::move(next);
  }
  size_t certified = 0, refuted = 0, inconclusive = 0;
  const auto attempts = decision["attempts"];
  if (!attempts.is_array() || !attempts.size())
    throw std::runtime_error("No paths to check");
  for (auto attempt : attempts.items()) {
    const auto verdict =
        attempt[distinct ? "distinct_discharged" : "order_discharged"];
    if (!verdict.is_boolean())
      throw std::runtime_error("Missing verdict");
    const bool claimed = verdict.flag();
    std::vector<Op> calls;
    for (auto name : attempt["bindings"].items())
      calls.push_back(operations.at(name.text()));
    bool witness = false;
    for (const auto &input : inputs) {
      auto records = input;
      for (auto op : calls)
        records = op(records);
      if (distinct && !correct_distinct(input, records, policy)) {
        if (claimed)
          throw std::runtime_error("Counterexample to " +
                                   attempt["bindings"].dump());
        witness = true;
      }
      for (size_t i = 1; !distinct && i < records.size(); ++i) {
        auto &a = records[i - 1], &b = records[i];
        bool inversion = comparator == "ascii-length"
                             ? (direction == "ascending" ? a.size() > b.size()
                                                         : a.size() < b.size())
                             : (direction == "ascending" ? a > b : a < b);
        if (inversion) {
          if (claimed)
            throw std::runtime_error("Counterexample to " +
                                     attempt["bindings"].dump());
          witness = true;
        }
      }
    }
    if (claimed)
      ++certified;
    else if (witness)
      ++refuted;
    else
      ++inconclusive;
  }
  auto out = Json::object();
  out.set("paths", Json::number(attempts.size()));
  out.set("inputs_per_path", Json::number(inputs.size()));
  out.set("certified_paths_checked", Json::number(certified));
  out.set("uncertified_with_counterexample", Json::number(refuted));
  out.set("uncertified_without_bounded_counterexample",
          Json::number(inconclusive));
  std::cout << out.dump() << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

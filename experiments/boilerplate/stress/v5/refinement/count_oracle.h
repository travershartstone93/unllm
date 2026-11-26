#pragma once

#include "wire.h"
#include <algorithm>

namespace refinement {
inline std::int64_t count_above(const Json &input, std::int64_t threshold) {
  const auto values = input_values(input);
  return std::ranges::count_if(values,
                               [=](auto value) { return value > threshold; });
}

inline Json example(const Json &input, std::int64_t output) {
  auto row = Json::object();
  row.set("input", input);
  row.set("output", Json::string(std::to_string(output)));
  return row;
}

inline void check_seed(const Json &seed, const auto &expected) {
  if (seed["input"].text() != "ints" || seed["output"].text() != "int" ||
      !seed["examples"].is_array() || !seed["examples"].size())
    throw std::runtime_error("Unsupported public count seed");
  bool empty_input = false;
  for (auto row : seed["examples"].items()) {
    const auto input = row["input"];
    if (expected(input) != integer(row["output"]))
      throw std::runtime_error("Seed contradicts the count contract");
    empty_input |= !input.size();
  }
  if (!empty_input)
    throw std::runtime_error("Seed needs the empty sequence case");
}

inline void cases_at_length(const std::vector<std::int64_t> &alphabet,
                            std::size_t limit,
                            std::vector<std::int64_t> &prefix,
                            std::size_t remaining, Json &cases) {
  if (!remaining) {
    if (cases.size() == limit)
      throw std::runtime_error("Public case cap exceeded");
    auto input = Json::array();
    for (auto number : prefix)
      input.push(Json::string(std::to_string(number)));
    cases.push(input);
    return;
  }
  for (auto number : alphabet) {
    prefix.push_back(number);
    cases_at_length(alphabet, limit, prefix, remaining - 1, cases);
    prefix.pop_back();
  }
}

struct CountDomain {
  std::int64_t threshold;
  Json inputs;
};

inline CountDomain count_domain(const Json &study) {
  const auto task = study["task"], domain = study["public_domain"];
  if (study["schema"].text() != "unllm.h4a-refinement-study/1" ||
      task["input"].text() != "ints" || task["output"].text() != "int" ||
      task["aggregate"].text() != "count" || task["predicate"].text() != "gt" ||
      !task["max_input_items"].is_integer() ||
      task["max_input_items"].integer() != 64)
    throw std::runtime_error("Unsupported public count contract");
  const auto alphabet = input_values(domain["alphabet"]);
  const auto max_items = domain["max_items"].integer();
  const auto limit = domain["cases"].integer();
  if (alphabet.empty() || !std::ranges::is_sorted(alphabet) ||
      std::ranges::adjacent_find(alphabet) != alphabet.end() ||
      !domain["max_items"].is_integer() || max_items < 0 || max_items > 64 ||
      !domain["cases"].is_integer() || limit < 1 || limit > 128)
    throw std::runtime_error("Invalid finite public domain");

  auto cases = Json::array();
  std::vector<std::int64_t> prefix;
  for (std::int64_t len = 0; len <= max_items; ++len)
    cases_at_length(alphabet, static_cast<std::size_t>(limit), prefix,
                    static_cast<std::size_t>(len), cases);
  if (cases.size() != static_cast<std::size_t>(limit))
    throw std::runtime_error("Public domain disagrees with its case count");
  return {integer(task["threshold"]), cases};
}
} // namespace refinement

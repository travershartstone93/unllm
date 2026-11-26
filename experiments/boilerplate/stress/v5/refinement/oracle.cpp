#include "wire.h"
#include <algorithm>
#include <iostream>

namespace {
using namespace refinement;

std::int64_t count_above(const Json &input, std::int64_t threshold) {
  const auto values = input_values(input);
  return std::ranges::count_if(values,
                               [=](auto value) { return value > threshold; });
}

void cases_at_length(const std::vector<std::int64_t> &alphabet,
                     std::int64_t threshold, std::size_t limit,
                     std::vector<std::int64_t> &prefix, std::size_t remaining,
                     Json &cases) {
  if (!remaining) {
    if (cases.size() == limit)
      throw std::runtime_error("Public case cap exceeded");
    auto input = Json::array();
    for (auto number : prefix)
      input.push(Json::string(std::to_string(number)));
    auto example = Json::object();
    example.set("input", input);
    example.set("output",
                Json::string(std::to_string(count_above(input, threshold))));
    cases.push(example);
    return;
  }
  for (auto number : alphabet) {
    prefix.push_back(number);
    cases_at_length(alphabet, threshold, limit, prefix, remaining - 1, cases);
    prefix.pop_back();
  }
}

Json public_suite(const Json &study, const Json &seed) {
  const auto task = study["task"], domain = study["public_domain"];
  if (study["schema"].text() != "unllm.h4a-refinement-study/1" ||
      task["input"].text() != "ints" || task["output"].text() != "int" ||
      task["aggregate"].text() != "count" || task["predicate"].text() != "gt" ||
      !task["max_input_items"].is_integer() ||
      task["max_input_items"].integer() != 64 ||
      seed["input"].text() != "ints" || seed["output"].text() != "int" ||
      !seed["examples"].is_array() || !seed["examples"].size())
    throw std::runtime_error("Unsupported public count contract");
  const auto threshold = integer(task["threshold"]);
  bool empty_input = false;
  for (auto example : seed["examples"].items()) {
    const auto input = example["input"];
    if (count_above(input, threshold) != integer(example["output"]))
      throw std::runtime_error("Seed contradicts the count contract");
    empty_input |= !input.size();
  }
  if (!empty_input)
    throw std::runtime_error("Seed needs the empty sequence case");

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
    cases_at_length(alphabet, threshold, static_cast<std::size_t>(limit),
                    prefix, static_cast<std::size_t>(len), cases);
  if (cases.size() != static_cast<std::size_t>(limit))
    throw std::runtime_error("Public domain disagrees with its case count");
  return cases;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 3)
    throw std::runtime_error("Usage: v5-refinement-oracle STUDY SEED");
  std::cout << public_suite(refinement::read_json(argv[1]),
                            refinement::read_json(argv[2]))
                   .dump()
            << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

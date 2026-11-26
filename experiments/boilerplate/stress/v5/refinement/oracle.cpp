#include "count_oracle.h"
#include <iostream>

int main(int argc, char **argv) try {
  using namespace refinement;
  if (argc != 3)
    throw std::runtime_error("Usage: v5-refinement-oracle STUDY SEED");
  const auto domain = count_domain(read_json(argv[1]));
  const auto expected = [&](const Json &input) {
    return count_above(input, domain.threshold);
  };
  check_seed(read_json(argv[2]), expected);
  auto cases = Json::array();
  for (auto input : domain.inputs.items())
    cases.push(example(input, expected(input)));
  std::cout << cases.dump() << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

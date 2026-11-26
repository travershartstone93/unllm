#include "wire.h"
#include <iostream>

std::int64_t algorithm(std::vector<std::int64_t> values);

int main(int argc, char **argv) try {
  using namespace refinement;
  if (argc != 3)
    throw std::runtime_error("Usage: program INPUT_JSON OUTPUT_JSON");
  const auto count = algorithm(input_values(read_json(argv[1])));
  std::ofstream output(argv[2], std::ios::binary);
  output.exceptions(std::ios::failbit | std::ios::badbit);
  output << Json::string(std::to_string(count)).dump() << '\n';
  output.close();
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

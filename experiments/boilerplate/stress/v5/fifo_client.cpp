// Compiled only against the generated public header. Expected results live in
// the verifier.
#include "work_queue.hpp"
#include <cstdint>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  std::ifstream input(argv[1]);
  std::ofstream output(argv[2]);
  std::optional<WorkQueue> a, b;
  std::string receiver, action;
  std::int64_t value;
  while (input >> receiver >> action >> value) {
    if (receiver != "A" && receiver != "B")
      return 2;
    auto &queue = receiver == "A" ? a : b;
    if (action == "open" && !queue) {
      queue.emplace();
      output << "open";
    } else if (!queue)
      return 2;
    else if (action == "close") {
      queue.reset();
      output << "closed";
    } else if (action == "offer")
      output << std::boolalpha << queue->offer(value);
    else if (action == "withdraw")
      output << std::boolalpha << queue->withdraw(value);
    else if (action == "claim") {
      const auto item = queue->claim();
      if (item)
        output << *item;
      else
        output << "empty";
    } else
      return 2;
    output << '\n';
  }
  output.close();
  return input.eof() && output && !a && !b ? 0 : 1;
}

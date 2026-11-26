#include "generated.hpp"

int main() {
  constexpr I largest_root = 3037000499;
  constexpr I largest_square = 9223372030926249001;
  if (algorithm({largest_root, 0}) != Seq{largest_square, largest_square} ||
      algorithm({-largest_root}) != Seq{largest_square} ||
      algorithm(Seq(64, 65536)).back() != I{274877906944})
    return 1;

  const auto rejects_overflow = [](const Seq &input) {
    try {
      algorithm(input);
    } catch (const std::overflow_error &) {
      return true;
    }
    return false;
  };
  return rejects_overflow({largest_root + 1}) &&
                 rejects_overflow({largest_root, largest_root})
             ? 0
             : 1;
}

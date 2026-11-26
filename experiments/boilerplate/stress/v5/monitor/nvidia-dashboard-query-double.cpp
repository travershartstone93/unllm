#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string_view>
#include <thread>

int main(int argc, char **argv) {
  constexpr std::string_view uuid = "GPU-00000000-0000-0000-0000-000000000001";
  const auto *locale = std::getenv("LC_ALL");
  if (argc != 4 || std::string_view(argv[1]).substr(0, 5) != "--id=" ||
      std::string_view(argv[1]).substr(5) != uuid ||
      std::string_view(argv[2]) != "--query-gpu=uuid,temperature.gpu" ||
      std::string_view(argv[3]) != "--format=csv,noheader,nounits" || !locale ||
      std::string_view(locale) != "C")
    return 2;
  int count = 0;
  std::ifstream("temperature-count") >> count;
  std::ofstream("temperature-count") << count + 1 << '\n';
  std::string mode;
  std::ifstream("temperature-mode") >> mode;
  if (mode == "slow") {
    std::ofstream("child-started") << "ready\n";
    std::this_thread::sleep_for(std::chrono::seconds(4));
    std::ofstream("child-completed") << "finished\n";
  } else if (mode != "sequence") {
    return 2;
  }
  constexpr std::string_view reports[] = {"N/A", "48.250", "48.75", "garbled",
                                          "50",  "50.010", "50.210"};
  if (count < 0 || std::size(reports) <= static_cast<std::size_t>(count))
    return 2;
  std::cout << uuid << ", " << reports[count] << '\n';
  // The last response looks valid but the tool reports failure.
  return count == 6;
}

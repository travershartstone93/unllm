#include "component.hpp"
#include "generated.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

namespace {
class PendingOutput {
public:
  explicit PendingOutput(const fs::path &target) {
    auto name = (target.parent_path() / ".unllm-output-XXXXXX").string();
    if (!::mkdtemp(name.data()))
      throw std::runtime_error("Cannot create output workspace");
    directory = std::move(name);
  }

  ~PendingOutput() {
    std::error_code error;
    fs::remove(path(), error);
    fs::remove(directory, error);
  }

  fs::path path() const { return directory / "result"; }

private:
  fs::path directory;
};
} // namespace

int main(int argc, char **argv) try {
  if (argc != 3)
    return 2;
  constexpr std::size_t max_records = 64;
  constexpr std::size_t max_width = 65536;
  if (!fs::is_regular_file(argv[1]) ||
      fs::file_size(argv[1]) > max_records * (max_width + 1))
    throw std::runtime_error("Input is missing, nonregular or too large");

  const auto records = bricks::lines(argv[1]);
  const auto lengths = bricks::lengths(records);
  if (lengths.size() > max_records ||
      std::any_of(lengths.begin(), lengths.end(),
                  [](auto n) { return n > max_width; }))
    throw std::runtime_error(
        "Record count or width exceeds the input contract");

  const auto result = algorithm(lengths);
  const PendingOutput pending(argv[2]);
  unllm::write_json_sequence(pending.path().c_str(), result);
  fs::rename(pending.path(), argv[2]);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

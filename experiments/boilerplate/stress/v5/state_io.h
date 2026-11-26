// Wire format shared by the fixed-goal harness and emitted applications.
#pragma once
#include "unllm/json.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace state_io {
using J = unllm::json::Value;
inline void require(bool condition, const std::string &message) {
  if (!condition)
    throw std::runtime_error(message);
}
inline std::string word(const J &v, bool empty_allowed = false) {
  const auto s = v.text();
  require(v.is_string() && (empty_allowed || !s.empty()) && s.size() <= 64 &&
              std::all_of(s.begin(), s.end(),
                          [](unsigned char c) { return c >= 32 && c <= 126; }),
          "Expected a bounded printable ASCII string");
  return s;
}
enum class Signature { value_bool, unit_optional, unit_ack };
struct Event {
  std::string id;
  Signature signature;
};
using Interface = std::vector<Event>;
struct Step {
  std::string owner;
  size_t event;
  std::string value;
};
inline Step parse_step(const J &step, const Interface &events, bool observed) {
  require(step.is_array() && step.size() == (observed ? 4u : 3u),
          "Incorrect event arity");
  auto owner = word(step.at(0)), id = word(step.at(1));
  auto found = std::find_if(events.begin(), events.end(),
                            [&](const auto &e) { return e.id == id; });
  require(found != events.end(), "Unknown event ID");
  std::string value;
  if (found->signature == Signature::value_bool)
    value = word(step.at(2), true);
  else
    require(step.at(2).null(), "Unexpected argument on a zero-argument event");
  return {owner, static_cast<size_t>(found - events.begin()), value};
}
inline J input_file(const char *path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  const auto length = file.tellg();
  require(length >= 0 && length <= 8 * 1024 * 1024,
          "Unreadable or oversized input");
  std::string bytes(static_cast<size_t>(length), '\0');
  file.seekg(0);
  file.read(bytes.data(), length);
  require(bool(file), "Input read failed");
  return J::parse(bytes);
}
inline void output_file(const char *path, const J &result) {
  std::ofstream file(path, std::ios::binary);
  file.exceptions(std::ios::badbit | std::ios::failbit);
  file << result.dump() << '\n';
  file.close();
}
template <class Machine>
int run_file(int argc, char **argv, const Interface &events) {
  if (argc != 3)
    return 2;
  try {
    auto input = input_file(argv[1]);
    require(input.is_array() && input.size() <= 65536, "Invalid event list");
    Machine machine;
    auto result = J::array();
    for (auto entry : input.items())
      result.push(machine.step(parse_step(entry, events, false)));
    output_file(argv[2], result);
    return 0;
  } catch (const std::exception &) {
    return 1;
  }
}
} // namespace state_io

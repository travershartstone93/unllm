#include "simulation.h"
#include <charconv>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace monitor {
namespace {
class ScriptedClock final : public Clock {
public:
  Milliseconds tick{0};
  Milliseconds now() const override { return tick; }
};

class SimulatedCpu final : public CpuSource {
public:
  std::optional<PercentBasisPoints> value;
  std::size_t reads = 0;

  std::optional<PercentBasisPoints> read() override {
    ++reads;
    return value;
  }
};

std::int64_t integer(const std::string &token) {
  std::int64_t number = 0;
  const auto end = token.data() + token.size();
  const auto parsed = std::from_chars(token.data(), end, number);
  if (parsed.ec != std::errc{} || parsed.ptr != end)
    throw std::runtime_error("Expected an integer: " + token);
  return number;
}

Milliseconds time(const std::string &token) {
  const auto instant = integer(token);
  if (instant < 0)
    throw std::runtime_error("Expected a nonnegative clock value");
  return Milliseconds{instant};
}

const char *name(Status status) {
  switch (status) {
  case Status::waiting:
    return "waiting";
  case Status::sampled:
    return "sampled";
  case Status::invalid_sample:
    return "invalid_sample";
  case Status::clock_regressed:
    return "clock_regressed";
  case Status::stopped:
    return "stopped";
  }
  throw std::logic_error("Unknown poll status");
}

void observe(std::ostream &out, Status status, const SimulatedCpu &source,
             const Monitor &monitor) {
  out << name(status) << '|' << source.reads << '|';
  const char *separator = "";
  for (const auto &sample : monitor.history()) {
    out << separator << sample.at.count() << ':' << sample.reading.value;
    separator = ",";
  }
  out << '\n';
}

std::string execute_script(std::istream &input, Configuration config) {
  std::string line, verb, timestamp, value, extra;
  if (!std::getline(input, line))
    throw std::runtime_error("Missing start time");
  std::istringstream start(line);
  if (!(start >> verb >> timestamp) || verb != "start" || start >> extra)
    throw std::runtime_error("Expected start and a time in milliseconds");
  ScriptedClock clock;
  clock.tick = time(timestamp);
  SimulatedCpu source;
  Monitor monitor(clock, source, config);
  std::ostringstream output;
  std::size_t events = 0;
  while (std::getline(input, line)) {
    if (++events > 1024)
      throw std::runtime_error("Simulation event limit exceeded");
    std::istringstream row(line);
    if (!(row >> verb))
      throw std::runtime_error("Expected a poll or stop event");
    if (verb == "stop" && !(row >> extra)) {
      monitor.stop();
      observe(output, Status::stopped, source, monitor);
    } else if (verb == "poll" && (row >> timestamp >> value) &&
               !(row >> extra)) {
      clock.tick = time(timestamp);
      source.value = value == "unavailable"
                         ? std::optional<PercentBasisPoints>{}
                         : PercentBasisPoints{integer(value)};
      observe(output, monitor.poll(), source, monitor);
    } else {
      throw std::runtime_error("Expected a poll or stop event");
    }
  }
  if (input.bad())
    throw std::runtime_error("Cannot read simulation script");
  return output.str();
}
} // namespace

int simulate(int argc, char **argv, Configuration config) try {
  if (argc != 3)
    throw std::runtime_error("Usage: program SCRIPT OUTPUT");
  std::ifstream input(argv[1], std::ios::binary);
  if (!input)
    throw std::runtime_error("Cannot open simulation script");
  const auto transcript = execute_script(input, config);
  std::ofstream output;
  output.exceptions(std::ios::failbit | std::ios::badbit);
  output.open(argv[2], std::ios::binary);
  output << transcript;
  output.close();
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
} // namespace monitor

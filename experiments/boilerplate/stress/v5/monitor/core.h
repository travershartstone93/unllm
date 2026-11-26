#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>

namespace monitor {
using Milliseconds = std::chrono::duration<std::int64_t, std::milli>;

struct PercentBasisPoints {
  std::int64_t value;
};
struct Sample {
  Milliseconds at;
  PercentBasisPoints reading;
};
struct Configuration {
  Milliseconds cadence;
  std::size_t capacity;
};

class Clock {
public:
  virtual ~Clock() = default;
  virtual Milliseconds now() const = 0;
};

class CpuSource {
public:
  virtual ~CpuSource() = default;
  virtual std::optional<PercentBasisPoints> read() = 0;
};

enum class Status {
  waiting,
  sampled,
  invalid_sample,
  clock_regressed,
  stopped
};

class Monitor {
public:
  Monitor(const Clock &clock, CpuSource &source, Configuration config);
  Monitor(const Monitor &) = delete;
  Monitor &operator=(const Monitor &) = delete;

  Status poll();
  void stop() { stopped_ = true; }
  const std::deque<Sample> &history() const { return history_; }

private:
  const Clock &clock_;
  CpuSource &source_;
  Configuration config_;
  Milliseconds start_, last_seen_;
  std::int64_t sampled_slot_ = 0;
  bool stopped_ = false;
  std::deque<Sample> history_;
};
} // namespace monitor

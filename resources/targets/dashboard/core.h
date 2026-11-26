#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <stdexcept>

namespace monitor {
using Milliseconds = std::chrono::duration<std::int64_t, std::milli>;

struct PercentBasisPoints {
  std::int64_t value;
};
struct MemoryBytes {
  std::int64_t value;
};
template <class Reading> struct SamplePoint {
  Milliseconds at;
  Reading reading;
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

template <class Reading> class Source {
public:
  virtual ~Source() = default;
  virtual std::optional<Reading> read() = 0;
};

enum class Status {
  waiting,
  sampled,
  invalid_sample,
  clock_regressed,
  stopped
};

const char *status_name(Status status);
bool valid(PercentBasisPoints reading);
bool valid(MemoryBytes reading);

template <class Reading> class Series {
public:
  Series(const Clock &clock, Source<Reading> &source, Configuration config)
      : clock_(clock), source_(source), config_(config), start_(clock.now()),
        last_seen_(start_) {
    if (config.capacity == 0 || config.cadence.count() <= 0 ||
        start_.count() < 0)
      throw std::invalid_argument("Invalid monitor configuration");
  }
  Series(const Series &) = delete;
  Series &operator=(const Series &) = delete;

  Status poll() {
    if (stopped_)
      return Status::stopped;
    const auto now = clock_.now();
    if (now < last_seen_)
      return Status::clock_regressed;
    last_seen_ = now;
    // A late poll can advance several slots without shifting the phase.
    const auto slot = (now - start_) / config_.cadence;
    if (slot <= sampled_slot_)
      return Status::waiting;
    sampled_slot_ = slot;

    const auto sample = source_.read();
    if (!sample || !valid(*sample))
      return Status::invalid_sample;
    history_.push_back({now, *sample});
    if (history_.size() > config_.capacity)
      history_.pop_front();
    return Status::sampled;
  }

  void stop() { stopped_ = true; }
  const std::deque<SamplePoint<Reading>> &history() const { return history_; }

private:
  const Clock &clock_;
  Source<Reading> &source_;
  Configuration config_;
  Milliseconds start_, last_seen_;
  std::int64_t sampled_slot_ = 0;
  bool stopped_ = false;
  std::deque<SamplePoint<Reading>> history_;
};

using CpuSource = Source<PercentBasisPoints>;
using Monitor = Series<PercentBasisPoints>;
using MemorySource = Source<MemoryBytes>;
using MemoryHistory = Series<MemoryBytes>;
} // namespace monitor

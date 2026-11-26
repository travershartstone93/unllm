#include "core.h"
#include <stdexcept>

namespace monitor {
Monitor::Monitor(const Clock &clock, CpuSource &source, Configuration config)
    : clock_(clock), source_(source), config_(config), start_(clock.now()),
      last_seen_(start_) {
  if (config.capacity == 0 || config.cadence.count() <= 0 || start_.count() < 0)
    throw std::invalid_argument("Invalid monitor configuration");
}

Status Monitor::poll() {
  if (stopped_)
    return Status::stopped;
  const auto now = clock_.now();
  if (now < last_seen_)
    return Status::clock_regressed;
  last_seen_ = now;
  // Count cadence slots from the start so a late poll cannot shift the phase.
  const auto slot = (now - start_) / config_.cadence;
  if (slot <= sampled_slot_)
    return Status::waiting;
  sampled_slot_ = slot;

  const auto sample = source_.read();
  if (!sample || sample->value < 0 || sample->value > 10000)
    return Status::invalid_sample;
  history_.push_back({now, *sample});
  if (history_.size() > config_.capacity)
    history_.pop_front();
  return Status::sampled;
}
} // namespace monitor

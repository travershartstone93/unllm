#include "core.h"

namespace monitor {
bool valid(PercentBasisPoints reading) {
  return reading.value >= 0 && reading.value <= 10000;
}

bool valid(MemoryBytes reading) { return reading.value >= 0; }

const char *status_name(Status status) {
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
} // namespace monitor

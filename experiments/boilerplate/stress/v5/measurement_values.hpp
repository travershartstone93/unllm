#pragma once
#include <cstdint>
#include <utility>
#include <vector>

namespace unllm::generated {
enum class MeasurementRole { record_byte_length, record_xxh32_seed_zero };
enum class MeasurementUnit { byte, not_applicable };

template <MeasurementRole Role, MeasurementUnit Unit> class Measurements {
public:
  explicit Measurements(std::vector<std::int64_t> values)
      : values_(std::move(values)) {}

  const std::vector<std::int64_t> &values() const { return values_; }

private:
  std::vector<std::int64_t> values_;
};
} // namespace unllm::generated

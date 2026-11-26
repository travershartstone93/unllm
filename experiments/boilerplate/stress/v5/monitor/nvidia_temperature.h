#pragma once
#include <QProcess>
#include <QTimer>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace monitor {
struct GpuMilliCelsius {
  std::int64_t value;
};

enum class TemperatureStatus {
  reading,
  unavailable,
  invalid_response,
  query_failed,
  deadline,
  output_limit
};

struct TemperatureResult {
  TemperatureStatus status;
  std::optional<GpuMilliCelsius> value;
};

TemperatureResult parse_nvidia_temperature(std::string_view device,
                                           std::string_view record);

class NvidiaTemperatureReader : public QObject {
public:
  using Completion = std::function<void(TemperatureResult)>;

  explicit NvidiaTemperatureReader(std::string device,
                                   QString program = "/usr/bin/nvidia-smi",
                                   int timeout_ms = 1500);
  ~NvidiaTemperatureReader() override;

  // Use the owning event loop. An active query never starts a second child.
  bool request(Completion completion);
  bool busy() const { return active_; }
  // Cancel the owned process and discard its completion callback.
  void cancel();

private:
  void collect();
  void stop_with(TemperatureStatus reason);
  void finish(TemperatureResult result);

  std::string device_;
  QByteArray output_;
  qsizetype received_ = 0;
  bool active_ = false;
  std::optional<TemperatureStatus> interrupted_;
  Completion completion_;
  QTimer deadline_;
  QProcess process_;
};
} // namespace monitor

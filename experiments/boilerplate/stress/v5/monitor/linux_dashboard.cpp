#include "linux_dashboard.h"
#include "linux_metrics.h"
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <iostream>
#include <string_view>

namespace monitor {
namespace {
class SteadyClock final : public Clock {
public:
  Milliseconds now() const override {
    return std::chrono::duration_cast<Milliseconds>(
        std::chrono::steady_clock::now() - origin_);
  }

private:
  const std::chrono::steady_clock::time_point origin_ =
      std::chrono::steady_clock::now();
};

template <class Reading> class ObservedSource final : public Source<Reading> {
public:
  explicit ObservedSource(Source<Reading> &source) : source_(source) {}
  std::optional<Reading> read() override {
    ++reads_;
    return source_.read();
  }
  qint64 reads() const { return reads_; }

private:
  Source<Reading> &source_;
  qint64 reads_ = 0;
};

int record_probe(QApplication &app, Dashboard &window,
                 const ObservedSource<PercentBasisPoints> &cpu,
                 const ObservedSource<MemoryBytes> &memory,
                 DashboardConfig config, const char *path) {
  app.setQuitOnLastWindowClosed(false);
  QJsonArray ticks, reads_at_close;
  bool closing = false, settled = false, post_close = false;
  int cpu_attempts = 0, memory_attempts = 0;
  const auto observe = [&](Status cpu_status, Status memory_status) {
    if (closing) {
      post_close = true;
      return;
    }
    if (cpu_status == Status::waiting && memory_status == Status::waiting)
      return;
    const auto progressed = [](Status value) {
      return value == Status::sampled || value == Status::invalid_sample;
    };
    cpu_attempts += progressed(cpu_status);
    memory_attempts += progressed(memory_status);
    ticks.append(window.displayed(cpu_status, memory_status));
    if (cpu_attempts < 4 || memory_attempts < 4)
      return;
    closing = true;
    reads_at_close = {cpu.reads(), memory.reads()};
    window.close();
    const auto cadence =
        std::max(config.cpu.cadence.count(), config.memory.cadence.count());
    QTimer::singleShot(cadence + config.timer_ms, &app, [&] {
      settled = true;
      app.quit();
    });
  };
  window.start([] {}, observe);
  QTimer::singleShot(7000, &app, &QApplication::quit);
  const auto exit = app.exec();
  if (exit != 0 || !settled)
    throw std::runtime_error("Linux dashboard probe did not complete");
  const QJsonObject closed{
      {"timer_running", window.timer_running()},
      {"post_close_callback", post_close},
      {"reads_at_close", reads_at_close},
      {"reads_after_close", QJsonArray{cpu.reads(), memory.reads()}}};
  const QJsonObject result{{"units", window.units()},
                           {"ticks", ticks},
                           {"closed", closed},
                           {"graph_ink", window.graph_ink()}};
  QFile output(QString::fromLocal8Bit(path));
  const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
  if (!output.open(QIODevice::WriteOnly) ||
      output.write(bytes) != bytes.size() || !output.flush())
    throw std::runtime_error("Cannot write Linux dashboard observations");
  return 0;
}
} // namespace

int run_linux_dashboard(int argc, char **argv, DashboardConfig config) try {
  const bool probe = argc == 3 && std::string_view(argv[1]) == "--probe";
  if (!probe && argc != 1)
    throw std::invalid_argument("Usage: program [--probe OUTPUT]");
  const auto *output = probe ? argv[2] : nullptr;
  QApplication app(argc, argv);
  SteadyClock clock;
  LinuxCpu linux_cpu;
  LinuxMemory linux_memory;
  ObservedSource<PercentBasisPoints> cpu(linux_cpu);
  ObservedSource<MemoryBytes> memory(linux_memory);
  Dashboard window(clock, cpu, memory, config);
  window.show();
  if (probe)
    return record_probe(app, window, cpu, memory, config, output);
  window.start([] {}, [](Status, Status) {});
  return app.exec();
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
} // namespace monitor

#include "nvidia_dashboard.h"
#include "linux_metrics.h"
#include "nvidia_temperature.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <algorithm>
#include <iostream>
#include <memory>

namespace monitor {
namespace {
class SteadyClock final : public Clock {
public:
  SteadyClock() { elapsed_.start(); }
  Milliseconds now() const override { return Milliseconds{elapsed_.elapsed()}; }

private:
  QElapsedTimer elapsed_;
};

using TemperatureObserver = std::function<void(QJsonObject)>;
using DashboardObserver = std::function<void(Status, Status)>;

class TemperatureDashboard final : public Dashboard {
public:
  TemperatureDashboard(const Clock &clock, CpuSource &cpu, MemorySource &memory,
                       DashboardConfig config, Configuration temperature,
                       const std::string &device)
      : Dashboard(clock, cpu, memory, config), clock_(clock),
        config_(temperature), start_(clock.now()),
        plot_("GPU temperature", "millicelsius", QColor("#82b8ff"), 200000,
              this),
        label_(device.empty() ? "No GPU selected"
                              : "Waiting for GPU temperature",
               this) {
    if (config_.cadence.count() <= 0 || config_.capacity == 0)
      throw std::invalid_argument("Invalid temperature configuration");
    if (!device.empty())
      reader_ = std::make_unique<NvidiaTemperatureReader>(device);
    layout()->addWidget(&plot_);
    layout()->addWidget(&label_);
    resize(560, 480);
  }

  void start_sampling(DashboardObserver dashboard, TemperatureObserver gpu) {
    Dashboard::start([] {},
                     [this, dashboard = std::move(dashboard),
                      gpu = std::move(gpu)](Status cpu, Status ram) {
                       poll_temperature(gpu);
                       dashboard(cpu, ram);
                     });
  }

  bool gpu_configured() const { return bool(reader_); }
  bool gpu_busy() const { return reader_ && reader_->busy(); }
  qint64 gpu_requests() const { return requests_; }
  QString gpu_label() const { return label_.text(); }
  QJsonArray gpu_points() const { return plot_.samples(); }
  QJsonArray all_units() const {
    auto result = units();
    result.append(plot_.unit());
    return result;
  }
  QJsonArray all_ink() {
    auto result = graph_ink();
    result.append(plot_.has_ink());
    return result;
  }

protected:
  void closeEvent(QCloseEvent *event) override {
    closed_ = true;
    if (reader_)
      reader_->cancel();
    Dashboard::closeEvent(event);
  }

private:
  void poll_temperature(const TemperatureObserver &observer) {
    if (!reader_ || closed_)
      return;
    const auto now = clock_.now();
    const auto slot = (now - start_) / config_.cadence;
    if (slot <= attempted_slot_)
      return;
    attempted_slot_ = slot;
    if (reader_->request([this, now, observer](TemperatureResult result) {
          if (!closed_)
            accept_temperature(now, result, observer);
        }))
      ++requests_;
  }

  void accept_temperature(Milliseconds now, TemperatureResult result,
                          const TemperatureObserver &observer) {
    const char *status = "invalid_response";
    QString label = "GPU response invalid";
    switch (result.status) {
    case TemperatureStatus::reading:
      if (result.value) {
        const auto milli = result.value->value;
        status = "reading";
        label = QStringLiteral("%1.%2 °C")
                    .arg(milli / 1000)
                    .arg(milli % 1000, 3, 10, QChar('0'));
        history_.push_back({now, *result.value});
        if (history_.size() > config_.capacity)
          history_.pop_front();
        plot_.set_history(history_);
      }
      break;
    case TemperatureStatus::unavailable:
      status = "unavailable";
      label = "GPU temperature unavailable";
      break;
    case TemperatureStatus::invalid_response:
      break;
    case TemperatureStatus::query_failed:
      status = "query_failed";
      label = "GPU temperature query failed";
      break;
    case TemperatureStatus::deadline:
      status = "deadline";
      label = "GPU temperature query timed out";
      break;
    case TemperatureStatus::output_limit:
      status = "output_limit";
      label = "GPU response too large";
      break;
    }
    label_.setText(label);
    if (observer)
      observer(QJsonObject{{"status", QString::fromLatin1(status)},
                           {"history", plot_.samples()},
                           {"label", label}});
  }

  const Clock &clock_;
  Configuration config_;
  Milliseconds start_;
  TypedPlot<GpuMilliCelsius> plot_;
  QLabel label_;
  std::deque<SamplePoint<GpuMilliCelsius>> history_;
  std::unique_ptr<NvidiaTemperatureReader> reader_;
  std::int64_t attempted_slot_ = 0;
  qint64 requests_ = 0;
  bool closed_ = false;
};

struct Arguments {
  std::string device;
  const char *output = nullptr;
  bool cancel_in_flight = false;
};

Arguments arguments(int argc, char **argv) {
  Arguments result;
  int i = 1;
  if (i + 1 < argc && std::string_view(argv[i]) == "--gpu") {
    result.device = argv[i + 1];
    if (result.device.empty())
      throw std::invalid_argument("Expected a GPU UUID");
    i += 2;
  }
  if (i + 2 == argc) {
    const std::string_view flag = argv[i];
    if (flag == "--probe" ||
        (flag == "--cancel-probe" && !result.device.empty())) {
      result.output = argv[i + 1];
      result.cancel_in_flight = flag == "--cancel-probe";
      return result;
    }
  }
  if (i == argc)
    return result;
  throw std::invalid_argument(
      "Usage: program [--gpu UUID] [--probe OUTPUT | --cancel-probe OUTPUT]");
}

int record_probe(QApplication &app, TemperatureDashboard &window,
                 DashboardConfig config, const Arguments &args) {
  app.setQuitOnLastWindowClosed(false);
  QJsonArray ticks, gpu;
  int cpu_attempts = 0, ram_attempts = 0;
  qint64 requests_at_close = 0;
  qsizetype completions_at_close = 0;
  bool closing = false, settled = false, post_close_tick = false,
       busy_at_close = false;
  window.start_sampling(
      [&](Status cpu, Status ram) {
        if (closing) {
          post_close_tick = true;
          return;
        }
        if (cpu == Status::waiting && ram == Status::waiting)
          return;
        cpu_attempts += cpu == Status::sampled || cpu == Status::invalid_sample;
        ram_attempts += ram == Status::sampled || ram == Status::invalid_sample;
        ticks.append(window.displayed(cpu, ram));
        const bool gpu_ready =
            !window.gpu_configured() ||
            (args.cancel_in_flight ? window.gpu_busy() : gpu.size() >= 7);
        if (cpu_attempts < 4 || ram_attempts < 4 || !gpu_ready)
          return;
        closing = true;
        requests_at_close = window.gpu_requests();
        completions_at_close = gpu.size();
        busy_at_close = window.gpu_busy();
        window.close();
        const auto cadence =
            std::max(config.cpu.cadence, config.memory.cadence).count();
        QTimer::singleShot(
            std::max<std::int64_t>(350, cadence + config.timer_ms), &app, [&] {
              settled = true;
              app.quit();
            });
      },
      [&](QJsonObject result) { gpu.append(result); });
  QTimer::singleShot(12000, &app, &QApplication::quit);
  if (app.exec() != 0 || !settled)
    throw std::runtime_error("Temperature dashboard probe did not complete");
  const QJsonObject closed{
      {"timer_running", window.timer_running()},
      {"post_close_tick", post_close_tick},
      {"gpu_busy_at_close", busy_at_close},
      {"gpu_busy_after_close", window.gpu_busy()},
      {"requests_at_close", requests_at_close},
      {"requests_after_close", window.gpu_requests()},
      {"completions_at_close", qint64(completions_at_close)},
      {"completions_after_close", qint64(gpu.size())}};
  const QJsonObject result{{"units", window.all_units()},
                           {"ticks", ticks},
                           {"gpu", gpu},
                           {"gpu_label", window.gpu_label()},
                           {"gpu_history", window.gpu_points()},
                           {"graph_ink", window.all_ink()},
                           {"closed", closed}};
  QFile output(QString::fromLocal8Bit(args.output));
  const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
  if (!output.open(QIODevice::WriteOnly) ||
      output.write(bytes) != bytes.size() || !output.flush())
    throw std::runtime_error("Cannot write temperature dashboard observations");
  return 0;
}
} // namespace

int run_nvidia_dashboard(int argc, char **argv, DashboardConfig config,
                         Configuration temperature) try {
  const auto args = arguments(argc, argv);
  QApplication app(argc, argv);
  SteadyClock clock;
  LinuxCpu cpu;
  LinuxMemory memory;
  TemperatureDashboard window(clock, cpu, memory, config, temperature,
                              args.device);
  window.show();
  if (args.output)
    return record_probe(app, window, config, args);
  window.start_sampling([](Status, Status) {}, {});
  return app.exec();
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
} // namespace monitor

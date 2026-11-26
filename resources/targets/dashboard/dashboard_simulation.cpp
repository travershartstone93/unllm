#include "dashboard.h"
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <limits>

namespace monitor {
namespace {
class ScriptedClock final : public Clock {
public:
  Milliseconds value{0};
  Milliseconds now() const override { return value; }
};

template <class Reading> class SimulatedSource final : public Source<Reading> {
public:
  std::optional<std::int64_t> raw;
  int reads = 0;
  std::optional<Reading> read() override {
    ++reads;
    if (raw)
      return Reading{*raw};
    return std::nullopt;
  }
};

std::int64_t integer(const QJsonValue &value) {
  constexpr auto missing = std::numeric_limits<qint64>::min();
  const auto n = value.toInteger(missing);
  if (n == missing)
    throw std::runtime_error("Expected a representable script integer");
  return n;
}

std::optional<std::int64_t> reading(const QJsonValue &value) {
  return value.isNull() ? std::optional<std::int64_t>{} : integer(value);
}

struct Frame {
  Milliseconds tick;
  std::optional<std::int64_t> cpu, memory;
};
struct Script {
  Milliseconds start;
  std::vector<Frame> frames;
  std::size_t close_after;
};

Script read_script(const char *path) {
  QFile file(QString::fromLocal8Bit(path));
  if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
    throw std::runtime_error("Cannot read a bounded dashboard script");
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject())
    throw std::runtime_error("Invalid dashboard script");
  const auto object = doc.object();
  const auto start = integer(object["start_ms"]);
  const auto close_after = integer(object["close_after"]);
  const auto frames = object["frames"].toArray();
  if (start < 0 || !object["frames"].isArray() || frames.size() > 256 ||
      close_after < 0 || close_after > frames.size())
    throw std::runtime_error("Invalid dashboard script size or timing");
  Script script{Milliseconds{start}, {}, std::size_t(close_after)};
  for (const auto &value : frames) {
    const auto frame = value.toArray();
    if (frame.size() != 3 || integer(frame[0]) < 0)
      throw std::runtime_error("Expected a timestamp and two source readings");
    script.frames.push_back({Milliseconds{integer(frame[0])}, reading(frame[1]),
                             reading(frame[2])});
  }
  return script;
}
} // namespace

int simulate_dashboard(int argc, char **argv, DashboardConfig config) try {
  if (argc != 3)
    throw std::runtime_error("Usage: program SCRIPT OUTPUT");
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  const auto script = read_script(argv[1]);
  ScriptedClock clock;
  clock.value = script.start;
  SimulatedSource<PercentBasisPoints> cpu;
  SimulatedSource<MemoryBytes> memory;
  Dashboard dashboard(clock, cpu, memory, config);
  QJsonArray ticks, graph_ink;
  std::size_t step = 0;
  bool closing = false, post_close = false, settled = false;
  const auto close = [&] {
    graph_ink = dashboard.graph_ink();
    closing = true;
    dashboard.close();
    QTimer::singleShot(25, &app, [&] {
      settled = true;
      app.quit();
    });
  };
  const auto prepare = [&] {
    if (step < script.frames.size()) {
      const auto &frame = script.frames[step++];
      clock.value = frame.tick;
      cpu.raw = frame.cpu;
      memory.raw = frame.memory;
    }
  };
  dashboard.show();
  dashboard.start(prepare, [&](Status cpu_status, Status memory_status) {
    if (closing) {
      post_close = true;
      return;
    }
    ticks.append(dashboard.displayed(cpu_status, memory_status));
    if (step == script.close_after)
      close();
  });
  if (script.close_after == 0)
    close();
  QTimer::singleShot(3000, &app, &QApplication::quit);
  app.exec();
  if (!settled)
    throw std::runtime_error(
        "Dashboard failed to close within the script deadline");
  const QJsonObject closed{{"timer_running", dashboard.timer_running()},
                           {"post_close_callback", post_close},
                           {"cpu_reads", cpu.reads},
                           {"memory_reads", memory.reads}};
  const QJsonObject result{{"units", dashboard.units()},
                           {"ticks", ticks},
                           {"closed", closed},
                           {"graph_ink", graph_ink}};
  QFile output(QString::fromLocal8Bit(argv[2]));
  const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
  if (!output.open(QIODevice::WriteOnly) ||
      output.write(bytes) != bytes.size() || !output.flush())
    throw std::runtime_error("Cannot write dashboard observations");
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
} // namespace monitor

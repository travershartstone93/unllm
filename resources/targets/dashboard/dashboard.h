#pragma once
#include "core.h"
#include <QColor>
#include <QJsonArray>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <utility>
#include <vector>

namespace monitor {
struct DashboardConfig {
  Configuration cpu, memory;
  int timer_ms;
};

class Plot : public QWidget {
public:
  Plot(QString title, QString unit, QColor color, double maximum,
       QWidget *parent);
  QJsonArray samples() const;
  const QString &unit() const { return unit_; }
  bool has_ink();

protected:
  using Point = std::pair<std::int64_t, std::int64_t>;
  void set_points(std::vector<Point> points);
  void paintEvent(QPaintEvent *) override;

private:
  QString title_, unit_;
  QColor color_;
  double maximum_;
  std::vector<Point> points_;
};

template <class Reading> class TypedPlot : public Plot {
public:
  using Plot::Plot;
  void set_history(const std::deque<SamplePoint<Reading>> &history) {
    std::vector<Point> points;
    points.reserve(history.size());
    for (const auto &sample : history)
      points.emplace_back(sample.at.count(), sample.reading.value);
    set_points(std::move(points));
  }
};

class Dashboard : public QWidget {
public:
  Dashboard(const Clock &clock, CpuSource &cpu, MemorySource &memory,
            DashboardConfig config);
  ~Dashboard() override;

  void start(std::function<void()> prepare,
             std::function<void(Status, Status)> observed);
  bool timer_running() const { return timer_.isActive(); }
  QJsonArray units() const;
  QJsonArray displayed(Status cpu, Status memory) const;
  QJsonArray graph_ink();

protected:
  void closeEvent(QCloseEvent *event) override;

private:
  void stop();
  Monitor cpu_;
  MemoryHistory memory_;
  TypedPlot<PercentBasisPoints> cpu_plot_;
  TypedPlot<MemoryBytes> memory_plot_;
  QTimer timer_;
  bool started_ = false;
};

int simulate_dashboard(int argc, char **argv, DashboardConfig config);
} // namespace monitor

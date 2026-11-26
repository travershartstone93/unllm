#include "dashboard.h"
#include <QCloseEvent>
#include <QImage>
#include <QPainter>
#include <QVBoxLayout>
#include <algorithm>

namespace monitor {
Plot::Plot(QString title, QString unit, QColor color, double maximum,
           QWidget *parent)
    : QWidget(parent), title_(std::move(title)), unit_(std::move(unit)),
      color_(color), maximum_(maximum) {
  setMinimumSize(220, 105);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void Plot::set_points(std::vector<Point> points) {
  points_ = std::move(points);
  update();
}

QJsonArray Plot::samples() const {
  QJsonArray samples;
  for (auto [time, value] : points_)
    samples.append(QJsonArray{qint64(time), qint64(value)});
  return samples;
}

void Plot::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  painter.fillRect(rect(), QColor("#17212d"));
  painter.setPen(QColor("#eaf0f7"));
  painter.drawText(12, 21,
                   title_ + QStringLiteral(" (") + unit_ + QStringLiteral(")"));
  const QRectF area = QRectF(rect()).adjusted(12, 31, -12, -12);
  painter.setPen(QColor("#4a596a"));
  painter.drawLine(area.bottomLeft(), area.bottomRight());
  if (points_.empty() || area.isEmpty())
    return;
  double ceiling = maximum_;
  if (ceiling <= 0)
    for (const auto &point : points_)
      ceiling = std::max(ceiling, double(point.second));
  ceiling = std::max(1.0, ceiling);
  const auto first = points_.front().first;
  const auto span = std::max<std::int64_t>(1, points_.back().first - first);
  QPolygonF path;
  for (const auto &[time, value] : points_) {
    const auto fraction = std::clamp(double(value) / ceiling, 0.0, 1.0);
    path.append({area.left() + area.width() * (double(time - first) / span),
                 area.bottom() - area.height() * fraction});
  }
  painter.setPen(QPen(color_, 2));
  painter.drawPolyline(path);
  painter.setBrush(color_);
  for (const auto &point : path)
    painter.drawEllipse(point, 2, 2);
}

bool Plot::has_ink() {
  QImage image(size(), QImage::Format_RGB32);
  image.fill(Qt::black);
  render(&image);
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      if (image.pixel(x, y) == color_.rgb())
        return true;
  return false;
}

Dashboard::Dashboard(const Clock &clock, CpuSource &cpu, MemorySource &memory,
                     DashboardConfig config)
    : cpu_(clock, cpu, config.cpu), memory_(clock, memory, config.memory),
      cpu_plot_("CPU utilization", "percent_basis_points", QColor("#54d9ad"),
                10000, this),
      memory_plot_("Memory used", "bytes", QColor("#ffb45f"), 0, this) {
  if (config.timer_ms <= 0)
    throw std::invalid_argument("Invalid dashboard timer interval");
  timer_.setInterval(config.timer_ms);
  timer_.setTimerType(Qt::PreciseTimer);
  setWindowTitle("System Monitor");
  auto *layout = new QVBoxLayout(this);
  layout->addWidget(&cpu_plot_);
  layout->addWidget(&memory_plot_);
  resize(560, 330);
}

Dashboard::~Dashboard() { stop(); }

void Dashboard::start(std::function<void()> prepare,
                      std::function<void(Status, Status)> observed) {
  if (started_)
    throw std::logic_error("Dashboard timer already started");
  started_ = true;
  connect(&timer_, &QTimer::timeout, this,
          [this, prepare = std::move(prepare), observed = std::move(observed)] {
            prepare();
            const auto cpu = cpu_.poll();
            const auto memory = memory_.poll();
            cpu_plot_.set_history(cpu_.history());
            memory_plot_.set_history(memory_.history());
            observed(cpu, memory);
          });
  timer_.start();
}

QJsonArray Dashboard::units() const {
  return {cpu_plot_.unit(), memory_plot_.unit()};
}

QJsonArray Dashboard::displayed(Status cpu, Status memory) const {
  return {QString::fromLatin1(status_name(cpu)),
          QString::fromLatin1(status_name(memory)), cpu_plot_.samples(),
          memory_plot_.samples()};
}

QJsonArray Dashboard::graph_ink() {
  return {cpu_plot_.has_ink(), memory_plot_.has_ink()};
}

void Dashboard::stop() {
  timer_.stop();
  cpu_.stop();
  memory_.stop();
}

void Dashboard::closeEvent(QCloseEvent *event) {
  stop();
  QWidget::closeEvent(event);
}
} // namespace monitor

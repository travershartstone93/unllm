#include "nvidia_temperature.h"
#include <QDir>
#include <QProcessEnvironment>
#include <charconv>
#include <stdexcept>
#include <utility>

namespace monitor {
namespace {
constexpr qsizetype output_limit = 1024;

std::string_view trim(std::string_view value) {
  constexpr auto whitespace = " \t\r\n";
  const auto first = value.find_first_not_of(whitespace);
  if (first == value.npos)
    return {};
  const auto last = value.find_last_not_of(whitespace);
  return value.substr(first, last - first + 1);
}

std::optional<std::string> gpu_uuid(std::string_view value) {
  if (value.size() != 40 || value.substr(0, 4) != "GPU-")
    return std::nullopt;
  std::string normalized(value);
  for (std::size_t i = 4; i < value.size(); ++i) {
    const auto c = value[i];
    if (i == 12 || i == 17 || i == 22 || i == 27) {
      if (c != '-')
        return std::nullopt;
    } else if (c >= 'A' && c <= 'F') {
      normalized[i] = char(c - 'A' + 'a');
    } else if (!((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'))) {
      return std::nullopt;
    }
  }
  return normalized;
}

std::optional<unsigned> unsigned_part(std::string_view text) {
  if (text.empty())
    return std::nullopt;
  unsigned value = 0;
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end)
    return std::nullopt;
  return value;
}

std::optional<GpuMilliCelsius> celsius(std::string_view text) {
  const auto dot = text.find('.');
  const auto whole = unsigned_part(text.substr(0, dot));
  if (!whole || *whole > 200)
    return std::nullopt;
  unsigned milli = *whole * 1000;
  if (dot != text.npos) {
    const auto fraction = text.substr(dot + 1);
    const auto part = unsigned_part(fraction);
    constexpr unsigned scale[] = {0, 100, 10, 1};
    if (!part || fraction.size() > 3)
      return std::nullopt;
    milli += *part * scale[fraction.size()];
  }
  if (milli > 200000)
    return std::nullopt;
  return GpuMilliCelsius{milli};
}
} // namespace

TemperatureResult parse_nvidia_temperature(std::string_view device,
                                           std::string_view record) {
  constexpr auto invalid = TemperatureStatus::invalid_response;
  if (record.size() > std::size_t(output_limit))
    return {invalid, {}};
  const auto row = trim(record);
  const auto comma = row.find(',');
  if (comma == row.npos || row.find_first_of("\r\n") != row.npos ||
      row.find(',', comma + 1) != row.npos)
    return {invalid, {}};
  const auto wanted = gpu_uuid(device);
  const auto actual = gpu_uuid(trim(row.substr(0, comma)));
  if (!wanted || actual != wanted)
    return {invalid, {}};
  const auto value = trim(row.substr(comma + 1));
  if (value == "N/A" || value == "[Not Supported]")
    return {TemperatureStatus::unavailable, {}};
  const auto sample = celsius(value);
  return {sample ? TemperatureStatus::reading : invalid, sample};
}

NvidiaTemperatureReader::NvidiaTemperatureReader(std::string device,
                                                 QString program,
                                                 int timeout_ms) {
  const auto uuid = gpu_uuid(device);
  if (!uuid || !QDir::isAbsolutePath(program) || timeout_ms <= 0)
    throw std::invalid_argument("Invalid NVIDIA temperature source");
  device_ = *uuid;
  process_.setProgram(std::move(program));
  process_.setArguments(
      {QStringLiteral("--id=") + QString::fromStdString(device_),
       "--query-gpu=uuid,temperature.gpu", "--format=csv,noheader,nounits"});
  QProcessEnvironment environment;
  environment.insert("LC_ALL", "C");
  process_.setProcessEnvironment(environment);
  process_.setStandardInputFile(QProcess::nullDevice());
  deadline_.setSingleShot(true);
  deadline_.setTimerType(Qt::PreciseTimer);
  deadline_.setInterval(timeout_ms);
  connect(&deadline_, &QTimer::timeout, this,
          [this] { stop_with(TemperatureStatus::deadline); });
  connect(&process_, &QProcess::readyReadStandardOutput, this,
          [this] { collect(); });
  connect(&process_, &QProcess::readyReadStandardError, this,
          [this] { collect(); });
  connect(&process_, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart && active_)
              finish({TemperatureStatus::query_failed, {}});
          });
  connect(&process_, &QProcess::finished, this,
          [this](int code, QProcess::ExitStatus status) {
            if (!active_)
              return;
            collect();
            if (interrupted_)
              finish({*interrupted_, {}});
            else if (code != 0 || status != QProcess::NormalExit)
              finish({TemperatureStatus::query_failed, {}});
            else
              finish(parse_nvidia_temperature(
                  device_, std::string_view(output_.constData(),
                                            std::size_t(output_.size()))));
          });
}

NvidiaTemperatureReader::~NvidiaTemperatureReader() {
  disconnect(&process_, nullptr, this, nullptr);
  cancel();
}

bool NvidiaTemperatureReader::request(Completion completion) {
  if (busy())
    return false;
  if (!completion)
    throw std::invalid_argument(
        "Temperature request needs a completion callback");
  active_ = true;
  received_ = 0;
  output_.clear();
  interrupted_.reset();
  completion_ = std::move(completion);
  deadline_.start();
  process_.start();
  return true;
}

void NvidiaTemperatureReader::collect() {
  const auto output = process_.readAllStandardOutput();
  const auto errors = process_.readAllStandardError();
  if (!active_ || interrupted_)
    return;
  if (output.size() > output_limit - received_ ||
      errors.size() > output_limit - received_ - output.size()) {
    stop_with(TemperatureStatus::output_limit);
    return;
  }
  received_ += output.size() + errors.size();
  output_ += output;
}

void NvidiaTemperatureReader::stop_with(TemperatureStatus reason) {
  if (active_ && !interrupted_) {
    interrupted_ = reason;
    deadline_.stop();
    process_.kill();
  }
}

void NvidiaTemperatureReader::cancel() {
  completion_ = {};
  deadline_.stop();
  if (active_)
    process_.kill();
}

void NvidiaTemperatureReader::finish(TemperatureResult result) {
  deadline_.stop();
  active_ = false;
  auto callback = std::exchange(completion_, {});
  if (callback)
    callback(result);
}
} // namespace monitor

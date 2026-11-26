#include "monitor/nvidia_temperature.h"
#include "package_record.h"
#include "transfer_support.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <chrono>
#include <iostream>
#include <thread>

namespace {
using namespace v5;
using namespace monitor;
using namespace std::chrono_literals;
constexpr std::string_view test_device =
    "GPU-00000000-0000-0000-0000-00000000000";
const fs::path oracle_path =
    fs::path(UNLLM_SOURCE_DIR) /
    "experiments/boilerplate/stress/v5/monitor/nvidia-temperature-oracle.json";

const char *name(TemperatureStatus status) {
  switch (status) {
  case TemperatureStatus::reading:
    return "reading";
  case TemperatureStatus::unavailable:
    return "unavailable";
  case TemperatureStatus::invalid_response:
    return "invalid_response";
  case TemperatureStatus::query_failed:
    return "query_failed";
  case TemperatureStatus::deadline:
    return "deadline";
  case TemperatureStatus::output_limit:
    return "output_limit";
  }
  throw std::logic_error("Unknown temperature status");
}

Json observed(TemperatureResult result) {
  auto value = Json::object();
  value.set("status", Json::string(name(result.status)));
  value.set("millicelsius",
            result.value ? Json::number(result.value->value) : Json());
  return value;
}

std::string line(const fs::path &file) {
  auto text = read_file(file);
  check(!text.empty() && text.back() == '\n', "Unterminated capture record");
  text.pop_back();
  return text;
}

std::string verify_capture(const fs::path &capture, const std::string &pin) {
  check(sha256(read_file(capture / "SHA256SUMS")) == pin,
        "Temperature capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  return line(capture / "uuid");
}

// A native process double that also checks the fixed tool arguments.
int tool_double(int argc, char **argv) {
  const auto device = std::string_view(argv[1]).substr(5);
  check(argc == 4 &&
            std::string_view(argv[2]) == "--query-gpu=uuid,temperature.gpu" &&
            std::string_view(argv[3]) == "--format=csv,noheader,nounits" &&
            qgetenv("LC_ALL") == "C" && device.starts_with(test_device) &&
            device.size() == test_device.size() + 1,
        "Unexpected temperature tool invocation");
  switch (device.back()) {
  case '1':
    std::cout << device << ", 48.47\n";
    return 0;
  case '2':
    std::cout << device << ", N/A\n";
    return 0;
  case '3':
    std::cout << device << ", 48.47\n";
    return 1;
  case '4':
    std::this_thread::sleep_for(3s);
    return 1;
  case '5':
    std::cout << std::string(800, 'o') << std::flush;
    std::cerr << std::string(800, 'e') << std::flush;
    std::this_thread::sleep_for(250ms);
    return 0;
  }
  return 1;
}

TemperatureResult await(NvidiaTemperatureReader &reader,
                        bool require_heartbeat = false) {
  QEventLoop loop;
  bool heartbeat = false;
  int callbacks = 0;
  std::optional<TemperatureResult> result;
  check(reader.request([&](TemperatureResult value) {
    ++callbacks;
    result = value;
    loop.quit();
  }),
        "Temperature request did not start");
  check(!reader.request([&](TemperatureResult) { ++callbacks; }),
        "Started an overlapping temperature request");
  QTimer::singleShot(10, &loop, [&] { heartbeat = reader.busy(); });
  QTimer::singleShot(4000, &loop, &QEventLoop::quit);
  if (!result)
    loop.exec();
  if (!result)
    reader.cancel();
  check(result && callbacks == 1 && !reader.busy(),
        "Temperature request did not finish exactly once");
  check(!require_heartbeat || heartbeat, "Slow query blocked the event loop");
  return *result;
}

Json transport_checks(const fs::path &missing_tool) {
  const auto executable = QCoreApplication::applicationFilePath();
  auto results = Json::object();
  auto expect = [&](NvidiaTemperatureReader &reader, const char *label,
                    TemperatureStatus status, std::optional<std::int64_t> milli,
                    bool heartbeat = false) {
    const auto result = await(reader, heartbeat);
    check(result.status == status &&
              (result.value ? std::optional(result.value->value)
                            : std::nullopt) == milli,
          std::string(label) + ": unexpected " + observed(result).dump());
    results.set(label, observed(result));
  };
  NvidiaTemperatureReader good(std::string(test_device) + '1', executable);
  expect(good, "success", TemperatureStatus::reading, 48470);
  expect(good, "success_after_reuse", TemperatureStatus::reading, 48470);
  NvidiaTemperatureReader unavailable(std::string(test_device) + '2',
                                      executable);
  expect(unavailable, "unavailable", TemperatureStatus::unavailable, {});
  NvidiaTemperatureReader failed(std::string(test_device) + '3', executable);
  expect(failed, "failed_even_with_valid_stdout",
         TemperatureStatus::query_failed, {});
  NvidiaTemperatureReader slow(std::string(test_device) + '4', executable, 400);
  expect(slow, "deadline_with_active_event_loop", TemperatureStatus::deadline,
         {}, true);
  NvidiaTemperatureReader large(std::string(test_device) + '5', executable);
  expect(large, "combined_output_limit", TemperatureStatus::output_limit, {});
  NvidiaTemperatureReader absent(std::string(test_device) + '1',
                                 QString::fromStdString(missing_tool.string()));
  expect(absent, "failed_to_start", TemperatureStatus::query_failed, {});

  QEventLoop loop;
  int cancelled_callbacks = 0;
  check(slow.request([&](TemperatureResult) { ++cancelled_callbacks; }),
        "Cancellation query did not start");
  QTimer::singleShot(20, &loop, [&] { slow.cancel(); });
  QTimer::singleShot(600, &loop, &QEventLoop::quit);
  loop.exec();
  check(!slow.busy() && cancelled_callbacks == 0,
        "Cancelled process stayed active or called its receiver");
  results.set("cancelled_callback_count", Json::number(cancelled_callbacks));
  expect(slow, "deadline_after_cancel_and_reuse", TemperatureStatus::deadline,
         {}, true);
  return results;
}

void live_probe(const fs::path &capture, const std::string &pin) {
  const auto uuid = verify_capture(capture, pin);
  const auto digest = run({"sha256sum", "/usr/bin/nvidia-smi"});
  check(digest.starts_with(line(capture / "program-sha256") + " "),
        "Installed temperature query differs from the frozen capture");
  NvidiaTemperatureReader reader(uuid);
  auto reads = Json::array();
  for (int i = 0; i < 3; ++i) {
    const auto sample = await(reader);
    check(sample.status == TemperatureStatus::reading && sample.value &&
              sample.value->value >= 0 && sample.value->value <= 200000,
          "Live probe did not provide a temperature: " +
              observed(sample).dump());
    reads.push(observed(sample));
  }
  std::cout << canonical(reads);
}
} // namespace

int main(int argc, char **argv) try {
  if (argc >= 2 && std::string_view(argv[1]).starts_with("--id="))
    return tool_double(argc, argv);
  QCoreApplication app(argc, argv);
  if (argc == 4 && std::string_view(argv[1]) == "--live-probe") {
    live_probe(fs::canonical(argv[2]), argv[3]);
    return 0;
  }
  check(argc == 5, "Usage: v5-nvidia-temperature-trial ORACLE_SHA CAPTURE_DIR "
                   "CAPTURE_SHA NEW_DIRECTORY");
  const auto oracle = pinned_json(oracle_path, argv[1]);
  check(oracle["schema"].text() == "unllm.nvidia-temperature-oracle/1" &&
            oracle["cases"].is_array() && oracle["cases"].size() > 0,
        "Invalid temperature oracle");
  const auto input_device = required_text(oracle, "device");
  auto decoder = Json::object();
  for (const auto &test : oracle["cases"].items()) {
    const auto label = required_text(test, "name");
    check(!decoder.contains(label) && test["row"].is_string() &&
              test.contains("millicelsius"),
          "Invalid or repeated temperature decoder fixture");
    const auto actual =
        observed(parse_nvidia_temperature(input_device, test["row"].text()));
    check(actual["status"].text() == required_text(test, "status") &&
              actual["millicelsius"].dump() == test["millicelsius"].dump(),
          label + ": " + actual.dump());
    decoder.set(label, actual);
  }
  const auto capture = fs::canonical(argv[2]);
  const auto device = verify_capture(capture, argv[3]);
  const auto frozen = observed(
      parse_nvidia_temperature(device, read_file(capture / "raw.csv")));
  check(frozen["status"].text() == "reading" &&
            frozen["millicelsius"].dump() ==
                line(capture / "expected-millicelsius"),
        "Frozen temperature did not match the independent calculation");
  const auto work = fs::absolute(argv[4]);
  check(fs::create_directory(work),
        "Use a fresh temperature experiment directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.nvidia-temperature-trial/1"));
  receipt.set("oracle_sha256", Json::string(argv[1]));
  receipt.set("capture_sha256", Json::string(argv[3]));
  receipt.set("frozen_capture", frozen);
  receipt.set("decoder", decoder);
  receipt.set("decoder_observations", Json::number(decoder.size()));
  receipt.set("transport", transport_checks(work / "absent-tool"));
  save(work / "receipt.json", canonical(receipt));
  std::cout << decoder.size() << " decoder fixtures, frozen capture, and "
            << receipt["transport"].size() << " process observations passed.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

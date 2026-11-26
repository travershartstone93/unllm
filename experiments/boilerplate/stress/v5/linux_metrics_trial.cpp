#include "monitor/linux_metrics.h"
#include "package_record.h"
#include "transfer_support.h"
#include <iostream>
#include <thread>

namespace {
using namespace v5;
using monitor::LinuxCpu;
using monitor::LinuxMemory;
const fs::path oracle_path =
    fs::path(UNLLM_SOURCE_DIR) /
    "experiments/boilerplate/stress/v5/monitor/linux-oracle.json";

template <class Reading> Json exact(std::optional<Reading> sample) {
  return sample ? Json::string(std::to_string(sample->value)) : Json();
}

void stage(const fs::path &path, const Json &snapshot) {
  if (snapshot.null()) {
    fs::remove(path);
    return;
  }
  check(snapshot.is_string(), "Expected a procfs snapshot string");
  save(path, snapshot.text());
}

void matches(const Json &actual, const Json &expected,
             const std::string &name) {
  check(actual.dump() == expected.dump(),
        name + " expected " + expected.dump() + ", got " + actual.dump());
}

std::string line(const fs::path &path) {
  auto text = read_file(path);
  check(!text.empty() && text.back() == '\n', "Unterminated capture record");
  text.pop_back();
  return text;
}

Json capture_checks(const fs::path &work, const fs::path &capture,
                    const std::string &pin) {
  check(sha256(read_file(capture / "SHA256SUMS")) == pin,
        "Host capture manifest changed");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, capture);
  const auto cpu_file = work / "replay-stat";
  LinuxCpu cpu(cpu_file);
  save(cpu_file, read_file(capture / "stat-0"));
  matches(exact(cpu.read()), {}, "Frozen host CPU warm-up");
  save(cpu_file, read_file(capture / "stat-1"));
  const auto measured_cpu = exact(cpu.read());
  matches(measured_cpu, Json::string(line(capture / "expected-cpu")),
          "Frozen host CPU delta");
  LinuxMemory memory(capture / "meminfo");
  const auto measured_memory = exact(memory.read());
  matches(measured_memory, Json::string(line(capture / "expected-memory")),
          "Frozen host memory");
  auto receipt = Json::object();
  receipt.set("capture_sha256", Json::string(pin));
  receipt.set("kernel", Json::string(line(capture / "kernel")));
  receipt.set("cpu_basis_points", measured_cpu);
  receipt.set("used_bytes", measured_memory);
  return receipt;
}

void check_independent_baselines(const fs::path &file) {
  save(file, "cpu 3 0 0 12 0 0 0 0\n");
  LinuxCpu earlier(file), later(file);
  matches(exact(earlier.read()), {}, "Earlier CPU warm-up");
  save(file, "cpu 4 0 0 14 0 0 0 0\n");
  matches(exact(later.read()), {}, "Later CPU warm-up");
  save(file, "cpu 6 0 0 14 0 0 0 0\n");
  matches(exact(earlier.read()), Json::string("6000"), "Earlier CPU baseline");
  matches(exact(later.read()), Json::string("10000"), "Later CPU baseline");
}

void live_probe() {
  LinuxCpu cpu;
  LinuxMemory memory;
  matches(exact(cpu.read()), {}, "Live CPU warm-up");
  auto reads = Json::array();
  for (int i = 0; i < 3; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    const auto value = cpu.read();
    const auto used = memory.read();
    auto result = Json::object();
    result.set("cpu_basis_points", exact(value));
    result.set("used_bytes", exact(used));
    reads.push(result);
  }
  std::cout << canonical(reads) << '\n';
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 2 && std::string(argv[1]) == "--live-probe") {
    live_probe();
    return 0;
  }
  check(argc == 5, "Usage: v5-linux-metrics-trial ORACLE_SHA CAPTURE_DIR "
                   "CAPTURE_SHA NEW_DIRECTORY");
  const auto oracle = pinned_json(oracle_path, argv[1]);
  check(oracle["schema"].text() == "unllm.linux-metrics-oracle/1",
        "Incompatible procfs oracle");
  const auto work = fs::absolute(argv[4]);
  check(fs::create_directory(work), "Use a fresh metrics experiment directory");
  const auto stat = work / "fixture-stat";
  const auto meminfo = work / "fixture-meminfo";
  auto cpu_cases = Json::object(), memory_cases = Json::object();
  std::size_t cpu_observations = 0;
  for (auto test : oracle["cpu"].items()) {
    const auto name = required_text(test, "name");
    const auto snapshots = test["snapshots"], expected = test["expected"];
    check(snapshots.is_array() && expected.is_array() && snapshots.size() &&
              snapshots.size() == expected.size() && !cpu_cases.contains(name),
          "Invalid or duplicate CPU fixture");
    LinuxCpu cpu(stat);
    auto observed = Json::array();
    for (std::size_t i = 0; i < snapshots.size(); ++i) {
      stage(stat, snapshots.at(i));
      const auto actual = exact(cpu.read());
      matches(actual, expected.at(i), name + "[" + std::to_string(i) + "]");
      observed.push(actual);
      ++cpu_observations;
    }
    cpu_cases.set(name, observed);
  }
  LinuxMemory memory(meminfo);
  for (auto test : oracle["memory"].items()) {
    const auto name = required_text(test, "name");
    check(!memory_cases.contains(name) && test.contains("expected"),
          "Invalid or duplicate memory fixture");
    stage(meminfo, test["snapshot"]);
    const auto actual = exact(memory.read());
    matches(actual, test["expected"], name);
    memory_cases.set(name, actual);
  }
  check(cpu_observations && memory_cases.size(), "No procfs fixtures executed");
  check_independent_baselines(stat);
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.linux-metrics-trial/1"));
  receipt.set("oracle_sha256", Json::string(argv[1]));
  receipt.set("cpu", cpu_cases);
  receipt.set("memory", memory_cases);
  receipt.set("cpu_observations", Json::number(cpu_observations));
  receipt.set("memory_observations", Json::number(memory_cases.size()));
  receipt.set("independent_baselines", Json::boolean(true));
  receipt.set("host_capture",
              capture_checks(work, fs::canonical(argv[2]), argv[3]));
  save(work / "receipt.json", canonical(receipt));
  std::cout << cpu_observations << " CPU and " << memory_cases.size()
            << " memory fixtures passed. Frozen host readings matched.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

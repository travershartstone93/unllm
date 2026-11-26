// Benchmark transport that records the provider's explicit cooldown between
// runs.
#include "unllm/symbolic/common.h"
#include <QSaveFile>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
double now() {
  return std::chrono::duration<double>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}
std::string environment(const char *name) {
  auto p = getenv(name);
  if (!p || !*p)
    throw std::runtime_error(std::string("Set ") + name);
  return p;
}
void save(const fs::path &p, const std::string &s) {
  QSaveFile f(QString::fromStdString(p.string()));
  if (!f.open(QIODevice::WriteOnly) ||
      f.write(s.data(), s.size()) != static_cast<qint64>(s.size()) ||
      !f.commit())
    throw std::runtime_error("Cannot save " + p.string());
}
Json read(const fs::path &p) {
  return fs::exists(p) ? Json::parse(read_file(p)) : Json::object();
}
class Lock {
  int fd;

public:
  explicit Lock(const fs::path &p)
      : fd(open(p.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
    if (fd < 0)
      throw std::runtime_error("Cannot open cooldown lock");
    while (flock(fd, LOCK_EX) < 0)
      if (errno != EINTR) {
        close(fd);
        throw std::runtime_error("Cannot lock cooldown record");
      }
  }
  ~Lock() { close(fd); }
};
void learn(const fs::path &cache, const std::string &model,
           const fs::path &events) {
  std::ifstream stream(events);
  if (!stream)
    return;
  auto entry = cache / sha256(model);
  for (std::string line; std::getline(stream, line);) {
    Json e;
    try {
      e = Json::parse(line);
    } catch (const std::exception &) {
      continue;
    }
    auto err = e["error"], retry = err["retryAfterMs"];
    if (e["type"].text() != "error" || !err["status"].is_integer() ||
        err["status"].integer() != 429 || !retry.is_number() ||
        retry.real() <= 0 || !e["timestamp"].is_integer())
      continue;
    double expiry = (e["timestamp"].real() + retry.real()) / 1000.0;
    if (expiry <= now())
      continue;
    Lock lock(entry.string() + ".lock");
    auto existing = read(entry)["expires"];
    if (existing.is_number() && existing.real() >= expiry)
      continue;
    auto data = Json::object();
    data.set("model", Json::string(model));
    data.set("expires", Json::real(expiry));
    data.set("origin", Json::string(events));
    data.set("error_type", Json::string(err["type"].text("provider.quota")));
    save(entry, data.dump());
  }
}
void seed(const fs::path &cache, const fs::path &root) {
  // Only visit attempts. Generated projects and archived candidate trees can be
  // large.
  for (const auto &task : fs::directory_iterator(root)) {
    auto calls = task.path() / "run/calls";
    if (!task.path().filename().string().starts_with("H") ||
        !fs::is_directory(calls))
      continue;
    for (const auto &stage : fs::directory_iterator(calls)) {
      auto attempts = stage.path() / "attempts";
      if (!fs::is_directory(attempts))
        continue;
      for (const auto &row : fs::directory_iterator(attempts)) {
        auto p = row.path();
        if (!fs::is_regular_file(p / "events.jsonl") ||
            fs::exists(p / "cooldown.json"))
          continue;
        auto model = read_file(p / "model.txt");
        auto last = model.find_last_not_of(" \t\r\n");
        if (last == model.npos)
          throw std::runtime_error("Missing model name");
        model = model.substr(model.find_first_not_of(" \t\r\n"),
                             last - model.find_first_not_of(" \t\r\n") + 1);
        learn(cache, model, p / "events.jsonl");
      }
    }
  }
}
int dispatch(char **argv, const std::string &real, bool collect) {
  argv[0] = const_cast<char *>(real.c_str());
  if (!collect) {
    execv(real.c_str(), argv);
    throw std::runtime_error("Cannot execute " + real);
  }
  auto pid = fork();
  if (pid < 0)
    throw std::runtime_error("Cannot start " + real);
  if (!pid) {
    execv(real.c_str(), argv);
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      throw std::runtime_error("Cannot wait for " + real);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
} // namespace
int main(int argc, char **argv) try {
  if (argc == 3 && std::string_view(argv[1]) == "--seed") {
    seed(environment("HARD_QUOTA_CACHE"), argv[2]);
    return 0;
  }
  auto real = environment("HARD_OPENCODE_BIN");
  if (fs::equivalent(real, "/proc/self/exe"))
    throw std::runtime_error("Benchmark transport points back to itself");
  std::string model;
  if (argc > 1 && std::string_view(argv[1]) == "run")
    for (int i = 2; i + 1 < argc; ++i)
      if (std::string_view(argv[i]) == "--model") {
        model = argv[i + 1];
        break;
      }
  if (model.empty())
    return dispatch(argv, real, false);
  fs::path cache = environment("HARD_QUOTA_CACHE"),
           call = fs::current_path().parent_path();
  auto events = fs::weakly_canonical(call / "events.jsonl");
  auto info = read(cache / sha256(model));
  auto expiry = info["expires"];
  double remaining = expiry.is_number() ? expiry.real() - now() : 0;
  if (remaining > 0) {
    save(events.parent_path() / "cooldown.json", info.dump());
    auto recovery = call.parent_path() / "service-recovery";
    if (fs::create_directory(recovery))
      save(recovery / "result.txt", "honor_provider_retry_after\n");
    auto err = Json::object();
    err.set("type", info["error_type"]);
    err.set("status", Json::number(429));
    err.set("message", Json::string("Benchmark transport honored an earlier "
                                    "429; no new network call."));
    err.set("retryAfterMs",
            Json::number(static_cast<int64_t>(remaining * 1000)));
    auto event = Json::object();
    event.set("type", Json::string("error"));
    event.set("error", err);
    event.set("benchmark_cooldown", Json::boolean(true));
    std::cout << event.dump() << '\n';
    return 1;
  }
  auto status = dispatch(argv, real, true);
  learn(cache, model, events);
  return status;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}

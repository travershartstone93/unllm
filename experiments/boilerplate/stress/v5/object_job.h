#pragma once
#include "incremental_objects.h"
#include "package_record.h"
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace v5 {
inline void flush_job_path(const fs::path &path, bool directory = false) {
  const auto fd = ::open(path.c_str(),
                         O_RDONLY | O_CLOEXEC | (directory ? O_DIRECTORY : 0));
  check(fd >= 0, "Cannot open job data for sync: " + path.string());
  const auto status = ::fsync(fd);
  ::close(fd);
  check(status == 0, "Cannot sync job data: " + path.string());
}

class JobLock {
  int fd;

public:
  explicit JobLock(const fs::path &directory)
      : fd(::open((directory / "writer.lock").c_str(),
                  O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600)) {
    check(fd >= 0, "Cannot open build job lock");
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
      ::close(fd);
      throw std::runtime_error("Build job already has a writer");
    }
  }
  ~JobLock() { ::close(fd); }
  JobLock(const JobLock &) = delete;
  JobLock &operator=(const JobLock &) = delete;
};

struct BuildBudgetExhausted : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct BuildNoProgress : std::runtime_error {
  using std::runtime_error::runtime_error;
};

inline Json resumable_checkpoint(const fs::path &directory,
                                 const std::string &pin) {
  const auto state = pinned_json(directory / "checkpoint.json", pin);
  const auto status = state["status"].text();
  if (status == "blocked")
    throw BuildNoProgress(
        "Build checkpoint blocked by a repeated compiler diagnostic");
  check(status == "running" || status == "cancelled" ||
            (status == "paused" &&
             state["stop_reason"].text() == "compile_deadline"),
        "Job checkpoint is not resumable");
  return state;
}

class ObjectJob {
public:
  ObjectJob(const fs::path &root, const Json &request, const std::string &pin)
      : directory(root), lock(root) {
    if (pin.empty()) {
      check(!fs::exists(directory / "checkpoint.json"), "Job already started");
      state = Json::object();
      state.set("version", Json::number(1));
      state.set("request", request);
      state.set("status", Json::string("running"));
      state.set("attempts_spent", Json::number(0));
      state.set("verification_attempts", Json::number(0));
      state.set("objects", Json::object());
      persist();
    } else {
      state = resumable_checkpoint(directory, pin);
      check(state["version"].integer() == 1 &&
                canonical(state["request"]) == canonical(request),
            "Checkpoint inputs or rules are incompatible");
      const auto spent = state["attempts_spent"].integer(-1);
      const auto verifies = state["verification_attempts"].integer(-1);
      check(state["objects"].is_object() && spent >= 0 &&
                spent <= request["attempt_limit"].integer() &&
                state["objects"].size() <= static_cast<std::size_t>(spent) &&
                verifies >= 0 && verifies <= 2,
            "Invalid checkpoint counters");
      if (state["status"].text() != "running") {
        if (state["status"].text() == "paused")
          state.set("stop_reason", Json());
        state.set("status", Json::string("running"));
        persist();
      }
    }
  }

  PriorObjects prior() const { return {directory / "staged", state}; }

  void cancel() {
    state.set("cancelled_object", state["active_object"]);
    state.set("active_object", Json());
    state.set("status", Json::string("cancelled"));
    persist();
  }

  void compile_timed_out(const std::string &object,
                         const std::string &inputs_pin) {
    check(state["active_object"].text() == object,
          "Compiler deadline has no reserved object");
    auto event = Json::object();
    event.set("object", Json::string(object));
    event.set("inputs_sha256", Json::string(inputs_pin));
    event.set("attempt", state["attempts_spent"]);
    event.set("timeout_ms", state["request"]["compile_timeout_ms"]);
    state.set("last_compile_timeout", event);
    state.set("active_object", Json());
    state.set("status", Json::string("paused"));
    state.set("stop_reason", Json::string("compile_deadline"));
    persist();
  }

  void reserve(const std::string &object) {
    const auto spent = state["attempts_spent"].integer();
    if (spent >= state["request"]["attempt_limit"].integer()) {
      exhaust();
      throw BuildBudgetExhausted("Compile attempt budget exhausted");
    }
    state.set("attempts_spent", Json::number(spent + 1));
    state.set("active_object", Json::string(object));
    persist();
  }

  void complete(const std::string &object, const Json &record) {
    flush_job_path(directory / "staged" / object);
    flush_job_path(directory / "staged", true);
    auto objects = state["objects"];
    if (state["compile_failure"].is_object() &&
        canonical(objects[object]) != canonical(record))
      state.set("compile_failure", Json());
    objects.set(object, record);
    state.set("objects", objects);
    if (state["active_object"].text() == object)
      state.set("active_object", Json());
    persist();
  }

  void compile_failed(const std::string &object, const std::string &inputs_pin,
                      int exit_code, const std::string &diagnostic) {
    check(state["active_object"].text() == object,
          "Compiler failure has no reserved object");
    auto key = Json::object();
    key.set("request_sha256", Json::string(digest(state["request"])));
    key.set("object", Json::string(object));
    key.set("inputs_sha256", Json::string(inputs_pin));
    key.set("exit_code", Json::number(exit_code));
    key.set("diagnostic_sha256", Json::string(sha256(diagnostic)));
    const auto fingerprint = digest(key);
    const auto previous = state["compile_failure"];
    // Cancelled, signalled and timed-out processes do not constitute repeated
    // compiler diagnostics. The block is scoped to this build job.
    int repeats = 0;
    if (exit_code == 1 && !diagnostic.empty())
      repeats = previous["key_sha256"].text() == fingerprint
                    ? previous["consecutive"].integer() + 1
                    : 1;
    key.set("key_sha256", Json::string(fingerprint));
    key.set("diagnostic", Json::string(diagnostic.substr(0, 4096)));
    key.set("diagnostic_truncated", Json::boolean(diagnostic.size() > 4096));
    key.set("consecutive", Json::number(repeats));
    state.set("compile_failure", key);
    state.set("active_object", Json());
    const auto limit =
        state["request"]["identical_compile_failure_limit"].integer();
    check(limit >= 1, "Missing repeated compile failure limit");
    const bool blocked = repeats >= limit;
    if (blocked) {
      state.set("status", Json::string("blocked"));
      state.set("stop_reason", Json::string("identical_compile_failure_limit"));
    }
    persist();
    if (blocked)
      throw BuildNoProgress(
          "Build stopped after repeated compiler diagnostic for " + object);
  }

  fs::path start_verification() {
    check(state["objects"].size() == state["request"]["units"].size() &&
              state["active_object"].null(),
          "Cannot verify an incomplete build job");
    const auto attempts = state["verification_attempts"].integer();
    if (attempts >= 2) {
      exhaust();
      throw BuildBudgetExhausted("Verification attempt budget exhausted");
    }
    state.set("verification_attempts", Json::number(attempts + 1));
    persist();
    const auto dir = directory / ("candidate-" + std::to_string(attempts + 1));
    check(fs::create_directory(dir), "Candidate directory already exists");
    return dir;
  }

  void verified(const fs::path &candidate) {
    const auto manifest = candidate / "manifest.json";
    flush_job_path(candidate / "program");
    flush_job_path(manifest);
    flush_job_path(candidate, true);
    state.set("status", Json::string("verified"));
    state.set("verified_candidate",
              Json::string(candidate.filename().string()));
    state.set("verified_manifest_sha256",
              Json::string(sha256(read_file(manifest))));
    persist();
  }

  const Json &snapshot() const { return state; }

private:
  fs::path directory;
  JobLock lock;
  Json state;

  void exhaust() {
    state.set("status", Json::string("exhausted"));
    persist();
  }

  void persist() {
    const auto path = directory / "checkpoint.pending";
    save(path, canonical(state));
    flush_job_path(path);
    fs::rename(path, directory / "checkpoint.json");
    flush_job_path(directory, true);
  }
};
} // namespace v5

#include "harness_sandbox.h"
#include "job_files.h"
#include "package_record.h"
#include <atomic>
#include <cerrno>
#include <csignal>
#include <functional>
#include <iostream>
#include <sys/wait.h>
#include <thread>

namespace {
using namespace v5;

std::string hash_file(const fs::path &file) {
  return sha256(read_file(file, 64 * 1024 * 1024));
}

fs::path relative_path(const std::string &name) {
  const fs::path path(name);
  check(!path.empty() && !path.is_absolute() && path.lexically_normal() == path,
        "Invalid catalog member path");
  for (const auto &part : path)
    check(part != "." && part != ".." && !part.empty(), "Invalid catalog member path");
  return path;
}

struct Catalog {
  fs::path bundle;
  std::string pin;
  std::size_t package_files = 0;
};

Catalog staged_catalog(const fs::path &package, const std::string &pin,
                       const std::string &baseline) {
  const auto manifest = pinned_json(package / "manifest.json", pin);
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["status"].text() == "local staged review" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Only a regular reviewed stage can be selected");
  check(manifest["baseline_sha256"].text() == baseline, "Stage has a different baseline");
  const auto files = manifest["files"];
  const auto bundle_pin = required_text(manifest, "bundle_sha256");
  check(files.is_object() && files.size() > 0 && files.size() <= 4096 &&
            files["bundle/SHA256SUMS"].text() == bundle_pin, "Invalid stage file inventory");
  for (const auto &[name, expected] : files.members()) {
    const auto file = package / relative_path(name);
    check(fs::is_regular_file(fs::symlink_status(file)) && fs::canonical(file) == file &&
              hash_file(file) == expected.text(),
          "Stage file differs from its pin: " + name);
  }
  const auto bundle = package / "bundle";
  verify_bundle_files(bundle, bundle_pin);
  return {bundle, bundle_pin, files.size()};
}

// The only writer root is created by this trial, independently of the live corpus.
class PrivateCatalog {
  const fs::path root;

public:
  explicit PrivateCatalog(const fs::path &directory, const Catalog &baseline) : root(directory) {
    check(fs::create_directory(root), "Expected a fresh private catalog root");
    fs::create_symlink(baseline.bundle, active());
    flush_job_path(root, true);
  }

  fs::path active() const { return root / "active"; }
  fs::path pending() const { return root / "active.pending"; }

  void select(const Catalog &expected, const std::function<Catalog()> &prepare,
              const std::function<void()> &before_rename = {}) const {
    JobLock lock(root);
    check(fs::read_symlink(active()) == expected.bundle &&
              hash_file(expected.bundle / "SHA256SUMS") == expected.pin,
          "Active catalog differs from the expected predecessor");
    const auto next = prepare();
    const auto leftover = fs::symlink_status(pending());
    if (fs::exists(leftover)) {
      check(fs::is_symlink(leftover), "Unexpected pending pointer type");
      check(fs::remove(pending()), "Cannot remove interrupted pending pointer");
    }
    fs::create_symlink(next.bundle, pending());
    flush_job_path(root, true);
    if (before_rename) before_rename();
    fs::rename(pending(), active());
    flush_job_path(root, true);
  }
};

void expect_refusal(const std::function<void()> &attempt, std::string_view reason) {
  try {
    attempt();
  } catch (const std::exception &error) {
    check(std::string_view(error.what()).find(reason) != std::string_view::npos,
          "Wrong publication refusal: " + std::string(error.what()));
    return;
  }
  check(false, "Invalid publication was accepted");
}

void interrupt_before_switch(const PrivateCatalog &live, const Catalog &baseline,
                             const std::function<Catalog()> &prepare, const Catalog &candidate) {
  const auto child = ::fork();
  check(child >= 0, "Cannot fork publication interruption control");
  if (child == 0) {
    try {
      live.select(baseline, prepare, [] { ::raise(SIGKILL); });
    } catch (...) {
      ::_exit(2);
    }
    ::_exit(3);
  }
  int status = 0;
  pid_t finished;
  do {
    finished = ::waitpid(child, &status, 0);
  } while (finished < 0 && errno == EINTR);
  check(finished == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL &&
            fs::read_symlink(live.active()) == baseline.bundle &&
            fs::read_symlink(live.pending()) == candidate.bundle,
        "Interrupted publication changed the selected catalog");
}

Json run_protected(const fs::path &root, const fs::path &work, const fs::path &corpus,
                   const fs::path &models, const Catalog &expected, const std::string &case_id) {
  const fs::path source = UNLLM_SOURCE_DIR;
  const fs::path stress = source / "experiments/boilerplate/stress";
  const fs::path bin = fs::canonical("/proc/self/exe").parent_path();
  const auto selected = fs::canonical(root / "boilerplate/active");
  check(selected == expected.bundle && fs::create_directory(work), "Unexpected protected replay catalog or output");
  const auto picker = corpus / "experiments/boilerplate-B27/replay-tools/brick-picker";
  const auto runtime = selected / "runtime/duckdb/lib";
  const auto suite = bin / "brick-end-user-check";
  Args replay{"env", "CORPUS_ROOT=" + root.string(), "PICKER=" + picker.string(),
              "UDPIPE_MODEL=" + (source / ".state/n16-bridge-8zw8jB/tools/ewt.udpipe").string(),
              "EMBEDDER=" + (source / "build/unllm_meaning").string(), "BGE_DIR=" + models.string(),
              "B42_RUNTIME=" + runtime.string(), "ARCH_PROGRAM_CATALOG=off", "BRICK_EDITOR=off",
              "OFFLINE_SPEC=" + (root / "offline-spec.json").string(), "HARD_CASE=" + case_id,
              "XDG_STATE_HOME=" + (work / "state").string(), "OMP_NUM_THREADS=1", "OPENBLAS_NUM_THREADS=1",
              "PATH=" + (stress / "offline-pipeline").string() + ":" + (stress / "mined-rows/transport").string() + ":/usr/bin"};
  const auto run_dir = work / "run";
  const auto ort_dir = fs::canonical(UNLLM_V5_ORT_DIR);
  std::vector<fs::path> mounts{selected, models, picker, ort_dir,
                               fs::canonical(ort_dir / "libonnxruntime.so.1").parent_path(),
                               corpus / "experiments/boilerplate-B16", corpus / "experiments/boilerplate-B19", root};
  auto invoke = [&](const Args &task, const char *log) {
    auto result = Process(harness_sandbox(task, source, bin, work, {}, mounts)).finish(after_ms(90000));
    save(work / log, result.err);
    check(result.exit_code == 0, std::string("Protected replay failed: ") + log);
    return result.out;
  };
  auto command = replay;
  command.insert(command.end(), {stress / "../integrated/run.sh", root / "request.txt", run_dir, suite});
  (void)invoke(command, "runner.stderr");
  const auto load = [&](const char *name) { return Json::parse(read_file(run_dir / name)); };
  const auto config = load("planning-config.json"), result = load("result.json");
  check(config["catalog"].text() == selected.string() && config["manifest"].text() == expected.pin &&
            result["passed"].flag() && result["completed_at"].text() == "deterministic" &&
            !result["stage5_used"].flag(), "Ordinary runner did not deliver on the selected catalog");
  check(read_file(run_dir / "calls/interpret/transport.log") == "offline-spec-replay\n" &&
            canonical(load("calls/interpret/response.json")) ==
                canonical(Json::parse(read_file(root / "offline-spec.json"))),
        "Ordinary runner did not use the frozen interpretation");
  const auto program = run_dir / "project/converter";
  command = replay;
  command.insert(command.end(), {suite, program, work / "held", "held"});
  const auto held = invoke(command, "held.stderr");
  save(work / "held.json", held);
  const auto require_success = [](const Json &checks, std::size_t count) {
    const auto rows = checks["checks"];
    check(rows.is_object() && rows.size() == count, "Missing protected fixture results");
    for (const auto &[name, verdict] : rows.members())
      check(verdict["pass_"].is_boolean() && verdict["pass_"].flag(), "Protected fixture failed: " + name);
  };
  const auto initial = load("initial-checks.json"), withheld = Json::parse(held);
  require_success(initial, 3);
  require_success(withheld, 2);
  auto summary = Json::object();
  summary.set("bundle_sha256", config["manifest"]);
  summary.set("source_sha256", Json::string(hash_file(run_dir / "project/converter.cpp")));
  summary.set("program_sha256", Json::string(hash_file(program)));
  summary.set("initial", initial);
  summary.set("held", withheld);
  summary.set("runtime_model_calls", Json::number(0));
  return summary;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 5, "Usage: v5-catalog-publication-trial CORPUS_MOUNT FIXTURE BGE_DIR NEW_DIR");
  const auto corpus = fs::canonical(argv[1]) / "unllm", models = fs::canonical(argv[3]);
  const auto fixture_bytes = read_file(argv[2], 65536);
  const auto fixture = Json::parse(fixture_bytes);
  check(fixture["schema"].text() == "unllm.catalog-publication-fixture/1", "Wrong publication fixture");
  const auto output = fs::absolute(argv[4]).lexically_normal();
  check(fs::canonical(output.parent_path()) == corpus / "experiments" && fs::create_directory(output),
        "Use a fresh output directory immediately under corpus experiments");
  const auto baseline_link = corpus / "boilerplate/active";
  const auto original_target = fs::read_symlink(baseline_link);
  const Catalog baseline{fs::canonical(baseline_link), required_text(fixture, "baseline_bundle_sha256")};
  verify_bundle_files(baseline.bundle, baseline.pin);
  const auto pinned_path = [&](const Json &row) {
    return corpus / relative_path(required_text(row, "path"));
  };
  const auto candidate_ref = fixture["candidate"], detached = fixture["detached"];
  const auto stage = fs::canonical(pinned_path(candidate_ref));
  const auto candidate_pin = required_text(candidate_ref, "sha256");
  const auto prepare = [&] { return staged_catalog(stage, candidate_pin, baseline.pin); };
  const auto candidate = prepare();
  check(candidate.pin != baseline.pin, "Expected a distinct executable generation");

  const auto root = output / "private";
  fs::create_directories(root / "experiments");
  for (const auto *name : {"boilerplate-B16", "boilerplate-B19"})
    fs::create_directory_symlink(corpus / "experiments" / name, root / "experiments" / name);
  const PrivateCatalog live(root / "boilerplate", baseline);
  const auto task = fixture["protected"];
  for (const auto &[field, filename] : {std::pair{"request", "request.txt"}, {"interpretation", "offline-spec.json"}}) {
    const auto bytes = read_file(pinned_path(task[field]), 65536);
    check(sha256(bytes) == required_text(task[field], "sha256"), "Protected input digest mismatch");
    save(root / filename, bytes);
  }
  const auto case_id = required_text(task, "case");
  const auto before = run_protected(root, output / "before", corpus, models, baseline, case_id);
  expect_refusal([&] {
    live.select(baseline, [&] { return staged_catalog(stage, baseline.pin, baseline.pin); });
  }, "Digest mismatch");
  expect_refusal([&] {
    live.select(baseline, [&] {
      return staged_catalog(pinned_path(detached), required_text(detached, "sha256"), baseline.pin);
    });
  }, "Only a regular reviewed stage");
  check(fs::read_symlink(live.active()) == baseline.bundle && !fs::is_symlink(live.pending()),
        "Refused publication changed a private pointer");
  interrupt_before_switch(live, baseline, prepare, candidate);
  const auto reader_snapshot = fs::canonical(live.active());

  std::atomic<bool> saw_old{false}, saw_new{false}, reader_error{false};
  std::jthread observer([&](std::stop_token stop) {
    while (!stop.stop_requested()) {
      std::error_code error;
      const auto selected = fs::read_symlink(live.active(), error);
      if (!error && selected == baseline.bundle) saw_old = true;
      else if (!error && selected == candidate.bundle) saw_new = true;
      else { reader_error = true; return; }
    }
  });
  auto observed = [&](const std::atomic<bool> &seen) {
    const auto deadline = after_ms(5000);
    while (!seen && !reader_error && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(seen && !reader_error, "Reader lost the active catalog pointer");
  };
  observed(saw_old);
  live.select(baseline, prepare);
  observed(saw_new);
  observer.request_stop();
  observer.join();
  check(!reader_error && reader_snapshot == baseline.bundle &&
            hash_file(reader_snapshot / "SHA256SUMS") == baseline.pin &&
            fs::read_symlink(live.active()) == candidate.bundle && !fs::is_symlink(live.pending()),
        "Activation did not preserve the old snapshot and select the reviewed candidate");
  expect_refusal([&] { live.select(baseline, prepare); }, "expected predecessor");
  const auto activated = run_protected(root, output / "activated", corpus, models, candidate, case_id);
  live.select(candidate, [&] {
    verify_bundle_files(baseline.bundle, baseline.pin);
    return baseline;
  });
  const auto restored = run_protected(root, output / "restored", corpus, models, baseline, case_id);
  check(canonical(before) == canonical(restored) &&
            before["source_sha256"].text() == activated["source_sha256"].text() &&
            canonical(before["initial"]) == canonical(activated["initial"]) &&
            canonical(before["held"]) == canonical(activated["held"]),
        "Protected source or behavior changed across publication");
  check(fs::read_symlink(baseline_link) == original_target &&
            hash_file(baseline_link / "SHA256SUMS") == baseline.pin,
        "Production catalog changed during the trial");

  auto report = Json::object();
  report.set("schema", Json::string("unllm.private-catalog-publication-trial/1"));
  report.set("fixture_sha256", Json::string(sha256(fixture_bytes)));
  report.set("candidate_manifest_sha256", Json::string(candidate_pin));
  report.set("candidate_file_pins", Json::number(candidate.package_files));
  report.set("protected_case", task["case"]);
  report.set("before", before);
  report.set("activated", activated);
  report.set("restored", restored);
  report.set("controls", Json::parse(R"({"wrong_stage_digest":"refused","detached_stage":"refused","stale_predecessor":"refused","killed_before_rename":"old_then_retried","concurrent_reader":"old_or_new","pinned_reader":"old_remained_available"})"));
  report.set("production_activation", Json::boolean(false));
  save(output / "receipt.json", canonical(report) + "\n");
  flush_job_path(output / "receipt.json");
  flush_job_path(output, true);
  for (const auto *arm : {"before", "activated", "restored"})
    check(fs::remove(output / arm / "run/project/converter"), "Disposable protected binary was not released");
  std::cout << "Private publication and rollback preserved the protected build\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

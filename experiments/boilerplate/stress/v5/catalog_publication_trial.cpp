#include "harness_sandbox.h"
#include "job_files.h"
#include "package_record.h"
#include <atomic>
#include <cerrno>
#include <csignal>
#include <functional>
#include <iostream>
#include <set>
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
  fs::path package;
  std::string manifest_pin;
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
  return {bundle, bundle_pin, files.size(), package, pin};
}

// The only writer root is created by this trial, independently of the live corpus.
class PrivateCatalog {
  const fs::path root;
  const bool package_pointer;

public:
  PrivateCatalog(const fs::path &directory, const Catalog &baseline, bool projected)
      : root(directory), package_pointer(projected) {
    check(fs::create_directory(root), "Expected a fresh private catalog root");
    fs::create_symlink(target(baseline), active());
    flush_job_path(root, true);
  }

  fs::path active() const { return root / "active"; }
  fs::path pending() const { return root / "active.pending"; }
  fs::path target(const Catalog &catalog) const {
    return package_pointer && !catalog.package.empty() ? catalog.package : catalog.bundle;
  }

  Catalog snapshot(const Catalog &baseline, const Catalog &candidate) const {
    const auto selected = fs::read_symlink(active());
    if (selected == target(baseline)) {
      check(hash_file(baseline.bundle / "SHA256SUMS") == baseline.pin, "Selected legacy bundle has changed");
      return baseline;
    }
    check(selected == target(candidate), "Selected catalog is outside the reviewed pair");
    check(hash_file(candidate.package / "manifest.json") == candidate.manifest_pin &&
              candidate.bundle == candidate.package / "bundle" &&
              hash_file(candidate.bundle / "SHA256SUMS") == candidate.pin,
          "Selected package or bundle has changed");
    return candidate;
  }

  void select(const Catalog &expected, const std::function<Catalog()> &prepare,
              const std::function<void()> &before_rename = {}) const {
    JobLock lock(root);
    check(fs::read_symlink(active()) == target(expected) &&
              hash_file(expected.bundle / "SHA256SUMS") == expected.pin,
          "Active catalog differs from the expected predecessor");
    const auto next = prepare();
    const auto leftover = fs::symlink_status(pending());
    if (fs::exists(leftover)) {
      check(fs::is_symlink(leftover), "Unexpected pending pointer type");
      check(fs::remove(pending()), "Cannot remove interrupted pending pointer");
    }
    fs::create_symlink(target(next), pending());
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
            fs::read_symlink(live.active()) == live.target(baseline) &&
            fs::read_symlink(live.pending()) == live.target(candidate),
        "Interrupted publication changed the selected catalog");
}

Json report_grounding(const Json &test, const fs::path &run_dir, const std::string &request) {
  const auto emission = Json::parse(read_file(run_dir / "components/emission.json"));
  const auto providers = emission["providers"];
  check(providers.size() == 1 && providers.at(0)["status"].text() == "complete",
        "Expected a complete one-output protected report");
  const auto report = providers.at(0)["grounding"];
  check(report["source"].text() == required_text(test, "grounding_source"), "Wrong grounded report source");
  auto trace = Json::object();
  trace.set("source", report["source"]);
  trace.set("bricks", providers.at(0)["bricks"]);
  if (test["kind"].text() == "reader") {
    auto fields = Json::array();
    for (const auto &field : report["layout"].items())
      fields.push(Json::string(required_text(field, "name")));
    check(canonical(fields) == canonical(test["reader_fields"]), "Wrong reader column layout");
    trace.set("fields", fields);
  } else {
    unsigned matches = 0;
    for (const auto &record : report["evidence"].items()) {
      if (record["path"].text() != "/winner" ||
          record["located_by"].text() != "rank_and_tie_sentences")
        continue;
      const auto quote = required_text(record, "quote");
      auto bound = [&](const char *start, const char *end) {
        const auto begin = record[start].integer(-1), limit = record[end].integer(-1);
        return begin >= 0 && limit > begin && static_cast<std::size_t>(limit) <= request.size() &&
               request.substr(begin, limit - begin) == quote;
      };
      check(bound("byte_start", "byte_end") && bound("tie_reference_start", "tie_reference_end") &&
                record["byte_start"].integer() != record["tie_reference_start"].integer(),
            "Ranking evidence spans do not match the protected request");
      trace.set("winner", record);
      ++matches;
    }
    check(matches == 1, "Expected one grounded pair of rank and tie citations");
  }
  return trace;
}

Json report_outputs(const fs::path &work) {
  auto result = Json::object();
  for (const auto *span : {"run/check-initial", "held"}) {
    for (const auto &entry : fs::recursive_directory_iterator(work / span)) {
      const auto parent = entry.path().parent_path().filename();
      if (entry.is_regular_file() && (parent == "out" || parent == "output"))
        result.set(entry.path().lexically_relative(work).string(), Json::string(hash_file(entry.path())));
    }
  }
  check(result.size() == 5, "Expected five protected output files");
  return result;
}

Catalog captured_catalog(const fs::path &run, const Catalog &expected) {
  const auto receipt = Json::parse(read_file(run / "catalog-snapshot.json"));
  const Catalog actual{required_text(receipt, "bundle"), required_text(receipt, "bundle_sha256"),
                       expected.package_files, required_text(receipt, "package"),
                       required_text(receipt, "manifest_sha256")};
  check(actual.bundle == expected.bundle && actual.pin == expected.pin && actual.package == expected.package &&
        actual.manifest_pin == expected.manifest_pin, "Ordinary intake captured a different generation");
  return actual;
}

// Pause the existing offline interpretation transport after catalog capture.
class OfflineIntakeGate {
  int fd;

public:
  explicit OfflineIntakeGate(const fs::path &state) : fd(-1) {
    fs::create_directories(state);
    fd = ::open(state.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    check(fd >= 0, "Cannot open offline intake lock");
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
      ::close(fd);
      throw std::runtime_error("Cannot pause offline intake");
    }
  }
  ~OfflineIntakeGate() { ::close(fd); }
  OfflineIntakeGate(const OfflineIntakeGate &) = delete;
  void release() { check(::flock(fd, LOCK_UN) == 0, "Cannot release offline intake"); }
};

Json run_protected(const fs::path &root, const fs::path &work, const fs::path &corpus,
                   const fs::path &models, const Catalog &expected, const std::string &case_id,
                   bool frozen_snapshot, const Json &test = {}, bool default_pointer = false,
                   const std::function<void(const Catalog &)> &on_capture = {}) {
  const fs::path source = UNLLM_SOURCE_DIR;
  const fs::path stress = source / "experiments/boilerplate/stress";
  const fs::path bin = fs::canonical("/proc/self/exe").parent_path();
  const auto selected = frozen_snapshot || default_pointer ? expected.bundle : fs::canonical(root / "boilerplate/active");
  check(selected == expected.bundle && fs::create_directory(work), "Unexpected protected replay catalog or output");
  const auto picker = corpus / "experiments/boilerplate-B27/replay-tools/brick-picker";
  const auto runtime = selected / "runtime/duckdb/lib";
  const auto grouped = test["oracle"].text() == "group_report";
  const auto suite = bin / (grouped ? "brick-report-check" : "brick-end-user-check");
  const auto &inputs = test.null() ? root : work;
  if (!test.null()) {
    for (const auto &[key, name] : {std::pair{"request", "request.txt"}, {"interpretation", "offline-spec.json"}}) {
      const auto ref = test[key];
      const auto bytes = read_file(corpus / relative_path(required_text(ref, "path")), 65536);
      check(sha256(bytes) == required_text(ref, "sha256"), "Protected report input digest changed");
      save(work / name, bytes);
    }
  }
  Args replay{"env", "CORPUS_ROOT=" + root.string(), "PICKER=" + picker.string(),
              "UDPIPE_MODEL=" + (source / ".state/n16-bridge-8zw8jB/tools/ewt.udpipe").string(),
              "EMBEDDER=" + (source / "build/unllm_meaning").string(), "BGE_DIR=" + models.string(),
              "B42_RUNTIME=" + runtime.string(), "ARCH_PROGRAM_CATALOG=off", "BRICK_EDITOR=off",
              "OFFLINE_SPEC=" + (inputs / "offline-spec.json").string(),
              (grouped ? "TRANSFER_CASE=" : "HARD_CASE=") + case_id,
              "XDG_STATE_HOME=" + (work / "state").string(), "OMP_NUM_THREADS=1", "OPENBLAS_NUM_THREADS=1",
              "PATH=" + (stress / "offline-pipeline").string() + ":" + (stress / "mined-rows/transport").string() + ":/usr/bin"};
  if (frozen_snapshot && !default_pointer)
    replay.push_back("BRICK_COMPONENT_CATALOG=" + selected.string());
  const auto run_dir = work / "run";
  const auto ort_dir = fs::canonical(UNLLM_V5_ORT_DIR);
  std::vector<fs::path> mounts{selected, models, picker, ort_dir,
                               fs::canonical(ort_dir / "libonnxruntime.so.1").parent_path(),
                               corpus / "experiments/boilerplate-B16", corpus / "experiments/boilerplate-B19", root};
  if (default_pointer && !expected.package.empty()) mounts.push_back(expected.package);
  auto invoke = [&](const Args &task, const char *log) {
    auto result = Process(harness_sandbox(task, source, bin, work, {}, mounts)).finish(after_ms(90000));
    save(work / log, result.err);
    return result;
  };
  auto command = replay;
  command.insert(command.end(), {stress / "../integrated/run.sh", inputs / "request.txt", run_dir, suite});
  auto execute = [&] {
    if (!on_capture) return invoke(command, "runner.stderr");
    OfflineIntakeGate gate(work / "state/opencode");
    Process runner(harness_sandbox(command, source, bin, work, {}, mounts));
    const auto ready = run_dir / "calls/interpret/attempts/1/model.txt";
    const auto deadline = after_ms(10000);
    while (!fs::exists(ready) && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(fs::exists(ready) && !fs::exists(run_dir / "calls/interpret/transport.log") &&
          !fs::exists(run_dir / "components/emission.json"), "Ordinary build did not pause after capture");
    on_capture(captured_catalog(run_dir, expected));
    check(!fs::exists(run_dir / "calls/interpret/transport.log"), "Offline intake resumed during private rollback");
    gate.release();
    auto result = runner.finish(after_ms(90000));
    save(work / "runner.stderr", result.err);
    return result;
  };
  const auto execution = execute();
  if (default_pointer)
    check(fs::is_regular_file(run_dir / "planning-config.json"),
          "Default runner did not resolve the active package into a provider bundle");
  const auto load = [&](const char *name) { return Json::parse(read_file(run_dir / name)); };
  const auto config = load("planning-config.json"), result = load("result.json");
  check(config["catalog"].text() == selected.string() && config["manifest"].text() == expected.pin &&
            result["passed"].is_boolean() && result["stage5_used"].is_boolean() &&
            !result["stage5_used"].flag(), "Ordinary runner did not deliver on the selected catalog");
  const auto raw = "calls/interpret/raw-response.json";
  const auto response = fs::is_regular_file(run_dir / raw) ? raw : "calls/interpret/response.json";
  check(read_file(run_dir / "calls/interpret/transport.log") == "offline-spec-replay\n" &&
            canonical(load(response)) == canonical(Json::parse(read_file(inputs / "offline-spec.json"))),
        "Ordinary runner did not use the frozen interpretation");
  const auto program = run_dir / "project/converter";
  auto summary = Json::object();
  summary.set("bundle_sha256", config["manifest"]);
  summary.set("runtime_model_calls", Json::number(0));
  if (default_pointer) {
    if (expected.package.empty())
      check(!fs::exists(run_dir / "catalog-snapshot.json"), "Legacy bundle exposed a package snapshot");
    else {
      (void)captured_catalog(run_dir, expected);
      summary.set("catalog_snapshot", load("catalog-snapshot.json"));
    }
  }
  const auto stage = required_text(result, "completed_at");
  if (!test.null()) {
    check(config["grounded_reports"].text() == "1" && config["rank_ties"].flag(), "B63 report settings changed");
    summary.set("stage", Json::string(stage));
    summary.set("passed", result["passed"]);
    summary.set("exit_code", Json::number(execution.exit_code));
    summary.set("frozen_request_sha256", test["request"]["sha256"]);
    summary.set("frozen_interpretation_sha256", test["interpretation"]["sha256"]);
  }
  if (!result["passed"].flag()) {
    check(!test.null() && stage == "invalid_interpretation" && execution.exit_code == 2 &&
              !fs::exists(program) && !fs::exists(run_dir / "initial-checks.json"),
          "Protected replay stopped outside the bounded intake refusal: " + stage);
    return summary;
  }
  check(stage == "deterministic" && execution.exit_code == 0, "Expected a verified first build: " + stage);
  command = replay;
  command.insert(command.end(), {suite, program, work / "held", "held"});
  const auto checked = invoke(command, "held.stderr");
  check(checked.exit_code == 0, "Protected held checks did not run");
  const auto held = checked.out;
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
  summary.set("source_sha256", Json::string(hash_file(run_dir / "project/converter.cpp")));
  summary.set("program_sha256", Json::string(hash_file(program)));
  summary.set("initial", initial);
  summary.set("held", withheld);
  if (!test.null()) {
    summary.set("grounding", report_grounding(test, run_dir, read_file(inputs / "request.txt")));
    summary.set("outputs", report_outputs(work));
  }
  return summary;
}

bool replay_reports(const Json &fixture, const std::string &fixture_pin, const PrivateCatalog &live,
                    const Catalog &baseline, const Catalog &candidate,
                    const std::function<Catalog()> &prepare, const fs::path &root,
                    const fs::path &work, const fs::path &corpus, const fs::path &models) {
  const auto cases = fixture["cases"];
  check(cases.is_array() && cases.size() > 0 && cases.size() <= 12, "Invalid protected case count");
  std::set<std::string> ids;
  for (const auto &test : cases.items()) {
    const auto id = required_text(test, "id");
    check(id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == id.npos && ids.insert(id).second &&
              (test["oracle"].text() == "group_report" || test["oracle"].text() == "end_user") &&
              (test["kind"].text() == "rank" || test["kind"].text() == "reader") &&
              (test["expected"].text() == "deterministic" || test["expected"].text() == "invalid_interpretation"),
          "Invalid protected report case: " + id);
  }
  auto arm = [&](const char *name, const Catalog &selected) {
    auto scores = Json::object();
    const auto output = work / name;
    fs::create_directory(output);
    for (const auto &test : cases.items()) {
      const auto id = test["id"].text();
      try {
        scores.set(id, run_protected(root, output / id, corpus, models, selected,
                                     required_text(test, "checker_case"), true, test));
      } catch (const std::exception &error) {
        auto failure = Json::object();
        failure.set("error", Json::string(error.what()));
        scores.set(id, failure);
      }
    }
    return scores;
  };
  const auto before = arm("before", live.snapshot(baseline, candidate));
  live.select(baseline, prepare);
  const auto after = arm("activated", live.snapshot(baseline, candidate));
  live.select(candidate, [&] {
    verify_bundle_files(baseline.bundle, baseline.pin);
    return baseline;
  });
  const auto restored = live.snapshot(baseline, candidate);
  check(restored.bundle == baseline.bundle, "Private report replay failed to roll back");

  auto differences = Json::array();
  for (const auto &test : cases.items()) {
    const auto id = test["id"].text();
    auto left = before[id].clone(), right = after[id].clone();
    check(!left.null() && !right.null(), "Missing protected replay result");
    const bool historical = left["stage"].text() == test["expected"].text();
    for (auto key : {"bundle_sha256", "program_sha256"}) {
      left.erase(key);
      right.erase(key);
    }
    if (!historical || canonical(left) != canonical(right))
      differences.push(Json::string(id));
  }
  auto report = Json::object();
  report.set("schema", Json::string("unllm.private-catalog-protected-replay/1"));
  report.set("case_manifest_sha256", Json::string(fixture_pin));
  report.set("catalog_manifest_sha256", Json::string(candidate.manifest_pin));
  report.set("before", before);
  report.set("activated", after);
  report.set("differences", differences);
  report.set("restored_bundle_sha256", Json::string(restored.pin));
  report.set("production_activation", Json::boolean(false));
  save(work / "receipt.json", canonical(report) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  if (differences.size() == 0)
    for (auto name : {"before", "activated"})
      for (const auto &test : cases.items())
        if (test["expected"].text() == "deterministic")
          check(fs::remove(work / name / test["id"].text() / "run/project/converter"),
                "Disposable report binary was not released");
  return differences.size() == 0;
}

ProcessResult consume_snapshot(const Args &command, const fs::path &bin, const fs::path &work,
                               const fs::path &package) {
  return Process(harness_sandbox(command, UNLLM_SOURCE_DIR, bin, work, package)).finish(after_ms(45000));
}

Json run_lookup(const Catalog &catalog, const fs::path &work, const fs::path &fixture) {
  auto report = Json::object();
  report.set("bundle_sha256", Json::string(catalog.pin));
  if (catalog.package.empty()) {
    report.set("status", Json::string("view_unavailable"));
    return report;
  }
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  check(fs::create_directory(work), "Expected fresh snapshot lookup directory");
  const auto outcome = consume_snapshot({bin / "v5-measurement-transfer", catalog.package,
                                         catalog.manifest_pin, fixture, work / "checksum", "projected"},
                                        bin, work, catalog.package);
  save(work / "transfer.stderr", outcome.err);
  check(outcome.exit_code == 0, "Snapshot lookup or build failed: " + outcome.err);
  const auto summary = Json::parse(read_file(work / "checksum/summary.json"));
  const auto decision = Json::parse(read_file(work / "checksum/0/build/decision.json"));
  check(summary["package"].text() == catalog.manifest_pin &&
            decision["package"].text() == catalog.manifest_pin &&
            decision["status"].text() == "selected" && decision["eligible"].size() == 1 &&
            decision["eligible"].at(0)["id"].text() == "line_xxh32" &&
            summary["programs"].at(0)["observed"].size() == 5 &&
            !fs::exists(work / "checksum/0/build/program"),
        "Missing pinned checksum result or executable cleanup");
  report.set("status", Json::string("selected"));
  report.set("manifest_sha256", Json::string(catalog.manifest_pin));
  report.set("checksum", summary["programs"].at(0));
  return report;
}

void refuse_mixed_projection(const Catalog &selected, const Catalog &earlier, const fs::path &work) {
  check(selected.pin == earlier.pin && selected.manifest_pin != earlier.manifest_pin &&
            hash_file(selected.package / "contracts.sqlite") != hash_file(earlier.package / "contracts.sqlite"),
        "Mixed projection control must vary the projection on identical bundle bytes");
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto target = work / "mixed-build";
  const auto result = consume_snapshot({bin / "v5-semantic-build", "build", earlier.package,
                                        selected.manifest_pin, work / "checksum/0/task.json", target},
                                       bin, work, earlier.package);
  save(work / "mixed.stderr", result.err);
  check(result.exit_code == 1 && result.err.find("Digest mismatch for manifest.json") != result.err.npos &&
            !fs::exists(target), "Mixed projection produced a build or failed outside manifest verification");
}
} // namespace

int main(int argc, char **argv) try {
  const bool default_pointer = argc == 7 && std::string_view(argv[6]) == "--default-pointer";
  check(argc == 5 || argc == 6 || default_pointer,
        "Usage: v5-catalog-publication-trial CORPUS_MOUNT FIXTURE BGE_DIR NEW_DIR [SNAPSHOT_OR_REPORT_FIXTURE [--default-pointer]]");
  const auto corpus = fs::canonical(argv[1]) / "unllm", models = fs::canonical(argv[3]);
  const auto fixture_bytes = read_file(argv[2], 65536);
  const auto fixture = Json::parse(fixture_bytes);
  const bool projected = argc >= 6;
  check(fixture["schema"].text() == "unllm.catalog-publication-fixture/1", "Wrong publication fixture");
  const auto output = fs::absolute(argv[4]).lexically_normal();
  check(fs::canonical(output.parent_path()) == corpus / "experiments" && fs::create_directory(output),
        "Use a fresh output directory immediately under corpus experiments");
  const auto baseline_link = corpus / "boilerplate/active";
  const auto original_target = fs::read_symlink(baseline_link);
  const Catalog baseline{fs::canonical(baseline_link), required_text(fixture, "baseline_bundle_sha256"), 0, {}, {}};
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
  const PrivateCatalog live(root / "boilerplate", baseline, projected);
  if (projected) {
    const auto bytes = read_file(argv[5], 65536);
    const auto extra = Json::parse(bytes);
    if (extra["schema"].text() == "unllm.catalog-protected-replay/1") {
      check(!default_pointer, "Default pointer trial requires a snapshot fixture");
      const auto matched = replay_reports(extra, sha256(bytes), live, baseline, candidate, prepare,
                                          root, output, corpus, models);
      check(fs::read_symlink(baseline_link) == original_target &&
                hash_file(baseline_link / "SHA256SUMS") == baseline.pin,
            "Production catalog changed during protected replay");
      return matched ? 0 : 2;
    }
  }
  auto current = [&] { return live.snapshot(baseline, candidate); };
  fs::path measurement;
  Catalog earlier;
  std::string snapshot_fixture_sha;
  if (projected) {
    const auto bytes = read_file(argv[5], 65536);
    snapshot_fixture_sha = sha256(bytes);
    const auto example = Json::parse(bytes);
    check(example["schema"].text() == "unllm.catalog-snapshot-fixture/1", "Wrong snapshot fixture");
    const auto checksum = example["checksum_fixture"], previous = example["same_bundle_earlier_stage"];
    measurement = fs::path(UNLLM_SOURCE_DIR) / relative_path(required_text(checksum, "path"));
    check(hash_file(measurement) == required_text(checksum, "sha256"), "Checksum fixture differs from pin");
    earlier = staged_catalog(fs::canonical(pinned_path(previous)), required_text(previous, "sha256"), baseline.pin);
  }
  const auto task = fixture["protected"];
  for (const auto &[field, filename] : {std::pair{"request", "request.txt"}, {"interpretation", "offline-spec.json"}}) {
    const auto bytes = read_file(pinned_path(task[field]), 65536);
    check(sha256(bytes) == required_text(task[field], "sha256"), "Protected input digest mismatch");
    save(root / filename, bytes);
  }
  const auto case_id = required_text(task, "case");
  const auto before_snapshot = current();
  const auto before = run_protected(root, output / "before", corpus, models, before_snapshot, case_id, projected, {}, default_pointer);
  auto lookup = Json::object();
  if (projected)
    lookup.set("before", run_lookup(before_snapshot, {}, measurement));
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
  const auto reader_snapshot = current();

  std::atomic<bool> saw_old{false}, saw_new{false}, reader_error{false};
  std::jthread observer([&](std::stop_token stop) {
    while (!stop.stop_requested()) {
      std::error_code error;
      const auto selected = fs::read_symlink(live.active(), error);
      if (!error && selected == live.target(baseline)) saw_old = true;
      else if (!error && selected == live.target(candidate)) saw_new = true;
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
  check(!reader_error && reader_snapshot.bundle == baseline.bundle &&
            hash_file(reader_snapshot.bundle / "SHA256SUMS") == baseline.pin &&
            fs::read_symlink(live.active()) == live.target(candidate) && !fs::is_symlink(live.pending()),
        "Activation did not preserve the old snapshot and select the reviewed candidate");
  expect_refusal([&] { live.select(baseline, prepare); }, "expected predecessor");
  const auto active_snapshot = current();
  auto verify_lookup = [&](const Catalog &captured) {
    lookup.set("activated", run_lookup(captured, output / "lookup-active", measurement));
    refuse_mixed_projection(captured, earlier, output / "lookup-active");
  };
  auto rollback = [&] {
    live.select(candidate, [&] {
      verify_bundle_files(baseline.bundle, baseline.pin);
      return baseline;
    });
  };
  Json activated;
  if (default_pointer) {
    const auto overridden = run_protected(root, output / "legacy-override", corpus, models, baseline, case_id, true);
    check(canonical(before) == canonical(overridden), "Explicit override did not stay on the legacy bundle");
    activated = run_protected(root, output / "activated", corpus, models, active_snapshot, case_id, true, {}, true,
                              [&](const Catalog &captured) {
                                rollback();
                                check(current().pin == baseline.pin, "Private rollback did not restore the predecessor");
                                verify_lookup(captured);
                              });
  } else {
    activated = run_protected(root, output / "activated", corpus, models, active_snapshot, case_id, projected);
    if (projected) verify_lookup(active_snapshot);
    rollback();
  }
  const auto restored_snapshot = current();
  const auto restored = run_protected(root, output / "restored", corpus, models, restored_snapshot, case_id, projected, {}, default_pointer);
  if (projected) {
    lookup.set("restored", run_lookup(restored_snapshot, {}, measurement));
    check(canonical(lookup["before"]) == canonical(lookup["restored"]) &&
              fs::read_symlink(live.active()) == live.target(baseline),
          "Rollback lost the baseline");
    if (!default_pointer) {
      lookup.set("in_flight", run_lookup(active_snapshot, output / "lookup-in-flight", measurement));
      const auto pending = run_protected(root, output / "in-flight", corpus, models, active_snapshot, case_id, true);
      check(canonical(lookup["activated"]) == canonical(lookup["in_flight"]) &&
            canonical(pending) == canonical(activated), "Request reselected its generation");
    }
  }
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
  if (projected) {
    report.set("schema", Json::string("unllm.private-catalog-snapshot-trial/1"));
    report.set("snapshot_fixture_sha256", Json::string(snapshot_fixture_sha));
    report.set("lookup", lookup);
    report.set("same_bundle_earlier_manifest_sha256", Json::string(earlier.manifest_pin));
    report.set("mixed_projection", Json::string("refused_before_build"));
    report.set("in_flight_assembly_matches_activation", Json::boolean(true));
  }
  if (default_pointer) {
    report.set("schema", Json::string("unllm.private-catalog-default-pointer-trial/1"));
    report.set("explicit_legacy_override", Json::string("passed"));
    report.set("rollback_after_capture_before_interpretation", Json::boolean(true));
    report.set("lookup_uses_ordinary_capture", Json::boolean(true));
  }
  save(output / "receipt.json", canonical(report) + "\n");
  flush_job_path(output / "receipt.json");
  flush_job_path(output, true);
  for (const auto *arm : {"before", "activated", "restored"})
    check(fs::remove(output / arm / "run/project/converter"), "Disposable protected binary was not released");
  if (default_pointer)
    check(fs::remove(output / "legacy-override/run/project/converter"), "Disposable override binary was not released");
  else if (projected)
    check(fs::remove(output / "in-flight/run/project/converter"), "Disposable snapshot binary was not released");
  std::cout << "Private publication and rollback preserved the protected build\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

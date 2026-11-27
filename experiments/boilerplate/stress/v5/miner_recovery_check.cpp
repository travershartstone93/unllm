#include "miner_batch_projection.h"
#include "miner_recovery_inputs.h"
#include "package_record.h"
#include "projection_readback.h"
#include <iostream>

namespace {
using namespace v5;

std::string hash_file(const fs::path &path) {
  check(fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path,
        "Missing or redirected miner file: " + path.string());
  return sha256(read_file(path, 64 * 1024 * 1024));
}

Json tree(const fs::path &root) {
  check(fs::canonical(root) == root && fs::is_directory(root), "Invalid miner artifact directory");
  auto result = Json::object();
  std::uintmax_t bytes = 0;
  for (const auto &entry : fs::recursive_directory_iterator(root)) {
    if (fs::is_directory(entry.symlink_status())) continue;
    check(fs::is_regular_file(entry.symlink_status()), "Unexpected file type in miner artifacts");
    bytes += entry.file_size();
    check(bytes <= 128 * 1024 * 1024 && result.size() < 4096, "Miner checkpoint exceeds the audit bound");
    result.set(entry.path().lexically_relative(root).generic_string(), Json::string(hash_file(entry.path())));
  }
  return result;
}

std::string col(const Stmt &query, int i) {
  const auto data = sqlite3_column_text(query.get(), i);
  check(data != nullptr, "Unexpected null in miner ledger");
  return reinterpret_cast<const char *>(data);
}

int64_t col_integer(const Stmt &query, int i) {
  check(sqlite3_column_type(query.get(), i) == SQLITE_INTEGER, "Expected integer in miner ledger");
  return sqlite3_column_int64(query.get(), i);
}

struct Archive {
  fs::path package;
  std::string pin;
  Json files, jobs, dependencies, attempts, streams, programs, projection, costs;
  Json worker_resources = Json::object();
  int64_t released = 0;
};

Archive verify_archive(const fs::path &root, const Json &pins) {
  const auto db_path = root / "queue.sqlite";
  const auto db_pin = required_text(pins, "queue_sha256");
  check(hash_file(db_path) == db_pin, "Miner queue database digest mismatch");
  PinnedDatabase database(db_path, db_pin);
  auto integrity = prepare(database.get(), "PRAGMA integrity_check");
  check(sqlite3_step(integrity.get()) == SQLITE_ROW && col(integrity, 0) == "ok" &&
            sqlite3_step(integrity.get()) == SQLITE_DONE, "Miner queue integrity check failed");
  auto config = prepare(database.get(), "SELECT value FROM config WHERE key='config_hash'");
  check(sqlite3_step(config.get()) == SQLITE_ROW, "Missing miner run configuration");
  const auto config_hash = col(config, 0);
  auto cancelled = prepare(database.get(), "SELECT value FROM config WHERE key='cancelled'");
  check(sqlite3_step(cancelled.get()) == SQLITE_ROW && col(cancelled, 0) == "0", "Miner run was cancelled");

  Archive result;
  result.package = root / "stage/package";
  result.pin = required_text(pins, "catalog_sha256");
  check(hash_file(result.package / "manifest.json") == result.pin, "Miner catalog manifest digest mismatch");
  const auto manifest = Json::parse(read_file(result.package / "manifest.json", 1024 * 1024));
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" && manifest["status"].text() == "local staged review",
        "Expected an isolated miner stage");
  result.files = manifest["files"];
  result.jobs = Json::object();
  result.programs = Json::object();
  result.attempts = Json::object();
  result.streams = Json::object();
  result.dependencies = Json::array();
  auto attempts = prepare(database.get(), "SELECT job,n,outcome,finished IS NOT NULL,detail FROM attempt ORDER BY job,n");
  std::map<std::string, std::string> committed, job_receipts;
  std::map<std::string, int> job_attempts;
  int rc;
  while ((rc = sqlite3_step(attempts.get())) == SQLITE_ROW) {
    const auto name = col(attempts, 0), outcome = col(attempts, 2);
    const auto n = col_integer(attempts, 1);
    check(col_integer(attempts, 3) == 1 && n == ++job_attempts[name] &&
              (outcome == "committed" || outcome == "interrupted") && !committed.contains(name),
          "Unexpected attempt history in miner ledger");
    if (!result.attempts.contains(name)) result.attempts.set(name, Json::array());
    result.attempts[name].push(Json::string(outcome));
    if (outcome == "committed") committed.emplace(name, col(attempts, 4));
  }
  check(rc == SQLITE_DONE, "Cannot read miner attempts");
  auto jobs = prepare(database.get(), "SELECT name,id,source,route,stream,state,attempts,receipt FROM job ORDER BY name");
  struct Release { std::string job; Json value; };
  std::vector<Release> releases;
  double cpu = 0, wall = 0;
  int64_t downloads = 0;
  while ((rc = sqlite3_step(jobs.get())) == SQLITE_ROW) {
    const auto name = col(jobs, 0), id = col(jobs, 1), receipt = col(jobs, 7);
    check(!name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == name.npos &&
              col(jobs, 5) == "done" && col_integer(jobs, 6) == job_attempts.at(name) &&
              committed.at(name) == receipt, "Job and committed attempt disagree");
    job_receipts.emplace(name, receipt);
    const auto output = root / name;
    check(hash_file(output / "checkpoint.json") == receipt, "Miner checkpoint digest mismatch: " + name);
    const auto checkpoint = Json::parse(read_file(output / "checkpoint.json", 65536));
    check(checkpoint["phase"].text() == name && checkpoint["job_id"].text() == id &&
              checkpoint["attempt"].integer() == job_attempts.at(name) && checkpoint["config_sha256"].text() == config_hash,
          "Miner checkpoint identity mismatch: " + name);
    auto files = tree(output);
    files.erase("checkpoint.json");
    check(record_hash(files) == checkpoint["tree_sha256"].text(), "Miner checkpoint payload changed: " + name);
    if (name == "stage") {
      auto actual = Json::object();
      for (const auto &[file, hash] : files.members())
        if (file.starts_with("package/") && file != "package/manifest.json") actual.set(file.substr(8), hash);
      check(checkpoint["manifest_sha256"].text() == result.pin && canonical(actual) == canonical(result.files) &&
                result.files["bundle/SHA256SUMS"].text() == manifest["bundle_sha256"].text(), "Unbound miner stage payload");
    }
    const auto resources = checkpoint["resources"];
    check(resources["cpu_seconds"].is_number() && resources["wall_seconds"].is_number() &&
              resources["download_bytes"].is_integer(), "Missing miner worker cost");
    cpu += resources["cpu_seconds"].real();
    wall += resources["wall_seconds"].real();
    downloads += resources["download_bytes"].integer();
    result.worker_resources.set(name, resources);
    check(!fs::exists(output / ".test-programs"), "Disposable program directory survived the checkpoint");
    if (files.contains("tested-programs.json")) {
      auto release = pinned_json(output / "tested-programs.json", files["tested-programs.json"].text());
      check(release["schema"].text() == "unllm.tested-programs/1" && release["phase"].text() == name &&
                release["config_sha256"].text() == config_hash, "Unbound program release receipt");
      for (const auto &[file, hash] : release["checked_outputs"].members())
        check(files[file].text() == hash.text() && !hash.text().empty(), "Released program verdict changed");
      releases.push_back({name, release});
      for (const auto &[program, hash] : release["program_sha256"].members()) {
        check(hash.is_string() && hash.text().size() == 64, "Invalid released program digest");
        result.programs.set(name + "/" + program, hash);
      }
      result.released += release["released_bytes"].integer();
    }
    auto job = Json::object();
    job.set("id", Json::string(id));
    job.set("source", Json::string(col(jobs, 2)));
    job.set("route", Json::string(col(jobs, 3)));
    job.set("stream", Json::string(col(jobs, 4)));
    result.jobs.set(name, job);
  }
  check(rc == SQLITE_DONE && result.jobs.contains("stage") && result.jobs.size() == result.attempts.size(), "Incomplete miner ledger");
  for (const auto &[name, release] : releases)
    for (const auto &[parent, hash] : release["input_checkpoints"].members())
      check(job_receipts.at(parent) == hash.text(), "Released program references a different input checkpoint: " + name);
  auto dependencies = prepare(database.get(), "SELECT job,requires FROM dependency ORDER BY job,requires");
  while ((rc = sqlite3_step(dependencies.get())) == SQLITE_ROW) {
    const auto name = col(dependencies, 0), parent = col(dependencies, 1);
    check(result.jobs.contains(name) && result.jobs.contains(parent), "Unbound miner dependency");
    result.dependencies.push(Json::string(name + "/" + parent));
  }
  check(rc == SQLITE_DONE, "Cannot read miner dependencies");
  auto streams = prepare(database.get(), "SELECT name,service FROM stream ORDER BY name");
  while ((rc = sqlite3_step(streams.get())) == SQLITE_ROW)
    result.streams.set(col(streams, 0), Json::number(col_integer(streams, 1)));
  check(rc == SQLITE_DONE, "Cannot read miner streams");
  result.costs = Json::object();
  result.costs.set("completed_worker_cpu_seconds", Json::real(cpu));
  result.costs.set("completed_worker_summed_wall_seconds", Json::real(wall));
  result.costs.set("download_bytes", Json::number(downloads));
  result.costs.set("config_sha256", Json::string(config_hash));
  result.projection = pinned_json(result.package / "cross-check.json", required_text(result.files, "cross-check.json"));
  return result;
}

Json compare_files(const Archive &recovered, const Archive &clean) {
  constexpr std::string_view index = "packs/brickcontracts/tantivy/";
  auto summary = Json::object(), index_changes = Json::object();
  std::size_t same = 0;
  for (const auto &[name, hash] : recovered.files.members()) {
    if (hash.text() == clean.files[name].text()) {
      ++same;
      continue;
    }
    check(name.starts_with(index) || name == "evidence/acquisition.json", "Stable catalog payload changed: " + name);
    if (name.starts_with(index)) index_changes.set(name, Json::string(clean.files.contains(name) ? "changed" : "recovered_only"));
  }
  for (const auto &[name, hash] : clean.files.members()) {
    if (recovered.files.contains(name)) continue;
    check(name.starts_with(index), "Extra clean catalog payload: " + name);
    index_changes.set(name, Json::string("clean_only"));
  }
  for (const auto *name : {"contracts.json", "class-contracts.json", "semantic-ports.json", "contracts.sqlite", "facts.dl",
                          "bundle/SHA256SUMS", "packs/brickcontracts/shard-000.sqlite"})
    (void)required_text(clean.files, name);
  summary.set("identical_files", Json::number(same));
  summary.set("recovered_files", Json::number(recovered.files.size()));
  summary.set("clean_files", Json::number(clean.files.size()));
  summary.set("tantivy_file_changes", index_changes);
  summary.set("acquisition_receipt_changed", Json::boolean(recovered.files["evidence/acquisition.json"].text() != clean.files["evidence/acquisition.json"].text()));
  return summary;
}

Json search_results(const Archive &archive, const fs::path &work) {
  const auto pack = archive.package / "packs/brickcontracts", scratch = work / "search-copy";
  const auto index = scratch / "tantivy";
  fs::create_directories(index);
  // Tantivy opens a lock file for reading the index. Give that lock a private copy.
  for (const auto &entry : fs::directory_iterator(pack / "tantivy"))
    fs::copy_file(entry.path(), index / entry.path().filename());
  fs::copy_file(pack / "shard-000.sqlite", scratch / "shard-000.sqlite");
  const auto before = canonical(tree(index));
  const auto hits = check_tantivy(scratch, required_text(archive.files, "packs/brickcontracts/shard-000.sqlite"),
                                  archive.projection["tantivy"]);
  check(canonical(tree(index)) == before, "Tantivy changed the private projection payload");
  fs::remove_all(scratch);
  return hits;
}

Json logic_results(const Archive &archive, const fs::path &work) {
  const auto dir = work / "deduced";
  fs::create_directory(dir);
  const fs::path source = UNLLM_SOURCE_DIR;
  run({source / ".deps/bin/souffle", "-F", archive.package / "facts", "-D", dir, archive.package / "facts.dl"});
  return check_deduced_relations(dir, archive.projection["logical"]);
}

Json transfer(const Archive &archive, const fs::path &fixture, const fs::path &work) {
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  run({bin / "v5-measurement-transfer", archive.package, archive.pin, fixture, work / "transfer", "projected"});
  const auto summary = Json::parse(read_file(work / "transfer/summary.json", 65536));
  const auto decision = Json::parse(read_file(work / "transfer/0/build/decision.json", 65536));
  check(decision["status"].text() == "selected" && decision["eligible"].size() == 1 &&
            decision["package"].text() == archive.pin && summary["package"].text() == archive.pin &&
            summary["programs"].size() == 1 &&
            summary["programs"].at(0)["binding"].text() == decision["eligible"].at(0)["id"].text(),
        "Recovered catalog did not deliver the public task");
  auto result = Json::object();
  result.set("task_sha256", decision["task_sha256"]);
  result.set("selected", decision["eligible"].at(0));
  result.set("program", summary["programs"].at(0));
  return result;
}

void check_deduction_tools(const Json &pins) {
  const fs::path source = UNLLM_SOURCE_DIR;
  for (const auto *path : {".deps/bin/souffle", ".deps/native/usr/bin/souffle"})
    check(hash_file(source / path) == required_text(pins, path), "Stale deduction tool");
}

void audit_archive(const fs::path &corpus, const Json &pins, const fs::path &work) {
  const auto archive = verify_archive(miner_run(corpus, pins, "v5-queue-"), pins);
  auto report = Json::object();
  report.set("schema", Json::string("unllm.miner-archive-audit/1"));
  report.set("queue_sha256", pins["queue_sha256"]);
  report.set("catalog_sha256", Json::string(archive.pin));
  report.set("checked_stage_files", Json::number(archive.files.size()));
  report.set("jobs", archive.jobs);
  report.set("dependencies", archive.dependencies);
  report.set("attempts", archive.attempts);
  report.set("worker_cost", archive.costs);
  report.set("worker_resources", archive.worker_resources);
  report.set("released_program_digests", archive.programs);
  report.set("released_bytes", Json::number(archive.released));
  check(fs::create_directory(work), "Use a fresh archive verification directory");
  save(work / "receipt.json", canonical(report));
  std::cout << "Archived miner checkpoints, program evidence and costs agree\n";
}

void verify_batch(const fs::path &corpus, const Json &inputs, const fs::path &work) {
  const auto pins = inputs["batch"];
  check_deduction_tools(inputs["deduction_tools"]);
  const auto archive = verify_archive(miner_run(corpus, pins, "v5-queue-"), pins);
  check(archive.projection["query_library"].text() == UNLLM_V5_RECOVERY_SEARCH_SHA256, "Unexpected batch search reader");
  for (const auto &[job, attempts] : archive.attempts.members())
    check(canonical(attempts) == R"(["committed"])", "The archived clean batch includes retries: " + job);
  check(fs::create_directory(work), "Use a fresh batch verification directory");
  const auto lexical = search_results(archive, work), logic = logic_results(archive, work);
  const auto bindings = verify_batch_bindings(archive.package, archive.files, lexical, logic);

  std::size_t rows = 0;
  for (const auto &binding : bindings.items()) rows += binding["kind"].text() == "row";
  const auto cpu = archive.costs["completed_worker_cpu_seconds"].real();
  const auto wall = archive.costs["completed_worker_summed_wall_seconds"].real();
  check(cpu > 0 && wall > 0, "Missing batch worker cost");
  int64_t peak_rss = 0, peak_disk = 0;
  for (const auto &[phase, resources] : archive.worker_resources.members()) {
    check(resources["largest_process_rss_kib"].is_integer() && resources["sampled_run_disk_bytes"].is_integer(),
          "Missing batch resource peak: " + phase);
    peak_rss = std::max(peak_rss, resources["largest_process_rss_kib"].integer());
    peak_disk = std::max(peak_disk, resources["sampled_run_disk_bytes"].integer());
  }
  auto cost = archive.costs.clone();
  cost.set("largest_process_rss_kib", Json::number(peak_rss));
  cost.set("peak_sampled_run_disk_bytes", Json::number(peak_disk));
  cost.set("integration_cpu_seconds", archive.worker_resources["integration"]["cpu_seconds"]);
  cost.set("admitted_row_bindings_per_worker_cpu_minute", Json::real(60.0 * rows / cpu));
  cost.set("admitted_row_bindings_per_summed_worker_wall_minute", Json::real(60.0 * rows / wall));
  auto report = Json::object();
  report.set("schema", Json::string("unllm.miner-batch-projection-audit/1"));
  report.set("catalog_sha256", Json::string(archive.pin));
  report.set("checked_stage_files", Json::number(archive.files.size()));
  report.set("completed_jobs", Json::number(archive.jobs.size()));
  report.set("released_program_digests", Json::number(archive.programs.size()));
  report.set("row_bindings", Json::number(rows));
  report.set("library_classes", Json::number(bindings.size() - rows));
  report.set("bindings", bindings);
  report.set("tantivy", lexical);
  report.set("souffle", logic);
  report.set("archived_worker_cost", cost);
  report.set("worker_resources", archive.worker_resources);
  report.set("activation_performed", Json::boolean(false));
  report.set("application_delivered", Json::boolean(false));
  save(work / "receipt.json", canonical(report));
  std::cout << "Archived batch, binding identities and projections agree\n";
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 5, "Usage: v5-miner-recovery-check CORPUS_MOUNT INPUTS FIXTURE|--batch|--archive NEW_DIR");
  const auto corpus = fs::canonical(argv[1]), work = fs::path(argv[4]);
  const auto inputs = Json::parse(read_file(argv[2], 65536));
  if (std::string_view(argv[3]) == "--archive") {
    audit_archive(corpus, inputs, work);
    return 0;
  }
  if (std::string_view(argv[3]) == "--batch") {
    verify_batch(corpus, inputs, work);
    return 0;
  }
  const auto fixture = fs::canonical(argv[3]);
  const auto receipt_pin = required_text(inputs["recovery"], "sha256");
  const auto receipt = pinned_json(miner_run(corpus, inputs["recovery"], "v5-recovery-") / "recovery.json", receipt_pin);
  const auto recovered_root = miner_run(corpus, inputs["recovered"], "v5-queue-"), clean_root = miner_run(corpus, inputs["clean"], "v5-queue-");
  check(recovered_root != clean_root && fs::path(required_text(receipt, "queue")).filename() == recovered_root.filename() &&
            receipt["manifest_sha256"].text() == required_text(inputs["recovered"], "catalog_sha256"), "Unbound interrupted queue receipt");
  check(hash_file(fixture) == required_text(inputs, "fixture_sha256"), "Stale public recovery fixture");
  check_deduction_tools(inputs["deduction_tools"]);
  const auto recovered = verify_archive(recovered_root, inputs["recovered"]), clean = verify_archive(clean_root, inputs["clean"]);
  const auto same = [](const Json &a, const Json &b) { return canonical(a) == canonical(b); };
  check(same(recovered.jobs, clean.jobs) && same(recovered.dependencies, clean.dependencies) &&
            same(recovered.streams, clean.streams) && same(recovered.streams, receipt["streams"]) &&
            recovered.costs["config_sha256"].text() == clean.costs["config_sha256"].text() &&
            recovered.jobs.size() == static_cast<std::size_t>(receipt["completed_jobs"].integer()) &&
            same(recovered.programs, clean.programs) && recovered.programs.size() == static_cast<std::size_t>(receipt["released_programs"].integer()) &&
            recovered.released == receipt["released_bytes"].integer(), "Recovered job or released-program identity differs from the clean queue");
  auto retried = Json::array();
  std::size_t recovered_attempts = 0;
  for (const auto &[name, attempts] : recovered.attempts.members()) {
    check(canonical(clean.attempts[name]) == R"(["committed"])", "Control queue retried a job");
    recovered_attempts += attempts.size();
    if (attempts.size() > 1) retried.push(Json::string(name));
  }
  check(retried.size() == 1 && recovered_attempts == static_cast<std::size_t>(receipt["attempt_count"].integer()) &&
            canonical(recovered.attempts[retried.at(0).text()]) == R"(["interrupted","committed"])", "Interrupted job did not commit exactly once after retry");
  const auto files = compare_files(recovered, clean);
  check(recovered.projection["query_library"].text() == UNLLM_V5_RECOVERY_SEARCH_SHA256 &&
            same(recovered.projection, clean.projection), "Projection comparison uses a different reader or archived scope");

  check(fs::create_directory(work), "Use a fresh miner recovery run directory");
  auto replay = [&](const Archive &archive, const std::string &arm) {
    const auto dir = work / arm;
    fs::create_directory(dir);
    auto observations = Json::object();
    observations.set("tantivy", search_results(archive, dir));
    observations.set("souffle", logic_results(archive, dir));
    observations.set("construction", transfer(archive, fixture, dir));
    save(dir / "observed.json", canonical(observations));
    return observations;
  };
  const auto recovered_output = replay(recovered, "recovered"), clean_output = replay(clean, "clean");
  check(same(recovered_output, clean_output), "Recovered projection or executed output diverges from the clean queue");
  auto report = Json::object();
  report.set("schema", Json::string("unllm.miner-recovery-comparison/1"));
  report.set("recovery_sha256", Json::string(receipt_pin));
  report.set("recovered_catalog_sha256", Json::string(recovered.pin));
  report.set("clean_catalog_sha256", Json::string(clean.pin));
  report.set("jobs", Json::number(recovered.jobs.size()));
  report.set("recovered_attempts", Json::number(recovered_attempts));
  report.set("retried", retried);
  report.set("retained_program_digests", Json::number(recovered.programs.size()));
  report.set("retained_program_digest_map_sha256", Json::string(digest(recovered.programs)));
  report.set("recovered_released_bytes", Json::number(recovered.released));
  report.set("recovered_worker_cost", recovered.costs);
  report.set("clean_worker_cost", clean.costs);
  report.set("archived_scheduler_controls", receipt["controls"]);
  report.set("files", files);
  report.set("matched_observations", recovered_output);
  report.set("application_delivered", Json::boolean(false));
  report.set("activation_performed", Json::boolean(false));
  save(work / "receipt.json", canonical(report));
  std::cout << "Recovered ledger and clean catalog projections agree\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

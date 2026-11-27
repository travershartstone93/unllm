#include "miner_recovery_inputs.h"
#include "package_record.h"
#include "pinned_database.h"
#include <algorithm>
#include <iostream>
#include <sstream>

extern "C" {
void *us_open(const char *);
uint32_t us_schema(const void *);
int32_t us_search(const void *, const char *, const char *, uint32_t, uint32_t *, int64_t *, float *);
void us_close(void *);
}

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
  const auto pack = archive.package / "packs/brickcontracts", index = work / "tantivy";
  fs::create_directory(index);
  // Tantivy opens a lock file for reading the index. Give that lock a private copy.
  for (const auto &entry : fs::directory_iterator(pack / "tantivy"))
    fs::copy_file(entry.path(), index / entry.path().filename());
  const auto before = canonical(tree(index));
  PinnedDatabase docs(pack / "shard-000.sqlite", required_text(archive.files, "packs/brickcontracts/shard-000.sqlite"));
  auto hits = Json::object();
  {
    std::unique_ptr<void, decltype(&us_close)> search(us_open(index.c_str()), us_close);
    check(search && us_schema(search.get()) >= 2, "Cannot read the staged Tantivy projection");
    const auto expected = archive.projection["tantivy"];
    check(expected.is_object() && expected.size() > 0 && expected.size() <= 32, "Missing pinned lexical queries");
    for (const auto &[query, want] : expected.members()) {
      uint32_t shard = 0;
      int64_t id = 0;
      float score = 0;
      check(us_search(search.get(), query.c_str(), nullptr, 1, &shard, &id, &score) == 1 && shard == 0,
            "Tantivy query did not return a title: " + query);
      auto doc = prepare(docs.get(), "SELECT title FROM docs WHERE doc_id=?");
      check(sqlite3_bind_int64(doc.get(), 1, id) == SQLITE_OK && sqlite3_step(doc.get()) == SQLITE_ROW &&
                col(doc, 0) == want.text() && sqlite3_step(doc.get()) == SQLITE_DONE, "Tantivy title mismatch: " + query);
      hits.set(query, want);
    }
  }
  check(canonical(tree(index)) == before, "Tantivy changed the private projection payload");
  fs::remove_all(index);
  return hits;
}

Json logic_results(const Archive &archive, const fs::path &work) {
  const auto dir = work / "deduced";
  fs::create_directory(dir);
  const fs::path source = UNLLM_SOURCE_DIR;
  run({source / ".deps/bin/souffle", "-F", archive.package / "facts", "-D", dir, archive.package / "facts.dl"});
  auto actual = Json::object();
  for (const auto *relation : {"Observed", "ObservedEvent", "TestedMethod", "TestedTransform", "MeasuredOutput"}) {
    std::istringstream lines(read_file(dir / (std::string(relation) + ".csv"), 65536));
    std::vector<std::string> rows;
    for (std::string line; std::getline(lines, line);) rows.push_back(line);
    std::sort(rows.begin(), rows.end());
    auto sorted = Json::array();
    for (const auto &row : rows) sorted.push(Json::string(row));
    check(canonical(sorted) == canonical(archive.projection["logical"][relation]), "Deduced catalog relation changed");
    actual.set(relation, sorted);
  }
  return actual;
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
} // namespace

int main(int argc, char **argv) try {
  check(argc == 5, "Usage: v5-miner-recovery-check CORPUS_MOUNT INPUTS FIXTURE NEW_DIR");
  const auto corpus = fs::canonical(argv[1]), fixture = fs::canonical(argv[3]), work = fs::path(argv[4]);
  const auto inputs = Json::parse(read_file(argv[2], 65536));
  const auto receipt_pin = required_text(inputs["recovery"], "sha256");
  const auto receipt = pinned_json(miner_run(corpus, inputs["recovery"], "v5-recovery-") / "recovery.json", receipt_pin);
  const auto recovered_root = miner_run(corpus, inputs["recovered"], "v5-queue-"), clean_root = miner_run(corpus, inputs["clean"], "v5-queue-");
  check(recovered_root != clean_root && fs::path(required_text(receipt, "queue")).filename() == recovered_root.filename() &&
            receipt["manifest_sha256"].text() == required_text(inputs["recovered"], "catalog_sha256"), "Unbound interrupted queue receipt");
  check(hash_file(fixture) == required_text(inputs, "fixture_sha256"), "Stale public recovery fixture");
  const fs::path source = UNLLM_SOURCE_DIR;
  for (const auto *path : {".deps/bin/souffle", ".deps/native/usr/bin/souffle"})
    check(hash_file(source / path) == required_text(inputs["deduction_tools"], path), "Stale deduction tool");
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

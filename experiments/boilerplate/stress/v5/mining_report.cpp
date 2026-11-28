#include "package_record.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <sstream>

namespace {
using namespace unllm::native;
namespace fs = std::filesystem;
using Ids = std::set<std::string>;

void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}

Json object(std::initializer_list<std::pair<std::string, Json>> fields) {
  auto result = Json::object();
  for (const auto &[key, value] : fields)
    result.set(key, value);
  return result;
}

void expect_schema(const Json &document, const std::string &schema) {
  require(document["schema"].text() == schema, "Expected " + schema);
}

std::size_t count(const Json &value, const std::string &field) {
  const auto number = value[field];
  require(number.is_integer() && number.integer() >= 0,
          "Invalid evidence count: " + field);
  return number.integer();
}

double measurement(const Json &value, const std::string &field) {
  const auto number = value[field];
  require(number.is_number() && std::isfinite(number.real()) &&
              number.real() >= 0,
          "Invalid machine-time evidence: " + field);
  return number.real();
}

Json list(const Ids &ids) {
  auto result = Json::array();
  for (const auto &id : ids)
    result.push(Json::string(id));
  return result;
}

std::string tuple(std::initializer_list<std::string> values) {
  auto items = Json::array();
  for (const auto &value : values)
    items.push(Json::string(value));
  return canonical(items);
}

Ids ids(const Json &values) {
  require(values.is_array(), "Expected a list of identities");
  Ids result;
  for (const auto &value : values.items()) {
    require(value.is_string() && !value.text().empty() &&
                result.insert(value.text()).second,
            "Invalid or repeated identity");
  }
  return result;
}

fs::path resolve(const fs::path &root, const std::string &name) {
  const fs::path relative(name);
  require(!relative.empty() && relative.is_relative() &&
              relative == relative.lexically_normal() &&
              relative.begin()->string() != "..",
          "Expected a relative evidence path: " + name);
  const auto file = fs::canonical(root / relative);
  const auto within = file.lexically_relative(root);
  require(!within.empty() && within.begin()->string() != "..",
          "Evidence escapes its root: " + name);
  return file;
}

std::string verify_bytes(const fs::path &file, const std::string &pin) {
  require(fs::is_regular_file(file), "Missing evidence: " + file.string());
  auto bytes = read_file(file, 64 * 1024 * 1024);
  require(sha256(bytes) == pin, "Evidence digest mismatch: " + file.string());
  return bytes;
}

struct Roots {
  fs::path corpus, repo;

  std::string bytes(const Json &ref) const {
    const auto root = ref["root"].text("corpus");
    require(root == "corpus" || root == "repo", "Unknown evidence root");
    return verify_bytes(
        resolve(root == "corpus" ? corpus : repo, required_text(ref, "path")),
        required_text(ref, "sha256"));
  }

  Json json(const Json &ref) const { return Json::parse(bytes(ref)); }
};

std::string member_pin(const std::string &seal, const std::string &member) {
  std::istringstream lines(seal);
  std::string result;
  for (std::string row; std::getline(lines, row);) {
    if (row.size() >= 66 && row.substr(66) == member) {
      require(row.substr(64, 2) == "  " && result.empty(),
              "Invalid seal row: " + member);
      result = row.substr(0, 64);
    }
  }
  require(!result.empty(), "Member missing from seal: " + member);
  return result;
}

struct Stage {
  fs::path directory;
  std::string pin;
  Json manifest;

  std::string member(const std::string &name) const {
    return verify_bytes(resolve(directory, name),
                        required_text(manifest["files"], name));
  }
  Json json(const std::string &name) const { return Json::parse(member(name)); }
};

Stage stage(const Roots &roots, const Json &ref) {
  const auto path = resolve(roots.corpus, required_text(ref, "path"));
  const auto pin = required_text(ref, "sha256");
  auto manifest = v5::pinned_json(path, pin);
  expect_schema(manifest, "unllm.staged-acquisition/1");
  require(manifest["status"].text() == "local staged review",
          "Expected a reviewed stage");
  return {path.parent_path(), pin, manifest};
}

std::string binding_key(const std::string &component,
                        const std::string &binding, const std::string &from,
                        const std::string &to) {
  return tuple({component, binding, from, to});
}

std::string raw_key(const Json &raw) {
  return binding_key(required_text(raw, "brick"), required_text(raw, "id"),
                     required_text(raw, "from"), required_text(raw, "to"));
}

std::string evidence_binding_key(const Json &key) {
  fields_only(key, {"component_id", "binding_id", "from", "to"});
  return binding_key(required_text(key, "component_id"),
                     required_text(key, "binding_id"),
                     required_text(key, "from"), required_text(key, "to"));
}

using Rows = std::map<std::string, Json>;

Rows rows(const Json &table) {
  require(table["providers"].is_array(), "Missing provider table");
  Rows result;
  for (const auto &raw : table["providers"].items())
    require(result.emplace(raw_key(raw), raw).second,
            "Repeated raw binding identity");
  return result;
}

Rows staged_rows(const Stage &package) {
  const auto seal = package.member("bundle/SHA256SUMS");
  require(sha256(seal) == required_text(package.manifest, "bundle_sha256") &&
              member_pin(seal, "providers/contracts.json") ==
                  required_text(package.manifest["files"],
                                "bundle/providers/contracts.json"),
          "Executable bundle and stage provider pins disagree");
  return rows(package.json("bundle/providers/contracts.json"));
}

Rows contracts(const Stage &package) {
  const auto rows = package.json("contracts.json");
  require(rows.is_array(), "Missing row contracts");
  Rows result;
  for (const auto &row : rows.items()) {
    const auto name = required_text(row, "capability_id");
    require(result.emplace(name, row).second,
            "Repeated capability in compatibility view: " + name);
  }
  return result;
}

bool describes(const Json &contract, const Json &raw) {
  const auto face = contract["interface"];
  return contract["legacy_brick"].text() == raw["brick"].text() &&
         face["callable"].text() == raw["call"].text() &&
         face["structural_input"].text() == raw["from"].text() &&
         face["structural_output"].text() == raw["to"].text();
}

std::string implementation(const Stage &package, const Json &contract) {
  const auto source = contract["source"];
  const auto pin = required_text(source, "implementation_sha256");
  require(sha256(package.member("bundle/" + required_text(source, "header"))) ==
              pin,
          "Contract implementation differs from its bundle member");
  return pin;
}

struct Metrics {
  enum Kind {
    jobs,
    candidates,
    requalified,
    retained,
    new_capabilities,
    reproduced_api,
    task_transfers,
    promoted,
    kind_count
  };
  std::array<Ids, kind_count> identities;

  Json counts() const {
    static constexpr const char *names[] = {
        "completed_mining_jobs",
        "candidates_tested",
        "known_operations_requalified",
        "retained_operations_first_qualified",
        "distinct_new_capabilities",
        "reproduced_api_profiles",
        "documented_fresh_task_transfers",
        "earlier_operations_promoted"};
    auto result = Json::object();
    for (std::size_t i = 0; i < identities.size(); ++i)
      result.set(names[i], Json::number(identities[i].size()));
    return result;
  }

  void add(const Metrics &other) {
    for (std::size_t i = 0; i < identities.size(); ++i)
      identities[i].insert(other.identities[i].begin(),
                           other.identities[i].end());
  }
};

struct Report {
  std::string id;
  Metrics metrics;
  Json detail;
};

struct Queue {
  std::string registry;
  std::string human_time;
  Ids phases;
  Json jobs;
  std::size_t attempts = 0;
  double wall = 0, cpu = 0;
  std::size_t bytes = 0;
};

Queue queue(const Roots &roots, const Stage &package, const Json &refs) {
  const auto status = roots.json(refs["status"]);
  const auto seal_ref = refs["stage_checkpoint"];
  const auto final = roots.json(seal_ref);
  const auto evidence = package.json("evidence/acquisition.json");
  expect_schema(status, "unllm.acquisition-status/1");
  expect_schema(evidence, "unllm.acquisition-evidence/1");
  require(status["manifest_sha256"].text() == package.pin &&
              status["cancelled"].is_boolean() && !status["cancelled"].flag() &&
              final["phase"].text() == "stage",
          "Queue status is not a successful stage report");
  std::map<std::string, Json> checkpoints;
  auto add = [&](const Json &checkpoint) {
    expect_schema(checkpoint, "unllm.acquisition-checkpoint/1");
    require(
        checkpoint["config_sha256"].text() == status["config_sha256"].text() &&
            checkpoints.emplace(required_text(checkpoint, "job_id"), checkpoint)
                .second,
        "Inconsistent job checkpoint");
  };
  require(evidence["checkpoints"].is_array() && status["jobs"].is_array(),
          "Missing queue records");
  for (const auto &checkpoint : evidence["checkpoints"].items())
    add(checkpoint);
  add(final);
  Queue result{required_text(evidence, "registry_sha256"),
               required_text(evidence, "human_time"),
               {},
               status["jobs"]};
  for (const auto &job : result.jobs.items()) {
    const auto id = required_text(job, "id");
    const auto found = checkpoints.find(id);
    require(found != checkpoints.end() && job["state"].text() == "done",
            "Missing completed job: " + id);
    const auto checkpoint = found->second;
    const auto name = required_text(job, "name");
    const auto source = required_text(job, "source");
    require(checkpoint["phase"].text() == name &&
                checkpoint["source"].text() == source &&
                count(checkpoint, "attempt") == count(job, "attempts") &&
                (name != "stage" ||
                 job["receipt_sha256"].text() == seal_ref["sha256"].text()) &&
                result.phases
                    .insert(tuple({name, source, required_text(job, "stream")}))
                    .second,
            "Job status and checkpoint differ: " + name);
    const auto resources = checkpoint["resources"];
    result.wall += measurement(resources, "wall_seconds");
    result.cpu += measurement(resources, "cpu_seconds");
    result.bytes += count(resources, "download_bytes");
    result.attempts += count(job, "attempts");
    checkpoints.erase(found);
  }
  require(checkpoints.empty(), "Checkpoint outside the status inventory");
  return result;
}

Json machine_time(const Queue &queue) {
  return object({{"worker_wall_seconds", Json::real(queue.wall)},
                 {"worker_cpu_seconds", Json::real(queue.cpu)},
                 {"download_bytes", Json::number(queue.bytes)}});
}

Report pilot(const Roots &roots, const Json &input) {
  const auto producer = stage(roots, input["producer"]["stage"]);
  const auto replay = stage(roots, input["replay"]["stage"]);
  const auto previous = stage(roots, input["previous_stage"]);
  require(previous.pin != producer.pin && previous.pin != replay.pin &&
              producer.pin != replay.pin,
          "Prior stage, producer and independent replay must be distinct");
  const auto original = queue(roots, producer, input["producer"]);
  const auto repeated = queue(roots, replay, input["replay"]);
  require(original.registry == repeated.registry &&
              original.phases == repeated.phases,
          "Independent repeat uses a different queue scope");
  auto shared = Json::object();
  for (const auto *file :
       {"contracts.json", "class-contracts.json", "semantic-ports.json",
        "contracts.sqlite", "bundle/SHA256SUMS",
        "bundle/providers/contracts.json", "evidence/standalone.json",
        "evidence/integration.json"}) {
    const auto pin = sha256(producer.member(file));
    require(sha256(replay.member(file)) == pin,
            "Independent repeat changed " + std::string(file));
    shared.set(file, Json::string(pin));
  }

  const auto review_document = roots.json(input["independent_review"]);
  const auto review = review_document["ordinary_mining"];
  require(review["producer_manifest_sha256"].text() == producer.pin &&
              review["clean_replay_manifest_sha256"].text() == replay.pin &&
              count(review, "clean_pilot_completed_jobs") ==
                  repeated.phases.size() &&
              review["contract_sqlite_semantic_ports_bundle_and_ordinary_"
                     "receipts_byte_equal"]
                  .flag(),
          "Independent review refers to a different replay");
  const auto review_seal = roots.bytes(input["independent_seal"]);
  require(sha256(review_seal) ==
                  review_document["artifact_manifest_sha256"].text() &&
              member_pin(review_seal, "replay-status.json") ==
                  input["replay"]["status"]["sha256"].text() &&
              member_pin(review_seal, "pilot.seconds") ==
                  input["replay_elapsed"]["sha256"].text(),
          "Independent artifacts differ from the review seal");
  std::istringstream seconds(roots.bytes(input["replay_elapsed"]));
  double replay_elapsed;
  std::string extra;
  require((seconds >> replay_elapsed) && std::isfinite(replay_elapsed) &&
              replay_elapsed >= 0 && !(seconds >> extra) &&
              std::abs(replay_elapsed -
                       measurement(review, "clean_pilot_wall_seconds")) < 1e-6,
          "Independent wall time differs from receipt");

  const auto yield = roots.json(input["yield"]);
  require(
      count(yield, "completed_jobs") == original.phases.size() &&
          count(yield, "download_bytes") == original.bytes &&
          count(yield, "activated") == 0 &&
          std::abs(original.wall -
                   measurement(yield, "total_worker_wall_seconds")) < 1e-6 &&
          std::abs(original.cpu - measurement(yield, "worker_cpu_seconds")) <
              1e-6,
      "Reported miner yield or resources differ from the queue");

  const auto raw = staged_rows(producer);
  const auto qualified = contracts(producer);
  const auto older = contracts(previous);
  const auto standalone = producer.json("evidence/standalone.json");
  const auto ordinary = producer.json("evidence/integration.json");
  Metrics metrics;
  const auto batch =
      digest(object({{"observations", shared},
                     {"operations", list(original.phases)},
                     {"registry", Json::string(original.registry)}}));
  for (const auto &phase : original.phases)
    metrics.identities[Metrics::jobs].insert(tuple({batch, phase}));

  Ids tested_operations;
  auto candidates = Json::array();
  auto candidate = [&](const std::string &name, const std::string &kind,
                       const std::string &key) {
    require(standalone[name].is_object() &&
                tested_operations.insert(name).second &&
                metrics.identities[Metrics::candidates].insert(key).second,
            "Missing or repeated standalone evidence: " + name);
    candidates.push(object({{"id", Json::string(name)},
                            {"kind", Json::string(kind)},
                            {"identity", Json::string(key)}}));
  };
  for (const auto &[name, contract] : qualified) {
    Ids matched;
    for (const auto &[key, row] : raw)
      if (describes(contract, row))
        matched.insert(key);
    require(matched.size() == 1 && ordinary[name].is_object() &&
                contract["qualification"]["level"].text() ==
                    "ordinary-emission-tested",
            "Missing exact ordinary row proof: " + name);
    candidate(name, "row", *matched.begin());
  }
  for (const auto &contract : producer.json("class-contracts.json").items()) {
    const auto name = required_text(contract, "provider_id");
    require(contract["qualification"]["level"].text() ==
                "ordinary-header-tested",
            "Missing ordinary class proof: " + name);
    candidate(
        name, "class",
        tuple({"class", name, required_text(contract["interface"], "type")}));
  }
  // The acquisition schema supplies one composition artifact, separately from
  // executable rows.
  if (standalone.contains("sketch"))
    candidate(
        "sketch", "composition-sketch",
        tuple({"sketch", sha256(producer.member("evidence/sketch.json"))}));
  require(tested_operations.size() == standalone.size(),
          "Unaccounted standalone test target");

  auto known = ids(input["requalifications"]);
  auto added = ids(input["new_capabilities"]);
  require(known.size() == count(yield, "known_api_requalifications") &&
              added.size() == count(yield, "distinct_new_capabilities"),
          "Declared operations disagree with measured yield");
  for (const auto &name : known) {
    const auto &current = qualified.at(name);
    require(implementation(producer, current) ==
                implementation(previous, older.at(name)),
            "Requalified operation changed implementation: " + name);
  }
  for (const auto &name : added)
    require(qualified.contains(name) && !older.contains(name),
            "New capability was already qualified: " + name);
  const auto fingerprints = review["independent_fingerprints"];
  require(fingerprints.is_object(),
          "Missing independent reproduction identity");
  for (const auto &[name, pin] : fingerprints.members()) {
    require(pin.text() == required_text(qualified.at(name)["fingerprint"],
                                        "observations_sha256"),
            "Independent fingerprint differs for " + name);
    metrics.identities[Metrics::reproduced_api].insert(name);
  }
  metrics.identities[Metrics::requalified] = known;
  metrics.identities[Metrics::new_capabilities] = added;

  return {
      batch, metrics,
      object(
          {{"candidates", candidates},
           {"shared_api_candidates", Json::number(fingerprints.size())},
           {"known_requalifications", list(known)},
           {"new_capabilities", list(added)},
           {"reproduced_api_fingerprints", fingerprints},
           {"matching_observation_pins", shared},
           {"producer_job_status", original.jobs},
           {"repeat_job_status", repeated.jobs},
           {"producer_attempts", Json::number(original.attempts)},
           {"independent_replay_attempts", Json::number(repeated.attempts)},
           {"machine_time", machine_time(original)},
           {"independent_replay_machine_time", machine_time(repeated)},
           {"independent_replay_elapsed_seconds", Json::real(replay_elapsed)},
           {"manual_effort",
            object({{"requalified_implementation_edits", Json::number(0)},
                    {"shared_tooling_edit_count", Json{}},
                    {"human_seconds", Json{}},
                    {"human_time_status", Json::string(original.human_time)},
                    {"note", Json::string("The requalified implementation "
                                          "matches the prior stage.")}})}})};
}

double timing_value(std::istream &stream, const std::string &field) {
  std::string token;
  const auto prefix = field + "=";
  require((stream >> token) && token.starts_with(prefix),
          "Missing recorded command timing: " + field);
  const auto text = token.substr(prefix.size());
  std::size_t end = 0;
  const auto value = std::stod(text, &end);
  require(end == text.size() && std::isfinite(value) && value >= 0,
          "Invalid command timing: " + field);
  return value;
}

Json retained_time(const Roots &roots, const Json &input, const Json &receipt) {
  auto result =
      object({{"receipt_elapsed_seconds",
               Json::real(count(receipt, "cumulative_elapsed_ms") / 1000.0)}});
  const auto timing = input["command_timing"];
  if (timing.null())
    return result;
  require(timing.is_array() && timing.size() == 2,
          "Expected the initial and resumed command timings");
  double wall = 0, cpu = 0;
  for (const auto &ref : timing.items()) {
    std::istringstream stream(roots.bytes(ref));
    wall += timing_value(stream, "wall_s");
    cpu += timing_value(stream, "cpu_user_s");
    cpu += timing_value(stream, "cpu_sys_s");
    std::string extra;
    require(!(stream >> extra), "Unexpected command timing field");
  }
  result.set("command_wall_seconds", Json::real(wall));
  result.set("command_cpu_seconds", Json::real(cpu));
  return result;
}

std::string retained_key(const Json &binding) {
  const auto key = binding["key"];
  require(digest(key) == required_text(binding, "logical_id"),
          "Retained binding logical identity differs");
  return evidence_binding_key(key);
}

Report retained(const Roots &roots, const Json &input) {
  const auto packet = roots.json(input["packet"]);
  const auto approval = roots.json(input["approval"]);
  const auto final = roots.json(input["receipt"]);
  const auto first = roots.json(input["prior_receipt"]);
  const auto staging = stage(roots, input["catalog"]);
  const auto raw = staged_rows(staging);
  expect_schema(packet, "unllm.h1b-retained-file-value-batch-review/1");
  expect_schema(approval, "unllm.h1b-retained-file-value-approval/1");
  require(approval["packet_sha256"].text() ==
                  input["packet"]["sha256"].text() &&
              approval["status"].text() ==
                  "approved_local_detached_qualification" &&
              packet["catalog_sha256"].text() == staging.pin &&
              packet["members"].is_array() && approval["members"].is_array(),
          "Retained packet, authorization or catalog differ");
  Rows planned, accepted;
  for (const auto &entry : packet["members"].items()) {
    const auto key = retained_key(entry["binding"]);
    require(digest(raw.at(key)) ==
                    required_text(entry["binding"], "binding_sha256") &&
                canonical(entry["raw_binding"]) == canonical(raw.at(key)) &&
                planned.emplace(key, entry["binding"]).second,
            "Retained packet differs from the catalog");
  }
  for (const auto &entry : approval["members"].items())
    require(accepted.emplace(retained_key(entry["binding"]), entry["binding"])
                .second,
            "Repeated retained approval");
  for (const auto *receipt : {&first, &final}) {
    expect_schema(*receipt, "unllm.h1b-retained-file-value-qualification/1");
    require((*receipt)["packet_sha256"].text() ==
                    input["packet"]["sha256"].text() &&
                (*receipt)["approval_sha256"].text() ==
                    input["approval"]["sha256"].text() &&
                (*receipt)["catalog_sha256"].text() == staging.pin &&
                count(*receipt, "distinct_capabilities_acquired") == 0 &&
                count(*receipt, "catalog_staged") == 0 &&
                (*receipt)["results"].is_array(),
            "Retained qualification refers to a different reviewed packet");
  }
  require(final["disposition"].text() == "completed" &&
              final["resume"]["prior_receipt_sha256"].text() ==
                  input["prior_receipt"]["sha256"].text() &&
              count(first, "elapsed_ms") + count(final, "elapsed_ms") ==
                  count(final, "cumulative_elapsed_ms") &&
              count(first, "candidate_attempts") +
                      count(final, "candidate_attempts") ==
                  count(final["resume"], "cumulative_candidate_attempts"),
          "Retained resume lineage differs");
  Metrics metrics;
  Rows prior_passes;
  for (const auto &entry : first["results"].items())
    if (entry["verdict"].text() == "passed_detached")
      require(
          prior_passes.emplace(retained_key(entry["binding"]), entry).second,
          "Repeated prior pass");
  auto tested = Json::array();
  for (const auto &entry : final["results"].items()) {
    const auto binding = entry["binding"];
    const auto key = retained_key(binding);
    require(canonical(binding) == canonical(planned.at(key)) &&
                canonical(binding) == canonical(accepted.at(key)) &&
                entry["verdict"].text() == "passed_detached" &&
                entry["direct"].is_array() && entry["direct"].size() > 0 &&
                entry["ordinary"].is_array() && entry["ordinary"].size() > 0 &&
                entry["exact_removal"]["gaps"].size() > 0 &&
                metrics.identities[Metrics::candidates].insert(key).second,
            "Unproven or repeated detached qualification: " + key);
    if (prior_passes.contains(key)) {
      require(canonical(prior_passes.at(key)) == canonical(entry),
              "Resume changed a prior observation");
      prior_passes.erase(key);
    }
    metrics.identities[Metrics::retained].insert(key);
    tested.push(binding);
  }
  require(prior_passes.empty() && tested.size() == planned.size() &&
              tested.size() == accepted.size() &&
              tested.size() == count(final, "detached_passes"),
          "Retained completed inventory differs from the approved members");

  return {
      digest(object({{"packet", final["packet_sha256"]},
                     {"approval", final["approval_sha256"]}})),
      metrics,
      object(
          {{"candidates", tested},
           {"queue_jobs", Json{}},
           {"candidate_attempts",
            final["resume"]["cumulative_candidate_attempts"]},
           {"machine_time", retained_time(roots, input, final)},
           {"manual_effort",
            object({{"per_binding_code_edits", final["per_binding_code_edits"]},
                    {"hand_authored_oracle_tables",
                     final["hand_authored_oracle_tables"]},
                    {"human_seconds", Json{}}})},
           {"resume_note",
            Json::string("Prior passes survived resume. No independent repeat "
                         "of this batch is supplied.")}})};
}

Report release(const Roots &roots, const Json &input) {
  const auto summary = roots.json(input["review"]);
  const auto evidence_seal = roots.bytes(input["evidence_seal"]);
  const auto after = stage(roots, input["released_stage"]);
  const auto earlier = stage(roots, input["earlier_stage"]);
  require(earlier.pin != after.pin,
          "Promotion requires a distinct earlier stage");
  const auto receipt = roots.json(input["activation_receipt"]);
  expect_schema(receipt, "unllm.h1b-live-activation/1");
  require(summary["state"].text() == "activated" &&
              receipt["state"].text() == "activated" &&
              receipt["rolled_back"].is_boolean() &&
              !receipt["rolled_back"].flag() &&
              summary["receipt_sha256"].text() ==
                  input["activation_receipt"]["sha256"].text() &&
              member_pin(evidence_seal, "receipt.json") ==
                  summary["receipt_sha256"].text() &&
              sha256(evidence_seal) ==
                  summary["artifact_manifest_sha256"].text() &&
              receipt["catalog"]["manifest_sha256"].text() == after.pin &&
              summary["active"]["manifest_sha256"].text() == after.pin &&
              summary["active"]["executable_bundle_sha256"].text() ==
                  after.manifest["bundle_sha256"].text() &&
              receipt["catalog"]["bundle_sha256"].text() ==
                  after.manifest["bundle_sha256"].text() &&
              receipt["ledger_sha256"].text() ==
                  summary["active"]["ledger_sha256"].text(),
          "Release evidence differs from the verified activation");

  const auto old_ref = input["legacy_seal"];
  const auto old_seal = roots.bytes(old_ref);
  require(sha256(old_seal) ==
                  summary["legacy"]["executable_bundle_sha256"].text() &&
              sha256(old_seal) ==
                  receipt["checks"]["legacy_maintenance_pre_switch"]
                         ["catalog_lookup"]["manifest_sha256"]
                             .text(),
          "Release predecessor pin differs");
  const auto before = rows(roots.json(input["legacy_providers"]));
  require(fs::path(input["legacy_providers"]["path"].text())
                      .parent_path()
                      .parent_path() ==
                  summary["legacy"]["path_relative_to_corpus"].text() &&
              fs::path(input["released_stage"]["path"].text()).parent_path() ==
                  summary["active"]["path_relative_to_corpus"].text(),
          "Release input paths differ from recorded snapshots");
  require(member_pin(old_seal, "providers/contracts.json") ==
              input["legacy_providers"]["sha256"].text(),
          "Legacy providers differ from the predecessor bundle");
  const auto live = staged_rows(after);
  const auto prior_rows = staged_rows(earlier);
  const auto live_contracts = contracts(after);
  const auto prior_contracts = contracts(earlier);

  auto added = Json::array(), removed = Json::array(), changed = Json::array(),
       unattributed = Json::array();
  Metrics metrics;
  for (const auto &[key, row] : before) {
    if (!live.contains(key))
      removed.push(row);
    else if (canonical(live.at(key)) != canonical(row))
      changed.push(row);
  }
  for (const auto &[key, row] : live) {
    if (before.contains(key))
      continue;
    Ids matched;
    if (prior_rows.contains(key) &&
        canonical(prior_rows.at(key)) == canonical(row))
      for (const auto &[name, contract] : live_contracts)
        if (describes(contract, row) && prior_contracts.contains(name) &&
            describes(prior_contracts.at(name), row) &&
            contract["qualification"]["level"].text() ==
                "ordinary-emission-tested" &&
            prior_contracts.at(name)["qualification"]["level"].text() ==
                "ordinary-emission-tested" &&
            implementation(after, contract) ==
                implementation(earlier, prior_contracts.at(name)))
          matched.insert(name);
    if (matched.size() != 1) {
      unattributed.push(row);
      continue;
    }
    const auto &name = *matched.begin();
    metrics.identities[Metrics::promoted].insert(name);
    added.push(
        object({{"binding", row},
                {"capability_id", Json::string(name)},
                {"implementation_sha256",
                 live_contracts.at(name)["source"]["implementation_sha256"]}}));
  }
  return {digest(object({{"prior", old_ref["sha256"]},
                         {"released", Json::string(after.pin)}})),
          metrics,
          object({{"before_row_bindings", Json::number(before.size())},
                  {"after_row_bindings", Json::number(live.size())},
                  {"promoted_bindings", added},
                  {"unattributed_added_bindings", unattributed},
                  {"removed_bindings", removed},
                  {"changed_previous_bindings", changed},
                  {"earlier_qualification_stage", Json::string(earlier.pin)}})};
}

std::string required_sha(const Json &value, const std::string &field) {
  const auto pin = required_text(value, field);
  require(pin.size() == 64 &&
              pin.find_first_not_of("0123456789abcdef") == pin.npos,
          "Invalid SHA-256: " + field);
  return pin;
}

std::vector<std::size_t> task_topology(const Json &task) {
  fields_only(task, {"goal_sha256", "operations_per_output"});
  const auto outputs = task["operations_per_output"];
  require(outputs.is_array() && outputs.size() > 0 && outputs.size() <= 64,
          "Expected a public file workflow with one or more output chains");
  std::vector<std::size_t> lengths;
  for (const auto &length : outputs.items()) {
    require(length.is_integer() && length.integer() > 0 &&
                length.integer() <= 64,
            "Invalid required operation count for output chain");
    lengths.push_back(length.integer());
  }
  std::sort(lengths.begin(), lengths.end());
  return lengths;
}

Report task_transfer(const Roots &roots, const Json &input) {
  fields_only(input,
              {"schema", "kind", "label", "qualification_stage",
               "execution_stage", "evaluation_receipt", "execution_receipt"});
  for (const auto *name : {"evaluation_receipt", "execution_receipt"})
    fields_only(input[name], {"path", "sha256", "root"});
  for (const auto *name : {"qualification_stage", "execution_stage"})
    if (input.contains(name))
      fields_only(input[name], {"path", "sha256"});
  const auto evaluation = roots.json(input["evaluation_receipt"]);
  const auto execution = roots.json(input["execution_receipt"]);
  expect_schema(evaluation, "unllm.mining-task-transfer-evaluation/1");
  expect_schema(execution, "unllm.mining-task-transfer-execution/1");
  fields_only(evaluation,
              {"schema", "visibility", "evidence_class",
               "qualification_catalog_sha256", "binding", "capability_id",
               "qualification_task", "fresh_task",
               "qualification_program_sha256", "execution_receipt_sha256",
               "independence", "verification"});
  fields_only(execution, {"schema", "visibility", "evidence_class", "route",
                          "status", "catalog_sha256", "goal_sha256",
                          "program_sha256", "used_bindings"});
  const auto evidence_class = required_text(evaluation, "evidence_class");
  const bool synthetic = evidence_class == "synthetic-control";
  require((synthetic || evidence_class == "independent-evaluation") &&
              execution["evidence_class"].text() == evidence_class &&
              evaluation["visibility"].text() == "public" &&
              execution["visibility"].text() == "public",
          "Task transfer requires public evaluation and execution receipts of "
          "the same evidence class");
  require(required_sha(evaluation, "execution_receipt_sha256") ==
              input["execution_receipt"]["sha256"].text(),
          "Evaluation refers to a different execution receipt");

  const auto independence = evaluation["independence"];
  fields_only(independence, {"qualification_author", "task_author", "evaluator",
                             "fresh_admitted_task"});
  const auto qualifier = required_text(independence, "qualification_author");
  require(required_text(independence, "task_author") != qualifier &&
              required_text(independence, "evaluator") != qualifier &&
              independence["fresh_admitted_task"].is_boolean() &&
              independence["fresh_admitted_task"].flag(),
          "Missing independent authorship or fresh task attestation");

  const auto baseline = evaluation["qualification_task"],
             fresh = evaluation["fresh_task"];
  const auto old_topology = task_topology(baseline),
             new_topology = task_topology(fresh);
  const auto goal = required_sha(fresh, "goal_sha256");
  require(required_sha(baseline, "goal_sha256") != goal &&
              old_topology != new_topology,
          "Self-replay: fresh task must have a different goal and output-chain "
          "structure");
  const auto old_program =
      required_sha(evaluation, "qualification_program_sha256");
  const auto program = required_sha(execution, "program_sha256");
  require(program != old_program,
          "Self-replay: execution reused the qualification program");

  const auto source = stage(roots, input["qualification_stage"]);
  const auto active = input.contains("execution_stage")
                          ? stage(roots, input["execution_stage"])
                          : source;
  const auto name = required_text(evaluation, "capability_id");
  const auto key = evidence_binding_key(evaluation["binding"]);
  const auto origin = staged_rows(source).at(key);
  const auto prior = contracts(source).at(name);
  const auto integration = source.json("evidence/integration.json")[name];
  const auto shared = integration["shared_api"];
  const auto header = implementation(source, prior);
  require(required_sha(evaluation, "qualification_catalog_sha256") ==
                  source.pin &&
              describes(prior, origin) &&
              prior["qualification"]["level"].text() ==
                  "ordinary-emission-tested" &&
              shared["schema"].text() == "unllm.pilot-api-qualification/2" &&
              evidence_binding_key(shared["binding"]) == key &&
              shared["binding_sha256"].text() == digest(origin) &&
              shared["header_sha256"].text() == header &&
              integration["staged"]["result"].text() == "passed" &&
              integration["staged"]["binary_sha256"].text() == old_program,
          "Qualification stage does not establish the original ordinary "
          "binding and program");
  const auto selected = staged_rows(active).at(key);
  const auto contract = contracts(active).at(name);
  require(canonical(selected) == canonical(origin) &&
              describes(contract, selected) &&
              contract["qualification"]["level"].text() ==
                  "ordinary-emission-tested" &&
              implementation(active, contract) == header &&
              required_sha(execution, "catalog_sha256") == active.pin &&
              required_sha(execution, "goal_sha256") == goal &&
              execution["route"].text() == "ordinary" &&
              execution["status"].text() == "executed" &&
              execution["used_bindings"].is_array(),
          "Ordinary execution, catalog or fresh goal differs from the claimed "
          "transfer");
  std::size_t uses = 0;
  for (const auto &used : execution["used_bindings"].items()) {
    fields_only(used, {"binding", "binding_sha256", "implementation_sha256"});
    if (evidence_binding_key(used["binding"]) == key) {
      require(required_sha(used, "binding_sha256") == digest(selected) &&
                  required_sha(used, "implementation_sha256") == header,
              "Executed binding revision differs from the qualified binding");
      ++uses;
    }
  }
  require(uses > 0, "No ordinary execution evidence for the claimed binding");
  const auto verification = evaluation["verification"];
  fields_only(verification, {"status", "oracle_sha256", "goal_sha256",
                             "program_sha256", "passed", "failed"});
  const auto oracle = required_sha(verification, "oracle_sha256");
  require(required_sha(verification, "goal_sha256") == goal &&
              required_sha(verification, "program_sha256") == program &&
              verification["status"].text() == "passed" &&
              count(verification, "passed") > 0 &&
              count(verification, "failed") == 0,
          "Independent oracle did not pass for the executed fresh task and "
          "program");

  const auto identity = tuple({key, goal});
  Metrics metrics;
  if (!synthetic)
    metrics.identities[Metrics::task_transfers].insert(identity);
  return {digest(object({{"evidence_class", Json::string(evidence_class)},
                         {"binding_task", Json::string(identity)}})),
          metrics,
          object({{"evidence_class", Json::string(evidence_class)},
                  {"binding", evaluation["binding"]},
                  {"qualification_task", baseline},
                  {"fresh_task", fresh},
                  {"program_sha256", Json::string(program)},
                  {"oracle_sha256", Json::string(oracle)},
                  {"passed_checks", verification["passed"]},
                  {"validation",
                   Json::string(synthetic ? "synthetic_control_passed"
                                          : "documented_transfer")}})};
}
} // namespace

int main(int argc, char **argv) try {
  require(
      argc >= 5 && argc % 2 == 1,
      "Usage: v5-mining-report CORPUS REPO INPUT SHA256 [INPUT SHA256 ...]");
  const Roots roots{fs::canonical(argv[1]), fs::canonical(argv[2])};
  auto batches = Json::array(), duplicates = Json::array();
  Metrics cumulative;
  Ids seen;
  std::size_t synthetic_controls = 0;
  for (int i = 3; i < argc; i += 2) {
    const auto input = Json::parse(verify_bytes(argv[i], argv[i + 1]));
    expect_schema(input, "unllm.mining-report-input/1");
    const auto kind = required_text(input, "kind");
    Report result;
    if (kind == "queue-pilot")
      result = pilot(roots, input);
    else if (kind == "retained-resume")
      result = retained(roots, input);
    else if (kind == "production-release")
      result = release(roots, input);
    else if (kind == "task-transfer")
      result = task_transfer(roots, input);
    else
      throw std::runtime_error("Unsupported mining evidence kind: " + kind);
    if (!seen.insert(tuple({kind, result.id})).second) {
      duplicates.push(object({{"batch_id", Json::string(result.id)},
                              {"input_sha256", Json::string(argv[i + 1])}}));
      continue;
    }
    if (result.detail["validation"].text() == "synthetic_control_passed")
      ++synthetic_controls;
    cumulative.add(result.metrics);
    batches.push(object({{"kind", Json::string(kind)},
                         {"batch_id", Json::string(result.id)},
                         {"input_sha256", Json::string(argv[i + 1])},
                         {"label", input["label"]},
                         {"counts", result.metrics.counts()},
                         {"details", result.detail},
                         {"inputs", input}}));
  }
  const bool measured = !cumulative.identities[Metrics::task_transfers].empty();
  const auto transfer =
      object({{"status", Json::string(measured ? "documented" : "unmeasured")},
              {"synthetic_controls_passed", Json::number(synthetic_controls)}});
  std::cout << object({{"schema", Json::string("unllm.mining-report/2")},
                       {"batches", batches},
                       {"duplicate_inputs", duplicates},
                       {"task_transfer", transfer},
                       {"cumulative", cumulative.counts()}})
                   .dump()
            << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << "v5-mining-report: " << error.what() << '\n';
  return 2;
}

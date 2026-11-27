#include "harness_miner_handoff.h"
#include "package_record.h"
#include <string_view>

namespace v5 {
namespace {
template <class Predicate> Json unique_row(const Json &rows, Predicate matches, const char *label) {
  check(rows.is_array(), "Expected rows in miner " + std::string(label));
  Json found;
  for (const auto &row : rows.items()) {
    if (!matches(row)) continue;
    check(found.null(), "Ambiguous miner " + std::string(label));
    found = row;
  }
  check(!found.null(), "Missing miner " + std::string(label));
  return found;
}

std::string checked_bytes(const fs::path &file, const std::string &hash, std::size_t limit) {
  check(fs::is_regular_file(fs::symlink_status(file)) && fs::canonical(file) == file,
        "Missing or redirected miner artifact: " + file.string());
  auto data = read_file(file, limit);
  check(sha256(data) == hash, "Miner artifact digest mismatch: " + file.string());
  return data;
}

bool includes(const Json &array, const std::string &text) {
  for (const auto &item : array.items())
    if (item.is_string() && item.text() == text) return true;
  return false;
}

std::string fixture_bytes(const Json &probe) {
  check(probe.contains("file") != probe.contains("file_hex"), "Expected one frozen file encoding");
  if (probe.contains("file")) {
    check(probe["file"].is_string(), "Invalid frozen text fixture");
    return probe["file"].text();
  }
  const auto hex = required_text(probe, "file_hex");
  check(hex.size() % 2 == 0 && hex.find_first_not_of("0123456789abcdef") == hex.npos, "Invalid frozen file bytes");
  constexpr std::string_view digits = "0123456789abcdef";
  std::string bytes;
  for (std::size_t i = 0; i < hex.size(); i += 2)
    bytes.push_back(static_cast<char>(16 * digits.find(hex[i]) + digits.find(hex[i + 1])));
  return bytes;
}
} // namespace

Json check_miner_handoff(const fs::path &package, const Json &pins, const Json &fixture) {
  auto resolved = Json::object(), hashes = Json::object();
  const auto manifest_pin = required_text(pins, "catalog_sha256");
  const auto manifest = Json::parse(checked_bytes(package / "manifest.json", manifest_pin, 1024 * 1024));
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" && manifest["status"].text() == "local staged review" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1", "Expected a reviewed staging envelope");
  const auto files = manifest["files"];
  auto member = [&](const std::string &name, std::size_t limit = 4 * 1024 * 1024) {
    const auto hash = required_text(files, name);
    auto data = checked_bytes(package / name, hash, limit);
    hashes.set(name, Json::string(hash));
    return data;
  };
  auto document = [&](const std::string &name) { return Json::parse(member(name)); };

  const auto source_id = required_text(pins, "source_id"), provider = required_text(pins, "provider_id"),
             binding = required_text(pins, "binding_id");
  const auto goals = fixture["goals"], probes = fixture["fixtures"];
  check(fixture["protocol"].text() == "unllm.measurement-transfer/1" && goals.is_array() && goals.size() == 1 &&
            goals.at(0)["reference_binding"].text() == binding && probes.is_array() && probes.size() > 0 && probes.size() <= 32,
        "Frozen measurement fixture does not name the registered binding");
  const auto registry = document("sources.json");
  check(registry["schema"].text() == "unllm.source-registry/1", "Unknown miner source registry");
  const auto source = unique_row(registry["sources"], [&](const Json &row) { return row["id"].text() == source_id; }, "source");
  const auto contract = unique_row(document("contracts.json"), [&](const Json &row) {
    return row["provider_id"].text() == provider && row["capability_id"].text() == binding;
  }, "contract");
  const auto origin = contract["source"], qualify = contract["qualification"], face = contract["interface"];
  const auto archive_hash = required_text(source, "sha256"), adapter_hash = required_text(source, "adapter_sha256");
  check(source["method"].text() == "signed-local-package" && source["approval"].text() == "local-pilot" &&
            origin["id"].text() == source_id && origin["source_registry_sha256"].text() == hashes["sources.json"].text() &&
            origin["archive_sha256"].text() == archive_hash && origin["implementation_sha256"].text() == adapter_hash &&
            origin["revision"].text() == source["revision"].text() && source["revision"].text() == "sha256:" + archive_hash &&
            qualify["level"].text() == "ordinary-emission-tested", "Source provenance or qualification does not bind the contract");

  const fs::path archive = required_text(source, "archive");
  check(archive.parent_path() == "/var/cache/pacman/pkg", "Expected a locally approved package archive");
  (void)checked_bytes(archive, archive_hash, 16 * 1024 * 1024);
  const auto members = source["files"];
  check(members.is_object() && members.size() > 0 && members.size() <= 32, "Invalid approved package members");
  for (const auto &[name, hash] : members.members()) {
    check(name.starts_with("/usr/") && fs::path(name).lexically_normal() == fs::path(name), "Invalid installed package member");
    (void)checked_bytes(name, hash.text(), 16 * 1024 * 1024);
  }

  PinnedEvidence evidence(package, files);
  const auto source_ref = required_text(pins, "source_evidence");
  (void)evidence.check_reference(source_ref);
  const auto trace = document(source_ref);
  check(trace["source_id"].text() == source_id && trace["archive_sha256"].text() == archive_hash &&
            trace["adapter_sha256"].text() == adapter_hash && canonical(trace["members"]) == canonical(members) &&
            canonical(trace["pkg_config"]) == canonical(source["pkg_config"]) &&
            includes(source["symbols"], required_text(trace["discovery"], "symbol")), "Extraction trace does not bind the source record");

  const auto impl = unique_row(document("bundle/providers/contracts.json")["providers"], [&](const Json &row) {
    return row["id"].text() == binding && row["brick"].text() == provider;
  }, "runtime binding");
  const fs::path header = required_text(origin, "header");
  check(header.parent_path() == "headers" && header.filename() == impl["header"].text() &&
            impl["call"].text() == face["callable"].text() && impl["effect"].text() == binding &&
            impl["from"].text() == fixture["input"]["port"].text() && impl["to"].text() == goals.at(0)["output"]["port"].text(),
        "Executable bundle differs from the qualified interface");
  check(sha256(member("bundle/" + header.string())) == adapter_hash, "Staged header differs from the extracted adapter");
  check(required_text(files, "bundle/SHA256SUMS") == required_text(manifest, "bundle_sha256"), "Unbound executable bundle");

  auto witness = [&](const std::string &key) {
    const auto ref = required_text(qualify, key);
    (void)evidence.check_reference(ref);
    const auto delimiter = ref.find('#');
    check(delimiter != ref.npos && ref.substr(delimiter + 1) == binding, "Miner qualification refers to another binding");
    return document(ref.substr(0, delimiter))[binding];
  };
  const auto standalone = witness("independent"), integrated = witness("integration");
  const auto staged = integrated["staged"];
  check(standalone["original_tasks_sha256"].text() == source["tests"]["oracle_sha256"].text() &&
            standalone["client_sha256"].text() == source["tests"]["client_sha256"].text() &&
            staged["result"].text() == "passed" && includes(staged["bricks"], provider) && staged["probes"].size() > 0 &&
            integrated["removed"]["result"].text() == "no complete program" &&
            integrated["baseline"]["result"].text() == "no complete program", "Miner qualification is incomplete");
  const auto modules = source["pkg_config"];
  check(modules.is_array() && modules.size() > 0, "Missing provider link dependency");
  for (const auto &module : modules.items())
    check(module.is_string() && includes(staged["packages"], module.text()), "Missing miner integration link dependency");

  const auto acquisition = document("evidence/acquisition.json");
  check(acquisition["schema"].text() == "unllm.acquisition-evidence/1" &&
            acquisition["activation"].text() == "pending main-project review", "Miner acquisition is not a staged handoff");
  auto jobs = Json::array();
  for (const auto &job : acquisition["checkpoints"].items())
    if (job["source"].text() == source_id) jobs.push(job);
  check(jobs.size() > 0, "Missing archived acquisition worker receipts");

  resolved.set("catalog_sha256", Json::string(manifest_pin));
  resolved.set("bundle_sha256", manifest["bundle_sha256"]);
  resolved.set("source_archive_sha256", Json::string(archive_hash));
  resolved.set("source_members", members);
  resolved.set("source_approval", source["approval"]);
  resolved.set("adapter_sha256", Json::string(adapter_hash));
  resolved.set("binding", impl);
  resolved.set("required_link_modules", modules);
  resolved.set("miner_artifact_sha256", hashes);
  resolved.set("miner_integration", staged);
  resolved.set("miner_standalone", standalone);
  resolved.set("miner_acquisition_checkpoints", jobs);
  return resolved;
}

Json verify_miner_transfer(const fs::path &work, const Json &inputs, const Json &fixture, Json &artifacts) {
  auto capture = [&](const fs::path &path) {
    const auto output = work / path;
    check(fs::is_regular_file(fs::symlink_status(output)) && fs::canonical(output) == output,
          "Missing or redirected main transfer artifact: " + path.string());
    const auto data = read_file(output, 4 * 1024 * 1024);
    artifacts.set(path.string(), Json::string(sha256(data)));
    return data;
  };
  const fs::path goal_dir = "trial/0", built = goal_dir / "build";
  const auto summary = Json::parse(capture("trial/summary.json"));
  const auto handoff = inputs["miner_handoff"], binding = handoff["binding"];
  const auto goal = fixture["goals"].at(0)["output"];
  const auto task = Json::parse(capture(goal_dir / "task.json"));
  fields_only(task, {"version", "input", "output", "input_type", "output_type", "parameters"});
  fields_only(task["parameters"], {});
  check(task["version"].text() == "unllm.semantic-task/1" && task["input_type"].text() == "text/plain" &&
            task["output_type"].text() == "application/json" && canonical(task["input"]) == canonical(fixture["input"]) &&
            canonical(task["output"]) == canonical(goal), "Main planner input differs from the frozen typed task");
  const auto decision = Json::parse(capture(built / "decision.json"));
  const auto eligible = decision["eligible"];
  check(decision["status"].text() == "selected" && decision["search_complete"].flag() && eligible.size() == 1 &&
            decision["package"].text() == handoff["catalog_sha256"].text() && decision["task_sha256"].text() == digest(task) &&
            canonical(eligible.at(0)) == canonical(binding), "Main planner did not select the qualified binding");
  const auto emission = Json::parse(capture(built / "emission.json"))["providers"];
  check(emission.size() == 1 && emission.at(0)["status"].text() == "complete" &&
            includes(emission.at(0)["bricks"], binding["brick"].text()), "Main emitter omitted the qualified component");
  const auto linked = Json::parse(capture(built / "link-packages.json"));
  for (const auto &module : handoff["required_link_modules"].items())
    check(includes(linked, module.text()), "Main assembler omitted the qualified link dependency");
  (void)capture(built / "main.cpp");
  check(capture(built / "component.hpp").find(required_text(binding, "call")) != std::string::npos,
        "Main emitted source omitted the qualified callable");

  const auto programs = summary["programs"];
  check(summary["arm"].text() == "projected" && summary["package"].text() == handoff["catalog_sha256"].text() &&
            summary["fixture"].text() == digest(fixture) && programs.size() == 1 &&
            programs.at(0)["binding"].text() == binding["id"].text(), "Main transfer receipt is unbound");
  const auto program = programs.at(0), probes = fixture["fixtures"], observed = program["observed"];
  check(observed.is_array() && observed.size() == probes.size(), "Missing main-side fixture observations");
  for (std::size_t i = 0; i < probes.size(); ++i) {
    const auto probe = probes.at(i);
    const auto dir = goal_dir / std::to_string(i);
    const auto data = Json::parse(capture(dir / "output/actual"));
    check(capture(dir / "input") == fixture_bytes(probe) && canonical(data) == canonical(probe["expected"].at(0)) &&
              canonical(data) == canonical(observed.at(i)), "Main development fixture differs: " + probe["name"].text());
  }
  const auto executable = required_text(program, "program");
  check(executable.size() == 64 && executable.find_first_not_of("0123456789abcdef") == executable.npos &&
            !fs::exists(work / built / "program"), "Missing historical executable digest or disposable binary cleanup");
  auto report = Json::object();
  report.set("schema", Json::string("unllm.miner-handoff-verification/1"));
  report.set("binding", binding["id"]);
  report.set("provider", binding["brick"]);
  report.set("application_delivered", Json::boolean(false));
  report.set("activation_performed", Json::boolean(false));
  report.set("file_checks_passed", Json::number(probes.size()));
  report.set("program_sha256", Json::string(executable));
  report.set("linked_packages", linked);
  return report;
}
} // namespace v5

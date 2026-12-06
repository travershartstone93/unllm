#include "unllm/symbolic/process.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace {
using namespace unllm::native;
namespace fs = std::filesystem;
constexpr std::size_t input_limit = 4 * 1024 * 1024;

void require(bool condition, const std::string &message) {
  if (!condition)
    throw std::runtime_error(message);
}

bool hex_pin(const std::string &text, std::size_t length) {
  return text.size() == length &&
         text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::string checked_bytes(const fs::path &path, const std::string &pin) {
  require(fs::is_regular_file(path), "Missing input: " + path.string());
  auto bytes = read_file(path, input_limit);
  require(hex_pin(pin, 64) && sha256(bytes) == pin,
          "Input pin mismatch: " + path.string());
  return bytes;
}

std::string invoke(const std::vector<std::string> &args) {
  auto result = Process(args, {}, input_limit).finish(after_ms(18000));
  require(result.exit_code == 0, args.front() + " failed: " + result.err);
  return result.out;
}

fs::path under(const fs::path &root, const std::string &name) {
  const fs::path relative(name);
  require(!relative.empty() && relative.is_relative() &&
              relative.lexically_normal() == relative &&
              relative.begin()->string() != "..",
          "Invalid relative input path: " + name);
  const auto path = fs::canonical(root / relative);
  const auto resolved = path.lexically_relative(root);
  require(!resolved.empty() && resolved.begin()->string() != "..",
          "Input escaped the corpus: " + name);
  return path;
}

bool same(const Json &left, const Json &right) {
  return canonical(left) == canonical(right);
}

bool same_edge(const Json &left, const Json &right) {
  return required_text(left, "from") == required_text(right, "from") &&
         required_text(left, "to") == required_text(right, "to");
}

Json matches(const Json &rows, const Json &edge, bool nested) {
  require(rows.is_array(), "Missing input binding rows");
  auto result = Json::array();
  for (const auto &row : rows.items()) {
    const auto key = nested ? row["binding"]["key"] : row;
    if (same_edge(key, edge))
      result.push(
          Json::string(required_text(key, nested ? "binding_id" : "id")));
  }
  return result;
}

void verify_upstream(const Json &upstream) {
  const auto project = required_text(upstream, "github_project");
  const auto commit = required_text(upstream, "commit");
  require(hex_pin(commit, 40) &&
              std::count(project.begin(), project.end(), '/') == 1 &&
              project.find_first_not_of(
                  "abcdefghijklmnopqrstuvwxyz"
                  "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_+-.") ==
                  std::string::npos,
          "Invalid upstream location");
  if (upstream.contains("tag")) {
    const auto tag = required_text(upstream, "tag");
    const auto ref = "refs/tags/" + tag;
    const auto expected_tag = required_text(upstream, "tag_object");
    const auto refs =
        invoke({"git", "ls-remote", "https://github.com/" + project + ".git",
                ref, ref + "^{}"});
    std::istringstream stream(refs);
    std::map<std::string, std::string> actual;
    for (std::string object, name; stream >> object >> name;)
      actual.emplace(name, object);
    require(actual[ref] == expected_tag &&
                (expected_tag == commit ? actual.size() == 1
                                        : actual[ref + "^{}"] == commit),
            "Upstream tag pin mismatch: " + project);
  }
  const auto files = upstream["files"];
  require(files.is_object() && files.size() > 0,
          "Missing upstream file pins: " + project);
  for (const auto &[name, pin] : files.members()) {
    require(!name.empty() && name.front() != '/' &&
                name.find("..") == std::string::npos &&
                name.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyz"
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_+-.") ==
                    std::string::npos &&
                hex_pin(pin.text(), 64),
            "Invalid upstream file pin: " + name);
    const auto url = "https://raw.githubusercontent.com/" + project + '/' +
                     commit + '/' + name;
    const auto bytes =
        invoke({"curl", "-q", "--proto", "=https", "--fail", "--silent",
                "--show-error", "--max-time", "15", "--max-filesize",
                std::to_string(input_limit), url});
    require(sha256(bytes) == pin.text(), "Upstream file pin mismatch: " + url);
  }
}

Json screen(const Json &manifest, const fs::path &corpus, const fs::path &miner,
            bool online) {
  const auto inputs = manifest["inputs"];
  auto pinned_input = [&](const std::string &name) {
    const auto ref = inputs[name];
    return checked_bytes(under(corpus, required_text(ref, "path")),
                         required_text(ref, "sha256"));
  };
  auto load = [&](const std::string &name) {
    return Json::parse(pinned_input(name));
  };

  const auto registry_pin = required_text(manifest, "source_registry_sha256");
  const auto revision = required_text(manifest, "miner_revision");
  require(hex_pin(revision, 40), "Expected a full miner commit ID");
  const auto registry_bytes = invoke(
      {"git", "-C", miner.string(), "show", revision + ":v5/sources.json"});
  require(sha256(registry_bytes) == registry_pin,
          "Miner source registry pin mismatch");
  const auto registry = Json::parse(registry_bytes);
  require(registry["schema"].text() == "unllm.source-registry/1",
          "Unexpected miner source registry");
  auto count_task = load("count_goal");
  const auto admission = count_task["admission"];
  count_task.erase("admission");
  const auto count_gap = load("count_gap");
  auto identity = Json::object();
  identity.set("goal_id", admission["goal_id"]);
  identity.set("obligation_ids", admission["obligation_ids"]);
  identity.set("typed_task", count_task);
  require(count_gap["schema"].text() == "unllm.capability-gap/1" &&
              admission["kind"].text() == "confirmed-typed-input" &&
              same(admission["goal_id"], count_gap["goal_id"]) &&
              same(admission["obligation_ids"], count_gap["obligation_ids"]) &&
              same(count_task, count_gap["typed_task"]) &&
              digest(identity) == count_gap["gap_id"].text() &&
              count_gap["diagnosis"]["kind"].text() ==
                  "no_qualified_provider" &&
              count_gap["mining_authorized"].is_boolean() &&
              !count_gap["mining_authorized"].flag(),
          "Integer goal and gap receipt differ");

  const auto record_goal = load("record_goal");
  const auto record_gap = load("record_gap");
  const auto comparison = load("record_comparison");
  const auto record_admission = load("record_admission");
  require(record_goal["input_type"].text() == "application/gzip" &&
              record_gap["status"].text() == "partial" &&
              record_gap["gaps"].size() == 1 &&
              same(record_gap["gaps"], comparison["without_decoder"]["gaps"]) &&
              same(record_gap["gaps"], record_admission["removed_gaps"]) &&
              record_admission["conversion"]["qualification"].text() ==
                  "ordinary-emission-tested",
          "Gzip conversion gap differs from the frozen removal control");

  const auto active = load("active_providers");
  const auto active_seal = pinned_input("active_generation");
  require(active_seal.find("\n" + inputs["active_providers"]["sha256"].text() +
                           "  providers/contracts.json\n") != std::string::npos,
          "Active provider table differs from the generation seal");
  const auto stage = load("stage_providers");
  const auto stage_manifest = load("stage_manifest");
  const auto inventory = load("frozen_inventory");
  const auto dispatch = load("dispatch");
  const auto pending = load("pending_discovery");
  const auto pending_review = load("pending_review");
  require(stage_manifest["files"]["bundle/providers/contracts.json"].text() ==
                  inputs["stage_providers"]["sha256"].text() &&
              same(dispatch["stage"]["manifest_sha256"],
                   inputs["stage_manifest"]["sha256"]) &&
              same(dispatch["inventory_sha256"],
                   inputs["frozen_inventory"]["sha256"]) &&
              same(pending["inventory_sha256"],
                   inputs["frozen_inventory"]["sha256"]) &&
              same(pending["registry_sha256"], Json::string(registry_pin)) &&
              same(pending_review["discovery_sha256"],
                   inputs["pending_discovery"]["sha256"]) &&
              pending_review["bindings"].size() == pending["results"].size(),
          "Stage or queue evidence belongs to different inputs");
  const auto last_admission = load("previous_fresh_admission");
  require(last_admission["schema"].text() == "unllm.file-value-admission/1" &&
              last_admission["counts"]["by_route"]
                            ["requires_integer_sequence_delivery"]
                                .integer() == 1 &&
              last_admission["counts"]["authorized"].integer(-1) == 0,
          "Unexpected previous miner admission verdict");

  std::map<std::string, Json> edges;
  auto derived = [&](const std::string &name, const std::string &from,
                     const std::string &to) {
    auto edge = Json::object();
    edge.set("from", Json::string(from));
    edge.set("to", Json::string(to));
    edges.emplace(name, edge);
  };
  const auto input_port = required_text(count_task["input"], "port");
  derived("integer_array_reader",
          "in:" + required_text(count_task, "input_type"), input_port);
  derived("integer_sequence_count", input_port,
          required_text(count_task["output"], "port"));
  edges.emplace("decoded_byte_records", record_gap["gaps"].at(0));

  std::set<std::string> seen, projects;
  auto results = Json::array();
  unsigned duplicates = 0, leads = 0;
  require(manifest["candidates"].is_array(), "Missing candidates");
  for (const auto &candidate : manifest["candidates"].items()) {
    const auto id = required_text(candidate, "id");
    const auto edge_id = required_text(candidate, "edge");
    const auto &edge = edges.at(edge_id);
    const auto upstream = candidate["upstream"];
    require(
        seen.insert(id).second &&
            projects.insert(required_text(upstream, "github_project")).second,
        "Repeated candidate or upstream project: " + id);
    if (online)
      verify_upstream(upstream);
    const auto callable = required_text(candidate, "callable");
    const auto registry_id = required_text(candidate, "proposed_registry_id");
    const auto target = required_text(candidate, "target");
    const auto related = candidate["related_registry_ids"].items();
    auto source_findings = Json::array();
    bool has_scope = false;
    for (const auto &source : registry["sources"].items()) {
      const auto source_id = required_text(source, "id");
      if (source_id != registry_id &&
          std::none_of(related.begin(), related.end(), [&](const Json &ref) {
            return ref.text() == source_id;
          }))
        continue;
      auto scope = Json::object();
      for (const auto *field : {"id", "approval", "symbols", "rights"})
        scope.set(field, source[field]);
      source_findings.push(scope);
      const auto symbols = source["symbols"].items();
      if (source_id == registry_id &&
          source["approval"].text() == "local-pilot" &&
          source["revision"].text() == upstream["commit"].text() &&
          std::any_of(symbols.begin(), symbols.end(), [&](const Json &symbol) {
            return symbol.text() == callable;
          }))
        has_scope = true;
    }
    auto jobs = Json::array();
    bool exact_job = false;
    for (const auto &job : registry["jobs"].items()) {
      if (job["target"].text() != target && job["callable"].text() != callable)
        continue;
      jobs.push(job);
      exact_job |= job["source"].text() == registry_id &&
                   job["target"].text() == target &&
                   job["callable"].text() == callable;
    }

    auto result = Json::object();
    result.set("id", Json::string(id));
    result.set("active_matches", matches(active["providers"], edge, false));
    result.set("staged_matches", matches(stage["providers"], edge, false));
    result.set("frozen_matches", matches(inventory["remaining"], edge, true));
    result.set("dispatch_matches", matches(dispatch["results"], edge, true));
    result.set("pending_matches", matches(pending["results"], edge, true));
    result.set("related_sources", source_findings);
    result.set("registry_job_matches", jobs);
    result.set("exact_scope_and_job_found",
               Json::boolean(has_scope && exact_job));
    const bool covered =
        result["active_matches"].size() || result["staged_matches"].size();
    const bool queued = result["frozen_matches"].size() ||
                        result["dispatch_matches"].size() ||
                        result["pending_matches"].size();
    const auto verdict = covered  ? "covered"
                         : queued ? "queued"
                                  : "requires_scope_and_route";
    require(candidate["expected_screen"].text() == verdict &&
                (covered || queued || (!has_scope && !exact_job)),
            "Candidate disposition or approval changed: " + id);
    duplicates += covered || queued;
    leads += !covered && !queued;
    result.set("disposition", Json::string(verdict));
    results.push(result);
  }
  auto report = Json::object();
  report.set("upstream_files_rechecked", Json::boolean(online));
  report.set("screened_projects", Json::number(projects.size()));
  report.set("covered_or_queued", Json::number(duplicates));
  report.set("leads_requiring_scope_and_route", Json::number(leads));
  report.set("verified_runnable", Json::number(0));
  report.set("results", results);
  return report;
}
} // namespace

int main(int argc, char **argv) try {
  const bool online = argc == 6 && std::string(argv[5]) == "--verify-upstream";
  require(argc == 5 || online, "Usage: h1b-source-batch MANIFEST SHA256 CORPUS "
                               "MINER-CHECKOUT [--verify-upstream]");
  const auto manifest = Json::parse(checked_bytes(argv[1], argv[2]));
  require(manifest["schema"].text() == "unllm.h1b-source-batch/1" &&
              manifest["ready_candidates"].is_array() &&
              manifest["ready_candidates"].size() == 0,
          "Expected a source review batch without executable authorization");
  std::cout << canonical(screen(manifest, fs::canonical(argv[3]),
                                fs::canonical(argv[4]), online))
            << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

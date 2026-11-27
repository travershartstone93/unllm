#include "harness_status.h"
#include "transfer_support.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <string_view>

namespace v5 {
namespace {
const std::set<std::string> gates_for_v5{
    "H0", "H1", "H1a", "H1b", "H2", "H2a", "H2b", "H3", "H3a", "H4", "H4a", "H4b", "H4c",
    "H5a", "H5b", "H5c", "H5", "H6", "I1", "I2", "I3", "I4", "I5", "P1", "P2", "P3", "P4",
    "P5", "P6", "P7", "P8", "RSI"};
const std::set<std::string> recorded_states{"satisfied", "failed", "pending_review", "blocked",
                                            "uncovered", "not_applicable", "stale"};

struct Options {
  fs::path map, corpus;
  std::string map_pin, gate, format = "json";
};

bool is_hex(const std::string &value, std::size_t length) {
  return value.size() == length && value.find_first_not_of("0123456789abcdef") == value.npos;
}

bool valid_id(const std::string &id) {
  return !id.empty() && id.size() <= 128 &&
         id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_") == id.npos;
}

Options arguments(int argc, char **argv, const fs::path &source) {
  check(argc >= 4 && std::string_view(argv[2]) == "--plan" && std::string_view(argv[3]) == "V5",
        "Usage: unllm-harness status --plan V5 [--corpus ROOT] [--gate ID] [--format json|markdown] [--map FILE SHA256]");
  Options options;
  options.map = source / "docs/V5_ACCEPTANCE_MAP.json";
  std::set<std::string_view> seen;
  for (int i = 4; i < argc; ++i) {
    const std::string_view flag = argv[i];
    check(seen.insert(flag).second && i + 1 < argc && argv[i + 1][0], "Duplicate or incomplete status argument");
    const std::string value = argv[++i];
    if (flag == "--corpus") options.corpus = fs::absolute(value);
    else if (flag == "--gate") options.gate = value;
    else if (flag == "--format") options.format = value;
    else if (flag == "--map") {
      check(i + 1 < argc && is_hex(argv[i + 1], 64), "An explicit acceptance map requires a SHA-256 pin");
      options.map = value;
      options.map_pin = argv[++i];
    } else {
      throw Unsupported("Unknown status argument");
    }
  }
  check(options.gate.empty() || gates_for_v5.contains(options.gate), "Unknown V5 gate");
  check(options.format == "json" || options.format == "markdown", "Unknown status report format");
  return options;
}

fs::path scoped_path(const Json &row) {
  const auto name = required_text(row, "path");
  const fs::path path(name);
  check(name.find('\0') == name.npos && path.is_relative() && path.has_filename() &&
            path.lexically_normal() == path && *path.begin() != ".." && path != ".",
        "Invalid relative path in the acceptance map");
  return path;
}

std::set<std::string> id_list(const Json &array) {
  check(array.is_array(), "Expected an acceptance map ID list");
  std::set<std::string> ids;
  for (const auto &entry : array.items())
    check(entry.is_string() && valid_id(entry.text()) && ids.insert(entry.text()).second,
          "Invalid or duplicate acceptance map reference");
  return ids;
}

void validate_map(const Json &map) {
  fields_only(map, {"schema", "plan", "snapshot", "evidence", "gates"});
  check(map["schema"].text() == "unllm.v5-acceptance-map/1", "Unknown acceptance map schema");
  const auto plan = map["plan"], snapshot = map["snapshot"], evidence = map["evidence"], gates = map["gates"];
  fields_only(plan, {"path", "revision", "sha256"});
  check(scoped_path(plan) == "docs/UNLLM_MASTER_PLAN_V5.md" &&
            is_hex(required_text(plan, "revision"), 40) && is_hex(required_text(plan, "sha256"), 64),
        "Invalid V5 plan identity");
  fields_only(snapshot, {"unllm_upgrade", "brick_miner"});
  check(is_hex(required_text(snapshot, "unllm_upgrade"), 40) && is_hex(required_text(snapshot, "brick_miner"), 40),
        "Invalid reviewed source revision");
  check(evidence.is_array() && evidence.size() > 0 && evidence.size() <= 512 &&
            gates.is_array() && gates.size() == gates_for_v5.size(), "Invalid acceptance map inventory");

  std::set<std::string> evidence_ids, referenced, gate_ids, criterion_ids;
  for (const auto &row : evidence.items()) {
    fields_only(row, {"id", "kind", "path", "store", "check", "sha256"});
    const auto id = required_text(row, "id"), store = required_text(row, "store"), kind = required_text(row, "kind");
    check(valid_id(id) && id != "plan" && evidence_ids.insert(id).second && (store == "repo" || store == "corpus") &&
              (kind == "development" || kind == "independent" || kind == "inventory" || kind == "mixed") &&
              is_hex(required_text(row, "sha256"), 64), "Invalid acceptance evidence record");
    (void)scoped_path(row);
    (void)required_text(row, "check");
  }
  for (const auto &gate : gates.items()) {
    fields_only(gate, {"id", "title", "governing", "criteria"});
    const auto id = required_text(gate, "id");
    check(gates_for_v5.contains(id) && gate_ids.insert(id).second, "Unknown or duplicate V5 gate");
    (void)required_text(gate, "title");
    if (gate.contains("governing")) {
      const auto governing = id_list(gate["governing"]);
      check(!governing.empty(), "Empty governing gate list");
      for (const auto &ref : governing)
        check(ref != id && ref.starts_with('H') && gates_for_v5.contains(ref), "Unknown governing milestone");
    }
    const auto criteria = gate["criteria"];
    check(criteria.is_array() && criteria.size() > 0 && criteria.size() <= 128, "Invalid gate criteria");
    for (const auto &row : criteria.items()) {
      fields_only(row, {"id", "state", "requirement", "evidence", "assessment", "next"});
      const auto key = required_text(row, "id"), state = required_text(row, "state");
      check(valid_id(key) && key.starts_with(id + ".") && key.size() > id.size() + 1 &&
                criterion_ids.insert(key).second && recorded_states.contains(state), "Invalid or duplicate criterion");
      (void)required_text(row, "requirement");
      (void)required_text(row, "assessment");
      const auto refs = id_list(row["evidence"]);
      for (const auto &ref : refs) {
        check(evidence_ids.contains(ref), "Unknown criterion evidence reference: " + ref);
        referenced.insert(ref);
      }
      if (state == "satisfied") check(!refs.empty(), "Satisfied criterion has no evidence");
      if ((state != "satisfied" && state != "not_applicable") || row.contains("next"))
        (void)required_text(row, "next");
    }
  }
  check(referenced == evidence_ids, "Acceptance map contains unreferenced evidence");
}

enum class Health { verified, stale, unavailable };
const char *name(Health health) {
  switch (health) {
  case Health::verified: return "verified";
  case Health::stale: return "stale";
  case Health::unavailable: return "unavailable";
  }
  throw std::logic_error("Unknown evidence verification state");
}

struct Verification {
  Health health;
  std::string actual, detail;

  Json json() const {
    auto result = Json::object();
    result.set("status", Json::string(name(health)));
    if (!actual.empty()) result.set("observed_sha256", Json::string(actual));
    if (!detail.empty()) result.set("diagnostic", Json::string(detail));
    return result;
  }
};

Verification verify_file(const fs::path &root, const Json &row) {
  if (root.empty()) return {Health::unavailable, {}, "Corpus root was not supplied"};
  std::error_code error;
  const auto base = fs::canonical(root, error);
  if (error) return {Health::unavailable, {}, "Artifact root is unavailable"};
  const auto path = fs::canonical(base / scoped_path(row), error);
  if (error) return {Health::unavailable, {}, "Artifact is unavailable"};
  const auto relative = path.lexically_relative(base);
  check(!relative.empty() && *relative.begin() != "..", "Acceptance artifact resolves outside its root");
  if (!fs::is_regular_file(path, error)) return {Health::unavailable, {}, "Artifact is not a readable regular file"};
  std::string actual;
  try {
    actual = sha256(read_file(path));
  } catch (const std::runtime_error &) {
    return {Health::unavailable, {}, "Artifact could not be read within the audit budget"};
  }
  if (actual != row["sha256"].text()) return {Health::stale, actual, "Artifact differs from its pinned SHA-256"};
  return {Health::verified, actual, {}};
}

void markdown(const Json &report) {
  std::cout << "# V5 acceptance status\n\nMap SHA-256 `" << report["map_sha256"].text()
            << "`\n\nPlan evidence **" << report["plan"]["verification"]["status"].text() << "**\n\n";
  for (const auto &gate : report["gates"].items()) {
    std::cout << "## " << gate["id"].text() << " " << gate["title"].text() << "\n\n";
    for (const auto &row : gate["criteria"].items()) {
      std::cout << "- `" << row["id"].text() << "` **" << row["effective_state"].text() << "**. "
                << row["requirement"].text() << " " << row["assessment"].text();
      if (row["recorded_state"].text() != row["effective_state"].text())
        std::cout << " Recorded assessment **" << row["recorded_state"].text() << "**.";
      if (row.contains("next")) std::cout << "\n  - " << row["next"].text();
      for (const auto &issue : row["evidence_issues"].items())
        std::cout << "\n  - `" << issue["id"].text() << "` **" << issue["status"].text()
                  << "**. " << issue["diagnostic"].text() << ' ' << issue["next"].text();
      std::cout << '\n';
    }
    std::cout << '\n';
  }
}
} // namespace

int report_acceptance_status(int argc, char **argv, const fs::path &source) {
  const auto options = arguments(argc, argv, source);
  const auto bytes = read_file(options.map, 1024 * 1024);
  const auto map_digest = sha256(bytes);
  check(options.map_pin.empty() || options.map_pin == map_digest, "Acceptance map digest mismatch");
  const auto map = Json::parse(bytes);
  validate_map(map);

  std::set<std::string> needed;
  auto selected = [&](const Json &gate) { return options.gate.empty() || gate["id"].text() == options.gate; };
  for (const auto &gate : map["gates"].items())
    if (selected(gate))
      for (const auto &row : gate["criteria"].items())
        for (const auto &id : row["evidence"].items()) needed.insert(id.text());

  auto plan = map["plan"].clone(), evidence = Json::array();
  const auto plan_check = verify_file(source, plan);
  plan.set("verification", plan_check.json());
  std::map<std::string, Verification> verdicts;
  auto worst = plan_check.health;
  for (auto row : map["evidence"].items()) {
    const auto id = row["id"].text();
    if (!needed.contains(id)) continue;
    const auto verdict = verify_file(row["store"].text() == "repo" ? source : options.corpus, row);
    verdicts.emplace(id, verdict);
    worst = std::max(worst, verdict.health);
    row.set("verification", verdict.json());
    evidence.push(row);
  }

  auto gates = Json::array(), counts = Json::object();
  std::map<std::string, unsigned> states;
  for (auto gate : map["gates"].items()) {
    if (!selected(gate)) continue;
    auto criteria = Json::array();
    for (auto row : gate["criteria"].items()) {
      auto issues = Json::array();
      auto health = plan_check.health;
      auto add_issue = [&](const std::string &id, const Verification &verdict) {
        if (verdict.health == Health::verified) return;
        auto issue = verdict.json();
        issue.set("id", Json::string(id));
        issue.set("next", Json::string(verdict.health == Health::stale
                                         ? "Restore the pinned artifact or review and re-pin its replacement."
                                         : "Make the pinned artifact available and rerun the audit."));
        issues.push(issue);
        health = std::max(health, verdict.health);
      };
      add_issue("plan", plan_check);
      for (const auto &ref : row["evidence"].items()) add_issue(ref.text(), verdicts.at(ref.text()));
      const auto recorded = row["state"].text();
      const std::string effective = health == Health::verified ? recorded : name(health);
      row.erase("state");
      row.set("recorded_state", Json::string(recorded));
      row.set("effective_state", Json::string(effective));
      row.set("evidence_issues", issues);
      ++states[effective];
      criteria.push(row);
    }
    gate.set("criteria", criteria);
    gates.push(gate);
  }
  for (const auto &[state, count] : states) counts.set(state, Json::number(count));

  const int code = worst == Health::unavailable ? 2 : worst == Health::stale ? 1 : 0;
  auto report = Json::object();
  report.set("schema", Json::string("unllm.v5-acceptance-status/1"));
  report.set("map_sha256", Json::string(map_digest));
  report.set("plan", plan);
  report.set("snapshot", map["snapshot"]);
  report.set("evidence", evidence);
  report.set("gates", gates);
  report.set("criterion_counts", counts);
  report.set("exit_code", Json::number(code));
  if (options.format == "markdown") markdown(report);
  else std::cout << canonical(report) << '\n';
  return code;
}
} // namespace v5

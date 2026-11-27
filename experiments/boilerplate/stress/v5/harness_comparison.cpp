#include "harness_comparison.h"
#include "harness_sandbox.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <sys/utsname.h>

namespace v5 {
namespace {
using Clock = std::chrono::steady_clock;
using Files = std::map<std::string, std::string>;

std::string digest_field(const Json &item, const std::string &field) {
  const auto value = required_text(item, field);
  check(value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos,
        "Invalid SHA-256: " + field);
  return value;
}

int bounded(const Json &value, const char *field, int maximum) {
  const auto n = value[field];
  check(n.is_integer() && n.integer() > 0 && n.integer() <= maximum,
        "Invalid comparison bound: " + std::string(field));
  return static_cast<int>(n.integer());
}

std::string checked_file(const fs::path &file, const std::string &pin) {
  check(fs::is_regular_file(file), "Missing comparison input: " + file.string());
  auto bytes = read_file(file, 1024 * 1024);
  check(sha256(bytes) == pin, "Comparison input digest mismatch: " + file.string());
  return bytes;
}

std::vector<std::string> records(const Json &rows) {
  check(rows.is_array() && rows.size() <= 1024, "Invalid file-check records");
  std::vector<std::string> result;
  for (const auto &row : rows.items()) {
    check(row.is_string() && row.text().find('\n') == std::string::npos,
          "Expected one string per file record");
    result.push_back(row.text());
  }
  return result;
}

std::string record_file(const std::vector<std::string> &rows) {
  std::string bytes;
  for (const auto &row : rows) bytes += row + '\n';
  return bytes;
}

bool matches(const std::string &actual, std::vector<std::string> expected,
             const std::string &order) {
  if (order != "first-occurrence") std::ranges::sort(expected);
  if (order != "any") return actual == record_file(expected);
  if (!actual.empty() && !actual.ends_with('\n')) return false;
  std::istringstream input(actual);
  std::vector<std::string> seen;
  for (std::string line; std::getline(input, line);) seen.push_back(std::move(line));
  std::ranges::sort(seen);
  return seen == expected;
}

struct Study {
  fs::path source, bin, package, inputs;
  std::string catalog, excluded, candidate;
  int wall_ms;
  Json oracle;
};

Json invoke_arm(const Study &study, const Json &entry, const fs::path &work,
                const std::string &mode, const std::string &archive_pin) {
  const auto start = Clock::now();
  const auto deadline = start + std::chrono::milliseconds(study.wall_ms);
  const auto goal = entry["goal"].text(), depth = std::to_string(entry["depth"].integer()),
             budget = std::to_string(entry["search_budget"].integer());
  const auto input = study.inputs / (goal + ".json"), initial = study.inputs / "initial.json";
  check(fs::create_directory(work), "Use a fresh comparison arm directory");
  auto result = Json::object(), artifacts = Json::object();
  result.set("mode", Json::string(mode));
  const bool widening = mode == "prerequisites";
  std::vector<fs::path> visible{input};
  Args command{study.bin / "v5-compose-lines", "search", study.package, study.catalog, input,
               work / "plan", "--depth", depth, "--budget", budget, "--exclude", study.excluded};
  if (mode != "reference") {
    command.insert(command.end(), {"--pool", initial});
    visible.push_back(initial);
  }
  if (widening) command.insert(command.end(), {"--distinct-search", "prerequisites"});
  auto invocation = Json::array();
  for (const auto &arg : command) invocation.push(Json::string(arg));
  result.set("argv", invocation);
  auto keep = [&](const fs::path &relative, const std::string &bytes) {
    const auto pin = sha256(bytes);
    artifacts.set(relative.string(), Json::string(pin));
    return pin;
  };
  std::string status = "infrastructure_error";
  try {
    auto child = Process(harness_sandbox(command, study.source, study.bin, work,
                                         study.package, visible), {}, 1024 * 1024).finish(deadline);
    result.set("exit_code", Json::number(child.exit_code));
    save(work / "stdout", child.out);
    save(work / "stderr", child.err);
    keep("stdout", child.out);
    keep("stderr", child.err);
    check((child.exit_code == 0 || child.exit_code == 2) && fs::is_regular_file(work / "plan/decision.json"),
          "Planner stopped without a comparable decision");
    const auto bytes = read_file(work / "plan/decision.json");
    const auto decision_pin = keep("plan/decision.json", bytes);
    const auto decision = Json::parse(bytes);
    check(decision["catalog"].text() == study.catalog && decision["arm"].text() == "search" &&
              decision["goal_sha256"].text() == digest(Json::parse(read_file(input))) &&
              decision["max_depth"].is_integer() && decision["max_depth"].integer() == entry["depth"].integer() &&
              decision["expansion_budget"].is_integer() && decision["expansion_budget"].integer() == entry["search_budget"].integer() &&
              decision["excluded_binding"].text() == study.excluded &&
              decision["distinct_search"].text() == (widening ? "prerequisites" : "forward") &&
              (mode == "reference" ? !decision.contains("retrieval_pool_sha256")
                                   : decision["retrieval_pool_sha256"].text() == digest(Json::parse(read_file(initial)))),
          "Effective planner inputs differ from the matched comparison");
    const auto attempts = decision["attempts"], backward = decision["prerequisite_trials"],
               probes = decision["distinct_probe_batches"], paths = decision["matched_paths"];
    check(attempts.is_array() && paths.is_array() && probes.is_integer() && probes.integer() >= 0 &&
              static_cast<std::size_t>(probes.integer()) <= attempts.size() &&
              (widening ? backward.is_array() : backward.null()) &&
              attempts.size() + backward.size() <= static_cast<std::size_t>(entry["search_budget"].integer()),
          "Invalid search counters");
    result.set("forward_attempts", Json::number(attempts.size()));
    result.set("backward_trials", Json::number(backward.size()));
    result.set("probe_batches", probes);
    result.set("certified_paths", paths);
    result.set("planner_status", decision["status"]);

    const auto program = work / "plan/program";
    Json program_pin;
    const auto verdict = required_text(decision, "status");
    if (child.exit_code == 0) {
      check(verdict == "built" && fs::is_regular_file(fs::symlink_status(program)) && paths.size(),
            "Planner returned success without materializing a certified program");
      program_pin = Json::string(keep("plan/program", read_file(program)));
      check(program_pin.text() == required_text(decision, "executable_sha256"),
            "Delivered program differs from the planner receipt");
      result.set("program_sha256", program_pin);
      auto file_checks = Json::array();
      status = "verification_failure";
      fs::create_directory(work / "files");
      bool all_pass = true;
      for (const auto &spec : study.oracle.items()) {
        const auto where = work / "files" / std::to_string(file_checks.size());
        fs::create_directory(where);
        const auto output = execute(program, where, record_file(records(spec["input"])),
                                    std::min(deadline, after_ms(10000)), false);
        const bool passed = matches(output, records(spec["first"]), goal);
        auto observation = Json::object();
        observation.set("matched", Json::boolean(passed));
        observation.set("output_sha256", Json::string(sha256(output)));
        file_checks.push(observation);
        result.set("file_checks", file_checks);
        all_pass &= passed;
      }
      if (all_pass) status = "verified_delivery";
    } else {
      check(verdict == "no_certified_match_within_scope" && !paths.size() &&
                fs::symlink_status(program).type() == fs::file_type::not_found,
            "Planner refusal is not a scoped certification result");
      status = "scoped_refusal";
    }
    result.set("matches_archive", Json::boolean(decision_pin == archive_pin &&
                   canonical(program_pin) == canonical(entry["program_sha256"])));
  } catch (const ProcessDeadlineExceeded &error) {
    status = "timeout";
    result.set("diagnostic", Json::string(error.what()));
  } catch (const ResourceLimit &error) {
    status = "budget_exhausted";
    result.set("diagnostic", Json::string(error.what()));
  } catch (const std::exception &error) {
    result.set("diagnostic", Json::string(error.what()));
  }
  result.set("artifacts", artifacts);
  result.set("status", Json::string(status));
  result.set("elapsed_ms", Json::number(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()));
  save(work / "arm.pending", canonical(result));
  fs::rename(work / "arm.pending", work / "arm.json");
  return result;
}

std::set<std::string> path_set(const Json &paths) {
  std::set<std::string> result;
  for (const auto &path : paths.items()) result.insert(canonical(path));
  return result;
}
} // namespace

int compare_prerequisites(int argc, char **argv, const fs::path &source) {
  check(argc == 9 && std::string_view(argv[5]) == "--package" && std::string_view(argv[7]) == "--fixtures",
        "Usage: unllm-harness compare MANIFEST SHA256 NEW_DIR --package PACKAGE --fixtures FROZEN_DIR");
  const auto spec_bytes = checked_file(argv[2], argv[3]);
  const auto spec = Json::parse(spec_bytes);
  fields_only(spec, {"schema", "id", "catalog_sha256", "candidate", "excluded_binding", "wall_ms",
                     "fixtures", "planner_rules", "cases"});
  check(spec["schema"].text() == "unllm.prerequisite-comparison/1", "Unknown prerequisite comparison schema");
  const auto id = required_text(spec, "id"), candidate = required_text(spec, "candidate"),
             excluded = required_text(spec, "excluded_binding"), catalog = digest_field(spec, "catalog_sha256");
  check((candidate == "prerequisites" || candidate == "fixed_initial") && excluded == "unique_lines",
        "Unsupported prerequisite comparison arms");
  const auto package = fs::canonical(argv[6]), archive = fs::canonical(argv[8]);
  (void)checked_file(package / "manifest.json", catalog);
  const auto fixture_pins = spec["fixtures"], rule_pins = spec["planner_rules"], cases = spec["cases"];
  fields_only(fixture_pins, {"any.json", "ascending.json", "first-occurrence.json", "initial.json", "file-tests.json"});
  fields_only(rule_pins, {"sequence_order_review.json", "sequence_distinct_review.json", "composition_witnesses.json"});
  Files frozen;
  for (const auto *name : {"any.json", "ascending.json", "first-occurrence.json", "initial.json", "file-tests.json"})
    frozen.emplace(name, checked_file(archive / name, digest_field(fixture_pins, name)));
  for (const auto *name : {"sequence_order_review.json", "sequence_distinct_review.json", "composition_witnesses.json"})
    (void)checked_file(source / "experiments/boilerplate/stress/v5" / name, digest_field(rule_pins, name));
  const auto initial = Json::parse(frozen.at("initial.json"));
  check(initial.is_array() && initial.size() == 1 && initial.at(0).text() == "adjacent_unique",
        "Unexpected frozen initial shortlist");
  const auto oracle = Json::parse(frozen.at("file-tests.json"));
  check(oracle.is_array() && oracle.size() == 10, "Unexpected archived file test count");
  for (const auto &row : oracle.items()) {
    fields_only(row, {"input", "first"});
    (void)records(row["input"]);
    (void)records(row["first"]);
  }
  check(cases.is_array() && cases.size() > 0 && cases.size() <= 6, "Invalid prerequisite comparison matrix");
  std::set<std::string> ids;
  for (const auto &entry : cases.items()) {
    fields_only(entry, {"goal", "depth", "search_budget", "reference_sha256", "candidate_sha256", "program_sha256"});
    const auto goal = required_text(entry, "goal");
    const auto depth = bounded(entry, "depth", 3);
    check((goal == "any" || goal == "ascending" || goal == "first-occurrence") &&
              ids.insert(goal + "-" + std::to_string(depth)).second, "Invalid or repeated comparison case");
    check(Json::parse(frozen.at(goal + ".json"))["distinct"]["order"].text() == goal,
          "Goal order differs from its comparison case");
    (void)bounded(entry, "search_budget", 4096);
    (void)digest_field(entry, "reference_sha256");
    (void)digest_field(entry, "candidate_sha256");
    check(entry.contains("program_sha256"), "Missing archived program expectation");
    if (!entry["program_sha256"].null()) (void)digest_field(entry, "program_sha256");
  }
  const auto wall = bounded(spec, "wall_ms", 180000);
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  auto tools = Json::object(), environment = Json::object();
  for (const auto *name : {"unllm-harness", "v5-compose-lines", "v5-contract-lookup", "brick-provider-plan", "unllm_logic_worker"})
    tools.set(name, Json::string(sha256(read_file(bin / name))));
  tools.set("bwrap", Json::string(sha256(read_file(sandbox_tool))));
  tools.set("c++", Json::string(sha256(read_file("/usr/bin/c++"))));
  utsname host{};
  check(uname(&host) == 0, "Cannot identify comparison host");
  environment.set("kernel", Json::string(host.release));
  environment.set("machine", Json::string(host.machine));
  environment.set("isolation", Json::string("linux_bwrap"));

  const auto path = fs::absolute(argv[4]).lexically_normal();
  const auto work = fs::canonical(path.parent_path()) / path.filename();
  check(fs::create_directory(work), "Use a fresh comparison directory");
  fs::permissions(work, fs::perms::owner_all);
  save(work / "experiment.json", spec_bytes);
  const auto inputs = work / "inputs";
  fs::create_directory(inputs);
  for (const auto &[name, bytes] : frozen)
    if (name != "file-tests.json") save(inputs / name, bytes);
  const Study study{source, bin, package, inputs, catalog, excluded, candidate, wall, oracle};

  auto results = Json::array();
  unsigned archive_matches = 0, regressions = 0, inconclusive = 0, reference_deliveries = 0, candidate_deliveries = 0;
  unsigned verification_failures = 0;
  bool identical_paths = true;
  for (const auto &entry : cases.items()) {
    const auto name = entry["goal"].text() + "-" + std::to_string(entry["depth"].integer());
    const auto pair = work / name;
    fs::create_directory(pair);
    auto baseline = invoke_arm(study, entry, pair / "reference", "reference", entry["reference_sha256"].text());
    auto proposed = invoke_arm(study, entry, pair / "candidate", study.candidate, entry["candidate_sha256"].text());
    const auto before = baseline["status"].text(), after = proposed["status"].text();
    const bool scored = (before == "verified_delivery" || before == "scoped_refusal" || before == "verification_failure") &&
                        (after == "verified_delivery" || after == "scoped_refusal" || after == "verification_failure");
    const bool regression = scored && before == "verified_delivery" && after != "verified_delivery";
    const bool same_paths = baseline["certified_paths"].is_array() && proposed["certified_paths"].is_array() &&
                            path_set(baseline["certified_paths"]) == path_set(proposed["certified_paths"]);
    identical_paths &= same_paths;
    archive_matches += baseline["matches_archive"].flag() + proposed["matches_archive"].flag();
    regressions += regression;
    inconclusive += !scored;
    reference_deliveries += before == "verified_delivery";
    candidate_deliveries += after == "verified_delivery";
    verification_failures += (before == "verification_failure") + (after == "verification_failure");
    auto row = entry.clone();
    row.set("id", Json::string(name));
    row.set("reference", baseline);
    row.set("candidate", proposed);
    row.set("transition", Json::string(scored ? before + "_to_" + after : "inconclusive"));
    row.set("protected_regression", Json::boolean(regression));
    row.set("same_certified_paths", Json::boolean(same_paths));
    results.push(row);
  }
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.prerequisite-comparison-receipt/1"));
  receipt.set("id", Json::string(id));
  receipt.set("experiment_sha256", Json::string(sha256(spec_bytes)));
  receipt.set("catalog_sha256", Json::string(catalog));
  receipt.set("fixture_pins", fixture_pins);
  receipt.set("rule_pins", rule_pins);
  receipt.set("tools_sha256", tools);
  receipt.set("environment", environment);
  receipt.set("results", results);
  receipt.set("reference_deliveries", Json::number(reference_deliveries));
  receipt.set("candidate_deliveries", Json::number(candidate_deliveries));
  receipt.set("archive_decisions_matched", Json::number(archive_matches));
  receipt.set("protected_regressions", Json::number(regressions));
  receipt.set("inconclusive_pairs", Json::number(inconclusive));
  receipt.set("verification_failures", Json::number(verification_failures));
  const bool matched = !regressions && !verification_failures && identical_paths && archive_matches == cases.size() * 2;
  const int code = inconclusive ? 2 : matched ? 0 : 1;
  receipt.set("exit_code", Json::number(code));
  const auto report = canonical(receipt);
  save(inputs / "file-tests.json", frozen.at("file-tests.json"));
  save(work / "receipt.pending", report);
  fs::rename(work / "receipt.pending", work / "receipt.json");
  std::cout << report << '\n';
  return code;
}
} // namespace v5

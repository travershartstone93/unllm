#include "bulk_acceptance.h"
#include "boxed_formula_build.h"
#include "standard_program_build.h"
#include "stage_projection_readback.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <regex>
#include <tuple>

namespace v5::bulk_acceptance {
namespace {
struct Catalog {
  Json reference;
  Package package;
  Entries exact;
  Entries raw;
  Json rows;
  binding_admission::QualifiedBindingView qualified;
  PinnedDatabase db;

  explicit Catalog(const Json &ref)
      : reference(ref), package(open_catalog(ref)), exact(exact_inventory(package)),
        raw(index(package.json("bundle/providers/contracts.json")["providers"], "id")),
        rows(package.json("bundle/providers/contracts.json")["providers"]), qualified(package),
        db(package.root / "contracts.sqlite", package.pin("contracts.sqlite")) {}

  Json candidates(const std::string &effect, const std::string &exclude = {}) const {
    auto result = Json::array();
    for (const auto &[logical, entry] : exact) {
      if (logical == exclude || entry["binding"]["effect"].text() != effect) continue;
      const auto &key = entry["binding"]["key"];
      const auto selected = qualified.select(db.get(), rows, binding_id(entry), required_text(key, "from"), required_text(key, "to"), {});
      check(!selected.null(), "Qualified planner candidate disappeared");
      result.push(selected["raw"]);
    }
    return result;
  }
};

std::string normalized(std::string value) {
  for (auto &ch : value) {
    const auto byte = static_cast<unsigned char>(ch);
    ch = std::isalnum(byte) ? static_cast<char>(std::tolower(byte)) : '_';
  }
  return value;
}

void add_names(std::set<std::string> &seen, const Json &row, std::initializer_list<const char *> names) {
  for (const auto *name : names)
    if (row[name].is_string() && !row[name].text().empty()) seen.insert(normalized(row[name].text()));
}

struct PriorCoverage {
  std::set<std::string> names;
  std::map<std::string, Json> behavior;
};

Json signature(const Json &observations, const char *value_key) {
  auto result = Json::object();
  for (const auto &row : observations.items()) {
    const auto input = row["input_sha256"].text();
    if (row["exit"].integer(-1) != 0 || !is_pin(input) || !row.contains(value_key)) continue;
    check(!result.contains(input) || equal(result[input], row[value_key]), "Conflicting successful behavior observations");
    result.set(input, row[value_key]);
  }
  return result;
}

PriorCoverage prior_coverage(const Catalog &parent, const Json &policy) {
  PriorCoverage result;
  const auto add_catalog = [&](const Package &pkg, const Entries &entries) {
    for (const auto &raw : pkg.json("bundle/providers/contracts.json")["providers"].items())
      add_names(result.names, raw, {"id", "effect", "call"});
    for (const auto &[logical, row] : entries) {
      check(is_pin(logical), "Invalid comparison binding identity");
      const auto contract = pkg.json(required_text(row, "contract"));
      add_names(result.names, row["binding"], {"effect", "call"});
      add_names(result.names, contract, {"capability_id"});
      add_names(result.names, contract["source"], {"symbol"});
      const auto dir = fs::path(required_text(row, "manifest")).parent_path();
      if (pkg.manifest["files"].contains((dir / "scope.json").string())) {
        const auto candidate = pkg.json((dir / "scope.json").string())["candidate"];
        add_names(result.names, candidate["profile"], {"meaning"});
        add_names(result.names, candidate["declaration"], {"symbol"});
      }
      const auto path = (dir / "standalone.json").string();
      if (!pkg.manifest["files"].contains(path)) continue;
      const auto direct = pkg.json(path);
      if (direct["candidate_executed"].flag() && direct["exit"].integer(-1) == 0)
        result.behavior.emplace(logical, signature(direct["observations"], "value"));
    }
  };
  add_catalog(parent.package, parent.exact);
  for (const auto &ref : policy["comparison_catalogs"].items()) {
    const auto pkg = open_catalog(ref);
    add_catalog(pkg, exact_inventory(pkg));
  }
  for (const auto &ref : policy["reserved_evidence"].items()) {
    const auto evidence = document(ref);
    bool recognized = false;
    for (const auto *field : {"proposed_worker_batch", "selected"}) {
      if (!evidence[field].is_array()) continue;
      recognized = true;
      for (const auto &row : evidence[field].items()) add_names(result.names, row, {"group", "symbol"});
    }
    if (evidence["schema"].text() == "unllm.gsl-array-worker-selection/1") {
      recognized = true;
      for (const auto *field : {"gsl_proposed", "cblas_conditional"})
        for (const auto &[group, row] : evidence[field].members()) {
          result.names.insert(normalized(group));
          add_names(result.names, row, {"symbol"});
        }
    }
    if (evidence["schema"].text() == "unllm.gsl-cumulative-worker-references/1") {
      recognized = true;
      for (const auto &[group, row] : evidence["operations"].members()) {
        result.names.insert(normalized(group));
        add_names(result.names, row, {"group", "symbol"});
      }
    }
    check(recognized, "Unsupported reserved evidence format");
  }
  return result;
}

Json compare_behavior(const Json &observed, const std::map<std::string, Json> &prior) {
  auto overlap = Json::array(), aliases = Json::array();
  const auto inputs = observed.members();
  std::size_t incomparable = 0;
  for (const auto &[logical, candidate] : prior) {
    if (inputs.size() < 2 || !std::ranges::all_of(inputs, [&](const auto &row) { return candidate.contains(row.first); })) {
      ++incomparable;
      continue;
    }
    auto different = Json::array();
    for (const auto &[input, expected] : inputs)
      if (!equal(candidate[input], expected)) different.push(s(input));
    if (different.size() == 0) aliases.push(s(logical));
    overlap.push(object({{"logical_id", s(logical)}, {"distinct_observations", different}}));
  }
  return object({{"comparable", overlap}, {"incomparable", n(incomparable)}, {"observational_aliases", aliases}});
}

Json plan(const Catalog &catalog, const Args &tools, const fs::path &job,
          const Json &spec, const std::string &effect, const std::string &exclude = {}) {
  fs::create_directory(job);
  const auto role = spec["roles"].at(0);
  auto result = emit_requirements(catalog.package.root / "bundle", fs::path(tools.at(0)).parent_path(), job,
      required_text(spec, "input_type"), required_text(role, "output_type"), role["requirement"],
      catalog.candidates(effect, exclude));
  check(result["clarifications"].size() == 0 && result["interpretation_errors"].size() == 0 &&
            result["providers"].is_array(), "Ordinary planner refused before selection");
  auto complete = Json::array();
  for (const auto &entry : result["providers"].items())
    if (entry["status"].text() == "complete" && entry["uncovered"].size() == 0) complete.push(entry);
  return complete;
}

Json observations(const fs::path &program, const fs::path &root, const Json &cases,
                  const Args &runtime = {}, double tolerance = 0, bool program_directory = false) {
  auto receipt = Json::array();
  for (const auto &test : cases.items()) {
    const auto job = root / ("case-" + std::to_string(receipt.size()));
    fs::create_directory(job);
    const auto data = test["input_hex"].is_string() ? decode_hex(test["input_hex"].text()) : test["input_bytes"].text();
    const bool refusal = test["refuse"].flag();
    const bool destination_present = !test["destination_present"].is_boolean() || test["destination_present"].flag();
    save(job / "input", data);
    fs::create_directory(job / "output");
    if (refusal && destination_present) save(job / "output/actual", "retained output\n");
    Args command{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--clearenv"};
    command.insert(command.end(), runtime.begin(), runtime.end());
    command.insert(command.end(), {
        "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
        "--dev", "/dev", "--proc", "/proc", "--tmpfs", "/tmp", "--ro-bind",
        program_directory ? program.parent_path() : program, program_directory ? "/app" : "/program",
        "--ro-bind", job / "input", "/input", "--bind", job / "output", "/out", "--chdir", "/out",
        "--", "/usr/bin/prlimit", "--core=0", "--fsize=1048576:1048576"});
    if (program_directory) command.push_back("--cpu=12:12");
    command.insert(command.end(), {"--", program_directory ? "/app/program" : "/program", "/input", "/out/actual"});
    const auto exit = regular(command, job, program_directory ? 24 : runtime.empty() ? 5 : 10);
    const auto path = job / "output/actual";
    const auto output = fs::is_regular_file(path) ? read_file(path) : std::string{};
    const auto observed = !refusal && exit["exit"].integer() == 0 ? Json::parse(output) : Json{};
    const auto want = test["expected"];
    const bool boxed = test["format"].text() == "boxed_json";
    const bool same_result = boxed ? boxed_formula_equal(observed, want, tolerance) :
        test["format"].text() == "json_program" ? boxed_formula_equal(observed, want) : equal(observed, want);
    const bool matched = refusal ? (exit["exit"].integer() == 1 &&
        (destination_present ? output == "retained output\n" : !fs::exists(fs::symlink_status(path))))
                                 : (exit["exit"].integer() == 0 && same_result);
    auto row = object({{"input_sha256", s(sha256(data))}, {"output_sha256", s(sha256(output))},
                       {"actual", observed}, {"matched", b(matched)}, {"witnesses", test["witnesses"]},
                       {"refusal_control", b(refusal)}, {"exit", exit["exit"]}});
    if (boxed) row.set("strict_match", b(boxed_formula_equal(observed, want) && exit["exit"].integer() == 0));
    if (test["destination_present"].is_boolean()) row.set("destination_present", b(destination_present));
    receipt.push(row);
  }
  return receipt;
}

bool all_match(const Json &rows) {
  return rows.size() > 0 && std::ranges::all_of(rows.items(), [](const Json &row) { return row["matched"].flag(); });
}

std::optional<StandardProgramEvidence> standard_source(const Json &plan) {
  Json matching;
  for (const auto &source : plan["sources"].items()) {
    if (source["kind"].text() != "standard_program_reference") continue;
    check(matching.null(), "Several standard reference sources need an exact campaign join");
    matching = source;
  }
  if (matching.null()) return {};
  return read_standard_program_evidence(matching);
}

int standard_preflight(const Json &input, const fs::path &output) {
  check(input["schema"].text() == "unllm.corpus-mining-preflight/1" &&
            !fs::exists(output) && equal(input["candidate_attempts"], n(0)), "Expected a fresh passive corpus preflight");
  const auto plan = document(input["plan"]);
  const auto source_scope = input["source_scope"];
  std::set<std::string> expected{canonical(plan["qualification_baseline"])}, compared;
  for (const auto &catalog : plan["comparison_catalogs"].items()) expected.insert(canonical(catalog));
  for (const auto &row : source_scope["comparison_catalogs"].items())
    check(compared.insert(canonical(row["catalog"])).second, "Repeated comparison catalog in standard preflight");
  check(equal(input["parent"], plan["qualification_baseline"]) && equal(source_scope["plan"], input["plan"]) &&
            compared == expected &&
            equal(source_scope["reserved_evidence"], plan["reserved_evidence"]), "Standard preflight crosses its pinned plan");
  (void)open_catalog(input["parent"]);
  const auto source = standard_source(plan);
  check(source.has_value() && source_scope["dispositions"].is_array(), "Standard preflight lacks a pinned native source");
  auto rows = Json::array();
  std::size_t passed = 0;
  for (const auto &row : source_scope["dispositions"].items()) {
    if (row["source"].text() != "ecl" || row["status"].text() != "enrolled") continue;
    auto review = object({{"job", row["job"]}, {"name", row["meaning"]}});
    try {
      const auto declaration = binding_admission::exact_row(source->census["declarations"], "name", required_text(row, "meaning"));
      check(equal(row["entry"], declaration["registration"]) && equal(row["operation_group"], declaration["operation_group"]),
            "Standard preflight crosses the signed registration");
      const auto part = verify_standard_program_part(*source, declaration);
      const auto scope = verify_standard_predicate_scope(*source, declaration, part);
      check(equal(row["job"], scope["job"]) && equal(row["native_service"]["service"], part["service"]) &&
                equal(row["native_service"]["library"], part["library"]) && equal(row["native_service"]["arity"], part["arity"]),
            "Standard preflight crosses the derived job or native link");
      review.set("scope", scope);
      review.set("verdict", s("source_scope_verified"));
      ++passed;
    } catch (const std::exception &error) {
      review.set("verdict", s("refused"));
      review.set("reason", s(error.what()));
    }
    rows.push(review);
  }
  const auto verdict = rows.size() > 0 && passed == rows.size();
  store_json(output, object({{"schema", s("unllm.standard-preflight-readback/1")}, {"plan", input["plan"]},
      {"parent", input["parent"]}, {"rows", rows}, {"enrolled", n(rows.size())}, {"verified", n(passed)},
      {"target_executions", n(0)}, {"qualification_credit", n(0)}}));
  return verdict ? 0 : 3;
}

Json section_review(const Json &contract, const Json &candidate, const Package &proof, const Json &result) {
  const auto property = contract["claims"], runtime = contract["interface"], source = contract["source"];
  auto assessed = Json::object();
  const auto set = [&](const char *number, const char *status, const char *owner, const Json &evidence) {
    assessed.set(number, object({{"status", s(status)}, {"owner", s(owner)}, {"evidence", evidence}}));
  };
  set("4.1", "exact_package_and_callable_checked", "consumer", object({{"interface", runtime}, {"source", source},
      {"qualification", contract["qualification"]}}));
  set("4.2", "pinned_source_context", "producer", object({{"source_locator", candidate["declaration"]},
      {"qualification", proof.manifest["catalog_sha256"]}}));
  const auto selection = result["selection"];
  set("4.3", equal(selection["staged_complete"], n(1)) && equal(selection["removed_complete"], n(0)) ?
      "ordinary_plan_and_removal_checked" : "pending_or_refused_ordinary_build",
      "consumer", result["selection"]);
  const auto retrieved = result["semantic_search"]["exact_rank"].integer() > 0;
  set("4.4", retrieved ? "same_binding_retrieved" : "pending_or_refused_discovery",
      "consumer", result["semantic_search"]);
  set("4.5", "retained_parent_rows_checked", "catalog", proof.manifest["catalog_sha256"]);
  set("4.6", retrieved ? "canonical_binding_discoverable" : "pending_or_refused_discovery",
      "catalog", result["binding"]["logical_id"]);
  set("4.7", result["successful_behavior"].size() > 0 ? "bounded_consumed_observations" : "producer_only_or_pending",
      "consumer", object({{"fingerprint", contract["fingerprint"]}, {"behavior_comparison", result["behavior_comparison"]}}));
  set("4.8", "qualified_claim_status_checked", "consumer", object({{"claims", result["claims"]},
      {"positive_signature", contract["property_signature"]}}));
  set("4.9", result["reference"].is_object() ? "independent_scope_joined" : "reference_pending",
      "reference", result["reference"]);
  set("4.10", property["upstream_usage"]["status"].text().empty() ? "unknown" : "declared_assessment",
      "producer", property["upstream_usage"]);
  set("4.11", "bounded_property_projection", "catalog", object({{"vocabulary", contract["vocabulary"]},
      {"scope", contract["qualification"]["scope"]}}));
  set("4.12", "category_coverage_reported_separately", "catalog",
      object({{"facets", contract["facets"]}, {"counting_family", contract["primary_family"]},
              {"question_assessment", property["specification_question"]}}));
  set("4.13", "source_and_attempt_checkpoint_joined", "producer", object({{"source_id", source["id"]},
      {"readback", result["terminal_checkpoint"]}, {"resources", result["producer_resources"]}}));
  return assessed;
}

Json family_denominators(const Json &rows, const Json &frozen, const Json &summary) {
  struct Count {
    std::size_t planned{}, attempted{}, attempt_rows{}, terminal{}, native_runs{}, staged{}, replayed{}, eligible{};
    std::map<std::string, std::size_t> producer, dispositions;
    Json blockers = Json::array();
  };
  std::map<std::string, Count> families;
  std::map<std::string, std::string> roster;
  auto attempted = std::set<std::string>{};
  for (const auto &[job, candidate] : frozen["candidates"].members()) {
    const auto family = candidate["family"].text("unknown");
    roster.emplace(job, family);
    ++families[family].planned;
  }
  if (frozen.null())
    for (const auto &selected : summary["selected"].items())
      roster.emplace(required_text(selected, "job"), selected["result"]["candidate"]["family"].text("unknown"));
  for (const auto &attempt : summary["terminal"]["attempt_history"].items()) {
    const auto job = required_text(attempt, "job");
    const auto family = roster.contains(job) ? roster.at(job) : "unjoined_terminal_job";
    auto &count = families[family];
    ++count.attempt_rows;
    if (attempted.insert(job).second) ++count.attempted;
  }
  std::set<std::string> seen_jobs;
  const auto pins = summary["terminal"]["checkpoints"];
  for (const auto &job : summary["jobs"].items()) {
    const auto name = required_text(job, "name");
    check(seen_jobs.insert(name).second && job["state"].text() == "done" && attempted.contains(name) &&
              equal(job["receipt_sha256"], pins[name]["sha256"]) && equal(job["attempts"], pins[name]["attempts"]),
        "Producer job state differs from the terminal ledger");
    const auto outcome = job["qualification"];
    if (!frozen.null() && outcome["candidate"].is_object())
      check(equal(outcome["candidate"], frozen["candidates"][name]), "Terminal family candidate differs from its freeze");
    const auto family = roster.contains(name) ? roster.at(name) : job["source"].text("unknown");
    auto &count = families[family];
    ++count.terminal;
    count.native_runs += outcome["candidate_executed"].flag();
    const auto disposition = outcome["disposition"].text("unknown");
    ++count.producer[disposition];
    if (disposition != "ordinary-qualified")
      count.blockers.push(object({{"job", s(name)}, {"disposition", s(disposition)}, {"reason", outcome["reason"]},
                                  {"checkpoint_sha256", job["receipt_sha256"]}}));
  }
  check(summary["jobs"].null() || seen_jobs.size() == attempted.size(), "Terminal jobs omit ledger attempts");
  for (const auto &row : rows.items()) {
    auto &count = families[row["family"].text("unknown")];
    ++count.staged;
    count.replayed += row["stage"].text() == "complete";
    count.eligible += row["fresh_credit"].flag();
    ++count.dispositions[row["disposition"].text("unknown")];
  }
  auto result = Json::array();
  for (const auto &[name, count] : families) {
    auto statuses = Json::object(), producer = Json::object();
    for (const auto &[status, total] : count.dispositions) statuses.set(status, n(total));
    for (const auto &[status, total] : count.producer) producer.set(status, n(total));
    result.push(object({{"family", s(name)}, {"staged_bindings", n(count.staged)},
      {"replayed_bindings", n(count.replayed)}, {"eligible_bindings", n(count.eligible)},
      {"approved_jobs", frozen.null() ? Json{} : n(count.planned)}, {"attempted_jobs", n(count.attempted)},
      {"attempt_rows", n(count.attempt_rows)}, {"terminal_jobs", n(count.terminal)}, {"producer_native_runs", n(count.native_runs)},
      {"producer_dispositions", producer}, {"producer_blockers", count.blockers}, {"dispositions", statuses}}));
  }
  return result;
}

void verify_return(const Json &receipt, const Catalog &parent, const Catalog &stage) {
  const auto lineage = stage.package.manifest["interfaces"]["bulk_qualification_successor"];
  check(receipt["schema"].text() == "unllm.bulk-qualification-return/1" &&
            receipt["production_activation"].is_boolean() && !receipt["production_activation"].flag() &&
            lineage["version"].text() == "unllm.bulk-qualification-catalog/1" &&
            equal(lineage["parent_sha256"], parent.reference["sha256"]), "Return or successor lineage differs");
  const auto embedded = stage.package.json(required_text(lineage, "record"));
  check(equal(embedded["members"], receipt["members"]) &&
            equal(embedded["parent"], parent.reference) &&
            equal(embedded["batch"], lineage["batch_sha256"]) &&
            equal(embedded["terminal_sqlite_sha256"], receipt["summary"]["terminal"]["sqlite_sha256"]),
        "Return crosses its sealed catalog metadata or terminal ledger");
  const auto execution = receipt["summary"]["execution"];
  check(execution["model_calls"].is_integer() && execution["model_calls"].integer() == 0 &&
            execution["per_symbol_manual_decisions"].is_integer() && execution["per_symbol_manual_decisions"].integer() == 0 &&
            receipt["summary"]["terminal"]["attempt_history"].size() > 0, "Missing offline execution accounting");
  const auto summary = receipt["summary"], terminal = summary["terminal"];
  const fs::path queue = required_text(summary, "queue");
  check(equal(embedded["queue"], summary["queue"]) && queue.is_absolute() &&
            fs::canonical(queue) == queue, "Sealed queue identity differs");
  const PinnedDatabase ledger(queue / "queue.sqlite", required_text(terminal, "sqlite_sha256"));
  auto attempts = prepare(ledger.get(), "SELECT job,n,started,finished,outcome,detail FROM attempt ORDER BY job,n");
  std::set<std::string> observed;
  int status;
  while ((status = sqlite3_step(attempts.get())) == SQLITE_ROW) {
    auto row = Json::object();
    int column = 0;
    for (const auto *key : {"job", "attempt", "started_at", "finished_at", "outcome", "detail"}) {
      const auto type = sqlite3_column_type(attempts.get(), column);
      if (type == SQLITE_TEXT)
        row.set(key, s(reinterpret_cast<const char *>(sqlite3_column_text(attempts.get(), column))));
      else if (type == SQLITE_INTEGER)
        row.set(key, Json::number(sqlite3_column_int64(attempts.get(), column)));
      else
        check(type == SQLITE_NULL, "Unexpected acquisition ledger value");
      if (type == SQLITE_NULL) row.set(key, Json{});
      ++column;
    }
    check(observed.insert(canonical(row)).second, "Duplicate native attempt evidence");
  }
  std::set<std::string> expected;
  for (const auto &row : terminal["attempt_history"].items())
    check(expected.insert(canonical(row)).second, "Duplicate reported attempt evidence");
  check(status == SQLITE_DONE && observed == expected, "Reported attempts differ from the terminal SQLite ledger");
  const auto members = index(receipt["members"], "logical_id");
  check(members.size() > 0 && equal(n(members.size()), receipt["net_new_selectable"]) &&
            parent.exact.size() + members.size() == stage.exact.size(), "Qualified delta count differs");
  for (const auto &[logical, row] : parent.exact)
    check(stage.exact.contains(logical) && equal(stage.exact.at(logical), row), "Retained exact row changed: " + logical);
  for (const auto &[logical, row] : members)
    check(!parent.exact.contains(logical) && stage.exact.contains(logical) && equal(stage.exact.at(logical), row),
          "Return member missing, crossed, or present in predecessor: " + logical);
}

Json checkpoint(const Json &summary, const Json &selected) {
  const auto job = required_text(selected, "job");
  check(std::regex_match(job, std::regex("family-bulk-[a-f0-9]{24}")), "Invalid terminal job name");
  const auto terminal = summary["terminal"];
  const auto final = terminal["checkpoints"][job];
  check(equal(final["sha256"], selected["checkpoint_sha256"]), "Selected checkpoint crosses the terminal ledger");
  Json committed;
  for (const auto &attempt : terminal["attempt_history"].items())
    if (attempt["job"].text() == job && attempt["outcome"].text() == "committed" &&
        equal(attempt["detail"], selected["checkpoint_sha256"])) {
      check(committed.null(), "Ambiguous terminal checkpoint");
      committed = attempt;
    }
  check(!committed.null(), "Missing committed attempt for " + job);
  const fs::path root = required_text(summary, "queue");
  const auto path = root / job / "checkpoint.json";
  check(fs::canonical(path) == path, "Checkpoint crosses its sealed job");
  const auto proof = pinned_json(path, required_text(selected, "checkpoint_sha256"));
  check(proof["schema"].text() == "unllm.acquisition-checkpoint/1" && proof["phase"].text() == job &&
            equal(proof["attempt"], committed["attempt"]) && equal(proof["config_sha256"], terminal["config_sha256"]),
        "Checkpoint does not describe the committed job");
  return proof;
}

Json category_check(const Catalog &catalog, const fs::path &tool, const fs::path &job) {
  fs::create_directory(job);
  auto result = regular({tool, catalog.package.root, required_text(catalog.reference, "sha256"), job / "readback"}, job, 120);
  const auto path = job / "readback/receipt.json";
  check(fs::is_regular_file(path), "Category checker returned no receipt: " + read_file(job / "stderr"));
  const auto receipt = Json::parse(read_file(path));
  check(equal(receipt["candidate_sha256"], catalog.reference["sha256"]), "Category receipt crossed catalog");
  result.set("readback_sha256", s(binding_admission::file_pin(path)));
  result.set("verified", receipt["passed"]);
  result.set("discovery", receipt["discovery"]["matches"]);
  return result;
}
} // namespace
} // namespace v5::bulk_acceptance

namespace v5::bulk_acceptance {
namespace {
void verify_detached(const Package &proof, const Json &raw, const Json &member,
                     const Json &candidate, const Json &selected) {
  const auto direct = proof.json("standalone.json"), emitted = proof.json("integration.json");
  const auto tested = proof.json("tested-programs.json");
  check(equal(emitted["row"], raw) && equal(emitted["header_sha256"], member["header_sha256"]) &&
            direct["candidate_executed"].flag() && direct["exit"].integer(-1) == 0 &&
            emitted["ordinary_complete"].integer(-1) == 1 && emitted["exact_removal_complete"].integer(-1) == 0 &&
            is_pin(direct["program_sha256"].text()) && is_pin(emitted["program_sha256"].text()) &&
            equal(direct["program_sha256"], tested["programs_sha256"]["direct"]) &&
            equal(emitted["program_sha256"], tested["programs_sha256"]["ordinary"]) &&
            equal(selected["behavior_sha256"], direct["behavior_sha256"]) &&
            equal(candidate["adapter_sha256"], member["header_sha256"]) &&
            direct["cases"].is_array() && direct["cases"].size() > 0 && emitted["observations"].size() > 0,
        "Retained qualification does not prove this executable binding and its exact removal");
}

int terminal_inventory(const Json &policy, const Json &receipt, const std::string &return_pin,
                       const fs::path &output) {
  check(policy["schema"].text() == "unllm.terminal-consumer-policy/1", "Unsupported terminal consumer policy");
  check(receipt["schema"].text() == "unllm.bulk-qualification-return/1",
        "Expected an ordinary terminal return with a committed qualification ledger");
  bool trusted_parent = equal(receipt["parent"], policy["parent"]);
  for (const auto &allowed : policy["trusted_parents"].items())
    trusted_parent |= equal(receipt["parent"], allowed);
  check(trusted_parent, "Return parent differs from frozen policy");
  check(!fs::exists(output), "Terminal inventory requires a new output file");
  const Catalog parent(receipt["parent"]), stage(receipt["catalog"]);
  verify_catalog(parent.package, required_text(parent.reference, "sha256"));
  verify_catalog(stage.package, required_text(stage.reference, "sha256"));
  verify_return(receipt, parent, stage);

  const auto summary = receipt["summary"];
  Entries selected;
  std::set<std::string> jobs;
  for (const auto &row : summary["selected"].items()) {
    check(jobs.insert(required_text(row, "job")).second &&
              selected.emplace(required_text(row["result"]["candidate"], "operation"), row).second,
          "Repeated job effect in terminal selection");
  }
  check(selected.size() == receipt["members"].size(), "Terminal selection and catalog delta differ");
  Entries descriptors, boxed_descriptors;
  if (stage.package.manifest["files"].contains("standard-programs.json")) {
    for (const auto &row : stage.package.json("standard-programs.json")["bindings"].items())
      check(descriptors.emplace(required_text(row, "logical_id"), row).second, "Repeated typed descriptor");
  }
  const auto boxed_view = stage.package.manifest["interfaces"]["boxed_formulas"];
  if (!boxed_view.null()) {
    check(boxed_view["version"].text() == boxed_bindings_version &&
              boxed_view["records"].text() == "boxed-formulas.json", "Unexpected boxed terminal projection");
    const auto projection = stage.package.json("boxed-formulas.json");
    check(projection["schema"].text() == boxed_bindings_version && projection["bindings"].is_array() &&
              projection["bindings"].size() <= 2500, "Invalid boxed terminal projection");
    for (const auto &row : projection["bindings"].items())
      check(boxed_descriptors.emplace(required_text(row, "logical_id"), row).second, "Repeated boxed descriptor");
  }
  Json boxed_runtime;
  auto rows = Json::array();
  for (const auto &entry : receipt["members"].items()) {
    const auto binding = entry["binding"], key = binding["key"];
    const auto logical = required_text(binding, "logical_id"), effect = required_text(binding, "effect");
    check(is_pin(logical) && selected.contains(effect), "Exact addition has no terminal selection");
    const auto row = selected.at(effect);
    const auto manifest_path = required_text(entry, "manifest");
    check(entry["manifest_sha256"].text() == stage.package.pin(manifest_path), "Crossed qualification manifest");
    const Package proof{stage.package.root / fs::path(manifest_path).parent_path(), stage.package.json(manifest_path)};
    const auto scoped = proof.json("scope.json"), candidate = scoped["candidate"];
    check(equal(proof.manifest["catalog_sha256"], parent.reference["sha256"]) &&
              equal(scoped["batch"], stage.package.manifest["interfaces"]["bulk_qualification_successor"]["batch_sha256"]) &&
              equal(candidate, row["result"]["candidate"]) &&
              row["result"]["disposition"].text() == "ordinary-qualified", "Crossed terminal scope or original parent");
    const auto committed = checkpoint(summary, row);
    const auto verified = stage.qualified.select(stage.db.get(), stage.rows, binding_id(entry),
        required_text(key, "from"), required_text(key, "to"), {"postconditions"});
    check(equal(verified["record"], binding), "Qualified index crosses the terminal addition");
    verify_detached(proof, verified["raw"], binding, candidate, row["result"]);
    auto descriptor = descriptors.contains(logical) ? descriptors.at(logical) : Json{};
    Json boxed_evidence;
    const bool boxed = candidate["profile"]["id"].text() == boxed_profile;
    if (boxed || boxed_descriptors.contains(logical)) {
      check(boxed && descriptor.null() && boxed_descriptors.contains(logical),
            "Terminal boxed addition has an absent or crossed descriptor");
      descriptor = boxed_descriptors.at(logical);
      boxed_evidence = verify_boxed_terminal_scope(descriptor, candidate, binding);
      if (boxed_runtime.null()) boxed_runtime = boxed_runtime_pins(stage.package);
      check(equal(boxed_runtime[required_text(boxed_evidence, "module")], boxed_evidence["module_sha256"]),
            "Boxed terminal module is absent from the runtime closure");
    } else if (!descriptor.null()) {
      for (const auto *field : {"operation", "standard_sha256", "standard_anchor", "signature", "runtime", "effects"})
        check(equal(descriptor[field], candidate["standard_program"][field]), "Typed projection crosses the terminal scope");
      check(equal(descriptor["binding_sha256"], binding["binding_sha256"]) &&
                equal(descriptor["contract_sha256"], binding["contract_sha256"]), "Crossed typed descriptor binding");
    }
    auto inventory_row = object({{"job", row["job"]}, {"binding", binding}, {"descriptor", descriptor}, {"candidate", candidate},
        {"checkpoint_sha256", row["checkpoint_sha256"]}, {"qualification_manifest", entry["manifest_sha256"]},
        {"producer_tested", proof.json("tested-programs.json")}, {"producer_resources", committed["resources"]}});
    if (boxed) inventory_row.set("boxed_evidence", boxed_evidence);
    rows.push(inventory_row);
  }
  auto inventory = object({{"schema", s("unllm.terminal-consumer-inventory/1")}, {"parent", parent.reference},
      {"stage", stage.reference}, {"return_sha256", s(return_pin)}, {"members", rows},
      {"member_denominator", n(rows.size())}, {"producer_terminal_jobs", summary["jobs"]},
      {"parent_exact_rows", n(parent.exact.size())}, {"stage_exact_rows", n(stage.exact.size())}});
  if (!boxed_runtime.null()) inventory.set("boxed_runtime_files", boxed_runtime);
  store_json(output, inventory);
  return 0;
}

int projection_readback(const Json &policy, const Json &receipt, const std::string &pin, const fs::path &work) {
  namespace view = stage_projection;
  const auto begin = std::chrono::steady_clock::now();
  check(policy["schema"].text() == "unllm.stage-projection-policy/1" && fs::create_directory(work),
        "Expected pinned stage projection policy and fresh work directory");
  const auto predecessor = receipt["parent"];
  bool authorized = false;
  for (const auto &parent : policy["trusted_parents"].items()) authorized |= equal(parent, predecessor);
  check(authorized, "Stage predecessor outside projection policy");
  auto terminal_policy = object({{"schema",s("unllm.terminal-consumer-policy/1")},{"parent",predecessor}});
  const auto inventory_path = work / "inventory.json";
  terminal_inventory(terminal_policy,receipt,pin,inventory_path);
  const auto inventory = Json::parse(read_file(inventory_path, 64 * 1024 * 1024));
  const auto stage = open_catalog(inventory["stage"]), parent = open_catalog(predecessor);
  const auto reference = [&](const Json &ref) {
    const auto path = fs::path(required_text(ref,"path"));
    check(path.is_absolute() && binding_admission::file_pin(path)==required_text(ref,"sha256"),
          "Projection tool or input differs from its pin: " + path.string());
    return path;
  };
  const auto souffle = reference(policy["souffle"]), lookup = reference(policy["compatibility_lookup"]);
  const auto category = reference(policy["category_checker"]);
  const auto queries = Json::parse(read_file(reference(policy["queries"])));
  check(queries.is_array() && queries.size() > 0 && queries.size() <= 24, "Unsupported projection query batch");
  const auto published_facts = rerun_facts(stage,souffle,work/"exact-stage");
  (void)rerun_facts(parent,souffle,work/"exact-parent");
  auto cat = Json::object();
  for (const auto &[name,pkg] : std::map<std::string,Package>{{"stage",stage},{"parent",parent}}) {
    const auto dir = work/name;
    fs::create_directory(dir);
    const auto manifest_pin = name == "stage" ? inventory["stage"]["sha256"].text() : predecessor["sha256"].text();
    const auto check_dir = dir/"categories";
    cat.set(name,regular({category,pkg.root,manifest_pin,check_dir},dir,120));
    const auto compatibility = dir/"compatibility";
    fs::create_directory(compatibility);
    regular({lookup,pkg.root,manifest_pin,"in:application/json","out:application/json","postconditions"},compatibility,30);
  }
  auto projection_queries = [&](const Package &pkg, const fs::path &dir) {
    PinnedDatabase db(pkg.root / "contracts.sqlite",pkg.pin("contracts.sqlite"));
    view::Lexical lexical(pkg,dir/"tantivy");
    const auto input = dir/"query-facts", output = dir/"query-deduction";
    fs::create_directory(input);
    fs::create_directory(output);
    for (const auto *name : {"Binding","Ports","Qualification","NamedEffect"}) {
      const auto rel = "binding-facts/" + std::string(name) + ".facts";
      fs::copy_file(package_file(pkg,rel),input/(std::string(name)+".facts"));
    }
    auto requests = read_file(package_file(pkg,"binding-facts/EffectRequest.facts"));
    for (const auto &query : queries.items()) {
      const auto value = required_text(query,"query");
      check(value.size() <= 256 && value.find_first_of("\r\n\t")==value.npos, "Unsupported deduction query text");
      requests += value + "\tin:application/json\tout:application/json\n";
    }
    save(input/"EffectRequest.facts",requests);
    const auto result = regular({souffle,"-F",input,"-D",output,pkg.root/"binding-rules.dl"},output,60);
    check(result["exit"].integer(-1)==0,"Shipped deductive query failed");
    const auto facts = lines(read_file(output/"ResolvedEffect.csv"));
    auto outcomes = Json::array();
    for (const auto &query : queries.items()) {
      const auto value = required_text(query,"query");
      const auto role = required_text(query,"structured_role_contains");
      check(role.size() < 40 && role.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==role.npos,"Invalid structured role word");
      const auto roles = view::select(db.get(),
          "SELECT b.logical_id,b.binding_id,s.direction,s.role,s.role_status,s.contract_hash FROM binding b "
          "JOIN semantic_port s ON s.provider=b.component_id AND s.binding=b.binding_id "
          "WHERE b.inport='in:application/json' AND b.outport='out:application/json' AND lower(s.role) LIKE ?", {"%"+role+"%"});
      auto derived = Json::array();
      for (const auto &fact : facts) if (fact.starts_with(value+"\t")) derived.push(s(fact));
      outcomes.push(object({{"query",query},{"lexical",lexical.query(value)},
                            {"structured_role_hits",view::cells_json(roles)},{"deductive_exact_effect_hits",derived}}));
    }
    store_json(dir/"queries.json",outcomes);
  };
  projection_queries(stage,work/"stage");
  projection_queries(parent,work/"parent");
  const auto exact = exact_inventory(stage);
  const auto coverage = stage.json("coverage.json");
  const auto ports = view::semantic_ports(stage);
  const auto observed = policy["observed_sqlite"];
  PinnedDatabase db(observed.null() ? stage.root/"contracts.sqlite" : reference(observed),
      observed.null() ? stage.pin("contracts.sqlite") : required_text(observed,"sha256"));
  view::Lexical lexical(stage,work/"member-tantivy");
  auto ledger = Json::array();
  std::size_t passed{}, claim_recall{};
  for (const auto &item : inventory["members"].items()) {
    const auto id = required_text(item["binding"],"logical_id");
    Json result;
    try {
      result = view::audit_member(stage,exact.at(id),item,db.get(),lexical,coverage,ports,published_facts);
    } catch (const std::exception &e) {
      result = object({{"logical_id",s(id)},{"job",item["job"]},{"binding",item["binding"]},{"family",item["candidate"]["family"]},
          {"diagnostic",s(e.what())},{"contract_round_trip",b(false)}});
    }
    passed += result["contract_round_trip"].flag();
    claim_recall += result["own_claim_query_rank_top64"].integer() > 0;
    ledger.push(result);
  }
  store_json(work/"member-ledger.json",ledger);
  auto producer = Json::array();
  for (const auto &row : inventory["producer_terminal_jobs"].items())
    producer.push(object({{"name",row["name"]},{"source",row["source"]},{"status",row["state"]},
        {"attempts",row["attempts"]},{"disposition",row["qualification"]["disposition"]},
        {"reason",row["qualification"]["reason"]},{"qualification_sha256",row["receipt_sha256"]}}));
  store_json(work/"producer-dispositions.json",producer);
  const auto wall = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-begin).count();
  store_json(work/"receipt.json",object({{"schema",s("unllm.stage-projection-readback/1")},{"parent",predecessor},
      {"stage",inventory["stage"]},{"terminal_sha256",s(pin)},{"member_denominator",inventory["member_denominator"]},
      {"inherited_exact_rows",inventory["parent_exact_rows"]},{"producer_job_denominator",n(producer.size())},
      {"round_trip_verified",n(passed)},{"own_claim_recalled_top64",n(claim_recall)},{"category_check",cat},
      {"manual_member_selections",n(0)},{"new_execution_count",n(0)},{"candidate_qualifications",n(0)},
      {"new_independent_growth",n(0)},{"model_calls",n(0)},{"wall_ms",Json::number(wall)},
      {"observed_sqlite_override",observed}}));
  return passed==ledger.size() && cat["parent"]["exit"].integer(-1)==0 && cat["stage"]["exit"].integer(-1)==0 ? 0 : 3;
}

Json check_member(const Catalog &parent, const Catalog &stage, const Json &entry,
                  const Json &receipt, const Json &policy, const Json &frozen,
                  const Json &stdlib, const Json &boxed_discovery, const Json &novelty, const StandardProgramEvidence *standard,
                  const Entries &measured, const Args &tools,
                  const Discovery &discovery, const std::set<std::string> &logic,
                  const PriorCoverage &prior, const fs::path &root) {
  const auto member = entry["binding"], key = member["key"];
  const auto logical = required_text(member, "logical_id"), id = binding_id(entry);
  const auto effect = required_text(member, "effect"), component = required_text(key, "component_id");
  const auto started = std::chrono::steady_clock::now();
  auto result = object({{"binding", member}, {"disposition", s("held")}, {"stage", s("proof_join")},
                        {"fresh_credit", b(false)}});
  fs::create_directory(root);
  Json checked_contract, checked_candidate;
  std::optional<Package> checked_proof;
  try {
    const auto prefix = fs::path(required_text(entry, "manifest")).parent_path();
    Package proof{stage.package.root / prefix, stage.package.json(required_text(entry, "manifest"))};
    check(equal(proof.manifest["catalog_sha256"], parent.reference["sha256"]), "Qualification proof crosses its original parent");
    const auto source = proof.json("scope.json"), candidate = source["candidate"];
    result.set("family", candidate["family"]);
    result.set("profile", candidate["profile"]["id"]);
    result.set("group", candidate["profile"]["meaning"]);
    const auto boxed = candidate["profile"]["id"].text() == boxed_profile;
    const auto json_part = candidate["profile"]["id"].text() == json_part_profile;
    const auto standard_part = candidate["profile"]["id"].text() == "standard-program-file/1";
    if (standard_part) result.set("group", candidate["standard_program"]["operation"]);
    if (boxed) {
      result.set("boxed_shape", s("logical_or_other"));
      result.set("group", s("openformula." + required_text(candidate["boxed"], "operation")));
      result.set("boxed_shape", s(boxed_formula_shape(candidate["boxed"]["signature"])));
    }
    const auto terminal = measured.find(effect);
    check(terminal != measured.end() && equal(terminal->second["result"]["candidate"], candidate) &&
              terminal->second["result"]["disposition"].text() == "ordinary-qualified" &&
              is_pin(terminal->second["checkpoint_sha256"].text()) &&
              equal(source["batch"], stage.package.manifest["interfaces"]["bulk_qualification_successor"]["batch_sha256"]),
          "Detached candidate did not join a measured terminal result");
    const auto job = required_text(terminal->second, "job");
    const auto terminal_proof = checkpoint(receipt["summary"], terminal->second);
    result.set("producer_job", s(job));
    result.set("terminal_checkpoint", terminal->second["checkpoint_sha256"]);
    result.set("producer_resources", terminal_proof["resources"]);
    if (!frozen.null())
      check(equal(frozen["candidates"][job], candidate), "Terminal candidate differs from the approved preflight");
    const auto contract = stage.package.json(required_text(entry, "contract"));
    if (standard_part) {
      const auto precondition = contract["claims"]["preconditions"]["status"].text();
      check(contract["claims"]["effects"]["status"].text() == "observed" &&
                (precondition == "declared" || precondition == "observed") &&
                contract["claims"]["postconditions"]["status"].text() == "observed",
            "Standard qualification lacks scoped effect, input-domain or output evidence");
    }
    std::set<std::string> properties;
    auto assessment = Json::object();
    for (const auto &[name, claim] : contract["claims"].members()) {
      const auto status = required_text(claim, "status");
      check(!claim["detail"].text().empty(), "Enrichment claim lacks its scope or reason: " + name);
      assessment.set(name, s(status));
      if (status == "observed") properties.insert(name);
    }
    check(contract["fingerprint"].is_object() && contract["property_signature"].is_array() &&
              contract["facets"].is_object() && assessment.size() > 0, "Missing enrichment assessment");
    for (const auto &property : contract["property_signature"].items())
      check(properties.contains(property.text()), "Property signature overstates observed evidence");
    result.set("claims", assessment);
    const auto from = required_text(key, "from"), to = required_text(key, "to");
    const auto checked = stage.qualified.select(stage.db.get(), stage.rows, id, from, to, properties);
    check(!checked.null() && equal(checked["record"], member), "Exact qualified SQLite lookup did not select this row");
    const auto raw = checked["raw"];
    verify_detached(proof, raw, member, candidate, terminal->second["result"]);
    checked_contract = contract;
    checked_candidate = candidate;
    checked_proof = proof;
    result.set("qualification_proof", entry["manifest_sha256"]);
    const auto fact = effect + "\t" + from + "\t" + to + "\t" + logical + "\t" +
                      required_text(member, "binding_sha256") + "\t" + required_text(member, "contract_sha256");
    result.set("stage", s("discovery"));
    check(logic.contains(fact), "Qualified effect is absent from the clean Souffle derivation");
    auto hits = discovery.recall(member, required_text(contract, "description"));
    result.set("semantic_search", hits);
    check(hits["exact_rank"].integer() > 0, "Semantic description did not retrieve the exact lexical binding");
    result.set("stage", s("independent_reference"));
    const auto program_source = !boxed && candidate["profile"]["method"].text() == "program_source";
    check(program_source || boxed || standard_part || candidate["profile"]["id"].text() == "stdlib-conformance-batch",
          "No independent replay adapter for " + candidate["profile"]["id"].text("the unregistered execution profile"));
    check(!standard_part || (standard && !standard->development), "Missing the authenticated standard-program source and native kit");
    const auto reference = boxed ? boxed_reference(candidate, boxed_discovery, policy["boxed_source_discovery"]) :
        json_part ? json_part_reference(candidate, document(policy["corpus_plan"])) :
        standard_part ? standard_reference(candidate, *standard) :
        program_source ? source_reference(candidate, document(policy["corpus_plan"])) : stdlib_reference(candidate, stdlib, policy);
    result.set("reference", reference.identity);
    if (json_part || standard_part) result.set("group", s(reference.group));
    bool novelty_held = false;
    if ((boxed || json_part || standard_part) && !frozen.null()) {
      const auto operation = boxed ? candidate["boxed"]["operation"] :
          standard_part ? s(reference.group) : reference.identity["operation"];
      const auto audit_key = boxed ? "openformula/" + required_text(candidate["boxed"], "discovery_candidate_id") :
          standard_part ? "standard/" + operation.text() + "/" + required_text(candidate["declaration"], "symbol") :
          "jq/" + operation.text();
      const auto reviewed = binding_admission::exact_row(novelty["incoming"], "record_id", audit_key);
      const auto evidence = reviewed["provenance"];
      const auto joined = boxed ? equal(evidence["reference"], policy["boxed_source_discovery"]) :
          standard_part ? equal(evidence["reference"], reference.identity["reference"]) &&
              equal(evidence["declaration_sha256"], reference.identity["declaration_sha256"]) &&
              equal(evidence["native_part"], reference.identity["native_part"]) && !evidence["development_only"].flag() :
          equal(evidence["reference"]["sha256"], reference.identity["oracle"]["sha256"]) &&
          equal(evidence["source_member_sha256"], reference.identity["source_member_sha256"]) &&
          reviewed["canonical_anchor"].text() == "jq/" + required_text(reference.identity, "source_member_sha256") +
                                              "/" + required_text(reference.identity, "callback");
      check(equal(reviewed["operation"], operation) && joined &&
                reviewed["origin"].text() == (boxed ? "incoming_openformula" :
                    standard_part ? "incoming_standard_program" : "incoming_json_parts"),
            "Semantic novelty audit disagrees with the exact source declaration");
      result.set("reference_novelty", object({{"record_id", reviewed["record_id"]},
          {"disposition", reviewed["disposition"]}, {"audit", policy["novelty_audit"]}}));
      const auto disposition = reviewed["disposition"].text();
      novelty_held = disposition != "discriminated_for_reported_peers" && disposition != "no_supported_overlap_evidenced";
    }
    if (boxed) {
      const auto goal = reference.identity["goal"];
      const auto staged = resolve_boxed_formula(stage.package.root, stage.reference["sha256"].text(), goal);
      const auto previous = resolve_boxed_formula(parent.package.root, parent.reference["sha256"].text(), goal);
      result.set("boxed_selection", object({{"staged", staged}, {"parent", previous}}));
      check(staged["status"].text() == "selected" && equal(staged["selected"]["qualified"], member) &&
                previous["status"].text() == "no_qualified_provider", "Boxed operation does not select a unique new exact binding");
      result.set("boxed_workflow", reference.identity["workflow"]);
    }
    if (standard_part) {
      const auto goal = reference.identity["goal"];
      const auto selected = resolve_standard_program(stage.package.root, stage.reference["sha256"].text(), goal);
      const auto before = resolve_standard_program(parent.package.root, parent.reference["sha256"].text(), goal);
      result.set("standard_selection", object({{"staged", selected}, {"parent", before}}));
      check(selected["status"].text() == "selected" && equal(selected["selected"]["qualified"], member) &&
                before["status"].text() == "no_qualified_provider", "Standard operation does not select the exact added binding");
    }
    result.set("route", s(reference.route));
    const auto symbol = required_text(candidate["declaration"], "symbol");
    const bool name_overlap = prior.names.contains(normalized(reference.group)) || prior.names.contains(normalized(effect)) ||
                              prior.names.contains(normalized(symbol));
    result.set("prior_name_overlap", b(name_overlap));
    const auto spec = proof.json("goal.json");
    check(spec["roles"].is_array() && spec["roles"].size() == 1 &&
              spec["input_type"].text() == candidate["profile"]["from"].text() &&
              spec["roles"].at(0)["requirement"]["outcome"].text() == effect &&
              spec["roles"].at(0)["output_type"].text() == "application/json", "Sealed specification targets a different operation");
    result.set("stage", s("ordinary_planner"));
    const auto emitted = plan(stage, tools, root / "stage", spec, effect);
    const auto without = plan(stage, tools, root / "removed", spec, effect, logical);
    const auto previous = plan(parent, tools, root / "parent", spec, effect);
    result.set("selection", object({{"staged_complete", n(emitted.size())}, {"removed_complete", n(without.size())},
                                     {"parent_complete", n(previous.size())}}));
    check(emitted.size() == 1 && without.size() == 0 && previous.size() == 0,
          "Missing, aliased, or predecessor-present ordinary result");
    const auto chosen = emitted.at(0), steps = chosen["plan"]["steps"];
    check(steps.is_array() && steps.size() == 1 && steps.at(0)["provider"].text() == id &&
              chosen["bricks"].size() == 1 && chosen["bricks"].at(0).text() == component,
          "Ordinary emitter selected a different binding");
    result.set("stage", s("materialization"));
    const auto callable = required_text(raw, "call"), header = required_text(raw, "header");
    check(std::regex_match(callable, std::regex("([A-Za-z_][A-Za-z0-9_]*::)*[A-Za-z_][A-Za-z0-9_]*")) &&
              std::regex_match(header, std::regex("[A-Za-z0-9_.-]+[.]h(pp)?")), "Unsupported standalone adapter declaration");
    const auto bundle = stage.package.root / "bundle";
    if (program_source && !json_part && !standard_part) {
      const auto source_path = package_file(stage.package, "bundle/" + required_text(contract["source"], "header"));
      const auto bytes = read_file(source_path);
      check(bytes.find(required_text(candidate["materialized"], "text")) != bytes.npos &&
                bytes.find("&::" + required_text(candidate["declaration"], "symbol")) != bytes.npos,
            "Selected implementation does not embed the frozen source and invocation");
    }
    const auto program_dir = root / (standard_part ? "standard-build" : "stage"), standalone_dir = root / "standalone";
    const auto direct_source = "#include \"" + header + "\"\nint main(int n,char**v){if(n!=3)return 2;"
                               "try{" + callable + "(v[1],v[2]);}catch(...){return 1;}}\n";
    if (!standard_part) {
      fs::create_directory(standalone_dir);
      compile(bundle, standalone_dir, object({{"source", s("// standalone\n")}, {"bricks", chosen["bricks"]}}), direct_source, {});
    }
    if (standard_part) {
      check(build_standard_program(stage.package.root, stage.reference["sha256"].text(), reference.identity["goal"],
          program_dir, fs::path(tools.front()).parent_path(), false) == 0, "Ordinary standard build refused");
    } else if (boxed)
      compile(bundle, program_dir, chosen, boxed_formula_driver(reference.identity["goal"]["signature"]),
              {"Qt6Core"}, {"-DUNLLM_REQUIRE_DISTINCT_IO"});
    else
      compile(bundle, program_dir, chosen);
    const auto direct = standalone_dir / "program", generated = program_dir / "program";
    result.set("programs", object({{"standalone_sha256", standard_part ? proof.json("standalone.json")["program_sha256"] :
                                                                         s(binding_admission::file_pin(direct))},
      {"emitted_sha256", s(binding_admission::file_pin(generated))}, {"goal_sha256", s(proof.pin("goal.json"))}, {"spec_sha256", s(proof.pin("spec.json"))},
      {"emission_sha256", s(binding_admission::file_pin(program_dir / "emission.json"))}}));
    store_json(root / "reference-cases.json", reference.cases);
    result.set("stage", s("behavior"));
    const auto integration = boxed ? document(policy["boxed_integration"]) : Json{};
    const auto runtime = standard_part ? Args{} : json_part ? json_part_runtime(stage.package, candidate) :
        boxed_formula_runtime(stage.package.root, stage.reference["sha256"].text(), integration);
    const auto tolerance = boxed_formula_tolerance(integration);
    const auto direct_results = standard_part ? Json{} : observations(direct, standalone_dir, reference.cases, runtime, tolerance);
    const auto generated_results = observations(generated, program_dir, reference.cases, runtime, tolerance, standard_part);
    if (standard_part) {
      result.set("standalone_source", s("authenticated_producer_qualification"));
      result.set("verified_runtime_link", Json::parse(read_file(program_dir / "runtime-link.json")));
    } else {
      result.set("standalone", direct_results);
    }
    result.set("emitted", generated_results);
    check((standard_part || all_match(direct_results)) && all_match(generated_results), "Independent behavior differs");
    const auto observed = signature(generated_results, "actual");
    const auto comparison = compare_behavior(observed, prior.behavior);
    result.set("behavior_comparison", comparison);
    result.set("successful_behavior", observed);
    const bool behavioral_overlap = comparison["observational_aliases"].size() > 0;
    result.set("stage", s("complete"));
    if (program_source || boxed || standard_part) {
      const auto domain = boxed ? reference.identity["goal"]["signature"] : reference.identity["input_domain"];
      if (novelty_held) {
        result.set("disposition", s("held_semantic_overlap"));
      } else if (domain.null()) {
        result.set("disposition", s("verified_grid_only"));
      } else if (name_overlap || behavioral_overlap) {
        result.set("disposition", s("excluded_existing_or_prepared"));
      } else {
        result.set("disposition", s("verified_source_domain"));
        result.set("fresh_credit", b(!frozen.null()));
      }
    } else {
      result.set("disposition", s("historical_pass"));
    }
  } catch (const std::exception &error) {
    result.set("reason", s(error.what()));
  }
  if (checked_proof) result.set("v5_audit", section_review(checked_contract, checked_candidate, *checked_proof, result));
  result.set("elapsed_ms", n(std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - started).count()));
  store_json(root / "receipt.json", result);
  if (result["stage"].text() == "complete" && !result.contains("reason")) {
    fs::remove(root / "standalone/program");
    fs::remove(root / "stage/program");
    if (result.contains("verified_runtime_link")) fs::remove(root / "standard-build/program");
  }
  return result;
}
Json campaign_enrollment(const Json &policy, const Json &receipt) {
  const auto request = document(policy["request"]), discovery = document(policy["discovery"]);
  const auto prep = document(policy["preparation"]);
  const auto request_schema = request["schema"].text();
  const auto resolved = request_schema == "unllm.program-mining-request/1"
      ? document(policy["resolved_campaign"]) : request;
  check(request_schema == "unllm.source-campaign/1" ||
            (request_schema == "unllm.program-mining-request/1" &&
             equal(request["source_policy"], resolved["discovery"]["policy"]) &&
             equal(request["cache_root"], resolved["discovery"]["cache_root"]) &&
             equal(document(request["qualification_policy"]), resolved["qualification"])),
        "Resolved source campaign differs from the request");
  check(resolved["schema"].text() == "unllm.source-campaign/1" &&
            discovery["schema"].text() == "unllm.program-source-followthrough/1" &&
            prep["schema"].text() == "unllm.source-campaign-preparation/1" &&
            equal(prep["campaign_sha256"], policy["request"]["sha256"]) &&
            equal(request["production_activation"], b(false)) &&
            equal(resolved["production_activation"], b(false)) &&
            equal(discovery["target_executions"], n(0)) && equal(discovery["qualified"], n(0)) &&
            equal(prep["candidate_attempts"], n(0)) && equal(prep["production_activation"], b(false)) &&
            equal(discovery["plan"], resolved["discovery"]["policy"]) &&
            equal(prep["registry_policy"], discovery["plan"]) &&
            equal(prep["source_fragment"], discovery["mine_corpus_sources"]),
        "Discovery crosses the frozen campaign or its preparation");
  const auto base = resolved["qualification"];
  const auto run = receipt["summary"]["process_environment"];
  check(is_pin(prep["derived_plan"]["sha256"].text()) &&
            equal(receipt["summary"]["approval"], prep["derived_plan"]["sha256"]) &&
            equal(run["proposal_sha256"], prep["derived_plan"]["sha256"]) &&
            equal(base["qualification_baseline"], receipt["parent"]),
        "Terminal return crosses the campaign's derived plan or parent");
  (void)absolute_file(discovery["selection"]);
  (void)document(prep["source_fragment"]);
  const auto plan = document(prep["derived_plan"]);
  check(base.is_object() && !base.contains("sources") && plan["sources"].is_array() &&
            plan.size() == base.size() + 1,
        "Campaign qualification must derive its source roster");
  for (const auto &[key, value] : base.members())
    check(equal(value, plan[key]), "Derived campaign changes its frozen qualification " + key);
  const auto preflight = document(policy["enrollment"]), decision = document(policy["approval"]);
  const auto scope = decision["execution_scope"];
  const auto eligible_jobs = scope.is_object() ? scope["eligible_jobs"] : decision["eligible_jobs"];
  check(preflight["schema"].text() == "unllm.corpus-mining-preflight/1" &&
            equal(preflight["candidate_attempts"], n(0)) && equal(preflight["production_activation"], b(false)) &&
            equal(preflight["plan"], prep["derived_plan"]) && equal(preflight["parent"], receipt["parent"]) &&
            decision["decision"].text() == "approved" && decision["kind"].text() == "scored-corpus-batch" &&
            equal(decision["proposal"], prep["derived_plan"]) && equal(decision["parent"], receipt["parent"]) &&
            equal(decision["production_activation"], b(false)) &&
            equal(decision["preflight_sha256"], preflight["preflight_sha256"]) &&
            equal(decision["worker_sha256"], preflight["worker_sha256"]) &&
            equal(decision["limits"], plan["limits"]) &&
            equal(eligible_jobs, n(preflight["jobs"].size())) &&
            equal(run["decision_sha256"], policy["approval"]["sha256"]) &&
            equal(run["worker_sha256"], decision["worker_sha256"]) &&
            equal(run["parent_sha256"], receipt["parent"]["sha256"]),
        "Terminal return crosses the campaign's approved enrollment");
  const fs::path queue = required_text(receipt["summary"], "queue");
  check(queue.is_absolute() && fs::canonical(queue) == queue,
        "Terminal queue path differs from its sealed identity");
  const auto dispatch_path = queue.parent_path() / "preflight.json";
  const auto dispatch_pin = required_text(run, "preflight_sha256");
  check(fs::canonical(dispatch_path) == dispatch_path, "Dispatch preflight path is redirected");
  const auto dispatch = pinned_json(dispatch_path, dispatch_pin);
  const auto dispatch_decision = dispatch["decision"];
  const auto decision_path = required_text(dispatch_decision, "path");
  const auto campaign_decision =
      (fs::path(required_text(prep["derived_plan"], "path")).parent_path() / "launch-decision.txt").string();
  check((equal(dispatch_decision, policy["approval"]) || decision_path == campaign_decision) &&
            equal(dispatch_decision["sha256"], policy["approval"]["sha256"]) &&
            equal(document(dispatch_decision), decision),
        "Dispatch decision crosses the approved authority");
  check(dispatch["schema"].text() == "unllm.bulk-qualification-preflight/1" &&
            equal(dispatch["production_activation"], b(false)) &&
            equal(dispatch["parent"], preflight["parent"]) &&
            equal(dispatch["approval"], decision["proposal"]) &&
            equal(dispatch["limits"], decision["limits"]) &&
            equal(dispatch["candidates"], preflight["jobs"]),
        "Dispatch preflight changes the approved enrollment");
  std::set<std::string> terminal;
  for (const auto &row : receipt["summary"]["jobs"].items()) {
    const auto id = required_text(row, "name");
    check(preflight["jobs"].contains(id) && terminal.insert(id).second,
          "Terminal return contains an unrelated enrolled job");
  }
  check(terminal.size() == preflight["jobs"].size(), "Terminal return omits frozen enrolled jobs");
  if (scope.is_object()) {
    const auto approved = scope["job_ids"];
    std::set<std::string> expected;
    check(approved.is_array() && equal(decision["reservation"]["work"], s(queue.string())),
          "Terminal return crosses its approved reservation");
    for (const auto &id : approved.items())
      check(id.is_string() && expected.insert(id.text()).second, "Invalid or repeated approved job");
    check(terminal == expected, "Terminal jobs cross the approved execution scope");
  }
  return object({{"preflight", preflight}, {"plan", plan}, {"discovery", discovery},
                 {"discovery_sha256", policy["discovery"]["sha256"]},
                 {"dispatch_preflight", object({{"path", s(dispatch_path.string())}, {"sha256", s(dispatch_pin)}})}});
}

Json campaign_service(const Json &context, const Json &candidate, const Package &stage) {
  const auto family = required_text(candidate, "family");
  const auto archive = candidate["source"]["archive"];
  (void)absolute_file(archive);
  Json released, materialized;
  for (const auto &project : context["discovery"]["projects"].items()) {
    const auto source = project["source"];
    if (project["row"]["package"].text() != family && source["release"]["package"].text() != family) continue;
    if (!equal(source["archive"]["artifact"], archive)) continue;
    check(released.null() && equal(source["release"]["version"], candidate["source"]["version"]) &&
              equal(source["signer"], candidate["source"]["signer"]), "Discovered release crosses the enrolled source");
    released = source;
  }
  check(!released.null(), "Enrolled source is absent from the actual discovery receipt");
  const auto signature = run({"/usr/bin/gpgv", "--keyring", absolute_file(released["keyring"]), "--status-fd", "1",
      absolute_file(released["signature"]), absolute_file(released["binary"]["artifact"])});
  check(signature.find("[GNUPG:] VALIDSIG " + required_text(released, "signer") + " ") != signature.npos,
        "Discovered package signature differs");
  (void)absolute_file(released["recipe"]["artifact"]);
  for (const auto &entry : context["plan"]["sources"].items()) {
    if (entry["package"].text() != family) continue;
    const auto kind = entry["kind"].text();
    if (kind != "native_postgres_parts" && kind != "native_relational_census") continue;
    check(materialized.null(), "More than one materialization lane names the selected source");
    materialized = entry;
  }
  check(!materialized.null(), "No materialized relational service is joined to the discovered release");
  const auto source_census = document(materialized["manifest"]);
  const auto origin = materialized["kind"].text() == "native_postgres_parts"
      ? materialized["registry"] : source_census["discovery"];
  check(equal(origin["sha256"], context["discovery_sha256"]),
        "Materialization cites a different discovery receipt");
  const auto parts = document(materialized["materialization"]);
  check(equal(parts["census"], materialized["manifest"]), "Native service cites a different source census");
  const auto part_ref = candidate["materialization"]["files"]["part.so"];
  (void)absolute_file(part_ref);
  auto services = parts["parts"];
  auto source = parts["source"];
  if (materialized["kind"].text() == "native_relational_census") {
    Json project;
    for (const auto &item : parts["projects"].items()) {
      if (item["package"].text() != family) continue;
      check(project.null(), "Duplicate materialized relational project");
      project = item;
    }
    services = project["parts"];
    source = project["source"];
  }
  for (const auto *key : {"release", "archive", "binary", "signature", "recipe", "signer"})
    check(equal(source[key], released[key]), std::string("Materialized service crosses the discovered ") + key);
  Json linked;
  for (const auto &part : services.items()) {
    if (!equal(part["service"], part_ref)) continue;
    check(linked.null(), "Materialized native service identity is ambiguous");
    linked = part;
  }
  check(!linked.null(), "Enrolled native service was not materialized by this campaign");
  if (family == "postgresql")
    check(equal(linked["oid"], candidate["source_claim"]["origin"]["oid"]) &&
              equal(linked["prosrc"], candidate["declaration"]["symbol"]), "Materialized service crosses the signed OID");
  const auto runtime = candidate["standard_program"]["runtime"];
  const auto entry = required_text(runtime, "entry"), entry_pin = required_text(part_ref, "sha256");
  check(entry == "part.so" && equal(runtime["files"][entry], part_ref["sha256"]),
        "Enrolled runtime entry crosses the materialized service");
  const auto package_path = "bundle/runtime/standard-programs/" + entry_pin + "/" + entry;
  check(stage.pin(package_path) == entry_pin && binding_admission::file_pin(package_file(stage, package_path)) == entry_pin,
        "Published native service bytes differ");
  return object({{"discovered_source", released}, {"materialization", materialized["materialization"]},
                 {"service", part_ref}, {"part_id", linked["id"]}, {"stage_runtime_entry", s(package_path)},
                 {"source_witnesses", materialized["source_witnesses"]}, {"source_reference", materialized["source_reference"]}});
}

int single_brick(const Json &policy, const Json &receipt, const std::string &return_pin,
                 const fs::path &dir) {
  const auto mode = required_text(policy, "mode");
  const bool supplemental = mode == "campaign-goal";
  check(policy["schema"].text() == "unllm.single-brick-replay/1" &&
            (mode == "historical" || mode == "campaign" || supplemental),
        "Unsupported single-brick proof scope");
  const bool fresh = mode != "historical";
  const auto context = fresh ? campaign_enrollment(policy, receipt) : Json{};
  const auto goal = supplemental ? document(policy["goal"]) : Json{};
  if (supplemental)
    check(goal["version"].text() == "unllm.standard-program-goal/1" && goal.size() == 4 &&
              !goal["operation"].text().empty() && is_pin(goal["standard_sha256"].text()) &&
              goal["signature"].is_object(), "Invalid supplemental standard program goal");
  const auto previous = fresh ? Json{} : document(policy["frozen_draw"]);
  if (!fresh)
    check(equal(previous["return_sha256"], s(return_pin)) && equal(previous["parent"], receipt["parent"]) &&
              equal(previous["stage"], receipt["catalog"]), "Archived draw crosses the authenticated terminal return");
  const Catalog parent(receipt["parent"]), stage(receipt["catalog"]);
  const auto work = fs::weakly_canonical(dir).string() + "/";
  check(!work.starts_with(parent.package.root.string() + "/") &&
            !work.starts_with(stage.package.root.string() + "/"), "Replay output crosses a sealed catalog");
  verify_catalog(parent.package, required_text(parent.reference, "sha256"));
  verify_catalog(stage.package, required_text(stage.reference, "sha256"));
  verify_return(receipt, parent, stage);
  const auto selected = receipt["summary"]["selected"];
  const auto draw = fresh ? Json{} : previous["applications"]["sample"].at(0);
  const auto historical_effect = fresh ? std::string{} :
      required_text(stage.exact.at(required_text(draw, "binding"))["binding"], "effect");
  const auto rule = supplemental ? "frozen-standard-program-goal/1" :
      fresh ? "published-family-profile-application-hash/1" : "archived-frozen-application-ordinal-0/1";
  const auto rank = [](const Json &row) {
    const auto candidate = row["result"]["candidate"];
    return std::tuple{candidate["family"].text(), candidate["profile"]["id"].text(),
        sha256("unllm-autonomous-200/applications/1\n" + candidate["standard_program"]["operation"].text()),
        row["job"].text()};
  };
  Json one;
  for (const auto &row : selected.items()) {
    const auto candidate = row["result"]["candidate"];
    if (fresh) {
      if (candidate["profile"]["id"].text() != "standard-program-file/1") continue;
      if (supplemental) {
        const auto descriptor = candidate["standard_program"];
        if (!equal(descriptor["operation"], goal["operation"]) ||
            !equal(descriptor["standard_sha256"], goal["standard_sha256"]) ||
            !equal(descriptor["signature"], goal["signature"])) continue;
        check(one.null(), "More than one published candidate satisfies the frozen goal");
      }
      if (one.null() || rank(row) < rank(one)) one = row;
    } else {
      if (candidate["operation"].text() != historical_effect) continue;
      check(one.null(), "Archived draw identifies several candidate jobs");
      one = row;
    }
  }
  check(!one.null(), "Frozen draw or campaign selected no supported published member");
  const auto candidate = one["result"]["candidate"];
  const auto job = required_text(one, "job");
  const auto effect = required_text(candidate, "operation");
  Json member;
  for (const auto &row : receipt["members"].items()) {
    if (row["binding"]["effect"].text() != effect) continue;
    check(member.null(), "Selected job maps to more than one published binding");
    member = row;
  }
  const auto binding = member["binding"];
  const auto logical = required_text(binding, "logical_id");
  if (!fresh) check(equal(draw["binding"], binding["logical_id"]), "Historical draw crosses the selected binding");
  else check(equal(context["preflight"]["jobs"][job], candidate), "Selected job differs from campaign enrollment");
  const auto terminal = checkpoint(receipt["summary"], one);
  const auto prefix = fs::path(required_text(member, "manifest")).parent_path();
  const Package proof{stage.package.root / prefix, stage.package.json(required_text(member, "manifest"))};
  const auto scope = proof.json("scope.json");
  check(equal(scope["candidate"], candidate) && equal(scope["batch"], receipt["summary"]["approval"]) &&
            equal(proof.manifest["catalog_sha256"], parent.reference["sha256"]) &&
            one["result"]["disposition"].text() == "ordinary-qualified", "Selected scope crosses its terminal proof");
  const auto key = binding["key"];
  const auto verified = stage.qualified.select(stage.db.get(), stage.rows, binding_id(member),
      required_text(key, "from"), required_text(key, "to"), {"postconditions"});
  check(equal(verified["record"], binding), "Ordinary qualified readback crosses the selected row");
  verify_detached(proof, verified["raw"], binding, candidate, one["result"]);
  auto result = object({{"schema", s("unllm.single-brick-lineage/1")}, {"mode", s(mode)}, {"selection_rule", s(rule)},
      {"job", s(job)}, {"binding", binding}, {"proof_sha256", member["manifest_sha256"]},
      {"source_claim", candidate["source_claim"]}, {"parent", parent.reference}, {"catalog", stage.reference},
      {"terminal_checkpoint", one["checkpoint_sha256"]}, {"terminal_config_sha256", terminal["config_sha256"]},
      {"return_sha256", s(return_pin)}, {"manual_member_goal_oracle_inputs", n(0)}, {"production_activation", b(false)}});
  check(fs::create_directory(dir), "Single-brick replay requires a fresh output directory");
  if (fresh) {
    result.set("campaign_source", campaign_service(context, candidate, stage.package));
    if (supplemental) result.set("goal", policy["goal"]);
    for (const auto *key : {"request", "resolved_campaign", "discovery", "preparation", "approval"})
      if (policy.contains(key)) result.set(key, policy[key]);
    result.set("enrollment", policy["enrollment"]);
    result.set("dispatch_preflight", context["dispatch_preflight"]);
    result.set("status", s("campaign_lineage_verified"));
    store_json(dir / "enrolled.json", object({{"key", s(job)}, {"value", candidate}}));
  } else {
    const auto old_policy = document(policy["historical_policy"]);
    check(sha256("unllm-autonomous-200/applications/1\n" + required_text(draw, "group")) ==
              draw["ordering_sha256"].text(), "Historical draw order differs");
    const auto formula = old_policy["boxed_source_discovery"];
    (void)absolute_file(candidate["source"]["archive"]);
    const auto reference = boxed_reference(candidate, document(formula), formula);
    const auto archived = binding_admission::exact_row(previous["members"], "group", draw["group"].text());
    check(equal(archived["binding"], binding) && equal(archived["reference"]["goal"], reference.identity["goal"]) &&
              equal(archived["boxed_workflow"], reference.identity["workflow"]), "Archived scenario crosses the public oracle");
    result.set("reference", reference.identity);
    result.set("source", candidate["source"]);
    result.set("draw", draw);
    result.set("campaign_break", s("Prepared historical roster has no fresh registry-to-enrollment receipt"));
    const auto builder = absolute_file(policy["builder"]);
    const auto integration = document(old_policy["boxed_integration"]);
    const auto goal = reference.identity["goal"], scenario = reference.identity["workflow"];
    const auto a = run_boxed_workflow(goal, scenario, parent.reference, builder, dir / "parent", false, integration);
    const auto z = run_boxed_workflow(goal, scenario, stage.reference, builder, dir / "stage", false, integration, true);
    result.set("parent_build", a);
    result.set("stage_build", z);
    result.set("builder", policy["builder"]);
    bool passed = a["status"].text() == "no_qualified_provider" && z["status"].text() == "delivered" &&
        equal(z["selected"]["qualified"]["logical_id"], s(logical));
    if (passed) {
      const auto path = dir / "stage/build/emission.json";
      const auto providers = Json::parse(read_file(path))["providers"];
      passed = providers.size() == 1 && providers.at(0)["status"].text() == "complete" &&
          providers.at(0)["plan"]["steps"].size() == 1 &&
          equal(providers.at(0)["plan"]["steps"].at(0)["provider"], key["binding_id"]);
      result.set("emission_sha256", s(binding_admission::file_pin(path)));
    }
    result.set("status", s(passed ? "historical_delivery_verified" : "historical_delivery_held"));
    store_json(dir / "selection.json", result);
    return passed ? 0 : 3;
  }
  store_json(dir / "selection.json", result);
  return 0;
}
} // namespace
} // namespace v5::bulk_acceptance

int main(int argc, char **argv) {
  using namespace v5;
  using namespace v5::bulk_acceptance;
  auto report = object({{"schema", s("unllm.bulk-downstream-verdict/1")}, {"production_activation", b(false)},
                        {"fresh_accepted", n(0)}, {"publication", s("held")}});
  fs::path work;
  bool owns_work = false;
  try {
    check(::setenv("PATH", "/usr/bin", 1) == 0 && ::setenv("UNLLM_MODEL", "off", 1) == 0 &&
              ::setenv("UNLLM_NO_SERVER", "1", 1) == 0 && ::unsetenv("UNLLM_FILE_BUILD_RESOURCES") == 0,
          "Could not establish the offline acceptance environment");
    if (argc == 5 && std::string_view(argv[1]) == "standard-preflight")
      return standard_preflight(pinned_json(argv[2], argv[3]), argv[4]);
    if (argc == 7 && std::string_view(argv[1]) == "single-brick")
      return single_brick(pinned_json(argv[2], argv[3]), pinned_json(argv[4], argv[5]), argv[5], fs::absolute(argv[6]));
    if (argc == 7 && std::string_view(argv[1]) == "terminal-inventory")
      return terminal_inventory(pinned_json(argv[2], argv[3]), pinned_json(argv[4], argv[5]), argv[5], fs::absolute(argv[6]));
    if (argc == 7 && std::string_view(argv[1]) == "projection-readback")
      return projection_readback(pinned_json(argv[2], argv[3]), pinned_json(argv[4], argv[5]), argv[5], fs::absolute(argv[6]));
    if (argc == 5 && std::string_view(argv[1]) == "program-references") {
      const auto policy = pinned_json(argv[2], argv[3]);
      const fs::path output = argv[4];
      check(!fs::exists(output) && policy["mode"].text() == "fresh" &&
                policy["schema"].text() == "unllm.bulk-downstream-policy/1", "Expected a fresh reference report and policy");
      const auto plan = document(policy["corpus_plan"]), preflight = document(policy["preflight"]);
      const auto boxed = policy["boxed_source_discovery"].null() ? Json{} : document(policy["boxed_source_discovery"]);
      const auto standard = standard_source(plan);
      check(equal(preflight["parent"], policy["parent"]) &&
                equal(preflight["numeric_scope"]["program_sources"]["plan"], policy["corpus_plan"]),
            "Reference census crosses the frozen producer plan");
      auto rows = Json::array();
      for (const auto &[job, candidate] : preflight["candidates"].members()) {
        const auto profile = candidate["profile"]["id"].text();
        if (profile != boxed_profile && profile != json_part_profile && profile != "standard-program-file/1") continue;
        auto row = object({{"job", s(job)}, {"family", candidate["family"]}, {"profile", s(profile)},
                           {"operation", candidate["operation"]}});
        try {
          check(profile != "standard-program-file/1" || standard.has_value(), "Standard source is unavailable");
          const auto reference = profile == boxed_profile ? boxed_reference(candidate, boxed, policy["boxed_source_discovery"]) :
              profile == json_part_profile ? json_part_reference(candidate, plan) : standard_reference(candidate, *standard);
          std::size_t probes = 0;
          for (const auto &test : reference.cases.items()) probes += test["witnesses"].integer();
          row.set("reference", reference.identity);
          row.set("probes", n(probes));
          row.set("status", s("reference_verified"));
        } catch (const std::exception &error) {
          row.set("status", s("reference_unresolved"));
          row.set("diagnostic", s(error.what()));
        }
        rows.push(row);
      }
      store_json(output, object({{"schema", s("unllm.program-reference-readback/1")}, {"policy_sha256", s(argv[3])},
          {"rows", rows}, {"target_executions", n(0)}, {"qualification_credit", n(0)}}));
      return 0;
    }
    if (argc == 5 && std::string_view(argv[1]) == "boxed-app") {
      const auto job = pinned_json(argv[2], argv[3]);
      check(job["schema"].text() == "unllm.boxed-formula-workflow/1" && job["development"].is_boolean(),
            "Unsupported boxed formula workflow");
      const auto builder = absolute_file(job["builder"]);
      const auto goal = document(job["goal"]);
      const auto scenario = object({{"input", document(job["input"])}, {"output", document(job["expected"])}});
      const auto integration = job["integration"].null() ? Json{} : document(job["integration"]);
      const auto dir = fs::absolute(argv[4]);
      check(fs::create_directory(dir), "Boxed formula workflow requires a fresh directory");
      const bool development = job["development"].flag();
      const auto parent = run_boxed_workflow(goal, scenario, job["parent"], builder, dir / "parent", development, integration);
      const auto stage = run_boxed_workflow(goal, scenario, job["catalog"], builder, dir / "stage", development, integration);
      const auto passed = parent["status"].text() == "no_qualified_provider" && stage["status"].text() == "delivered";
      store_json(dir / "coverage.json", object({{"schema", s("unllm.boxed-formula-workflow-score/1")},
          {"input_sha256", s(argv[3])}, {"parent", parent}, {"stage", stage}, {"improved", b(passed)},
          {"development_only", b(development)}, {"fresh_credit", n(0)}}));
      return passed ? 0 : 3;
    }
    check(argc == 6, "Usage: v5-bulk-acceptance POLICY POLICY_SHA RETURN RETURN_SHA NEW_WORKDIR");
    const auto policy = pinned_json(argv[1], argv[2]);
    const auto receipt = pinned_json(argv[3], argv[4]);
    work = fs::absolute(argv[5]);
    check(fs::create_directory(work), "Acceptance requires a fresh work directory");
    owns_work = true;
    const auto mode = required_text(policy, "mode");
    const bool fresh = mode == "fresh";
    check(policy["schema"].text() == "unllm.bulk-downstream-policy/1" && (fresh || mode == "historical"),
          "Unsupported acceptance policy");
    report.set("mode", s(mode));
    report.set("policy_sha256", s(argv[2]));
    report.set("return_sha256", s(argv[4]));
    check(equal(receipt["parent"], policy["parent"]), "Return parent differs from frozen policy");
    const Catalog parent(receipt["parent"]), stage(receipt["catalog"]);
    report.set("parent", parent.reference);
    report.set("stage", stage.reference);
    report.set("parent_exact_rows", n(parent.exact.size()));
    report.set("stage_exact_rows", n(stage.exact.size()));
    verify_catalog(parent.package, required_text(parent.reference, "sha256"));
    verify_catalog(stage.package, required_text(stage.reference, "sha256"));
    verify_return(receipt, parent, stage);
    report.set("execution", receipt["summary"]["execution"]);
    report.set("producer_dispositions", receipt["summary"]["site_dispositions"]);
    const auto scope = receipt["summary"]["numeric_scope"]["program_sources"];
    report.set("program_source_census", scope);
    Json frozen;
    std::optional<StandardProgramEvidence> standard;
    std::string live_before;
    if (fresh) {
      const auto plan_doc = document(policy["corpus_plan"]);
      standard = standard_source(plan_doc);
      frozen = document(policy["preflight"]);
      (void)absolute_file(policy["launch_decision"]);
      (void)absolute_file(policy["miner_worker"]);
      const auto run = receipt["summary"]["process_environment"];
      const auto live = policy["live_manifest"];
      (void)absolute_file(live);
      live_before = required_text(live, "sha256");
      check(equal(scope["plan"], policy["corpus_plan"]) && equal(frozen["parent"], parent.reference) &&
                equal(frozen["numeric_scope"]["program_sources"], scope) &&
                equal(plan_doc["comparison_catalogs"], policy["comparison_catalogs"]) &&
                equal(plan_doc["reserved_evidence"], policy["reserved_evidence"]) &&
                equal(run["preflight_sha256"], policy["preflight"]["sha256"]) &&
                equal(run["decision_sha256"], policy["launch_decision"]["sha256"]) &&
                equal(run["worker_sha256"], policy["miner_worker"]["sha256"]) &&
                equal(run["parent_sha256"], parent.reference["sha256"]) &&
                plan_doc["acceptance"]["minimum_distinct"].integer() >= 200,
            "Fresh run crosses its frozen census, reservations, or minimum");
      report.set("fresh_freeze", object({{"plan", policy["corpus_plan"]}, {"preflight", policy["preflight"]},
                                        {"launch_decision", policy["launch_decision"]}, {"worker", policy["miner_worker"]},
                                        {"live_manifest_before", s(live_before)}}));
    }
    auto profiles = Json::object();
    for (const auto &ref : policy["stdlib_reference"].items())
      for (const auto &[key, profile] : document(ref)["profiles"].members()) {
        // The frozen transfer takes precedence over its historical reference.
        if (!profiles.contains(key)) profiles.set(key, profile);
      }
    const auto stdlib = object({{"profiles", profiles}});
    const auto boxed_discovery = policy["boxed_source_discovery"].null() ? Json{} : document(policy["boxed_source_discovery"]);
    const auto novelty = policy["novelty_audit"].null() ? Json{} : document(policy["novelty_audit"]);
    if ((!boxed_discovery.null() || !novelty.null() || standard) && fresh) {
      check(novelty["schema"].text() == "unllm.semantic-novelty-audit/1" &&
                novelty["rule"].text() == "typed-common-probes/1" &&
                equal(novelty["baseline"], parent.reference) && equal(novelty["reserved"], policy["reserved_evidence"]) &&
                equal(novelty["catalog_comparators"], policy["comparison_catalogs"]) &&
                equal(novelty["target_executions"], n(0)),
            "Program qualification needs the independent audit for this prior and reserved catalog scope");
      report.set("reference_novelty_audit", policy["novelty_audit"]);
      if (standard) {
        const auto sources = novelty["standard_sources"];
        check(sources.is_array() && sources.size() == 1 && equal(sources.at(0), standard->source) &&
                  equal(novelty["plan"], policy["corpus_plan"]) &&
                  equal(novelty["standard_development"], b(false)) &&
                  equal(novelty["additional_comparators"], policy["additional_comparators"]),
            "Standard novelty audit crosses its approved source or prior staged catalogs");
      }
    }
    const auto category = absolute_file(policy["tools"]["category"]);
    const auto souffle = absolute_file(policy["tools"]["souffle"]);
    const auto planner = absolute_file(policy["tools"]["planner"]);
    const auto worker = absolute_file(policy["tools"]["logic_worker"]);
    check(worker == planner.parent_path() / "unllm_logic_worker" && planner.filename() == "brick-provider-plan",
          "Pinned planner and logic worker must be siblings");
    check(fs::canonical(absolute_file(policy["tools"]["compiler"])) == fs::canonical("/usr/bin/c++") &&
              fs::canonical(absolute_file(policy["tools"]["pkg_config"])) == fs::canonical("/usr/bin/pkg-config"),
          "Compiler or package tool differs from ordinary build");
    const auto controls = policy["reference_controls"];
    auto checked_controls = Json::array();
    for (const auto &ref : controls.items()) {
      (void)document(ref);
      checked_controls.push(object({{"reference", ref}, {"qualification_credit", n(0)}}));
    }
    report.set("reference_controls", checked_controls);
    report.set("parent_categories", category_check(parent, category, work / "parent-categories"));
    report.set("stage_categories", category_check(stage, category, work / "stage-categories"));
    const auto logic = rerun_facts(stage.package, souffle, work / "clean-facts");
    const auto parent_logic = rerun_facts(parent.package, souffle, work / "parent-facts");
    report.set("binding_facts", object({{"parent_effect_facts", n(parent_logic.size())},
                                        {"stage_effect_facts", n(logic.size())}, {"clean_parity", b(true)}}));
    auto prior = prior_coverage(parent, policy);
    const Discovery discovery(stage.package);
    Entries measured;
    for (const auto &row : receipt["summary"]["selected"].items())
      check(measured.emplace(required_text(row["result"]["candidate"], "operation"), row).second,
            "Aliased measured effect");
    check(measured.size() == receipt["members"].size(), "Terminal cohort does not match retained members");
    auto rows = Json::array();
    std::vector<Json> sample;
    std::set<std::string> groups;
    std::size_t historical = 0, grid = 0, accepted = 0;
    const Args tools{planner, worker};
    for (const auto &entry : receipt["members"].items()) {
      const auto logical = required_text(entry["binding"], "logical_id");
      check(is_pin(logical), "Invalid logical binding identity");
      auto result = check_member(parent, stage, entry, receipt, policy, frozen, stdlib, boxed_discovery, novelty,
                                 standard ? &*standard : nullptr, measured, tools,
                                 discovery, logic, prior, work / logical);
      if (result["group"].is_string() && !groups.insert(normalized(result["group"].text())).second) {
        result.set("disposition", s("held"));
        result.set("reason", s("Alias of an earlier canonical operation"));
        result.set("fresh_credit", b(false));
        store_json(work / logical / "receipt.json", result);
      }
      historical += result["disposition"].text() == "historical_pass";
      grid += result["disposition"].text() == "verified_grid_only";
      accepted += result["fresh_credit"].flag();
      if (result["successful_behavior"].size() > 0)
        prior.behavior.emplace(logical, result["successful_behavior"]);
      sample.push_back(result);
      rows.push(result);
    }
    report.set("members", rows);
    report.set("member_denominator", n(rows.size()));
    report.set("family_denominators", family_denominators(rows, frozen, receipt["summary"]));
    report.set("group_denominator", n(groups.size()));
    report.set("historical_replays", n(historical));
    report.set("grid_only_replays", n(grid));
    report.set("applications", run_application_policy(policy, parent.reference, stage.reference, sample, work / "applications"));
    const bool categories = report["parent_categories"]["verified"].flag() && report["stage_categories"]["verified"].flag();
    const bool regressions = report["applications"]["protected_pass"].flag();
    report.set("verified_fresh_member_count", n(accepted));
    if (fresh) {
      (void)absolute_file(policy["live_manifest"]);
      report["fresh_freeze"].set("live_manifest_after", s(live_before));
    }
    const auto minimum = fresh ? document(policy["corpus_plan"])["acceptance"]["minimum_distinct"].integer() : 0;
    const bool passed = categories && regressions &&
        (fresh ? accepted == rows.size() && accepted >= static_cast<std::size_t>(minimum) : historical == rows.size());
    report.set("fresh_accepted", n(fresh && passed ? accepted : 0));
    report.set("verdict", s(!passed ? "held" : fresh ? "fresh_pass" : "historical_pass"));
    store_json(work / "coverage.json", report);
    return passed ? 0 : 3;
  } catch (const std::exception &error) {
    report.set("verdict", s("refused"));
    report.set("reason", s(error.what()));
    if (owns_work && !fs::exists(work / "coverage.json"))
      store_json(work / "coverage.json", report);
    std::cerr << error.what() << '\n';
    return 2;
  }
}

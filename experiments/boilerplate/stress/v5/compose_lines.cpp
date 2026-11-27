// H2: compile a fixed behavioral goal against an isolated, reviewed catalog.
#include "binding_qualification.h"
#include "composition_search.h"
#include "package_record.h"
#include "sequence_prerequisites.h"
#include "writer_routes.h"
#include <algorithm>
#include <charconv>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
using namespace v5;
namespace {
const fs::path sources =
    fs::path(UNLLM_SOURCE_DIR) / "experiments/boilerplate/stress/v5";
const std::string reviewed_bundle =
    "436db92629463daee559de2cbbc1c81519e12306d5bf01cc6d2883f3140e779c";

size_t bound(std::string_view value, size_t max) {
  size_t n = 0;
  auto [end, error] =
      std::from_chars(value.data(), value.data() + value.size(), n);
  check(error == std::errc{} && end == value.data() + value.size() && n &&
            n <= max,
        "Invalid positive search bound");
  return n;
}
Json eligible(const fs::path &bin, const fs::path &pkg, const std::string &pin,
              const Json &manifest, const std::string &exclude,
              const std::string &binding,
              const Json &order_review, OrderRules &rules,
              const Json &key_review, KeyRules &key_rules) {
  const auto contracts =
      pinned_json(pkg / "contracts.json",
                  required_text(manifest["files"], "contracts.json"));
  Args lookup{bin / "v5-contract-lookup", pkg, pin, "strings", "strings"};
  Json exact;
  if (!binding.empty()) {
    lookup.insert(lookup.end(), {"--binding", binding});
    constexpr auto name = "bundle/providers/contracts.json";
    const auto raw = pinned_json(pkg / name, required_text(manifest["files"], name));
    for (const auto &row : raw["providers"].items())
      if (row["id"].text() == binding && row["from"].text() == "strings" && row["to"].text() == "strings")
        exact = row;
  }
  lookup.insert(lookup.end(), {"postconditions", "invariants"});
  const auto retrieved = Json::parse(run(lookup));
  auto pool = Json::array();
  std::set<std::string> seen, returned, expected;
  for (const auto &c : contracts.items()) {
    const auto iface = c["interface"];
    if ((binding.empty() || (!exact.null() && c["provider_id"].text() == exact["brick"].text() &&
                             c["capability_id"].text() == exact["effect"].text())) &&
        c["qualification"]["level"].text() == "ordinary-emission-tested" &&
        iface["structural_input"].text() == "strings" &&
        iface["structural_output"].text() == "strings" &&
        c["claims"]["invariants"]["status"].text() == "observed" &&
        c["claims"]["postconditions"]["status"].text() == "observed")
      expected.insert(required_text(c, "capability_id"));
  }
  for (const auto &row : retrieved.items()) {
    returned.insert(required_text(row, "effect"));
    auto id = required_text(row, "id");
    check(binding.empty() || id == binding, "Exact lookup returned a different binding");
    if (id == exclude || !sequence_candidate(row) || !row["when"].null())
      continue;
    size_t joined = 0;
    bool stateless = false;
    for (const auto &c : contracts.items())
      if (c["provider_id"].text() == row["brick"].text() &&
          c["capability_id"].text() == row["effect"].text()) {
        ++joined;
        const auto iface = c["interface"];
        check(iface["structural_input"].text() == "strings" &&
                  iface["structural_output"].text() == "strings" &&
                  iface["callable"].text() == row["call"].text() &&
                  c["source"]["header"].text() ==
                      "headers/" + row["header"].text() &&
                  required_text(c["source"], "implementation_sha256") ==
                      required_text(manifest["files"],
                                    "bundle/headers/" + row["header"].text()) &&
                  c["qualification"]["level"].text() ==
                      "ordinary-emission-tested" &&
                  c["claims"]["invariants"]["status"].text() == "observed" &&
                  c["claims"]["postconditions"]["status"].text() == "observed",
              "Disagreement between canonical contract and projected binding");
        if (c["claims"]["state_protocol"]["status"].text() == "not-applicable")
          stateless = true;
        if (order_review.contains(id)) {
          const auto law = reviewed_order_law(
              order_review[id], row, record_hash(c),
              required_text(c["source"], "implementation_sha256"));
          rules.emplace(id, law);
          if (law != OrderLaw::unknown && key_review.contains(id)) {
            const auto kind = required_text(key_review, id);
            if (kind == "permutation")
              key_rules.emplace(id, KeyEffect::permutation);
            else if (kind == "stable-global")
              key_rules.emplace(id, KeyEffect::stable_global);
            else if (kind == "stable-runs")
              key_rules.emplace(id, KeyEffect::stable_runs);
            else
              throw Unsupported("Unknown reviewed distinct-record effect");
          }
        }
      }
    check(joined == 1, "Missing or ambiguous canonical binding");
    if (!stateless)
      continue;
    check(seen.insert(id).second, "Duplicate eligible binding");
    pool.push(row);
  }
  check(returned == expected,
        "Qualified candidate projection is incomplete or stale");
  return pool;
}

Json add_detached(Json &pool, const fs::path &corpus, const fs::path &pkg,
                  const Json &manifest, const std::string &parent_pin,
                  const Json &overlay, const std::string &excluded) {
  using namespace v5::binding_admission;
  const auto stages = overlay["stages"];
  check(overlay["schema"].text() == "unllm.detached-sequence-overlay/1" &&
            overlay["parent_sha256"].text() == parent_pin && stages.is_array() &&
            stages.size() > 0 && stages.size() <= shortlist_limit,
        "Invalid detached sequence overlay or parent pin");
  const auto active_pin = file_pin(corpus / "boilerplate/active/SHA256SUMS");
  const Package parent{pkg, manifest};
  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  std::map<std::string, std::string> regular;
  for (const auto &row : pool.items()) regular.emplace(required_text(row, "id"), digest(row));
  std::set<std::string> seen;
  auto audited = Json::array();
  for (const auto &ref : stages.items()) {
    const auto stage = open_package(corpus, ref);
    const auto payload = stage.json("payload.json");
    const auto qualified_id = required_text(payload, "qualified_logical_id");
    const auto entry = exact_row(payload["bindings"], "logical_id", qualified_id);
    const auto id = required_text(entry["key"], "binding_id");
    const auto row = exact_row(rows, "id", id);
    const auto record = qualified_transform(parent, stage, row, parent_pin, active_pin);
    const auto contract = stage.json("contract.json"), claims = contract["claims"];
    check(sequence_candidate(row) && row["when"].null() && contract["refinements"].null() &&
              claims["state_protocol"]["status"].text() == "not-applicable" &&
              claims["invariants"]["status"].text() == "observed" &&
              claims["postconditions"]["status"].text() == "observed" &&
              seen.insert(id).second, "Unsupported or duplicate detached sequence binding: " + id);
    const bool included = id != excluded;
    auto audit = object({{"binding", record}, {"stage_sha256", ref["sha256"]},
                         {"included", Json::boolean(included)}});
    const auto existing = regular.find(id);
    if (existing != regular.end()) {
      check(existing->second == record["binding_sha256"].text(),
            "Detached qualification differs from the regular binding: " + id);
      audit.set("already_qualified", Json::boolean(true));
    } else if (included) {
      pool.push(row);
    }
    audited.push(audit);
  }
  check(file_pin(corpus / "boilerplate/active/SHA256SUMS") == active_pin,
        "Active catalog changed during detached admission");
  return audited;
}

Args make_probe(const fs::path &bundle, const fs::path &dir, const Json &pool) {
  check(fs::create_directory(dir), "Existing probe directory");
  std::set<std::string> headers, owners;
  std::ostringstream functions;
  for (auto row : pool.items()) {
    headers.insert(required_text(row, "header"));
    owners.insert(required_text(row, "brick"));
    functions << "[](const Records &r)->Records{return "
              << required_text(row, "call") << "(r);},\n";
  }
  std::ostringstream header;
  for (const auto &h : headers)
    header << "#include \"" << h << "\"\n";
  auto bricks = Json::array();
  for (const auto &owner : owners)
    bricks.push(Json::string(owner));
  auto plan = Json::object();
  plan.set("source", Json::string(header.str()));
  plan.set("bricks", bricks);
  std::ostringstream driver;
  driver << "#include \"component.hpp\"\n#include \""
         << (fs::path(UNLLM_SOURCE_DIR) / "include/unllm/json.h").string()
         << "\"\n#include \"" << (sources / "composition_probe.h").string()
         << "\"\nint main(){return serve_operations({\n"
         << functions.str() << "});}\n";
  compile(bundle, dir, plan, driver.str());
  return {"bwrap",         "--unshare-all", "--die-with-parent",
          "--clearenv",    "--ro-bind",     "/usr",
          "/usr",          "--symlink",     "usr/lib",
          "/lib",          "--symlink",     "usr/lib",
          "/lib64",        "--dev",         "/dev",
          "--tmpfs",       "/tmp",          "--ro-bind",
          dir / "program", "/probe",        "--chdir",
          "/tmp",          "/probe"};
}
Json operations(const Json &path, const Json &pool, Json &selected) {
  auto ops = Json::array();
  std::set<std::string> included;
  check(path.is_array() && path.size() && path.size() <= 3,
        "Expected one to three bound operations");
  for (auto name : path.items()) {
    bool found = false;
    for (auto row : pool.items())
      if (row["id"].text() == name.text() && name.is_string()) {
        if (included.insert(name.text()).second)
          selected.push(row);
        auto op = Json::object();
        op.set("outcome", row["effect"]);
        op.set("parameters", Json::object());
        ops.push(op);
        found = true;
        break;
      }
    check(found, "Supplied operation unavailable");
  }
  auto goal = Json::object();
  goal.set("operations", ops);
  goal.set("uncovered", Json::array());
  return goal;
}
int build(const fs::path &bin, const fs::path &pkg, const fs::path &dir,
          const Json &pool, const Examples &examples,
          const SearchOptions &options, const Json &delivery,
          bool backward_writers, const OrderRules &rules,
          const KeyRules &key_rules, Json &report) {
  const auto emitted = dir / "physical";
  check(fs::create_directory(emitted), "Existing physical build");
  auto selected = Json::array();
  const auto path = report["selected"];
  const auto req = operations(path, pool, selected);
  if (examples.distinct) {
    KeyFacts facts;
    auto trace = Json::array();
    for (auto call : order_calls(path, rules)) {
      auto id = path.at(call.input);
      facts = after_keys(facts, call, key_effect(key_rules, id.text()));
      auto step = key_trace(facts);
      step.set("binding", id);
      trace.push(step);
    }
    report.set("distinct_trace", trace);
    if (!meets_distinct(facts, *examples.distinct)) {
      report.set("status", Json::string("distinct_requirement_unproven"));
      return 2;
    }
  }
  if (examples.required_order) {
    const auto calls = order_calls(path, rules);
    auto trace = Json::array();
    std::optional<OrderedValue> fact;
    for (const auto &call : calls) {
      fact = after_call(call, fact);
      auto step = Json::object();
      step.set("binding", path.at(call.input));
      step.set("input_value", Json::number(call.input));
      step.set("result_value", Json::number(call.output));
      step.set("known_order", fact ? order_json(fact->order) : Json());
      trace.push(step);
    }
    report.set("order_trace", trace);
    if (fact != OrderedValue{path.size(), *examples.required_order}) {
      report.set("status", Json::string("output_order_unproven"));
      return 2;
    }
  }
  const auto output =
      delivery.null() ? "text/plain" : required_text(delivery, "output_type");
  auto plan_for = [&](const fs::path &work, const std::string &writer) {
    return emit_requirements(pkg / "bundle", bin, work, "text/plain", output,
                             req, selected, options.exclude,
                             writer)["providers"]
        .at(0);
  };
  Json plan;
  if (!delivery.contains("preferred_writer")) {
    plan = plan_for(emitted, "");
  } else {
    const auto preferred = required_text(delivery, "preferred_writer");
    const auto budget = delivery["max_writer_attempts"].integer();
    auto catalog =
        Json::parse(read_file(pkg / "bundle/providers/contracts.json"));
    std::string last_output;
    if (backward_writers) {
      for (auto row : selected.items())
        if (row["id"].text() == path.at(path.size() - 1).text())
          last_output = required_text(row, "to");
      check(!last_output.empty(), "Missing final operation port");
    }
    plan = plan_writers(
        catalog["providers"], output, preferred, options.exclude,
        static_cast<size_t>(budget), report,
        [&](size_t index, const std::string &id) {
          auto work = emitted / ("writer-" + std::to_string(index));
          check(fs::create_directory(work), "Existing writer attempt");
          return plan_for(work, id);
        },
        last_output);
    if (plan.null())
      return 2;
  }
  if (plan["status"].text() != "complete") {
    report.set("status", Json::string("wiring_incomplete"));
    report.set("gaps", plan["typed_gaps"]);
    return 2;
  }
  std::vector<std::string> actual;
  std::set<std::string> binding_ids;
  for (auto row : selected.items())
    binding_ids.insert(row["id"].text());
  for (auto step : plan["plan"]["steps"].items()) {
    auto id = required_text(step, "provider");
    if (path.size() > 1 && id.starts_with("op_")) {
      const auto prefix = "op_" + std::to_string(actual.size()) + "_";
      check(id.starts_with(prefix), "Incorrect operation occurrence");
      id = id.substr(prefix.size());
    }
    if (binding_ids.contains(id))
      actual.push_back(id);
  }
  check(actual.size() == path.size(),
        "Physical planner changed operation count");
  for (size_t i = 0; i < actual.size(); ++i)
    check(actual[i] == path.at(i).text(),
          "Physical planner changed operation order");
  if (examples.refined()) {
    const auto steps = plan["plan"]["steps"];
    // Only these file adapters were reviewed for passing the ordered sequence
    // to the destination. An intervening conversion needs its own frame.
    bool wired = steps.size() == path.size() + 2 &&
                 steps.at(0)["provider"].text() == "read_lines" &&
                 steps.at(steps.size() - 1)["provider"].text() ==
                     (output == "text/plain" ? "write_lines" : "write_texts");
    for (size_t i = 1; wired && i <= path.size(); ++i)
      wired = steps.at(i)["from"].text() == "strings" &&
              steps.at(i)["to"].text() == "strings";
    if (!wired) {
      report.set("status", Json::string(examples.distinct
                                            ? "distinct_requirement_unproven"
                                            : "output_order_unproven"));
      return 2;
    }
  }
  compile(pkg / "bundle", emitted, plan);
  auto passes = Json::array();
  for (size_t i = 0; i < examples.outputs.size(); ++i) {
    auto cd = emitted / std::to_string(i);
    check(fs::create_directory(cd), "Existing execution directory");
    auto bytes =
        execute(emitted / "program", cd, encode(examples.inputs.at(i)));
    Json records;
    if (output == "text/plain")
      records = decode(bytes);
    else {
      try {
        check(bytes.find('\0') == std::string::npos, "NUL in JSON output");
        records = Json::parse(bytes);
      } catch (const std::exception &) {
        report.set("status", Json::string("invalid_output_encoding"));
        report.set("failed_example", Json::number(i));
        return 2;
      }
    }
    if (examples.distinct && !in_domain(records)) {
      report.set("status", Json::string("invalid_output_encoding"));
      report.set("failed_example", Json::number(i));
      return 2;
    }
    if (canonical(comparison_rows(records, examples.unordered())) !=
        canonical(
            comparison_rows(examples.outputs.at(i), examples.unordered()))) {
      report.set("status", Json::string("public_example_mismatch"));
      report.set("failed_example", Json::number(i));
      report.set("observed_output_sha256", Json::string(digest(records)));
      return 2;
    }
    passes.push(Json::string(digest(records)));
  }
  report.set("public_output_digests", passes);
  report.set("source_sha256",
             Json::string(sha256(read_file(emitted / "component.hpp"))));
  report.set("executable_sha256",
             Json::string(sha256(read_file(emitted / "program"))));
  return 0;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc >= 6,
        "Usage: v5-compose-lines search|physical PACKAGE MANIFEST_SHA GOAL "
        "NEW_DIR [--depth N] [--budget N] [--exclude ID] [--binding ID] [--pool FILE] [--plan "
        "FILE] [--delivery FILE] [--writer-search backward] [--order-search "
        "forward|backward] [--distinct-search "
        "forward|screened|deferred|prerequisites] "
        "[--reuse-mode "
        "reference|fingerprint|property|ledger|combined] "
        "[--evidence FILE --evidence-sha SHA256] "
        "[--detached FILE --detached-sha SHA256 --corpus MOUNT]");
  const std::string mode = argv[1], pin = argv[3];
  check(mode == "search" || mode == "physical", "Unknown planner arm");
  const fs::path pkg = fs::canonical(argv[2]), dir = fs::absolute(argv[5]),
                 bin = fs::canonical("/proc/self/exe").parent_path();
  SearchOptions options;
  bool explicit_budget = false;
  bool backward_writers = false;
  std::string order_search;
  std::string distinct_search;
  std::string supplied, shortlist, binding;
  std::string reuse, prior, prior_sha;
  std::string detached, detached_pin, corpus_mount;
  Json delivery;
  for (int i = 6; i < argc; i += 2) {
    check(i + 1 < argc, "Missing option value");
    const std::string key = argv[i], value = argv[i + 1];
    if (key == "--depth")
      options.depth = bound(value, 3);
    else if (key == "--budget") {
      options.budget = bound(value, sequence_budget_limit);
      explicit_budget = true;
    } else if (key == "--exclude")
      options.exclude = value;
    else if (key == "--binding" && mode == "search") {
      check(binding.empty() && !value.empty(), "Use one nonempty exact binding identity");
      binding = value;
    } else if (key == "--plan" && mode == "physical")
      supplied = value;
    else if (key == "--pool" && mode == "search")
      shortlist = value;
    else if (key == "--writer-search" && value == "backward")
      backward_writers = true;
    else if (key == "--order-search" && mode == "search" &&
             (value == "forward" || value == "backward"))
      order_search = value;
    else if (key == "--distinct-search" && mode == "search" &&
             (value == "forward" || value == "screened" ||
              value == "deferred" || value == "prerequisites"))
      distinct_search = value;
    else if (key == "--reuse-mode" && mode == "search")
      reuse = value;
    else if (key == "--evidence" && mode == "search")
      prior = value;
    else if (key == "--evidence-sha" && mode == "search")
      prior_sha = value;
    else if (key == "--detached" && mode == "search")
      detached = value;
    else if (key == "--detached-sha" && mode == "search")
      detached_pin = value;
    else if (key == "--corpus" && mode == "search")
      corpus_mount = value;
    else if (key == "--delivery") {
      delivery = Json::parse(read_file(value, 4096));
      fields_only(delivery,
                  {"output_type", "preferred_writer", "max_writer_attempts"});
      const auto output = required_text(delivery, "output_type");
      check(output == "application/json" || output == "text/plain",
            "Unsupported output format");
      check(delivery.contains("preferred_writer") ==
                delivery.contains("max_writer_attempts"),
            "Ranked delivery requires a writer and an attempt budget");
      if (delivery.contains("preferred_writer")) {
        required_text(delivery, "preferred_writer");
        auto budget = delivery["max_writer_attempts"];
        check(budget.is_integer() && budget.integer() > 0 &&
                  budget.integer() <= 64,
              "Invalid writer attempt budget");
      }
    } else
      throw Unsupported("Unknown option for " + mode);
  }
  check(mode != "physical" || !supplied.empty(),
        "Physical handoff requires --plan");
  check(!backward_writers || delivery.contains("preferred_writer"),
        "Backward writer search needs ranked delivery");
  check(prior.empty() == prior_sha.empty() &&
            (prior.empty() || (!reuse.empty() && reuse != "reference")),
        "Evidence reuse needs a snapshot, matching digest and an enabled arm");
  check(detached.empty() == detached_pin.empty() && detached.empty() == corpus_mount.empty(),
        "Detached sequence admission needs an overlay, digest and corpus mount");
  check(binding.empty() || (shortlist.empty() && detached.empty() && distinct_search != "prerequisites"),
        "Exact binding search cannot be combined with a wider candidate source");
  check(fs::create_directory(dir), "Use a fresh build directory");
  const auto goal = Json::parse(read_file(argv[4], 1024 * 1024));
  auto report = Json::object();
  report.set("goal_sha256", Json::string(digest(goal)));
  report.set("catalog", Json::string(pin));
  report.set("arm", Json::string(mode));
  if (!binding.empty()) report.set("exact_binding", Json::string(binding));
  if (backward_writers)
    report.set("writer_search", Json::string("backward"));
  if (!delivery.null()) {
    report.set("delivery", delivery);
    report.set("delivery_sha256", Json::string(digest(delivery)));
  }
  save(dir / "goal.json", canonical(goal));
  Examples examples;
  try {
    examples = read_examples(goal);
  } catch (const Unsupported &e) {
    report.set("status", Json::string("unsupported_goal"));
    report.set("reason", Json::string(e.what()));
    save(dir / "decision.json", canonical(report));
    return 2;
  }
  const auto manifest = pinned_json(pkg / "manifest.json", pin);
  check(required_text(manifest, "bundle_sha256") == reviewed_bundle,
        "Unreviewed implementation bundle");
  verify_bundle_files(pkg / "bundle", reviewed_bundle);
  check(order_search.empty() || examples.required_order,
        "Order search requires a goal with an output order");
  check(distinct_search.empty() || examples.distinct,
        "Distinct search requires a distinct-record goal");
  Json order_review, key_review;
  OrderRules rules;
  KeyRules key_rules;
  if (examples.refined()) {
    auto bytes = read_file(sources / "sequence_order_review.json");
    order_review = Json::parse(bytes);
    report.set("order_review_sha256", Json::string(sha256(bytes)));
    if (examples.required_order)
      report.set("order_search",
                 Json::string(order_search.empty() ? "forward" : order_search));
    if (examples.distinct) {
      const auto source = read_file(sources / "sequence_distinct_review.json");
      const auto review = Json::parse(source);
      check(review["order_review_sha256"].text() == sha256(bytes) &&
                review["effects"].is_object(),
            "Distinct effects and reviewed provider identities disagree");
      key_review = review["effects"];
      report.set("distinct_review_sha256", Json::string(sha256(source)));
      report.set(
          "distinct_search",
          Json::string(distinct_search.empty() ? "forward" : distinct_search));
    }
  }
  auto pool = eligible(bin, pkg, pin, manifest, options.exclude, binding, order_review,
                       rules, key_review, key_rules);
  if (!detached.empty()) {
    const auto overlay = pinned_json(detached, detached_pin);
    report.set("detached_overlay_sha256", Json::string(detached_pin));
    report.set("detached_admission", add_detached(pool, fs::canonical(corpus_mount) / "unllm",
                                                 pkg, manifest, pin, overlay, options.exclude));
  }
  const auto qualified = pool;
  if (!shortlist.empty()) {
    auto ids = Json::parse(read_file(shortlist, 32768));
    check(ids.is_array() && ids.size() <= shortlist_limit,
          "Invalid retrieval shortlist");
    std::set<std::string> allowed;
    for (auto id : ids.items())
      check(id.is_string() && allowed.insert(id.text()).second,
            "Invalid or duplicate shortlist entry");
    auto retained = Json::array();
    for (auto row : pool.items())
      if (allowed.erase(row["id"].text()))
        retained.push(row);
    check(allowed.empty(), "Shortlist includes an unqualified binding");
    pool = retained;
    report.set("retrieval_pool_sha256", Json::string(digest(ids)));
  }
  if (!explicit_budget && mode == "search")
    options.budget = default_sequence_budget(
        distinct_search == "prerequisites" ? qualified.size() : pool.size(),
        options.depth);
  std::optional<PrerequisitePaths> prerequisites;
  if (distinct_search == "prerequisites") {
    check(qualified.size() <= shortlist_limit,
          "Qualified pool exceeds the prerequisite pilot bound");
    save(dir / "initial-candidates.json", canonical(pool));
    report.set("initial_candidates_sha256", Json::string(digest(pool)));
    report.set("qualified_candidates_sha256", Json::string(digest(qualified)));
    prerequisites.emplace(find_prerequisites(qualified, pool, key_rules, rules,
                                             *examples.distinct, options.depth,
                                             options.budget));
    report.set("prerequisite_trials", prerequisites->trials);
    report.set("complete_proofs", Json::number(prerequisites->completed));
    pool = Json::array();
    if (!prerequisites->exhausted)
      for (auto row : qualified.items())
        if (prerequisites->bindings.contains(row["id"].text()))
          pool.push(row);
  }
  save(dir / "candidates.json", canonical(pool));
  report.set("candidates_sha256", Json::string(digest(pool)));
  report.set("excluded_binding", Json::string(options.exclude));
  report.set("max_depth", Json::number(options.depth));
  report.set("expansion_budget", Json::number(options.budget));
  std::optional<SequenceEvidence> evidence;
  if (mode == "physical") {
    report.set("selected", Json::parse(read_file(supplied, 32768)));
    report.set("status", Json::string("selected"));
  } else if (prerequisites && !pool.size()) {
    report.set("status", Json::string(prerequisites->exhausted
                                          ? "search_budget_exhausted"
                                          : "no_certified_match_within_scope"));
    report.set("attempts", Json::array());
    report.set("matched_paths", Json::array());
    report.set("distinct_probe_batches", Json::number(0));
  } else if (!pool.size()) {
    report.set("status", Json::string("no_eligible_candidates"));
    report.set("attempts", Json::array());
  } else {
    auto witnesses =
        Json::parse(read_file(sources / "composition_witnesses.json"));
    auto runner = dir / "probe";
    const auto command = make_probe(pkg / "bundle", runner, pool);
    Process probe(command);
    std::unique_ptr<Process> verifier;
    if (!reuse.empty()) {
      auto context =
          sequence_context(runner / "program", pin, manifest, pool, witnesses);
      if (examples.refined())
        context.set("order_review_sha256", report["order_review_sha256"]);
      if (examples.distinct)
        context.set("distinct_review_sha256", report["distinct_review_sha256"]);
      save(dir / "context.json", canonical(context));
      evidence.emplace(reuse, digest(goal), context);
      if (!prior.empty()) {
        evidence->import_snapshot(prior, prior_sha, dir);
        report.set("prior_sha256", Json::string(prior_sha));
      }
      if (reuse == "ledger" || reuse == "combined")
        verifier = std::make_unique<Process>(command);
    }
    auto started = std::chrono::steady_clock::now();
    auto distinct_mode = DistinctSearch::forward;
    if (distinct_search == "screened")
      distinct_mode = DistinctSearch::screened;
    else if (distinct_search == "deferred" || prerequisites)
      distinct_mode = DistinctSearch::deferred;
    auto result =
        discover(probe, pool, examples, witnesses, options,
                 evidence ? &*evidence : nullptr, verifier.get(), rules,
                 order_search == "backward", key_rules, distinct_mode,
                 prerequisites ? &prerequisites->prefixes : nullptr);
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - started)
                       .count();
    check(probe.finish(after_ms(5000)).exit_code == 0,
          "Evaluation subprocess failed");
    if (verifier)
      check(!verifier->finish(after_ms(5000)).exit_code,
            "Confirmation subprocess failed");
    if (evidence) {
      save(dir / "search-microseconds", std::to_string(elapsed));
      report.set("work", evidence->metrics());
    }
    for (auto [key, value] : result.members())
      report.set(key, value);
    report.set("ambiguity_bank_sha256", Json::string(digest(witnesses)));
    report.set("probe_sha256",
               Json::string(sha256(read_file(runner / "program"))));
    save(dir / "decision.json", canonical(report));
    fs::remove(runner / "program");
  }
  int code = 2;
  if (report["status"].text() == "selected")
    code = build(bin, pkg, dir, pool, examples, options, delivery,
                 backward_writers, rules, key_rules, report);
  if (!code)
    report.set("status", Json::string("built"));
  const auto status = report["status"].text();
  if (evidence && reuse != "reference" &&
      (!code || status == "ambiguous" ||
       status == "identity_requires_clarification" ||
       status == "no_match_within_scope" ||
       status == "no_certified_match_within_scope"))
    report.set("evidence_sha256", Json::string(evidence->publish(dir)));
  save(dir / "decision.json", canonical(report));
  if (!code)
    fs::rename(dir / "physical/program", dir / "program");
  std::cout << report["status"].text() << '\n';
  return code;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

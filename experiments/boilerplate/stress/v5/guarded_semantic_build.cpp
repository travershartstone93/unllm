// H1 consumer of reviewed per-port claims. Selection never receives an expected
// provider.
#include "capability_gap.h"
#include "file_gap_referral.h"
#include "file_lookup.h"
#include "harness_diagnostics.h"
#include "lf_input_record_claims.h"
#include "package_record.h"
#include "pinned_database.h"
#include "prepared_typed_projection.h"
#include "qualified_binding_view.h"
#include "record_domain_review.h"
#include "reviewed_archive_records.h"
#include "reviewed_conditional_records.h"
#include "reviewed_file_endpoints.h"
#include "reviewed_run_relation.h"
#include "run_synthesis.h"
#include "transactional_file_driver.h"
#include "transfer_support.h"
#include <iostream>
#include <map>
#include <set>
using namespace v5;
namespace {
Json from_package(const fs::path &pkg, const Json &files,
                  const std::string &name) {
  return pinned_json(pkg / name, required_text(files, name));
}

void resolve_aligned_values(const fs::path &pkg, const std::string &pin, const Json &task,
                            const Json &endpoint_profile, Json &decision) {
  using binding_admission::object;
  const auto requirement = task["operation"][aligned_values];
  const auto source = object({{"input_type", requirement["input_type"]}, {"input", requirement["input"]}});
  const auto from = "in:" + required_text(source, "input_type");
  const auto to = required_text(source["input"], "port");
  const auto manifest = pinned_json(pkg / "manifest.json", pin);
  const auto rows = from_package(pkg, manifest["files"], "bundle/providers/contracts.json")["providers"];
  auto lookup = object({{"required", requirement}, {"from", Json::string(from)}, {"to", Json::string(to)},
                        {"search_complete", Json::boolean(true)}});
  auto candidates = Json::array();
  for (const auto &row : rows.items())
    if (row["effect"].null() && row["from"].text() == from && row["to"].text() == to)
      candidates.push(row);
  lookup.set("connectors", candidates);
  std::string status = "no_qualified_provider";
  if (candidates.size()) {
    try {
      const auto approval = endpoint_review(endpoint_profile);
      const auto evidence = verify_strict_int64_reader(pkg, manifest, source, &approval.registry);
      const auto reader = input_connector(rows, source);
      lookup.set("binding", reader);
      lookup.set("binding_sha256", Json::string(digest(reader)));
      lookup.set("proof", evidence.proof);
      status = "verified_available";
    } catch (const std::exception &error) {
      lookup.set("diagnostic", Json::string(error.what()));
      status = "missing_evidence";
    }
  }
  lookup.set("status", Json::string(status));
  decision.set("record_side_selection", object({
      {"status", decision["status"]}, {"eligible", decision["eligible"]},
      {"search_complete", decision["search_complete"]}}));
  decision.set("aligned_values_lookup", lookup);
  if (decision["status"].text() == "selected" && status != "verified_available") {
    decision.set("eligible", Json::array());
    decision.set("status", Json::string(status));
  }
}

void compare_port(const Json &want, const Json &actual, const std::string &dir,
                  Json &mismatches, Json &unknown) {
  for (std::string field : {"role", "unit", "cardinality"}) {
    if (!want.contains(field) &&
        !(field == "unit" && want.contains("unit_status")))
      continue;
    const auto status = required_text(actual, field + "_status");
    const auto label = Json::string(dir + "." + field);
    if (status == "unknown")
      unknown.push(label);
    else if (want.contains(field) ? (status != "observed" ||
                                     actual[field].text() != want[field].text())
                                  : status != "not-applicable")
      mismatches.push(label);
  }
}

std::string lookup_run_representatives(
    const binding_admission::Package &package, sqlite3 *db, const Json &task,
    const Json &available, const Json &endpoint_profile, const Json &families,
    const std::map<std::string, Json> &records, const std::map<std::string, Json> &bindings,
    const std::map<std::string, Json> &contracts, Json &decision) {
  using binding_admission::object;
  const auto port = required_text(task["input"], "port");
  const auto source = "in:" + required_text(task, "input_type");
  const auto sink = "out:" + required_text(task, "output_type");
  const binding_admission::QualifiedBindingView exact(package);
  const auto transform_hits = exact.edge(db, port, port);
  const auto reader_hits = exact.edge(db, source, port);
  const auto writer_hits = exact.edge(db, port, sink);
  if (transform_hits.size() > 64 || reader_hits.size() > 64 || writer_hits.size() > 64)
    return "candidate_budget";

  // The historical table is diagnostic only. New reviewed bindings can be
  // selected by their exact contract and observations without that table.
  const fs::path rules = fs::path(UNLLM_SOURCE_DIR) / "experiments/boilerplate/stress/v5";
  const auto key_review = pinned_json(rules / "sequence_distinct_review.json",
      "057361e30566d4f4154f827326415beba018a9c9903ce43037fc814fd264ee07");
  const auto order_review = pinned_json(rules / "sequence_order_review.json",
      required_text(key_review, "order_review_sha256"));
  auto leads = Json::array(), eligible = Json::array();
  for (const auto &[id, semantics] : records) {
    const auto raw = bindings.at(id);
    const auto name = required_text(raw, "id");
    const auto member = families[name];
    const bool historical = key_review["effects"][name].text() == "stable-runs";
    if (!historical && member["facts"]["operator"].text() != stable_run_representatives &&
        std::ranges::none_of(transform_hits.items(), [&](const Json &hit) {
          return hit["binding_id"].text() == name && hit["component_id"].text() == id;
        })) continue;
    check(semantics.contains("input") && semantics.contains("output"), "Incomplete sequence port projection");
    const auto record = binding_admission::binding_record(package, raw, contracts.at(id));
    auto wrong = Json::array(), unknown = Json::array();
    compare_port(task["input"], semantics["input"], "input", wrong, unknown);
    compare_port(task["output"], semantics["output"], "output", wrong, unknown);
    const auto qualified = exact.select(db, available, name, port, port, {"postconditions", "invariants"});
    if (qualified.null()) unknown.push(Json::string("exact_binding"));
    Json review;
    std::string diagnostic;
    if (!qualified.null() && !wrong.size() && !unknown.size()) {
      try {
        review = reviewed_run_relation(package, task, qualified, semantics, member);
      } catch (const std::exception &error) {
        diagnostic = error.what();
      }
    }
    if (review.null()) unknown.push(Json::string("run_relation_review"));
    auto lead = object({
        {"provider", raw["brick"]}, {"binding", raw["id"]}, {"identity", record},
        {"historical_order_review", order_review[name]},
        {"input", semantics["input"]}, {"output", semantics["output"]},
        {"mismatches", wrong}, {"unknown", unknown}, {"qualified", qualified}});
    if (!diagnostic.empty()) lead.set("review_diagnostic", Json::string(diagnostic));
    if (historical) leads.push(lead);
    decision["considered"].push(lead);
    if (!review.null()) {
      auto selected = qualified.clone();
      selected.set("review", review);
      eligible.push(selected);
    }
  }

  auto readback = object({{"required_operation", task["operation"]},
      {"transform_index_hits", transform_hits}, {"reader_index_hits", reader_hits},
      {"writer_index_hits", writer_hits}, {"historical_transform_leads", leads},
      {"eligible_transforms", eligible}});
  try {
    readback.set("reader_proof", reviewed_lf_file_reader(package, available, task, endpoint_profile));
    readback.set("reader_status", Json::string("reviewed_lf_framing"));
  } catch (const std::exception &error) {
    readback.set("reader_status", Json::string("unverified"));
    readback.set("reader_diagnostic", Json::string(error.what()));
  }
  readback.set("writer_requirement", task["output"][output_record_termination.key]);
  readback.set("writer_status", Json::string(writer_hits.size()
      ? "record_termination_unverified" : "no_qualified_writer"));
  const bool native_lf = task["input"]["domain"].text() == ascii_identifier_records;
  if (readback.contains("reader_proof") && eligible.size() == 1 && native_lf) {
    const auto selected = eligible.at(0);
    const auto writer = object({
        {"implementation", Json::string("native_ascii_lf")},
        {"domain", task["input"]["domain"]},
        {"termination", task["output"][output_record_termination.key]},
        {"empty_result", Json::string("zero_bytes")},
        {"obligations", task["admission"][output_record_termination.obligations]}});
    readback.set("writer_status", Json::string("native_ascii_lf"));
    readback.set("writer", writer);
    decision.set("sequence_file_lookup", readback);
    decision.set("input_record_claim_evidence", readback["reader_proof"]);
    decision["eligible"].push(selected["raw"]);
    decision.set("search_complete", Json::boolean(true));
    return "selected";
  }
  const auto stage = !readback.contains("reader_proof") ? "reviewed_lf_reader"
      : eligible.size() != 1 ? "qualified_run_transform_lookup" : "qualified_lf_writer";
  readback.set("first_failed_stage", Json::string(stage));
  decision.set("sequence_file_lookup", readback);
  decision.set("search_complete", Json::boolean(true));
  return readback["reader_status"].text() == "reviewed_lf_framing" && eligible.size() > 1
      ? "ambiguous" : "missing_evidence";
}

using PortKey = std::tuple<std::string, std::string, std::string>;
using Ports = std::map<PortKey, Json>;
const std::map<std::string, std::string> dimensions{
    {"role", "roles"}, {"unit", "units"}, {"cardinality", "cardinalities"}};

void verify_fact(const Json &fact, const Json &vocabulary,
                 PinnedEvidence &evidence) {
  bool witnessed = false;
  for (const auto &[field, names] : dimensions) {
    const auto status = required_text(fact, field + "_status");
    if (status == "observed") {
      check(vocabulary[names].contains(required_text(fact, field)),
            "Unrecognized identifier in reviewed semantic port");
      witnessed = true;
    } else {
      const bool na = field == "unit" && status == "not-applicable";
      check(fact.contains(field) && fact[field].null() &&
                (status == "unknown" || na),
            "Invalid semantic evidence state");
      witnessed |= na;
    }
  }
  if (!witnessed)
    return;
  auto refs = fact["evidence"];
  check(refs.is_array() && refs.size(), "Missing semantic evidence");
  for (const auto &ref : refs.items())
    evidence.check_reference(ref.text());
}

Json position_observation(const Json &families, const Json &raw,
                          const Json &input, const Json &output) {
  const auto member = families[raw["id"].text()];
  if (member["disposition"].text() != "selectable") return {};
  const auto facts = member["facts"];
  check(canonical(member["binding"]) == canonical(raw) &&
            member["contract_sha256"].text() == output["contract_hash"].text(),
        "Family observation differs from its exact binding or contract");
  for (const auto &port : {input, output}) {
    const auto projected = facts[required_text(port, "direction")];
    for (auto field : {"role", "role_status", "unit", "unit_status", "cardinality", "cardinality_status"})
      check(projected.contains(field) && canonical(projected[field]) == canonical(port[field]),
            "Family observation differs from the selected semantic port");
  }
  const auto restriction = facts["input_restriction"];
  if (restriction["status"].text() != "declared" ||
      restriction["domain"].text() != "finite_ordered_byte_records" ||
      !restriction["discharge_required"].is_boolean() || restriction["discharge_required"].flag() ||
      input["role"].text() != "ordered_text_records" || input["role_status"].text() != "observed" ||
      output["role_status"].text() != "observed" ||
      output["cardinality"].text() != "singleton" || output["cardinality_status"].text() != "observed" ||
      output["unit"].text() != "zero_based_record_position" || output["unit_status"].text() != "observed")
    return {};
  return facts;
}

bool matches_position(const Json &facts, const Json &requested) {
  const auto boundary = facts["boundary"];
  for (const auto &[field, value] : requested.members()) {
    const auto observed = field == "role" ? facts["output"][field] : boundary[field];
    if (canonical(observed) != canonical(value)) return false;
  }
  return true;
}

Json reviewed_record_order(const Json &contract, const Json &binding,
                           PinnedEvidence &evidence) {
  const auto postcondition = contract["claims"]["postconditions"];
  // The inherited measure view expresses this scoped guarantee as a textual
  // postcondition. Require the complete reviewed assertion and its witnesses.
  if (postcondition["status"].text() != "observed" ||
      postcondition["detail"].text() !=
          "Returned the stored byte count for each string, in order, on the specified probes.")
    return {};
  auto witnesses = Json::object();
  for (const auto &source : postcondition["evidence"].items()) {
    const auto ref = source.text();
    if (!ref.ends_with("#" + required_text(binding, "effect"))) return {};
    witnesses.set(ref, Json::string(evidence.check_reference(ref)));
  }
  if (witnesses.size() < 2) return {};
  auto proof = Json::object();
  proof.set("binding", binding["id"]);
  proof.set("contract_sha256", Json::string(record_hash(contract)));
  proof.set("order", Json::string("input"));
  proof.set("evidence", witnesses);
  return proof;
}

Json reviewed_bounded_record_map(const binding_admission::Package &package, sqlite3 *db,
                                 const Json &available, const Json &member,
                                 const Json &binding, const Json &contract, const Json &guard) {
  const auto facts = member["facts"];
  const auto relation = facts["relation"], restriction = facts["input_restriction"];
  if (member["disposition"].text() != "selectable" ||
      canonical(member["binding"]) != canonical(binding) ||
      member["contract_sha256"].text() != record_hash(contract) ||
      facts["schema"].text() != "unllm.family-semantic-observations/1" ||
      relation["kind"].text() != "map_each_record" || relation["order"].text() != "input" ||
      restriction["status"].text() != "declared_by_adapter" ||
      !restriction["discharge_required"].flag() ||
      !restriction["argument_index"].is_integer() || restriction["argument_index"].integer() != 0 ||
      !restriction["domain"].is_object())
    return {};
  fields_only(relation, {"kind", "order"});
  fields_only(restriction, {"status", "discharge_required", "argument_index", "domain"});
  const auto expected = unllm::native::record_guard_facts(restriction["domain"]);
  if (!expected.upper || !unllm::native::record_domain_implies(unllm::native::record_guard_facts(guard), expected))
    return {};

  const auto qualified = binding_admission::QualifiedBindingView(package).select(
      db, available, required_text(binding, "id"), required_text(binding, "from"),
      required_text(binding, "to"), {"postconditions"});
  if (qualified.null() ||
      qualified["record"]["contract_sha256"].text() != member["contract_sha256"].text())
    return {};
  return binding_admission::object({{"binding", qualified}, {"relation", relation},
                                    {"restriction", restriction}, {"checked_domain", guard}});
}

Json reviewed_measurement_binding(const binding_admission::Package &package,
                                  const Json &contract, const Json &binding) {
  // The inherited measure qualification predates the detached exact-row view.
  // Join its ordinary row, retained source members and two archived executions.
  const auto id = required_text(binding, "id");
  const auto source = package.json("evidence/measure-source.json");
  const auto origin = contract["source"], qualification = contract["qualification"];
  if (canonical(source["operations"][id]["binding"]) != canonical(binding) ||
      source["source_id"].text() != required_text(origin, "id") ||
      source["archive_sha256"].text() != required_text(origin, "archive_sha256") ||
      source["revision"].text() != required_text(origin, "revision") ||
      qualification["independent"].text() != "evidence/standalone.json#" + id ||
      qualification["integration"].text() != "evidence/integration.json#" + id)
    return {};
  auto record = binding_admission::binding_record(package, binding, contract);
  const auto closure = source["unchanged_members"];
  check(closure.is_object() && closure.contains(required_text(origin, "header")),
        "Missing measurement implementation closure");
  auto members = Json::object();
  for (const auto &[path, member] : closure.members()) {
    const auto file = fs::path(path);
    const auto dir = file.parent_path(), name = file.filename();
    check((dir == "headers" || dir == "providers") && name != "." && name != ".." &&
              member.is_array() && member.size() == 2 && member.at(1).is_string(),
          "Invalid retained measurement source member");
    const auto pin = member.at(1).text();
    const auto compiled = "bundle/" + path;
    check(package.pin(compiled) == pin &&
              binding_admission::file_pin(package.root / compiled) == pin &&
              (dir == "providers" || !fs::exists(package.root / "bundle/providers" / name)),
          "Measurement implementation closure differs: " + path);
    members.set(compiled, member.at(1));
  }
  const auto direct = package.json("evidence/standalone.json")[id]["observations"];
  const auto staged = package.json("evidence/integration.json")[id]["staged"];
  const auto probes = staged["probes"];
  check(staged["result"].text() == "passed" && direct.is_array() && direct.size() &&
            probes.is_array() && probes.size() >= direct.size() &&
            std::ranges::any_of(staged["bricks"].items(), [&](const Json &used) {
              return used.text() == binding["brick"].text();
            }), "Missing exact ordinary measurement observations");
  for (std::size_t i = 0; i < direct.size(); ++i)
    check(direct.at(i).is_array() && probes.at(i).text() == digest(direct.at(i)),
          "Direct and ordinary measurement observations differ");
  record.set("implementation_members", members);
  record.set("source_evidence_sha256", Json::string(package.pin("evidence/measure-source.json")));
  record.set("matching_observations", Json::number(direct.size()));
  return record;
}

Json resolve(const fs::path &pkg, const std::string &pin, const Json &task,
             const InputClaimReview *claim_review, const Json &endpoint_profile,
             const Json &conditional_authority, ConditionalRecords &conditional) {
  validate_semantic_envelope(task);
  const auto in = task["input"], out = task["output"];
  const auto operation = required_file_operation(task);
  const auto positions = position_requirements(task);
  const bool position_search = positions.size() != 0;
  const bool measure = preprocessed_measurement_task(task);
  const bool preprocess = task["operation"].contains(record_preprocess.key);
  const bool archive_source = zip_record_source(task);
  auto decision = file_lookup_decision(pin, operation);
  auto eligible = decision["eligible"], considered = decision["considered"],
       unrecognized = decision["unrecognized"];
  auto finish = [&](const std::string &status) {
    decision.set("status", Json::string(status));
    return decision;
  };
  const auto manifest = pinned_json(pkg / "manifest.json", pin);
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Unsupported package");
  if (manifest.contains("sequence_development_fixture")) {
    const auto *authorized = std::getenv("UNLLM_SEQUENCE_DEVELOPMENT_FIXTURE_SHA256");
    check(manifest["sequence_development_fixture"].text() == "unllm.sequence-emission-fixture/1" &&
              authorized && pin == authorized && stable_run_representatives_task(task),
          "Development sequence fixture requires explicit local test opt-in");
    decision.set("authority", Json::string("development_fixture"));
    decision.set("application_credit", Json::boolean(false));
  }
  check(claim_review || manifest["status"].text() != input_claim_trial_status,
        "Disposable input claim package requires resolve-only review");
  if (!semantic_ports_resolved(task))
    return finish("clarify");
  if (relational_row_task(task))
    return lookup_relational_file({pkg, manifest}, task, endpoint_profile, decision);
  const auto guard = requested_record_guard(task);
  if (!guard.null()) {
    decision.set("record_guard_requirement", guard);
    if (in.contains("record_guard") && !endpoint_profile.is_object()) {
      decision.set("input_record_diagnostic",
                   Json::string("A runtime record guard needs the reviewed record endpoints"));
      return finish("missing_evidence");
    }
  }
  const auto input_domain = in["domain"].text();
  if (input_domain == valid_utf8_domain)
    decision.set("input_domain_premise", in["domain"]);
  if (out.contains(output_write_failure.key))
    decision.set(output_write_failure.key, out[output_write_failure.key]);
  if (out.contains(output_replacement.key))
    decision.set(output_replacement.key, out[output_replacement.key]);
  auto view = manifest["interfaces"]["semantic_ports"];
  if (view.null())
    return finish("view_unavailable");
  check(view["version"].text() == "unllm.semantic-ports/1" &&
            view["contracts"].text() == "semantic-ports.json" &&
            view["vocabulary"].text() == "semantic-vocabulary.json",
        "Unsupported semantic port view");
  const auto files = manifest["files"];
  const auto vocabulary = from_package(pkg, files, "semantic-vocabulary.json");
  check(required_text(vocabulary, "id") == view["version"].text(),
        "Semantic vocabulary version mismatch");
  for (const auto &[field, names] : dimensions) {
    check(vocabulary[names].is_object(),
          "Missing semantic vocabulary dimension");
    for (std::string direction : {"input", "output"}) {
      // The typed operation supplies its output meaning and length unit.
      if (!operation.null() && !measure && direction == "output" &&
          (field == "role" || field == "unit"))
        continue;
      if (task[direction].contains(field) &&
          !vocabulary[names].contains(task[direction][field].text()))
        unrecognized.push(Json::string(direction + "." + field));
    }
  }
  const auto facts = from_package(pkg, files, "semantic-ports.json");
  Json families;
  if (position_search || stable_run_representatives_task(task) ||
      (in["port"].text() == "strings" && out["port"].text() == "strings")) {
    const auto family = manifest["interfaces"]["family_semantic_observations"];
    if (!family.is_object()) {
      if (position_search && !archive_source) unrecognized.push(Json::string("operation.observation"));
    } else {
      check(family["version"].text() == "unllm.family-semantic-observations/1" &&
                family["ports"].text() == view["contracts"].text(),
            "Unsupported family semantic observation view");
      families = from_package(pkg, files, required_text(family, "evidence"));
      check(families["schema"].text() == family["version"].text(),
            "Family observation schema differs from manifest");
    }
  }
  check(facts.is_array(), "Expected per-port contract array");
  Ports ports;
  for (const auto &fact : facts.items()) {
    const auto key =
        PortKey{required_text(fact, "provider"), required_text(fact, "binding"),
                required_text(fact, "direction")};
    check(ports.emplace(key, fact).second, "Duplicate semantic port record");
  }
  std::map<std::string, Json> contracts;
  for (const auto &c : from_package(pkg, files, "contracts.json").items())
    check(contracts.emplace(required_text(c, "provider_id"), c).second,
          "Duplicate qualified row contract");
  const auto available =
      from_package(pkg, files, "bundle/providers/contracts.json")["providers"];
  const binding_admission::Package package{pkg, manifest};
  auto finish_record_selection = [&]() {
    if (!preprocess) return finish("selected");
    try {
      const auto review = review_conditional_records(package, pin, task, conditional_authority,
                                                     available, conditional);
      decision.set("conditional_record_review", review);
      if (conditional.selected.null())
        return finish(review["status"].text() == "ambiguous" ? "ambiguous" : "missing_evidence");
      return finish("selected");
    } catch (const std::exception &error) {
      decision.set("conditional_record_review", binding_admission::object({
          {"status", Json::string("unverified")}, {"diagnostic", Json::string(error.what())}}));
      return finish("missing_evidence");
    }
  };
  PinnedDatabase db(pkg / "contracts.sqlite",
                    required_text(files, "contracts.sqlite"));
  if (aligned_group_task(task)) {
    decision.set("group_reduction", task["operation"][group_reduce]);
    decision.set("search_complete", Json::boolean(true));
    if (unrecognized.size()) return finish("unsupported_semantics");
    try {
      const auto endpoints = reviewed_file_endpoints(package, available, task, endpoint_profile);
      decision.set("input_record_claim_evidence", endpoints["reader"]);
      decision.set("output_endpoint_evidence", endpoints["writer"]);
    } catch (const std::exception &error) {
      decision.set("input_record_diagnostic", Json::string(error.what()));
      return finish("missing_evidence");
    }
    decision.set("conditional_interface_present",
                 Json::boolean(manifest["interfaces"]["conditional_bindings"].is_object()));
    return finish_record_selection();
  }
  Json archive_review;
  if (archive_source) {
    archive_review = reviewed_zip_records(package, db.get(), available, task);
    decision.set("archive_reader_review", archive_review);
    if (endpoint_profile.is_object()) {
      const auto authority = endpoint_review(endpoint_profile);
      decision.set("output_endpoint_evidence",
                   reviewed_file_writer(package, available, task, endpoint_profile,
                                        authority.qualification_parent_pin));
    }
  }
  if (position_search) {
    const auto hits = binding_admission::qualified_port_hits(db.get(), in["port"].text(), out["port"].text());
    decision.set("exact_port_candidates", hits);
    if (hits.size() > 64) return finish("candidate_budget");
  }
  // LEFT JOIN keeps structurally compatible providers visible if their semantic
  // projection is damaged.
  auto q = prepare(db.get(), R"SQL(
    SELECT p.provider,p.capability,p.contract_hash,
      json_object('binding',s.binding,'direction',s.direction,'role',s.role,'role_status',s.role_status,
                  'unit',s.unit,'unit_status',s.unit_status,'cardinality',s.cardinality,
                  'cardinality_status',s.cardinality_status,'contract_hash',s.contract_hash)
    FROM provider p JOIN port t USING(provider) LEFT JOIN semantic_port s ON s.provider=p.provider
    WHERE p.level='ordinary-emission-tested' AND t.input=? AND t.output=?
    ORDER BY p.provider,s.binding,s.direction
  )SQL");
  bind_text(q, 1, in["port"].text());
  bind_text(q, 2, out["port"].text());
  std::map<std::string, Json> records, bindings;
  PinnedEvidence evidence(pkg, files);
  std::set<PortKey> seen;
  int rc;
  while ((rc = sqlite3_step(q.get())) == SQLITE_ROW) {
    auto text_col = [&](int col) {
      const auto bytes = sqlite3_column_text(q.get(), col);
      check(bytes != nullptr, "Incomplete projected binding");
      return std::string(reinterpret_cast<const char *>(bytes));
    };
    auto id = text_col(0), cap = text_col(1), hash = text_col(2);
    auto row = Json::parse(text_col(3));
    auto binding = required_text(row, "binding"),
         direction = required_text(row, "direction");
    auto key = PortKey{id, binding, direction};
    check(seen.insert(key).second && ports.contains(key),
          "Missing or duplicate canonical semantic port");
    const auto &fact = ports.at(key);
    for (auto &[name, value] : row.members())
      check(fact.contains(name) && canonical(fact[name]) == canonical(value),
            "Semantic projection differs: " + id + "." + name);
    check(row["contract_hash"].text() == hash &&
              (direction == "input" || direction == "output"),
          "Invalid semantic port identity");
    verify_fact(fact, vocabulary, evidence);
    if (!records.contains(id)) {
      if (records.size() >= 64)
        return finish("candidate_budget");
      auto c = contracts.at(id);
      check(c["capability_id"].text() == cap &&
                c["qualification"]["level"].text() ==
                    "ordinary-emission-tested" &&
                c["interface"]["structural_input"].text() ==
                    in["port"].text() &&
                c["interface"]["structural_output"].text() ==
                    out["port"].text() &&
                record_hash(c) == hash,
            "Row contract differs from projection");
      Json impl;
      for (auto a : available.items()) {
        if (a["id"].text() != binding || a["brick"].text() != id ||
            a["effect"].text() != cap ||
            a["from"].text() != in["port"].text() ||
            a["to"].text() != out["port"].text())
          continue;
        check(impl.null() &&
                  a["call"].text() == c["interface"]["callable"].text(),
              "Nonunique or inconsistent implementation");
        impl = a;
      }
      check(!impl.null(), "Missing implementation for semantic binding");
      bindings.emplace(id, impl);
      auto record = Json::object();
      record.set("binding", Json::string(binding));
      record.set("provider", Json::string(id));
      records.emplace(id, record);
    }
    auto &record = records.at(id);
    check(record["binding"].text() == binding && !record.contains(direction),
          "Conflicting semantic binding");
    record.set(direction, fact);
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(db.get()));
  // Detect missing *whole* provider rows too, including a lost ambiguous rival.
  size_t expected = 0;
  for (auto &[id, c] : contracts) {
    auto face = c["interface"];
    if (c["qualification"]["level"].text() == "ordinary-emission-tested" &&
        face["structural_input"].text() == in["port"].text() &&
        face["structural_output"].text() == out["port"].text())
      ++expected;
  }
  check(expected == records.size(), "Incomplete structural projection");
  if (stable_run_representatives_task(task)) {
    if (unrecognized.size()) return finish("unsupported_semantics");
    return finish(lookup_run_representatives(package, db.get(), task, available, endpoint_profile, families,
                                            records, bindings, contracts, decision));
  }
  bool insufficient = false;
  Json order_evidence;
  std::map<std::string, Json> bounded_maps;
  const auto requested_positions = positions.items();
  std::vector<std::vector<Json>> position_matches(positions.size());
  for (auto &[id, record] : records) {
    check(record.contains("input") && record.contains("output"),
          "Incomplete two-port projection");
    auto wrong = Json::array(), unknown = Json::array();
    compare_port(in, record["input"], "input", wrong, unknown);
    auto required_output = out.clone();
    if (position_search) {
      // Each branch contributes one evidenced position to the result list.
      required_output.erase("role");
      required_output.erase("unit");
      if (aligned_values_task(task)) required_output.erase("unit_status");
      required_output.set("cardinality", Json::string("singleton"));
    }
    compare_port(required_output, record["output"], "output", wrong, unknown);
    const auto mapped_string_records = in["port"].text() == "strings" && out["port"].text() == "strings" &&
        record["output"]["cardinality"].text() == "per_input_item";
    if (mapped_string_records && !wrong.size() && !unknown.size()) {
      auto proof = reviewed_bounded_record_map(package, db.get(), available,
                                               families[record["binding"].text()], bindings.at(id),
                                               contracts.at(id), guard);
      if (proof.null()) unknown.push(Json::string("bounded_record_map"));
      else bounded_maps.emplace(record["binding"].text(), proof);
    } else if (out.contains(output_order.key) && !wrong.size() && !unknown.size()) {
      auto proof = reviewed_record_order(contracts.at(id), bindings.at(id), evidence);
      if (measure && !proof.null()) {
        const auto binding = reviewed_measurement_binding(package, contracts.at(id), bindings.at(id));
        if (binding.null()) proof = {};
        else proof.set("binding_record", binding);
      }
      if (proof.null()) unknown.push(Json::string("output.order"));
      else order_evidence = proof;
    }
    if (!operation.null() && !measure && !wrong.size()) {
      const auto fact = ports.at({id, record["binding"].text(), "output"});
      // A named result role alone does not establish comparison, indexing
      // origin or the empty/no-match policies.
      const bool different_archive_role = archive_source && fact["role_status"].text() == "observed" &&
          std::ranges::none_of(requested_positions, [&](const Json &position) {
            return position["role"].text() == fact["role"].text();
          });
      if (different_archive_role)
        wrong.push(Json::string("output.role"));
      else if (!position_search || families.null())
        unknown.push(Json::string("operation"));
      else {
        const auto raw = bindings.at(id);
        const auto input_fact = ports.at({id, record["binding"].text(), "input"});
        const auto observed = position_observation(families, raw, input_fact, fact);
        std::vector<std::size_t> matches;
        if (!observed.null())
          for (std::size_t slot = 0; slot < positions.size(); ++slot)
            if (matches_position(observed, positions.at(slot))) matches.push_back(slot);
        if (matches.empty()) {
          wrong.push(Json::string("operation"));
        } else {
          const auto references = fact["evidence"];
          check(references.is_array() && references.size(),
                "Observed operation lacks pinned evidence");
          for (const auto &ref : references.items()) evidence.check_reference(ref.text());
          const binding_admission::Package pinned{pkg, manifest};
          const binding_admission::QualifiedBindingView exact(pinned);
          if (exact.select(db.get(), available, record["binding"].text(), in["port"].text(),
                           out["port"].text(), {"postconditions"}).null())
            unknown.push(Json::string("exact_binding"));
          else if (!unknown.size()) {
            auto selection = Json::object();
            selection.set("binding", raw);
            selection.set("contract_sha256", fact["contract_hash"]);
            selection.set("observation", observed);
            for (const auto slot : matches) position_matches[slot].push_back(selection);
          }
        }
      }
    }
    auto diag = Json::object();
    diag.set("binding", record["binding"]);
    diag.set("provider", record["provider"]);
    diag.set("mismatches", wrong);
    diag.set("unknown", unknown);
    considered.push(diag);
    if (!position_search && !wrong.size() && !unknown.size())
      eligible.push(bindings.at(id));
    if (!wrong.size() && unknown.size())
      insufficient = true;
  }
  decision.set("search_complete", Json::boolean(true));
  if (position_search) {
    auto results = Json::array();
    bool missing = false, ambiguous = false;
    for (std::size_t slot = 0; slot < positions.size(); ++slot) {
      const auto &matches = position_matches[slot];
      auto entry = Json::object(), evidence = Json::array();
      for (const auto &match : matches) evidence.push(match);
      entry.set("required", positions.at(slot));
      entry.set("matches", evidence);
      results.push(entry);
      missing |= matches.empty();
      ambiguous |= matches.size() > 1;
      if (matches.size() == 1) eligible.push(matches.front()["binding"]);
    }
    decision.set("position_results", results);
    if (archive_source) {
      std::string positional_status = "selected";
      if (unrecognized.size()) positional_status = "unsupported_semantics";
      else if (missing) positional_status = insufficient ? "missing_evidence" : "missing_operation";
      else if (ambiguous) positional_status = "ambiguous";
      decision.set("positional_lookup_status", Json::string(positional_status));
      if (archive_review["status"].text() != "verified") {
        decision.set("input_record_diagnostic", archive_review["status"]);
        return finish("missing_evidence");
      }
      if (positional_status != "selected") return finish(positional_status);
      if (!decision.contains("output_endpoint_evidence")) {
        decision.set("output_endpoint_diagnostic", Json::string("ZIP positional output requires the reviewed writer"));
        return finish("missing_evidence");
      }
      return finish_record_selection();
    }
    if (unrecognized.size()) return finish("unsupported_semantics");
    if (missing) return finish(insufficient ? "missing_evidence" : "missing_operation");
    if (ambiguous) return finish("ambiguous");
    if (adjacent_pair_task(task))
      decision.set("operation_observation", position_matches.front().front()["observation"]);
  }
  if (!operation.null() && !position_search && !measure) {
    auto reader = Json::object();
    try {
      const auto evidence = verify_strict_int64_reader(
          pkg, manifest, task, claim_review ? &claim_review->registry : nullptr);
      reader.set("status", Json::string("verified_available"));
      reader.set("proof", evidence.proof);
    } catch (const std::exception &error) {
      reader.set("status", Json::string("unverified"));
      reader.set("diagnostic", Json::string(error.what()));
    }
    decision.set("input_reader_availability", reader);
    if (unrecognized.size()) return finish("unsupported_semantics");
    if (insufficient) return finish("missing_evidence");
    if (!claim_review && reader["status"].text() == "verified_available") {
      const auto synthesis = synthesize_file_run_step(operation);
      decision.set("native_synthesis", synthesis);
      if (synthesis["status"].text() == "candidate") {
        decision.set("input_domain_evidence", reader["proof"]);
        return finish("selected");
      }
    }
    return finish("missing_operation");
  }
  if (eligible.size() == 1 || position_search) {
    if (!order_evidence.null()) decision.set("output_order_evidence", order_evidence);
    if (eligible.size() == 1 && bounded_maps.contains(eligible.at(0)["id"].text()))
      decision.set("bounded_record_map", bounded_maps.at(eligible.at(0)["id"].text()));
    if (unllm::native::record_guard_facts(guard).upper && !endpoint_profile.is_object()) {
      decision.set("input_record_diagnostic", Json::string("A byte limit needs verified file endpoints"));
      return finish("missing_evidence");
    }
    if (out.contains(output_replacement.key) && !endpoint_profile.is_object()) {
      decision.set("output_endpoint_diagnostic", Json::string("Replacement requires reviewed file endpoints"));
      return finish("missing_evidence");
    }
    if (archive_source) {
      if (archive_review["status"].text() != "verified") {
        decision.set("input_record_diagnostic", archive_review["status"]);
        return finish("missing_evidence");
      }
      if (!decision.contains("output_endpoint_evidence")) {
        decision.set("output_endpoint_diagnostic", Json::string("ZIP measurement requires the reviewed writer"));
        return finish("missing_evidence");
      }
      return finish_record_selection();
    }
    if (in.contains("record_framing")) {
      auto requirements = Json::object();
      requirements.set("record_framing", in["record_framing"]);
      requirements.set("separator_policy", in["separator_policy"]);
      decision.set("input_record_requirements", requirements);
      try {
        const auto connector = input_connector(available, task);
        requirements.set("connector", connector["id"]);
        requirements.set("provider", connector["brick"]);
        if (endpoint_profile.is_object()) {
          const auto endpoints =
              reviewed_file_endpoints(package, available, task, endpoint_profile);
          decision.set("input_record_claim_evidence", endpoints["reader"]);
          decision.set("output_endpoint_evidence", endpoints["writer"]);
          return finish_record_selection();
        }
        if (claim_review) {
          decision.set("input_record_claim_evidence",
                       reviewed_lf_input_claim(pkg, manifest, task, connector, *claim_review));
          return finish("selected");
        }
        (void)exact_reader_contract(from_package(pkg, files, "contracts.json"), connector);
        // This catalog interface cannot attest to record framing or separator policy.
        decision.set("input_record_diagnostic", Json::string("Missing reviewed record framing and separator evidence"));
      } catch (const std::exception &error) {
        decision.set("input_record_diagnostic", Json::string(error.what()));
      }
      return finish("missing_evidence");
    }
    if (input_domain == strict_int64_array_domain) {
      try {
        const auto reader = verify_strict_int64_reader(
            pkg, manifest, task, claim_review ? &claim_review->registry : nullptr);
        decision.set("input_domain_evidence", reader.proof);
        if (claim_review)
          decision.set("input_record_claim_evidence",
                       reviewed_input_record_claim(pkg, manifest, task, reader, *claim_review));
      } catch (const std::exception &error) {
        decision.set("input_domain_diagnostic", Json::string(error.what()));
        return finish("missing_evidence");
      }
    }
    if (claim_review && input_domain != strict_int64_array_domain)
      return finish("missing_evidence");
    return finish("selected");
  }
  if (eligible.size() > 1)
    return finish("ambiguous");
  if (!records.size())
    return finish("no_qualified_provider");
  return finish(insufficient ? "missing_evidence" : "incompatible");
}
} // namespace
int guarded_semantic_main(int argc, char **argv) try {
  check(argc >= 2, "Expected a semantic builder command");
  std::string mode = argv[1];
  const bool run_evidence = mode == "verify-run-evidence";
  const bool check_gap = mode == "check-gap";
  const bool build_prefix = mode == "build-row-prefix";
  const bool review = mode == "review-input-claims";
  const bool reviewed_build = mode == "build-reviewed-file";
  const bool prepared_build = mode == "build" && argc == 9 &&
                              std::string_view(argv[6]) == "--prepare-typed-projection";
  const bool endpoint_profile_arg = (mode == "build" || check_gap || build_prefix) && argc >= 9 &&
                                    std::string_view(argv[6]) == "--reviewed-endpoints";
  const bool endpoint_build = mode == "build" && endpoint_profile_arg;
  const bool review_domains = endpoint_build && (argc == 12 || argc == 15) &&
                             std::string_view(argv[9]) == "--review-record-domains";
  const bool review_conditional = (endpoint_build || (check_gap && endpoint_profile_arg)) && argc == 12 &&
                                 std::string_view(argv[9]) == "--reviewed-conditional";
  const bool compare_record_review = review_domains && argc == 15 &&
                                     std::string_view(argv[12]) == "--expect-record-review";
  check((mode == "resolve" && argc == 5) || (run_evidence && argc == 7) ||
            ((mode == "build" || check_gap) && argc == 6) ||
            (review && argc == 7) || (reviewed_build && argc == 8) ||
            (endpoint_profile_arg && argc == 9) || (review_domains && argc == 12) || compare_record_review ||
            review_conditional || prepared_build,
        "Usage: v5-semantic-build resolve PACKAGE PIN TASK | build PACKAGE PIN TASK NEW_DIRECTORY | "
        "verify-run-evidence PACKAGE PIN TASK REVIEW REVIEW_PIN | "
        "check-gap PACKAGE PIN TASK REFUSED_DIRECTORY [--reviewed-endpoints PROFILE PIN "
        "[--reviewed-conditional HANDOFF PIN]] | "
        "build-row-prefix PACKAGE PIN TASK NEW_DIRECTORY --reviewed-endpoints PROFILE PIN | "
        "review-input-claims PACKAGE PIN TASK AUTHORITY PIN | "
        "build-reviewed-file PACKAGE PIN TASK NEW_DIRECTORY AUTHORITY PIN | "
        "build PACKAGE PIN TASK NEW_DIRECTORY --reviewed-endpoints PROFILE PIN "
        "[--review-record-domains RECEIPT PIN [--expect-record-review PROOF PIN] | "
        "--reviewed-conditional HANDOFF PIN] | "
        "build PACKAGE PIN TASK NEW_DIRECTORY --prepare-typed-projection PROFILE PIN");
  const auto pkg = fs::canonical(argv[2]);
  const auto task_bytes = read_file(argv[4], 64 * 1024);
  const auto task = Json::parse(task_bytes);
  if (run_evidence) {
    const binding_admission::Package package{pkg, pinned_json(pkg / "manifest.json", argv[3])};
    auto proof = verify_pending_run_review(package, argv[3], task, sha256(task_bytes), pinned_json(argv[5], argv[6]));
    proof.set("review_sha256", Json::string(argv[6]));
    std::cout << canonical(proof) << '\n';
    return 0;
  }
  const auto identity = admitted_identity(task);
  const auto normalized = identity.null() ? task : replay_admission(identity);
  // Validate the original envelope before any normalization can remove fields.
  const auto authority = review ? input_claim_review(argv[5], argv[6]) :
                         reviewed_build ? input_claim_review(argv[6], argv[7]) : InputClaimReview{};
  if (reviewed_build)
    check(task["input"].contains("record_framing") && authority.build_catalog_pin == argv[3],
          "Reviewed file build requires the authorized LF trial catalog");
  const auto endpoint_path = endpoint_profile_arg ? fs::canonical(argv[7]) : fs::path{};
  const std::string endpoint_pin = endpoint_profile_arg ? argv[8] : "";
  const auto endpoint_profile = endpoint_profile_arg ? pinned_json(endpoint_path, endpoint_pin) : Json{};
  const auto conditional_authority = review_conditional
      ? conditional_return_authority(argv[10], argv[11]) : Json{};
  if (endpoint_profile_arg)
    check((task["input"].contains("record_framing") || zip_record_source(task)) && endpoint_profile.is_object(),
          "Endpoint proof requires a confirmed record source");
  ConditionalRecords conditional;
  auto answer = resolve(pkg, argv[3], task, review || reviewed_build ? &authority : nullptr,
                        endpoint_profile, conditional_authority, conditional);
  const bool aligned = aligned_values_task(task);
  if (aligned) resolve_aligned_values(pkg, argv[3], task, endpoint_profile, answer);
  answer.set("task_sha256", Json::string(digest(normalized)));
  if (mode == "resolve" || review) {
    std::cout << canonical(answer) << '\n';
    return 0;
  }
  const auto dir = fs::absolute(argv[5]);
  if (check_gap) {
    const auto job = fs::canonical(dir);
    classify_file_build_decision(task, answer);
    const auto checked = checked_file_refusal(job, argv[3], task, identity, answer);
    bool exported = false;
    for (const auto &entry : fs::directory_iterator(job)) {
      const auto name = entry.path().filename();
      if (name == verified_file_batch) {
        check(file_gap_export_requested(), "Set UNLLM_BEHAVIOUR_DISCOVERY_MODULE for file gap readback");
        verify_file_gap(file_gap_experiments(), job, pkg, argv[3], std::getenv("UNLLM_BEHAVIOUR_DISCOVERY_MODULE"),
                        task_bytes, checked, endpoint_path, endpoint_pin);
        exported = true;
      } else
        check(name == "decision.json" || name == "gap.json", "Unexpected artifact in refused build");
    }
    check(exported || !file_gap_export_requested(), "Missing configured file gap referral");
    std::cout << canonical(checked) << '\n';
    return 0;
  }
  if (build_prefix) {
    check(relational_update_task(task) && answer["native_row_prefix"].is_object() &&
              answer["status"].text() == "no_qualified_provider",
          "A row prefix needs a verified reader and a checked destination miss");
    check(fs::create_directory(dir), "Use a fresh prefix directory");
    verify_bundle(pkg, argv[3]);
    save(dir / "decision.json", canonical(answer));
    const auto plan = emit_lf_row_pipeline(task, answer, dir);
    const BuildPackageExclusion exclusion{task[excluded_build_package.key].text(),
        task["admission"][excluded_build_package.obligations]};
    compile(pkg / "bundle", dir, plan, row_prefix_driver, transfer_packages, {"-pipe", "-Os"}, Deadline::max(), exclusion);
    const auto receipt = binding_admission::object({
        {"schema", Json::string("unllm.row-prefix/1")}, {"catalog_sha256", answer["package"]},
        {"task_sha256", answer["task_sha256"]},
        {"program_sha256", Json::string(binding_admission::file_pin(dir / "program"))},
        {"destination_gap_id", Json::string(digest(identity))},
        {"application_delivered", Json::boolean(false)}});
    save(dir / "prefix.json", canonical(receipt));
    return 0;
  }
  classify_file_build_decision(task, answer);
  const auto preparation = prepared_build
      ? plan_prepared_projection(task, identity, answer, pinned_json(argv[7], argv[8]), argv[8])
      : PreparedTypedProjection{};
  if (prepared_build)
    answer.set("qualification_preparation", preparation.decision);
  check(fs::create_directory(dir), "Use a fresh build directory");
  save(dir / "decision.json", canonical(answer));
  if (answer["status"].text() != "selected" && !preparation.selected()) {
    write_gap(dir, identity, answer, answer["status"].text());
    if (mode == "build" && !prepared_build && !identity.null() && file_gap_export_requested()) {
      try {
        const auto job = fs::canonical(dir);
        const auto checked = checked_file_refusal(job, argv[3], task, identity, answer);
        const auto files = file_gap_manifest(file_gap_experiments(), job, pkg, argv[3],
                                             std::getenv("UNLLM_BEHAVIOUR_DISCOVERY_MODULE"),
                                             task_bytes, checked, endpoint_path, endpoint_pin);
        publish_file_gap(job, task_bytes, files);
      } catch (const std::exception &error) {
        std::cerr << "File gap referral: " << error.what() << '\n';
      }
    }
    return 2;
  }
  verify_bundle(pkg, argv[3]);
  auto chosen = answer["eligible"];
  const auto *added_provider = conditional.selected.null() ? nullptr : &conditional.provider;
  const auto qualified_selection = answer["relation_reader_lookup"]["qualified_typed_reader"]["selected"];
  const auto projection = qualified_selection.is_object()
      ? prepare_qualified_typed_reader({pkg, pinned_json(pkg / "manifest.json", argv[3])}, qualified_selection)
      : preparation;
  const auto record_guard = requested_record_guard(task);
  const auto bounded = unllm::native::record_guard_facts(record_guard).upper.has_value();
  Json plan;
  try {
    const auto builder = fs::canonical("/proc/self/exe").parent_path();
    if (projection.selected()) {
      plan = emit_prepared_projection(task, projection, dir, qualified_selection.is_object());
    } else if (answer.contains("native_row_pipeline")) {
      check(endpoint_build, "Row pipeline needs the reviewed LF reader");
      plan = emit_lf_row_pipeline(task, answer, dir);
    } else if (answer.contains("native_synthesis")) {
      const auto manifest = pinned_json(pkg / "manifest.json", argv[3]);
      const auto rows = from_package(pkg, manifest["files"], "bundle/providers/contracts.json")["providers"];
      plan = emit_synthesized_run(rows, task, answer, dir);
    } else if (stable_run_representatives_task(task)) {
      const auto writer = answer["sequence_file_lookup"]["writer"];
      check(endpoint_build && writer["implementation"].text() == "native_ascii_lf" && chosen.size() == 1,
            "Run representative build needs a reviewed selection and native LF output");
      const auto requirement = binding_admission::object({
          {"outcome", chosen.at(0)["effect"]}, {"parameters", task["parameters"]},
          {"uncovered", Json::array()}, {"native_lf_output", Json::string("printable_ascii_lf")}});
      plan = emit_requirements(pkg / "bundle", builder, dir, required_text(task, "input_type"),
                               required_text(task, "output_type"), requirement, chosen)["providers"].at(0);
    } else if (ordered_positions_task(task) || preprocessed_measurement_task(task) || aligned_group_task(task)) {
      check(endpoint_build, "File composition requires reviewed endpoints");
      auto branches = Json::array(), candidates = Json::array();
      std::set<std::string> seen;
      for (const auto &binding : chosen.items()) {
        auto branch = Json::object();
        branch.set("outcome", binding["effect"]);
        branch.set("parameters", task["parameters"]);
        branches.push(branch);
        if (seen.insert(required_text(binding, "id")).second) candidates.push(binding);
      }
      auto requirement = Json::object();
      if (aligned_group_task(task)) {
        check(added_provider && branches.size() == 0, "Grouping requires a reviewed transform and native reduction");
        requirement.set(group_reduce, task["operation"][group_reduce]);
      } else if (preprocessed_measurement_task(task)) {
        check(added_provider && branches.size() == 1, "Measurement needs a trusted record transform and one measured vector");
        requirement.set("per_record_result", branches.at(0));
      } else {
        requirement.set("ordered_results", branches);
      }
      if (aligned) requirement.set(aligned_values, task["operation"][aligned_values]);
      requirement.set("uncovered", Json::array());
      if (zip_record_source(task)) {
        const auto reader = answer["archive_reader_review"]["selected"]["raw"];
        requirement.set("input_source", binding_admission::object({
            {"outcome", Json::string(required_text(reader, "effect"))},
            {"parameters", Json::object()}}));
        candidates.push(reader);
      }
      if (!record_guard.null()) requirement.set("record_guard", record_guard);
      if (added_provider)
        requirement.set("preprocess", binding_admission::object({
            {"outcome", added_provider->binding["effect"]}, {"parameters", Json::object()}}));
      plan = emit_requirements(pkg / "bundle", builder,
                               dir, required_text(task, "input_type"), required_text(task, "output_type"),
                               requirement, candidates, {}, {}, false, added_provider)
                 ["providers"].at(0);
    } else if (!record_guard.null()) {
      auto requirement = binding_admission::object({
          {"outcome", chosen.at(0)["effect"]}, {"parameters", task["parameters"]},
          {"uncovered", Json::array()}, {"record_guard", record_guard}});
      plan = emit_requirements(pkg / "bundle", builder, dir, required_text(task, "input_type"),
                               required_text(task, "output_type"), requirement, chosen)
                 ["providers"].at(0);
    } else {
      plan = emit(pkg / "bundle", builder, dir, required_text(task, "input_type"),
                required_text(task, "output_type"),
                required_text(chosen.at(0), "effect"), task["parameters"],
                chosen)["providers"]
               .at(0);
    }
    check(plan["status"].text() == "complete" && plan["uncovered"].is_array() &&
              !plan["uncovered"].size(),
          "Incomplete program plan");
    if (answer.contains("input_domain_evidence"))
      check(plan["plan"]["steps"].size() &&
                plan["plan"]["steps"].at(0)["provider"].text() ==
                    answer["input_domain_evidence"]["connector"].text(),
            "File plan did not use the verified domain reader");
    if (reviewed_build)
      check(plan["plan"]["steps"].size() &&
                plan["plan"]["steps"].at(0)["provider"].text() ==
                    required_text(answer["input_record_claim_evidence"], "connector"),
            "File plan did not use the verified framing reader");
    if (endpoint_build && !answer.contains("native_row_pipeline")) {
      const auto steps = plan["plan"]["steps"];
      const auto reader = zip_record_source(task)
          ? required_text(answer["archive_reader_review"]["selected"]["raw"], "id")
          : required_text(answer["input_record_claim_evidence"], "connector");
      const std::size_t first_result = added_provider ? 2 : 1;
      const bool native_lf = stable_run_representatives_task(task);
      const auto sink = steps.at(steps.size() - 1);
      check(steps.size() == chosen.size() + first_result + 1 + (aligned ? 2 : 0) &&
                steps.at(0)["provider"].text() == reader &&
                (native_lf ? (sink["implementation"].text() == "native_ascii_lf" &&
                              sink["provider"].null() && sink["from"].text() == "strings" &&
                              sink["to"].text() == "out:text/plain")
                           : sink["provider"].text() == required_text(answer["output_endpoint_evidence"], "connector")),
            "File plan differs from the verified endpoints or result count");
      for (std::size_t i = 0; i < chosen.size(); ++i)
        check(steps.at(i + first_result)["provider"].text() == required_text(chosen.at(i), "id"),
              "File plan differs from the selected result order");
      if (ordered_positions_task(task))
        check(plan["plan"]["kind"].text() == "ordered_results", "Missing ordered result collection");
      if (preprocessed_measurement_task(task))
        check(plan["plan"]["kind"].text() == "per_record_result", "Missing ordered measurement vector");
      if (aligned) {
        const auto companion = answer["aligned_values_lookup"], flow = plan["plan"][aligned_values];
        check(companion["status"].text() == "verified_available" &&
                  flow["reader"]["provider"].text() == companion["proof"]["connector"].text() &&
                  canonical(flow["reader"]["binding"]) == canonical(companion["binding"]) &&
                  canonical(flow["required"]) == canonical(task["operation"][aligned_values]) &&
                  canonical(steps.at(steps.size() - 3)) == canonical(flow["reader"]) &&
                  canonical(steps.at(steps.size() - 2)) == canonical(flow["projection"]),
              "File plan did not use the verified aligned reader and projection");
        if (aligned_group_task(task)) {
          const auto reduction = flow["projection"];
          check(plan["plan"]["kind"].text() == aligned_group_sum &&
                    reduction["implementation"].text() == "native_group_reduce" &&
                    canonical(reduction["contract"]) == canonical(task["operation"][group_reduce]) &&
                    canonical(reduction["alignment"]) == canonical(flow["required"]["alignment"]) &&
                    reduction["key_value"].text() == "transformed" &&
                    reduction["integer_values"].text() == "values",
                "Emitted group reduction differs from the admitted aligned-input contract");
        }
        save(dir / "aligned-values-proof.json", canonical(binding_admission::object({
            {"catalog_sha256", answer["package"]}, {"task_sha256", answer["task_sha256"]},
            {"lookup", companion}, {"flow", flow},
            {"source_sha256", Json::string(sha256(required_text(plan, "source")))},
            {"plan_sha256", Json::string(digest(plan["plan"]))}})));
      }
    }
    const auto guard = record_review::verified_guard(task, answer, plan);
    if (bounded) {
      const auto admission = task["admission"];
      save(dir / "record-size-proof.json", canonical(binding_admission::object({
          {"catalog_sha256", answer["package"]}, {"task_sha256", answer["task_sha256"]},
          {"obligation_ids", admission[task["input"].contains("record_guard")
                                          ? "input_record_guard_obligations"
                                          : "input_domain_obligations"]},
          {"reader_evidence", answer["input_record_claim_evidence"]},
          {"flow", guard}, {"source_sha256", Json::string(sha256(required_text(plan, "source")))}})));
    }
    if (added_provider) {
      const auto proof = verified_conditional_flow(conditional, task, answer, plan, guard);
      save(dir / "conditional-argument-proof.json", canonical(proof));
    }
    if (review_domains) {
      const binding_admission::Package package{pkg, pinned_json(pkg / "manifest.json", argv[3])};
      const auto receipt = pinned_json(argv[10], argv[11]);
      const auto proof = record_review::pending_domains(package, receipt, argv[11], answer, plan, guard, argv[8]);
      if (compare_record_review)
        check(canonical(proof) == canonical(pinned_json(argv[13], argv[14])),
              "Saved record-domain review differs from the actual reader, call edges or guard");
      save(dir / "record-domain-review.json", canonical(proof));
    }
  } catch (const std::exception &) {
    write_gap(dir, identity, answer, "planning_failed");
    throw;
  }
  try {
    const auto driver = projection.selected() || endpoint_build ||
                        answer[output_write_failure.key].text() == preserve_on_write_failure
                            ? transactional_file_driver : default_file_driver;
    const BuildPackageExclusion exclusion{task[excluded_build_package.key].text(),
        task["admission"][excluded_build_package.obligations]};
    Args compile_options;
    if (answer.contains("native_row_pipeline")) {
      compile_options.push_back("-pipe");
      compile_options.push_back("-Os");
    }
    if (bounded || added_provider || answer.contains("native_row_pipeline") || stable_run_representatives_task(task))
      compile_options.push_back("-DUNLLM_REQUIRE_DISTINCT_IO");
    if (added_provider && reported_zip_records(task))
      compile_options.push_back("-DUNLLM_UTF8_ARCHIVE_PATHNAMES");
    if (aligned)
      compile_options.push_back("-DUNLLM_ALIGNED_VALUES");
    if (projection.selected())
      compile_options = stage_prepared_projection(projection, dir);
    compile(pkg / "bundle", dir, plan, driver, projection.selected() ? Args{"Qt6Core"} : transfer_packages,
            compile_options, Deadline::max(), exclusion, added_provider, projection.compiler.string());
    if (preparation.selected()) {
      const auto file_hash = [](const fs::path &path) { return Json::string(binding_admission::file_pin(path)); };
      auto files = Json::object();
      for (const auto &name : {"decision.json", "emission.json", "compiler-argv.json", "link-packages.json",
                               "component.hpp", "main.cpp", "program", prepared_row_header})
        files.set(name, file_hash(dir / name));
      const std::string library = "prepared-reader/" + required_text(preparation.binding, "library");
      files.set(library, file_hash(dir / library));
      const std::string runtime = "prepared-reader/runtime/lib/libsqlite3.so.0";
      files.set(runtime, file_hash(dir / runtime));
      const auto evidence = binding_admission::object({
          {"schema", Json::string("unllm.typed-projection-compile/1")},
          {"status", Json::string("compiled_unexecuted")}, {"preparation", preparation.decision},
          {"catalog_sha256", answer["package"]}, {"task_sha256", answer["task_sha256"]},
          {"gap_id", Json::string(digest(identity))}, {"builder_sha256", file_hash(fs::canonical("/proc/self/exe"))},
          {"reader_invocations", Json::number(0)}, {"files", files}});
      save(dir / "qualification-preparation.json", canonical(evidence));
    }
    if (review_domains) {
      const auto evidence = binding_admission::object({
          {"program_sha256", Json::string(binding_admission::file_pin(dir / "program"))},
          {"record_domain_review_sha256", Json::string(binding_admission::file_pin(dir / "record-domain-review.json"))}});
      save(dir / "record-domain-program.json", canonical(evidence));
    }
  } catch (const std::exception &) {
    write_gap(dir, identity, answer, "build_failed");
    throw;
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

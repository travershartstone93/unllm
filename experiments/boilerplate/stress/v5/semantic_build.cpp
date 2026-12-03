// H1 consumer of reviewed per-port claims. Selection never receives an expected
// provider.
#include "capability_gap.h"
#include "installed_file_build.h"
#include "package_record.h"
#include "pinned_database.h"
#include "reviewed_file_endpoints.h"
#include "reviewed_record_map.h"
#include "transactional_file_driver.h"
#include "transfer_support.h"
#include "../../integrated/record_guard_emit.h"
#include <iostream>
#include <map>
#include <set>
using namespace v5;
namespace {
Json from_package(const fs::path &pkg, const Json &files,
                  const std::string &name) {
  return pinned_json(pkg / name, required_text(files, name));
}
bool validate_port(const Json &spec, bool bounded) {
  if (!bounded) fields_only(spec, {"port", "role", "unit", "unit_status", "cardinality"});
  required_text(spec, "port");
  for (auto key : {"role", "unit", "cardinality"})
    if (spec.contains(key))
      required_text(spec, key);
  if (!spec.contains("unit_status"))
    return true;
  const auto status = required_text(spec, "unit_status");
  if (spec.contains("unit") ||
      (status != "not-applicable" && status != "unknown"))
    throw Unsupported(
        "Use a named unit, not-applicable, or an unresolved unit");
  return status != "unknown";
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
Json resolve(const fs::path &pkg, const std::string &pin, const Json &task, const Json &guard) {
  fields_only(task, {"version", "input", "output", "input_type", "output_type",
                     "parameters", "admission"});
  check(task["version"].text() == "unllm.semantic-task/1",
        "Unsupported task version");
  const auto in = task["input"], out = task["output"];
  required_text(task, "input_type");
  required_text(task, "output_type");
  // This pilot admits only nullary transforms. Never silently drop a requested
  // parameter.
  fields_only(task["parameters"], {});
  auto decision = Json::object(), eligible = Json::array(),
       considered = Json::array();
  decision.set("eligible", eligible);
  decision.set("considered", considered);
  auto unrecognized = Json::array();
  decision.set("unrecognized", unrecognized);
  decision.set("search_complete", Json::boolean(false));
  decision.set("package", Json::string(pin));
  auto finish = [&](const std::string &status) {
    decision.set("status", Json::string(status));
    return decision;
  };
  const auto manifest = pinned_json(pkg / "manifest.json", pin);
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Unsupported package");
  const bool input_known = validate_port(in, !guard.null()), output_known = validate_port(out, !guard.null());
  if (!input_known || !output_known)
    return finish("clarify");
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
    for (std::string direction : {"input", "output"})
      if (task[direction].contains(field) &&
          !vocabulary[names].contains(task[direction][field].text()))
        unrecognized.push(Json::string(direction + "." + field));
  }
  const auto facts = from_package(pkg, files, "semantic-ports.json");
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
  Json families;
  const auto family = manifest["interfaces"]["family_semantic_observations"];
  if (in["port"].text() == "strings" && out["port"].text() == "strings" && family.is_object()) {
    check(family["version"].text() == "unllm.family-semantic-observations/1" &&
              family["ports"].text() == view["contracts"].text(),
          "Unsupported family semantic observation view");
    families = package.json(required_text(family, "evidence"));
    check(families["schema"].text() == family["version"].text(), "Family observation schema differs");
  }
  if (!guard.null()) decision.set("record_guard_requirement", guard);
  PinnedDatabase db(pkg / "contracts.sqlite",
                    required_text(files, "contracts.sqlite"));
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
  bool insufficient = false;
  std::map<std::string, Json> bounded_maps;
  PinnedEvidence order_witnesses(pkg, files);
  for (auto &[id, record] : records) {
    check(record.contains("input") && record.contains("output"),
          "Incomplete two-port projection");
    auto wrong = Json::array(), unknown = Json::array();
    compare_port(in, record["input"], "input", wrong, unknown);
    compare_port(out, record["output"], "output", wrong, unknown);
    if (!wrong.size() && !unknown.size()) {
      if (in["port"].text() == "strings" && out["port"].text() == "strings" &&
          record["output"]["cardinality"].text() == "per_input_item") {
        auto proof = reviewed_bounded_record_map(package, db.get(), available,
                                                 families[record["binding"].text()], bindings.at(id),
                                                 contracts.at(id), guard);
        if (proof.null()) unknown.push(Json::string("bounded_record_map"));
        else bounded_maps.emplace(record["binding"].text(), proof);
      } else if (out.contains("order") &&
                 reviewed_record_order(contracts.at(id), bindings.at(id), order_witnesses).null()) {
        unknown.push(Json::string("output.order"));
      }
    }
    auto diag = Json::object();
    diag.set("binding", record["binding"]);
    diag.set("provider", record["provider"]);
    diag.set("mismatches", wrong);
    diag.set("unknown", unknown);
    considered.push(diag);
    if (!wrong.size() && !unknown.size())
      eligible.push(bindings.at(id));
    if (!wrong.size() && unknown.size())
      insufficient = true;
  }
  decision.set("search_complete", Json::boolean(true));
  if (eligible.size() == 1) {
    const auto id = eligible.at(0)["id"].text();
    if (bounded_maps.contains(id)) decision.set("bounded_record_map", bounded_maps.at(id));
    return finish("selected");
  }
  if (eligible.size() > 1)
    return finish("ambiguous");
  if (!records.size())
    return finish("no_qualified_provider");
  return finish(insufficient ? "missing_evidence" : "incompatible");
}
} // namespace
int main(int argc, char **argv) try {
  if (argc == 4 && std::string_view(argv[1]) == "--installed")
    return installed_file_build(argv[2], argv[3]);
  if (argc == 7 && std::string_view(argv[1]) == "--review-request")
    return review_installed_file(argv[2], std::string_view(argv[3]) == "archive",
                                 std::string_view(argv[4]) == "json", argv[5], argv[6]);
  check(argc == 5 || argc == 6 || argc == 9, "Usage: v5-semantic-build resolve PACKAGE PIN "
                                "TASK | build PACKAGE PIN TASK NEW_DIRECTORY [--reviewed-endpoints PROFILE PIN]");
  std::string mode = argv[1];
  const bool with_endpoints = argc == 9 && std::string_view(argv[6]) == "--reviewed-endpoints";
  check((mode == "resolve" && argc == 5) || (mode == "build" && (argc == 6 || with_endpoints)),
        "Invalid command or argument count");
  const auto pkg = fs::canonical(argv[2]);
  const auto task = Json::parse(read_file(argv[4], 64 * 1024));
  const auto identity = admitted_identity(task);
  const auto normalized = identity.null() ? task : replay_admission(identity);
  const auto guard = bounded_file_task(task) ? validate_bounded_file_task(task) : Json{};
  check(!with_endpoints || !guard.null(), "Endpoint profile requires a confirmed bounded file goal");
  // Validate the original envelope before any normalization can remove fields.
  auto answer = resolve(pkg, argv[3], task, guard);
  answer.set("task_sha256", Json::string(digest(normalized)));
  if (mode == "resolve") {
    std::cout << canonical(answer) << '\n';
    return 0;
  }
  const auto dir = fs::absolute(argv[5]);
  check(fs::create_directory(dir), "Use a fresh build directory");
  if (!task["output"].contains("role") &&
      answer["status"].text() != "ambiguous") {
    answer.set("status", Json::string("clarify"));
    answer.set("question", Json::string("What should the output measure?"));
  } else if (answer["unrecognized"].size()) {
    answer.set("status", Json::string("unsupported_semantics"));
  }
  auto reader = Json{}, writer = Json{};
  if (!guard.null() && answer["status"].text() == "selected") {
    try {
      check(with_endpoints, "Selected bounded file goal requires reviewed endpoints");
      const auto path = fs::canonical(argv[7]);
      const auto profile = pinned_json(path, argv[8]);
      fields_only(profile, {"schema", "catalog_sha256", "compiler", "qualification_parent_sha256",
                            "reader_stage", "reader_claim", "writer_stage", "writer_replay", "writer_runtime"});
      const binding_admission::Package package{pkg, pinned_json(pkg / "manifest.json", argv[3])};
      const auto status = package.manifest["status"].text();
      check(profile["schema"].text() == "unllm.file-build-profile/1" &&
                profile["catalog_sha256"].text() == argv[3] &&
                (status == "local staged review" || status == "local additive staged review"),
            "File-build profile requires the exact reviewed catalog generation");
      const auto rows = package.json("bundle/providers/contracts.json")["providers"];
      reader = reviewed_file_reader(package, task,
          endpoint_connector(rows, "in:" + required_text(task, "input_type"),
                             required_text(task["input"], "port")), profile, path.parent_path());
      writer = reviewed_file_writer(package, rows, task, profile, path.parent_path());
      answer.set("input_record_claim_evidence", reader);
      answer.set("output_endpoint_evidence", writer);
    } catch (const std::exception &error) {
      answer.set("status", Json::string("missing_evidence"));
      answer.set("input_record_diagnostic", Json::string(error.what()));
    }
  }
  save(dir / "decision.json", canonical(answer));
  if (answer["status"].text() != "selected") {
    write_gap(dir, identity, answer, answer["status"].text());
    return 2;
  }
  verify_bundle(pkg, argv[3]);
  auto chosen = answer["eligible"];
  Json plan;
  try {
    const auto bin = fs::canonical("/proc/self/exe").parent_path();
    if (!guard.null()) {
      const auto requirements = binding_admission::object({
          {"outcome", chosen.at(0)["effect"]}, {"parameters", task["parameters"]},
          {"uncovered", Json::array()}, {"record_guard", guard}});
      auto candidates = Json::array();
      for (const auto &row : {reader["raw"], chosen.at(0), writer["raw"]}) candidates.push(row);
      plan = emit_requirements(pkg / "bundle", bin, dir, required_text(task, "input_type"),
                               required_text(task, "output_type"), requirements,
                               candidates, {}, {}, false, false)["providers"].at(0);
      const auto steps = plan["plan"]["steps"];
      check(steps.size() == 3 && steps.at(0)["provider"].text() == reader["raw"]["id"].text() &&
                steps.at(1)["provider"].text() == chosen.at(0)["id"].text() &&
                steps.at(2)["provider"].text() == writer["raw"]["id"].text(),
            "File plan differs from the reviewed reader, operation and writer");
      const auto flow = record_guard_flow(guard, steps, false, "value_1");
      const auto source = required_text(plan, "source");
      check(canonical(flow) == canonical(plan["plan"]["record_guard"]) &&
                source.find(record_guard_call("value_1", guard)) != source.npos,
            "File plan did not enforce its confirmed byte limit");
      save(dir / "record-size-proof.json", canonical(binding_admission::object({
          {"catalog_sha256", answer["package"]}, {"task_sha256", answer["task_sha256"]},
          {"flow", flow}, {"source_sha256", Json::string(sha256(source))}})));
    } else {
      plan = emit(pkg / "bundle", bin, dir, required_text(task, "input_type"),
                  required_text(task, "output_type"), required_text(chosen.at(0), "effect"),
                  task["parameters"], chosen)["providers"].at(0);
    }
    check(plan["status"].text() == "complete" && plan["uncovered"].is_array() &&
              !plan["uncovered"].size(),
          "Incomplete program plan");
  } catch (const std::exception &) {
    write_gap(dir, identity, answer, "planning_failed");
    throw;
  }
  try {
    if (guard.null()) compile(pkg / "bundle", dir, plan);
    else compile(pkg / "bundle", dir, plan, transactional_file_driver, transfer_packages,
                 {"-DUNLLM_REQUIRE_DISTINCT_IO"});
  } catch (const std::exception &) {
    write_gap(dir, identity, answer, "build_failed");
    throw;
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

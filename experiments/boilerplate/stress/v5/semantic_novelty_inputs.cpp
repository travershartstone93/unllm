#include "semantic_novelty.h"
#include "standard_program_evidence.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace v5::novelty {
namespace {
using bulk_acceptance::absolute_file;
using bulk_acceptance::document;
using bulk_acceptance::equal;
using bulk_acceptance::is_pin;
using bulk_acceptance::open_catalog;
using bulk_acceptance::package_file;
using binding_admission::Package;

Json array(std::initializer_list<Json> args) {
  auto result = Json::array();
  for (const auto &value : args) result.push(value);
  return result;
}

Json pinned_member(const Package &pkg, const std::string &name) {
  return pinned_json(package_file(pkg, name), pkg.pin(name));
}

Json locator(const Json &pin, const std::string &member, const std::string &id) {
  return object({{"artifact", pin}, {"member", s(member)}, {"case_id", s(id)}});
}

Record make_record(std::string id, std::string origin, std::string operation, std::string profile,
                   std::string state, const Json &domain, const Json &source) {
  Record result;
  result.id = std::move(id);
  result.origin = std::move(origin);
  result.operation = std::move(operation);
  result.profile = std::move(profile);
  result.evidence_state = std::move(state);
  result.domain = domain;
  result.provenance = source;
  add_alias(result, s(result.operation));
  return result;
}

bool scalar_tuple(const Json &args) {
  if (!args.is_array()) return false;
  return std::ranges::all_of(args.items(), [](const auto &v) {
    return v.is_number() || v.is_string() || v.is_boolean();
  });
}

std::string formula_protocol(const Json &row, const Json &arguments) {
  const auto syntax = row["standard"]["syntax"].text();
  std::string roles;
  std::string word;
  std::set<std::string> tokens;
  for (const unsigned char ch : syntax + " ") {
    if (std::isalpha(ch)) word += static_cast<char>(std::tolower(ch));
    else if (!word.empty()) { tokens.insert(word); word.clear(); }
  }
  for (const auto *term : {"date", "dateparam", "time", "duration", "reference", "complex", "criteria", "currency", "unit"})
    if (tokens.contains(term)) roles += std::string("/") + term;
  if (!roles.empty()) return "openformula-contextual/1" + roles;
  return scalar_tuple(arguments) ? "positional-scalars/1" : "openformula-boxed-range/1";
}

void add_probe(Record &record, const Json &args, const Json &value, const Json &evidence,
               const std::string &protocol, const std::string &outcome = "value", double radius = 0) {
  check(args.is_array() && std::isfinite(radius) && radius >= 0, "Unsupported typed comparison evidence");
  record.probes.push_back({args, value, evidence, protocol, outcome, radius});
}

void standard_probe(Record &row, const Json &args, const Json &values, const Json &evidence,
                    bool preserve_lisp_numeric_kind = false) {
  check(args.is_array() && values.is_array(), "Standard probes require ordered arguments and return values");
  const auto output = values.size() == 1 ? values.at(0) : object({{"ordered_standard_values", values}});
  add_probe(row, args, output, evidence, preserve_lisp_numeric_kind ? "standard-lisp-values/1" :
            scalar_tuple(args) ? "positional-scalars/1" : "standard-tagged-values/1");
}

// These adapters only expose the typed subset of actual retained outputs.
// Opaque or contextual input still has an exact-wire observation.
bool measured_program(Record &row, const Json &candidate, const Json &spec, const Json &actual, const Json &evidence) {
  const auto profile = candidate["profile"]["id"].text();
  if (profile == "jq-json-program-file/1") {
    const auto request = Json::parse(spec["bytes"].text());
    if (!request.contains("input") || !request["arguments"].is_array()) return false;
    auto args = array({request["input"]});
    for (const auto &arg : request["arguments"].items()) args.push(arg);
    add_probe(row, args, actual, evidence, scalar_tuple(args) ? "positional-scalars/1" : "jq-json-input/1");
    return true;
  }
  const auto standard = profile == "standard-program-file/1";
  const auto boxed = candidate["boxed"].is_object();
  if (!standard && !boxed) return false;
  const auto input = Json::parse(spec["bytes"].text());
  if (input["schema"].text() != (standard ? "unllm.standard-arguments/1" : "unllm.boxed-formula-input/1") ||
      actual["schema"].text() != (standard ? "unllm.standard-results/1" : "unllm.boxed-formula-output/1") ||
      !input["rows"].is_array() || !actual["rows"].is_array() || input["rows"].size() != actual["rows"].size())
    return false;
  const auto declaration = candidate["declaration"]["independent_reference"];
  if (boxed && declaration["standard"]["syntax"].text().empty()) return false;
  auto staged = row;
  for (std::size_t i = 0; i < input["rows"].size(); ++i) {
    const auto given = input["rows"].at(i), returned = actual["rows"].at(i);
    if (!given["id"].is_string() || !equal(given["id"], returned["id"]) || !given["arguments"].is_array() ||
        (standard ? !returned["values"].is_array() : !returned.contains("value"))) return false;
    auto case_evidence = evidence.clone();
    case_evidence.set("row_id", given["id"]);
    if (standard) standard_probe(staged, given["arguments"], returned["values"], case_evidence);
    else add_probe(staged, given["arguments"], returned["value"], case_evidence, formula_protocol(declaration, given["arguments"]));
  }
  row.probes = std::move(staged.probes);
  return true;
}

std::optional<int64_t> decimal(const Json &input) {
  const auto text = input.text();
  int64_t integer = 0;
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), integer);
  if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
      std::to_string(integer) != text) return {};
  return integer;
}


std::optional<double> floating_radius(const Json &mode, double number) {
  const auto name = mode["mode"].text();
  if (mode.null() || name == "equal_binary64" || name == "equal_numeric") return 0.0;
  if (name == "go_tolerance" && mode["relative_to"].text() == "observed" && mode["strict"].flag()) {
    const auto text = mode["epsilon_decimal"].text();
    double epsilon = 0;
    const auto p = std::from_chars(text.data(), text.data() + text.size(), epsilon);
    if (p.ec == std::errc{} && p.ptr == text.data() + text.size() && epsilon > 0 && epsilon <= 1e-6)
      return epsilon * (number == 0 ? 1 : std::abs(number));
  }
  if (name == "gsl_absolute_plus_relative" && mode["absolute"].is_number() && mode["relative"].is_number()) {
    const auto a = mode["absolute"].real(), r = mode["relative"].real();
    if (a >= 0 && a <= 1e-6 && r > 0 && r <= 1e-6) return a + r * std::abs(number);
  }
  return {};
}

bool measured_numeric(Record &r, const Json &candidate, const Json &spec, const Json &actual,
                      const Json &evidence) {
  const auto profile = candidate["profile"];
  const auto mode = profile["id"].text();
  if (mode != "gmp-integer" && (mode != "native-abi-batch" || profile["method"].text() != "math")) return false;
  const auto args = Json::parse(spec["bytes"].text());
  if (mode == "gmp-integer" && args.is_array() && actual.is_array() && actual.size() == 1) {
    auto decoded = Json::array();
    for (const auto &item : args.items()) {
      const auto val = decimal(item);
      if (!val) return false;
      decoded.push(Json::number(*val));
    }
    const auto value = decimal(actual.at(0));
    if (!value) return false;
    add_probe(r, decoded, Json::number(*value), evidence, "positional-scalars/1");
    return true;
  }
  if (mode != "native-abi-batch" || profile["method"].text() != "math" ||
      !args.is_array() || !actual.is_array() || args.size() != actual.size() ||
      args.size() != spec["native_comparators"].size()) return false;
  bool decoded_at_least_one = false;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (!args.at(i).is_array()) continue;
    auto decoded = Json::array();
    for (const auto &arg : args.at(i).items()) {
      if (arg.is_integer()) decoded.push(arg);
      else if (const auto val = hex64(arg)) decoded.push(Json::real(*val));
    }
    const auto value = hex64(actual.at(i));
    if (decoded.size() != args.at(i).size() || !value) continue;
    const auto radius = floating_radius(spec["native_comparators"].at(i), *value);
    if (!radius) continue;
    auto item = evidence.clone();
    item.set("batch_index", n(i));
    add_probe(r, decoded, Json::real(*value), item, "positional-scalars/1", "value", *radius);
    decoded_at_least_one = true;
  }
  return decoded_at_least_one;
}

void load_catalog(std::vector<Record> &records, std::map<std::string, std::size_t> &qualified,
                  const Json &ref, const std::string &role, Json &sources, bool extended = false) {
  const auto pkg = open_catalog(ref);
  const auto manifest = required_text(ref, "sha256");
  const auto rows = bulk_acceptance::index(pinned_member(pkg, "bundle/providers/contracts.json")["providers"], "id");
  const auto entries = bulk_acceptance::exact_inventory(pkg);
  std::set<std::string> admitted;
  for (const auto &[logical, entry] : entries) {
    const auto binding = entry["binding"], key = binding["key"];
    const auto bind = required_text(key, "binding_id");
    const auto raw = rows.at(bind);
    check(is_pin(logical) && digest(key) == logical && digest(raw) == binding["binding_sha256"].text() &&
              equal(raw["from"], key["from"]) && equal(raw["to"], key["to"]) && equal(raw["brick"], key["component_id"]),
          "Baseline raw binding differs from qualified identity");
    admitted.insert(bind);
    const auto contract_path = required_text(entry, "contract");
    check(pkg.pin(contract_path) == binding["contract_sha256"].text() &&
              pkg.pin(required_text(entry, "manifest")) == entry["manifest_sha256"].text(),
          "Baseline contract or qualification manifest crossed its publication pin");
    const auto contract = pinned_member(pkg, contract_path);
    const auto id = "binding/" + logical + "/" + required_text(binding, "contract_sha256");
    const auto inserted = qualified.emplace(id, records.size());
    if (!inserted.second) {
      records.at(inserted.first->second).provenance["views"].push(ref);
      continue;
    }
    const auto dir = fs::path(required_text(entry, "manifest")).parent_path();
    const auto scope_path = (dir / "scope.json").string(), standalone_path = (dir / "standalone.json").string();
    const auto candidate = pkg.manifest["files"].contains(scope_path) ? pinned_member(pkg, scope_path)["candidate"] : Json{};
    const auto interface = contract["interface"], profile = candidate["profile"];
    auto info = object({{"views", array({ref})}, {"contract", s(contract_path)}, {"binding", binding}});
    auto domain = object({{"structural", array({interface["structural_input"], interface["structural_output"]})},
                          {"semantic", array({interface["semantic_input"], interface["semantic_output"]})},
                          {"qualification_scope", contract["qualification"]["scope"]}, {"profile", profile}});
    auto row = make_record(id, role, required_text(contract, "capability_id"),
                           profile["id"].text("reviewed-row"), "qualified_metadata", domain, info);
    add_alias(row, binding["effect"]);
    add_alias(row, binding["call"]);
    add_alias(row, candidate["declaration"]["symbol"]);
    add_alias(row, profile["meaning"]);
    if (extended && candidate["standard_program"].is_object()) {
      const auto scope = candidate["standard_program"];
      add_alias(row, scope["operation"]);
      add_alias(row, scope["standard_anchor"]);
      row.domain.set("standard_program", scope["signature"]);
    }
    const auto fp = contract["fingerprint"];
    if (is_pin(fp["suite_sha256"].text()) && is_pin(fp["observations_sha256"].text()))
      row.fingerprint = digest(array({fp["suite_sha256"], fp["observations_sha256"]}));
    if (pkg.manifest["files"].contains(standalone_path)) {
      const auto direct = pinned_member(pkg, standalone_path);
      const auto detached = pinned_member(pkg, required_text(entry, "manifest"));
      check(detached["files"]["standalone.json"].text() == pkg.pin(standalone_path),
            "Measured baseline case differs from detached evidence");
      if (direct["candidate_executed"].flag() && direct["exit"].integer(-1) == 0) {
        const auto cases = direct["cases"];
        std::map<std::string, Json> by_input;
        for (const auto &item : cases.items())
          if (item["bytes"].is_string()) by_input.emplace(sha256(item["bytes"].text()), item);
        for (const auto &seen : direct["observations"].items()) {
          const auto hash = seen["input_sha256"].text();
          if (!is_pin(hash) || !seen.contains("value")) continue;
          const auto evidence = locator(ref, standalone_path, hash);
          const auto matching = by_input.find(hash);
          const auto code = seen["exit"].integer(-1);
          const auto value = seen["value"];
          if (code == 0 && matching != by_input.end() &&
              (measured_numeric(row, candidate, matching->second, value, evidence) ||
               (extended && measured_program(row, candidate, matching->second, value, evidence)))) continue;
          add_probe(row, array({s(hash)}),
                    code == 0 ? value : object({{"exit", seen["exit"]}, {"diagnostic", seen["diagnostic"]}}), evidence,
                    "exact-file-bytes/1:" + interface["structural_input"].text() + ":" + interface["structural_output"].text(),
                    code == 0 ? "value" : "process_refusal");
        }
        row.evidence_state = row.probes.empty() ? "qualified_opaque_observations" : "qualified_measured_observations";
      }
    }
    records.push_back(std::move(row));
  }
  for (const auto &[id, raw] : rows) {
    if (admitted.contains(id)) continue;
    auto row = make_record("raw/" + manifest + "/" + id, role + "_raw", raw["effect"].text(id),
                           "raw-call", "unqualified_lead",
                           object({{"from", raw["from"]}, {"to", raw["to"]}, {"parameters", raw["args"]}}),
                           object({{"catalog", ref}, {"raw", raw}}));
    add_alias(row, raw["call"]);
    records.push_back(std::move(row));
  }
  sources.push(object({{"role", s(role)}, {"input", ref}, {"raw_rows", n(rows.size())}, {"exact_rows", n(entries.size())}}));
}

void load_formula(std::vector<Record> &records, const Json &config, Json &sources) {
  const auto proposal = document(config["proposal"]), reference = document(config["reference"]);
  const auto standard = proposal["standard"];
  check(proposal["schema"].text() == "unllm.program-openformula-worker-proposal/1" &&
            reference["schema"].text() == "unllm.program-openformula-discovery/1" &&
            equal(proposal["reference_manifest_sha256"], config["reference"]["sha256"]) &&
            equal(reference["source_archive_sha256"], proposal["source_archive_sha256"]) &&
            equal(standard, reference["standard"]) &&
            equal(proposal["counts"]["target_executions"], n(0)) && equal(reference["counts"]["target_executions"], n(0)) &&
            equal(proposal["counts"]["ordinary_eligible"], n(0)), "OpenFormula proposal crosses the independent source evidence");
  (void)absolute_file(standard);
  const auto declarations = bulk_acceptance::index(reference["declarations"], "candidate_id");
  std::size_t operations = 0, probes = 0;
  for (const auto &[name, projection] : proposal["proposed"].members()) {
    const auto id = required_text(projection, "candidate_id");
    const auto &original = declarations.at(id);
    for (const auto *key : {"standard", "definition", "registration", "entry", "callback", "argument_abi", "cases"})
      check(equal(projection[key], original[key]), "OpenFormula proposal crosses frozen declaration " + name + " " + key);
    const auto norm = original["standard"];
    check(name == required_text(norm, "operation") && original["callback_mode"].text() == "boxed_values" &&
              original["signed_descriptor_exported"].flag() && equal(norm["sha256"], standard["sha256"]),
          "Unproved boxed OpenFormula declaration: " + name);
    auto row = make_record("openformula/" + id, "incoming_openformula", name, "boxed-value",
        "independent_reference_only", object({{"syntax", norm["syntax"]}, {"result", norm["result"]},
            {"argument_abi", original["argument_abi"]}, {"limits", s("finite observed witness inputs; runtime domain pending")}}),
        object({{"proposal", config["proposal"]}, {"reference", config["reference"]}, {"candidate_id", s(id)},
                {"standard", norm}, {"entry", original["entry"]}, {"callback_definition", original["definition"]}}));
    row.anchor = "openformula/" + required_text(norm, "sha256") + "/" + required_text(norm, "section");
    add_alias(row, original["registered_name"]);
    add_alias(row, original["callback"]);
    std::set<std::string> case_ids;
    for (const auto &entry : original["cases"].items()) {
      const auto case_id = required_text(entry, "id");
      check(is_pin(case_id) && case_ids.insert(case_id).second && entry.contains("expected"),
            "Unkeyed independent formula case: " + name);
      const auto args = entry["arguments"], value = entry["expected"];
      const bool error = value.is_object() && value["error"].is_string();
      add_probe(row, args, value, locator(config["reference"], id, case_id),
                formula_protocol(original, args), error ? "spreadsheet_error" : "value");
      ++probes;
    }
    ++operations;
    records.push_back(std::move(row));
  }
  check(equal(n(operations), config["count"]), "OpenFormula proposal denominator differs");
  sources.push(object({{"role", s("incoming_openformula")}, {"input", config}, {"selected", n(operations)}, {"probes", n(probes)}}));
}

void load_json_parts(std::vector<Record> &records, const Json &config, Json &sources) {
  const auto part = document(config["manifest"]);
  check(part["schema"].text() == "unllm.jq-program-native-parts/1" && equal(part["native_target_calls"], n(0)) &&
            equal(part["qualified_or_staged"], n(0)), "Expected read-only jq reference inventory");
  (void)absolute_file(part["input"]["independent_reference"]);
  std::size_t selected = 0, observed = 0, excluded = 0;
  auto dispositions = Json::object();
  for (const auto &item : part["declarations"].items()) {
    const auto state = required_text(item, "disposition");
    dispositions.set(state, n(dispositions[state].integer() + 1));
    if (state != "prepared_reference_and_native_closure") { ++excluded; continue; }
    const auto name = required_text(item, "name"), callback = required_text(item, "callback");
    for (const auto *file : {"program", "shared_object", "runtime", "source"})
      (void)absolute_file(item["materialization"][file]);
    check(equal(item["materialization"]["direct_callback"], item["callback"]), "jq source closure crossed its function");
    const auto independent = document(item["reference"]);
    check(independent.is_array() && equal(n(independent.size()), item["observations"]) &&
              item["distinct_results"].integer() >= 2, "jq positive reference denominator differs");
    auto row = make_record("jq/" + name, "incoming_json_parts", name, "jv-native-record",
        "independent_reference_and_compiled_part",
        object({{"arguments_after_input", item["arguments"]}, {"limits", s("one JSON input value and literal JSON arguments; only retained successful inputs observed")}}),
        object({{"manifest", config["manifest"]}, {"reference", item["reference"]}, {"manual", item["manual"]},
                {"source_member_sha256", part["source_member_sha256"]}, {"program", item["materialization"]["program"]}}));
    add_alias(row, s(callback));
    row.anchor = "jq/" + required_text(part, "source_member_sha256") + "/" + callback;
    for (const auto &case_ : independent.items()) {
      const auto call = case_["case"];
      check(call.contains("input") && call["arguments"].is_array() && case_.contains("result") &&
                equal(n(call["arguments"].size()), item["arguments"]), "Invalid jq reference invocation");
      auto args = array({call["input"]});
      for (const auto &arg : call["arguments"].items()) args.push(arg);
      add_probe(row, args, case_["result"], locator(item["reference"], name, digest(call)),
                scalar_tuple(args) ? "positional-scalars/1" : "jq-json-input/1");
      ++observed;
    }
    ++selected;
    records.push_back(std::move(row));
  }
  check(equal(n(selected), config["count"]) && equal(n(observed), config["observations"]),
        "jq positive prepared cohort differs from its handoff");
  sources.push(object({{"role", s("incoming_json_parts")}, {"input", config}, {"selected", n(selected)},
                       {"probes", n(observed)}, {"excluded", n(excluded)}, {"dispositions", dispositions}}));
}

void load_reserved(std::vector<Record> &records, const Json &ref, Json &sources) {
  const auto doc = document(ref);
  const auto schema = doc["schema"].text(), stamp = required_text(ref, "sha256");
  std::size_t count = 0, probes = 0;
  for (const auto &row : doc["proposed_worker_batch"].items()) {
    const auto id = required_text(row, "candidate_id"), group = required_text(row, "group");
    auto item = make_record("reserved/" + stamp + "/" + id, "reserved", group, "gsl-prepared-roster",
        "reserved_identity_only", object({{"family", row["family"]}, {"selected_cases", row["selected_case_ids"]}}),
        object({{"manifest", ref}, {"candidate_id", row["candidate_id"]}}));
    add_alias(item, row["symbol"]);
    records.push_back(std::move(item));
    ++count;
  }
  if (schema == "unllm.gsl-cumulative-worker-references/1") {
    for (const auto &[group, row] : doc["operations"].members()) {
      const auto id = required_text(row, "candidate_id");
      auto item = make_record("reserved/" + stamp + "/" + id, "reserved", group, required_text(row, "case_format"),
          "reserved_independent_scalar_or_statistics", object({{"declaration", row["declaration"]},
              {"precision_scope", row["discriminator"]}}), object({{"manifest", ref}, {"candidate_id", row["candidate_id"]}}));
      add_alias(item, row["symbol"]);
      for (const auto &probe : row["cases"].items()) {
        const auto expected = probe["expected"];
        const auto val = expected["value"];
        auto args = Json::array();
        for (const auto &arg : probe["inputs"].items()) {
          auto cell = object({{"name", arg["name"]}, {"type", arg["type"]}, {"value", arg["value"]}});
          args.push(cell);
        }
        if (args.size() == 0 || !val.is_number() || expected["status"]["value"].integer(-1) != 0) continue;
        const auto a = expected["absolute_tolerance"].is_number() ? expected["absolute_tolerance"].real() : 0;
        const auto r = expected["relative_tolerance"].is_number() ? expected["relative_tolerance"].real() : 0;
        const auto radius = a + r * std::abs(val.real());
        check(a >= 0 && r >= 0, "Reserved GSL comparison has negative tolerance");
        const auto signature = "gsl-reference/1:" + item.profile + ":" + expected["path"].text();
        add_probe(item, args, val, locator(ref, group, required_text(probe, "case_id")), signature, "value", radius);
        ++probes;
      }
      records.push_back(std::move(item));
      ++count;
    }
  } else if (schema == "unllm.gsl-array-worker-selection/1") {
    for (const auto *lane : {"gsl_proposed", "cblas_conditional"})
      for (const auto &[group, row] : doc[lane].members()) {
        const auto id = required_text(row, "candidate_id");
        auto item = make_record("reserved/" + stamp + "/" + id, "reserved", group, required_text(row, "case_format"),
            "reserved_array_state_oracle", object({{"domain", row["domain"]}, {"declaration", row["declaration"]},
                {"lane", s(lane)}}), object({{"manifest", ref}, {"candidate_id", row["candidate_id"]}}));
        add_alias(item, row["symbol"]);
        for (const auto &test : row["cases"].items()) {
          if (!test["arguments"].is_array() || !test.contains("expected") ||
              !test["complete_write_projection"].flag()) continue;
          auto value = object({{"result", test["expected"]}, {"status", test["expected_status"]},
                               {"unchanged_destination", test["rejects_unchanged_destination"]}});
          add_probe(item, test["arguments"], value, locator(ref, group, required_text(test, "case_id")),
                    "gsl-array-state/1:" + item.profile, "state_transition");
          ++probes;
        }
        records.push_back(std::move(item));
        ++count;
      }
  } else {
    check(doc["proposed_worker_batch"].is_array(), "Unknown reserved source schema");
  }
  sources.push(object({{"role", s("reserved")}, {"input", ref}, {"records", n(count)}, {"probes", n(probes)}}));
}

void load_development(std::vector<Record> &records, const Json &source, Json &sources) {
  const auto doc = document(source);
  check(doc["schema"].text() == "unllm.semantic-novelty-controls/1" && doc["records"].is_array() &&
            doc["records"].size() <= 64, "Malformed development novelty input");
  for (const auto &row : doc["records"].items()) {
    const auto id = required_text(row, "id"), role = required_text(row, "origin");
    check(role == "baseline_control" || role == "reserved_control" || role == "incoming_control",
          "Development input cannot claim a real catalog role");
    auto record = make_record(id, role, required_text(row, "operation"), required_text(row, "profile"),
        "development_only", row["domain"], object({{"fixture", source}}));
    record.anchor = row["anchor"].text();
    for (const auto &alias : row["aliases"].items()) add_alias(record, alias);
    for (const auto &probe : row["probes"].items())
      add_probe(record, probe["arguments"], probe["result"],
                locator(source, id, required_text(probe, "id")), required_text(probe, "protocol"),
                probe["outcome"].text("value"), probe["radius"].is_number() ? probe["radius"].real() : 0);
    records.push_back(std::move(record));
  }
  sources.push(object({{"role", s("development_controls")}, {"input", source}, {"records", n(doc["records"].size())}}));
}

void load_standard(std::vector<Record> &records, const Json &source, bool development, Json &sources,
                   const std::string &role = "incoming_standard_program") {
  const auto evidence = read_standard_program_evidence(source, development);
  std::size_t selected = 0, probes = 0, linked = 0;
  std::set<std::string> inspected;
  auto dispositions = Json::object(), details = Json::array();
  for (const auto &declaration : evidence.census["declarations"].items()) {
    const auto status = required_text(declaration, "disposition");
    const auto name = required_text(declaration, "name");
    check(inspected.insert(name).second, "Repeated standard source name");
    dispositions.set(status, n(dispositions[status].integer() + 1));
    if (status != "prepared_independent_reference") continue;
    const auto registration = declaration["registration"];
    const auto group = required_text(declaration, "operation_group"), symbol = required_text(registration, "symbol");
    const auto part = verify_standard_program_part(evidence, declaration);
    linked += !part.null();
    auto row = make_record("standard/" + group + "/" + symbol, role, group, "standard-program-file/1",
        development ? "development_reference_only" : part.null() ? "standard_reference_without_native_link" :
                      "independent_standard_reference_and_signed_native_link",
        declaration["domain"], object({{"reference", source["reference"]}, {"registration", registration},
          {"meaning", declaration["meaning"]}, {"effects", declaration["effects"]}, {"native_part", part},
          {"declaration_sha256", s(digest(declaration))}, {"development_only", b(development)}}));
    add_alias(row, declaration["name"]);
    add_alias(row, declaration["meaning"]["standard_name"]);
    add_alias(row, registration["symbol"]);
    const auto anchor = declaration["meaning"]["standard_name"].text();
    if (!development && !anchor.empty()) row.anchor = "common-lisp-standard/" + anchor;
    std::set<std::string> ids;
    const auto cases = declaration["cases"];
    check(cases.is_array() && cases.size() <= 256, "Standard reference cases exceed the audit bound");
    for (const auto &trial : cases.items()) {
      const auto id = required_text(trial, "id");
      check(ids.insert(id).second && trial["arguments"].is_array() && trial["values"].is_array(),
            "Repeated or malformed typed standard reference case");
      const auto origin = trial["origin"].text();
      check(development || (trial["source"].is_object() &&
          (origin == "ansi_literal_checked_in_sbcl" || origin == "ansi_projection_checked_in_sbcl" || origin == "sbcl_variation")),
          "Standard reference case has no independent source");
      auto authority = locator(source["reference"], name, id);
      authority.set("upstream", trial["source"]);
      authority.set("origin", trial["origin"]);
      standard_probe(row, trial["arguments"], trial["values"], authority, role == "standard_reference_comparator");
      ++probes;
    }
    details.push(object({{"declaration", s(name)}, {"linked", b(!part.null())}, {"witnesses", n(cases.size())}}));
    records.push_back(std::move(row));
    ++selected;
  }
  sources.push(object({{"role", s(role)}, {"input", source}, {"selected", n(selected)},
      {"probes", n(probes)}, {"native_links", n(linked)}, {"dispositions", dispositions}, {"rows", details}}));
}

void load_enrolled(std::vector<Record> &records, const Json &policy, Json &sources) {
  const auto config = policy["enrolled_batch"];
  const auto approval = document(config["launch"]);
  const auto decision = document(approval["decision"]);
  (void)absolute_file(approval["worker"]);
  const auto preflight = document(config["preflight"]), ledger = document(config["parent_replay"]);
  check(preflight["schema"].text() == "unllm.corpus-mining-preflight/1" &&
            equal(preflight["plan"], policy["plan"]) && equal(preflight["parent"], policy["baseline"]) &&
            equal(preflight["plan"], approval["plan"]) && equal(preflight["parent"], approval["parent"]) &&
            equal(preflight["worker_sha256"], approval["worker"]["sha256"]) &&
            equal(preflight["preflight_sha256"], approval["preflight_sha256"]) &&
            equal(preflight["candidate_attempts"], n(0)) &&
            equal(decision["eligible_jobs"], n(preflight["jobs"].size())) &&
            equal(decision["proposal"], policy["plan"]) && equal(decision["parent"], policy["baseline"]) &&
            equal(decision["limits"], approval["limits"]) &&
            equal(decision["worker_sha256"], approval["worker"]["sha256"]) &&
            equal(decision["preflight_sha256"], approval["preflight_sha256"]) &&
            equal(decision["production_activation"], b(false)) && decision["decision"].text() == "approved" &&
            decision["kind"].text() == "scored-corpus-batch", "Enrolled novelty input crosses the frozen approval");
  check(ledger["schema"].text() == "unllm.main-enrolled-sql-dispositions/1" &&
            equal(ledger["roster_sha256"], policy["plan"]["sha256"]) &&
            equal(ledger["catalog_sha256"], policy["baseline"]["sha256"]) &&
            ledger["jobs"].is_array() && ledger["jobs"].size() == preflight["jobs"].size(),
        "Enrolled novelty input crosses the ordinary replay ledger");
  const auto dispositions = bulk_acceptance::index(ledger["jobs"], "id");
  std::map<std::string, std::size_t> families;
  std::map<std::string, std::string> references, archive_members;
  std::size_t observations = 0, refused = 0;
  for (const auto &[id, job] : preflight["jobs"].members()) {
    const auto family = required_text(job, "family");
    const auto standard = job["standard_program"];
    const auto claim = job["source_claim"];
    const auto signature = standard["signature"], effects = standard["effects"];
    const auto operation = required_text(standard, "operation");
    const auto replay = dispositions.at(id);
    const auto goal = object({{"version", s("unllm.standard-program-goal/1")}, {"operation", standard["operation"]},
                             {"standard_sha256", standard["standard_sha256"]}, {"signature", signature}});
    check(equal(replay["family"], job["family"]) && equal(replay["operation"], standard["operation"]) &&
              is_pin(replay["goal_sha256"].text()) &&
              sha256(canonical(goal) + "\n") == replay["goal_sha256"].text() &&
              job["profile"]["id"].text() == "standard-program-file/1" &&
              (family == "ecl" || equal(signature, claim["signature"])), "Enrolled novelty crosses the ordered goal: " + id);
    auto info = object({{"preflight", config["preflight"]}, {"goal", goal}, {"goal_sha256", replay["goal_sha256"]},
                        {"declaration", job["declaration"]}, {"signed_archive", job["source"]["archive"]},
                        {"source_provenance", claim["origin"]}, {"raw_operation", job["operation"]},
                        {"canonical_source_anchor", standard["standard_anchor"]}, {"effects", effects},
                        {"original_semantics", job["semantics"]}, {"wire_status", replay["wire"]}});
    if (family == "ecl") info.set("standard_source", claim["standard"]);
    auto record = make_record(id, "incoming_enrolled_" + family, operation, job["profile"]["id"].text(),
                              "frozen_public_reference_only", signature, info);
    record.anchor = family == "ecl" ? "common-lisp-standard/" + operation : required_text(standard, "standard_anchor");
    add_alias(record, job["declaration"]["symbol"]);
    add_alias(record, claim["origin"]["independent_rule_review"]["semantic_group"]);
    const auto oracle = claim["oracle_classes"];
    for (const auto &item : oracle.items()) {
      const auto ref = item["reference"];
      if (ref.null()) {
        check(item["kind"].text() == "signed_upstream_literal", "Unknown enrolled row provenance");
        const auto where = item["origin"];
        const fs::path member = required_text(where, "member");
        const fs::path declared = required_text(job["declaration"], "member");
        check(!member.has_root_path() && member.lexically_normal() == member && *member.begin() != ".." &&
                  where["line"].integer() > 0, "Invalid enrolled signed literal locator");
        const auto archive = job["source"]["archive"];
        const auto location = (*declared.begin() / member).string();
        const auto key = required_text(archive, "sha256") + "/" + location;
        const auto member_pin = required_text(where, "sha256");
        const auto [previous, added] = archive_members.emplace(key, member_pin);
        if (added) {
          const auto path = absolute_file(archive);
          check(sha256(run({"bsdtar", "-xOf", path, location})) == member_pin,
                "Enrolled literal differs from its signed archive member");
        }
        check(previous->second == member_pin, "Enrolled literal changes its archive pin");
        continue;
      }
      const auto path = required_text(ref, "path"), pin = required_text(ref, "sha256");
      const auto [first, added] = references.emplace(path, pin);
      if (added) (void)absolute_file(ref);
      check(first->second == pin, "Enrolled row reference changed its digest");
    }
    const auto cases = job["cases"];
    check(cases.is_array() && cases.size() > 0 && cases.size() <= 16, "Invalid frozen enrolled cases");
    std::size_t row_number = 0;
    for (std::size_t i = 0; i < cases.size(); ++i) {
      const auto item = cases.at(i);
      const auto bytes = required_text(item, "bytes");
      if (item["refuse"].flag()) { ++refused; continue; }
      const auto args = Json::parse(bytes)["rows"], result = item["expected"]["rows"];
      check(args.is_array() && result.is_array() && args.size() == result.size(),
            "Enrolled reference crosses its file argument rows");
      for (std::size_t j = 0; j < args.size(); ++j) {
        const auto input = args.at(j), output = result.at(j);
        check(equal(input["id"], output["id"]) && input["id"].is_string(),
              "Enrolled reference changes ordered row identity");
        auto evidence = locator(config["preflight"], id, input["id"].text());
        evidence.set("file_index", n(i));
        if (row_number < oracle.size()) evidence.set("upstream", oracle.at(row_number));
        standard_probe(record, input["arguments"], output["values"], evidence, family == "ecl");
        ++row_number;
        ++observations;
      }
    }
    check(family == "ecl" || row_number == oracle.size(), "Enrolled SQL row provenance is incomplete: " + id);
    ++families[family];
    records.push_back(std::move(record));
  }
  auto counts = Json::object();
  for (const auto &[family, count] : families) counts.set(family, n(count));
  check(equal(counts, approval["job_counts"]), "Enrolled novelty source denominator differs");
  sources.push(object({{"role", s("incoming_enrolled_batch")}, {"input", config}, {"families", counts},
      {"probes", n(observations)}, {"refusals", n(refused)}, {"verified_reference_files", n(references.size())},
      {"verified_literal_archive_members", n(archive_members.size())}}));
}
} // namespace

std::vector<Record> load_records(const Json &policy, Json &sources) {
  std::vector<Record> records;
  if (!policy["development_controls"].null()) {
    check(policy.size() == 4, "Development controls must run in a separate policy");
    load_development(records, policy["development_controls"], sources);
    return records;
  }
  const auto plan = document(policy["plan"]);
  check(plan["schema"].text() == "unllm.corpus-mining-plan/1" &&
            equal(plan["qualification_baseline"], policy["baseline"]) &&
            equal(plan["comparison_catalogs"], policy["catalog_comparators"]) &&
            equal(plan["reserved_evidence"], policy["reserved"]),
        "Novelty policy crosses frozen catalog or exclusion scope");
  std::map<std::string, std::size_t> qualified;
  const auto standard_sources = policy["standard_sources"];
  const bool enrolled = policy["enrolled_batch"].is_object();
  const bool extended = standard_sources.is_array() || policy["additional_comparators"].is_array() || enrolled;
  load_catalog(records, qualified, policy["baseline"], "staged_baseline", sources, extended);
  for (const auto &ref : policy["catalog_comparators"].items())
    load_catalog(records, qualified, ref, "live_comparator", sources, extended);
  for (const auto &ref : policy["additional_comparators"].items())
    load_catalog(records, qualified, ref, "prior_staged_comparator", sources, true);
  for (const auto &ref : policy["reserved"].items()) load_reserved(records, ref, sources);
  if (!policy["openformula"].null()) load_formula(records, policy["openformula"], sources);
  if (!policy["json_parts"].null()) load_json_parts(records, policy["json_parts"], sources);
  for (const auto &source : standard_sources.items())
    load_standard(records, source, policy["standard_development"].flag(), sources);
  if (enrolled) {
    for (const auto &source : policy["standard_reference_comparators"].items()) {
      check(std::ranges::any_of(plan["sources"].items(), [&](const auto &pinned) {
        return equal(source, pinned) && pinned["kind"].text() == "standard_program_reference";
      }), "Enrolled standard reference crosses the approved plan");
      load_standard(records, source, false, sources, "standard_reference_comparator");
    }
    load_enrolled(records, policy, sources);
  }
  return records;
}
} // namespace v5::novelty

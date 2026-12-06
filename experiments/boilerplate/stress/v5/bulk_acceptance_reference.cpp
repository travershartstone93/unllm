#include "bulk_acceptance.h"
#include "boxed_formula_build.h"
#include "boxed_formula_transport.h"
#include "standard_program_build.h"
#include "standard_program_transport.h"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cctype>

namespace v5::bulk_acceptance {
namespace {
Json array(std::initializer_list<Json> rows) {
  auto result = Json::array();
  for (const auto &row : rows) result.push(row);
  return result;
}

using ArchiveMembers = std::map<std::string, std::pair<std::string, std::size_t>>;

const ArchiveMembers &archive_members(const Json &source, const Json &discovery) {
  static std::map<std::string, ArchiveMembers> cache;
  const auto ref = source["archive"];
  const fs::path path = required_text(ref, "path");
  const auto pin = required_text(ref, "sha256");
  const auto inventory = required_text(source["discovery"], "sha256");
  if (const auto found = cache.find(pin + inventory); found != cache.end()) return found->second;
  check(path.is_absolute() && fs::is_regular_file(path) && fs::file_size(path) <= 512 * 1024 * 1024 &&
            run({"/usr/bin/sha256sum", "--", path}).starts_with(pin + "  "),
        "Source archive bytes differ from the frozen input");
  std::set<std::string> wanted;
  for (const auto &row : discovery["declarations"].items()) {
    if (row["pending_reason"].is_string()) continue;
    for (const auto *name : {"closure", "semantic_evidence"})
      for (const auto &part : row[name].items()) wanted.insert(required_text(part, "member"));
    const auto domain_source = row["input_domain"]["source"];
    if (domain_source["member"].is_string()) wanted.insert(domain_source["member"].text());
  }
  check(wanted.size() <= 8192, "Source evidence exceeds the archive-member bound");
  ArchiveMembers result;
  std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
  check(reader && archive_read_support_filter_gzip(reader.get()) == ARCHIVE_OK &&
            archive_read_support_filter_xz(reader.get()) == ARCHIVE_OK &&
            archive_read_support_filter_zstd(reader.get()) == ARCHIVE_OK &&
            archive_read_support_format_tar(reader.get()) == ARCHIVE_OK &&
            archive_read_open_filename(reader.get(), path.c_str(), 65536) == ARCHIVE_OK,
        "Cannot open pinned program archive");
  archive_entry *entry = nullptr;
  std::size_t total = 0;
  int status;
  while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
    std::string name = archive_entry_pathname(entry);
    if (name.starts_with("./")) name.erase(0, 2);
    if (!wanted.contains(name)) continue;
    const auto size = archive_entry_size(entry);
    check(size >= 0 && size <= 512 * 1024 && archive_entry_filetype(entry) == AE_IFREG &&
              !archive_entry_hardlink(entry) && !result.contains(name) &&
              total + size <= 32 * 1024 * 1024, "Archive evidence member is unbounded or ambiguous");
    std::string content(size, '\0');
    for (std::size_t read = 0; read < content.size();) {
      const auto got = archive_read_data(reader.get(), content.data() + read, content.size() - read);
      check(got > 0, "Incomplete archived evidence member");
      read += got;
    }
    total += size;
    result.emplace(name, std::pair{sha256(content), 1 + std::ranges::count(content, '\n')});
  }
  check(status == ARCHIVE_EOF, "Archive readback stopped before EOF");
  return cache.emplace(pin + inventory, std::move(result)).first->second;
}

void check_location(const ArchiveMembers &archive, const Json &location, bool line) {
  const auto it = archive.find(required_text(location, "member"));
  const auto offset = location["line"].integer();
  check(it != archive.end() && it->second.first == required_text(location, "sha256") &&
            (!line || (offset > 0 && equal(n(offset), location["line"]) &&
                       static_cast<std::size_t>(offset) <= it->second.second)),
        "Source evidence locator does not match the archive member");
}

bool domain_accepts(const Json &domain, const std::string &hex, const std::string &bytes) {
  if (bytes.size() > static_cast<std::size_t>(domain["maximum_bytes"].integer())) return false;
  if (domain["kind"].text() == "octets") return true;
  if (domain["kind"].text() == "ascii")
    return std::ranges::all_of(bytes, [](unsigned char value) { return value < 128; });
  return std::ranges::any_of(domain["values"].items(), [&](const Json &value) { return value.text() == hex; });
}

Json stdlib_request(const Json &row) {
  const auto sequence = row["args"].at(0)["kind"].text() == "receiver";
  auto args = Json::array(), storage = Json::array(), observe = Json::array(), expected = Json::array();
  for (const auto &field : row["expected"].items()) {
    auto projection = Json::object();
    for (const auto &[key, value] : field.members())
      if (key != "expected" && key != "expected_line" && key != "assertion_line") projection.set(key, value);
    observe.push(projection);
    const auto kind = required_text(field, "kind");
    expected.push(kind == "bool" || kind == "container_empty" ? b(field["expected"].integer() != 0) : field["expected"]);
  }
  for (const auto &slot : row["buffers"].items()) storage.push(slot["initial"]);
  const auto generation = sequence ? row["buffers"].at(0)["source_generation"] : n(0);
  for (const auto &arg : row["args"].items()) {
    const auto kind = required_text(arg, "kind");
    if (kind == "receiver") continue;
    if (kind == "iterator") {
      if (sequence) check(equal(arg["source_generation"], generation), "Crossed independent iterator generation");
      args.push(sequence ? array({arg["buffer"], generation, arg["offset"]}) : array({arg["buffer"], arg["offset"]}));
    } else {
      check(kind == "int", "Unsupported historical reference argument: " + kind);
      args.push(arg["value"]);
    }
  }
  if (!sequence)
    return object({{"input", object({{"args", args}, {"storage", storage}, {"observe", observe}})}, {"expected", expected}});
  const auto step = object({{"receiver", n(0)}, {"generation", generation}, {"args", args}, {"observe", observe}});
  const auto input = object({{"receiver", n(0)}, {"generation", generation}, {"initial", storage.at(0)}, {"steps", array({step})}});
  return object({{"input", input}, {"expected", array({object({{"receiver", n(0)},
      {"generation", n(generation.integer() + 1)}, {"values", expected}})})}});
}
} // namespace

Reference stdlib_reference(const Json &candidate, const Json &tests, const Json &policy) {
  const auto profile = tests["profiles"][required_text(candidate, "profile_id")];
  const auto group = required_text(profile, "operation");
  check(group == candidate["profile"]["meaning"].text() &&
            profile["symbol"].text() == candidate["declaration"]["symbol"].text() &&
            profile["cases"].is_array(), "Crossed independent standard-library profile");
  const auto reference = index(profile["cases"], "case_id");
  auto inputs = Json::array(), expected = Json::array();
  std::set<std::string> seen;
  for (const auto &selected : candidate["native_cases"].items()) {
    const auto id = required_text(selected, "case_id");
    const auto match = reference.find(id);
    check(seen.insert(id).second && match != reference.end() && equal(match->second, selected) &&
              selected["proof"]["expected_origin"].text() == "signed_source_assertion",
          "Historical typed case differs from independent source");
    const auto sample = stdlib_request(match->second);
    inputs.push(sample["input"]);
    expected.push(sample["expected"]);
  }
  check(seen.size() >= 2 && seen.size() <= 64, "Historical control needs 2 to 64 independent probes");
  auto cases = array({object({{"input_bytes", s(canonical(inputs))}, {"expected", expected},
                              {"witnesses", n(seen.size())}})});
  return {cases, policy["stdlib_reference"], group, "public_api"};
}

Reference standard_reference(const Json &candidate, const StandardProgramEvidence &source) {
  const auto scope = candidate["standard_program"], frozen = source.source["reference"];
  const bool derived = !candidate["source_claim"].null();
  const auto group = derived ? required_text(candidate["semantics"], "operation") : required_text(scope, "operation");
  const auto declaration = candidate["declaration"];
  const auto symbol = required_text(declaration, "symbol");
  Json selected;
  for (const auto &entry : source.census["declarations"].items()) {
    if (entry["operation_group"].text() != group || entry["registration"]["symbol"].text() != symbol) continue;
    check(selected.null(), "Ambiguous standard source declaration");
    selected = entry;
  }
  check(!selected.null() && selected["disposition"].text() == "prepared_independent_reference",
        "No independently evidenced standard operation for this declaration");
  const auto service = verify_standard_program_part(source, selected);
  const auto registration = selected["registration"];
  const auto parts = source.native_parts;
  const auto runtime = scope["runtime"];
  Json proved_domain;
  if (derived) {
    const auto proved = verify_standard_predicate_scope(source, selected, service);
    check(equal(scope, proved["standard_program"]) && equal(declaration, proved["declaration"]) &&
              equal(candidate["source_claim"], proved["source_claim"]) && equal(candidate["operation"], proved["effect"]) &&
              equal(candidate["materialization"]["files"]["part.so"], service["service"]) &&
              equal(candidate["materialization"]["files"][required_text(parts, "soname")], service["library"]),
          "Source-derived standard candidate crosses its independently verified predicate scope");
    proved_domain = proved["input_domain"];
  } else {
    check(equal(scope["reference"], frozen) && equal(scope["standard_anchor"], selected["meaning"]["standard_name"]) &&
              equal(scope["effects"], selected["effects"]) && equal(declaration["line"], registration["line"]) &&
              equal(declaration["member"], registration["member"]),
          "Standard scope crosses the reference registration");
  }
  check(!service.null() && is_pin(scope["standard_sha256"].text()) &&
            equal(candidate["source"]["archive"]["sha256"], parts["source"]["sha256"]) &&
            runtime["entry"].text() == "part.so" && runtime["files"].size() == 2 &&
            equal(runtime["files"]["part.so"], service["service"]["sha256"]) &&
            equal(runtime["files"][required_text(parts, "soname")], service["library"]["sha256"]),
        "Qualified standard scope crosses the independent declaration or native closure");
  const auto signature = scope["signature"];
  const auto arity = service["arity"].integer();
  check(arity >= 0 ? signature["required"].integer() == arity && signature["arguments"].size() == static_cast<std::size_t>(arity) :
                    signature["required"].integer() >= -arity - 1 && signature["arguments"].size() <= 12,
        "Standard scope disagrees with source arity");
  auto goal = object({{"version", s(standard_goal_version)}, {"operation", scope["operation"]},
      {"signature", signature}, {"standard_sha256", scope["standard_sha256"]}});
  const auto domain = selected["domain"];
  const auto arity_scope = domain["arity"];
  check(domain.is_object() && arity_scope["minimum"].is_integer() && arity_scope["maximum"].is_integer() &&
            signature["required"].integer() >= arity_scope["minimum"].integer() &&
            signature["arguments"].size() <= static_cast<std::size_t>(arity_scope["maximum"].integer(-1)),
        "Standard signature exceeds the independent reference arity");
  using namespace unllm::standard_program;
  const auto typed = signature_from(unllm::standard_program::document(QByteArray::fromStdString(signature.dump())));
  const auto wrap = [](const char *version, const Json &rows) {
    return object({{"schema", s(version)}, {"rows", rows}});
  };
  std::set<std::string> ids, distinguishing_inputs, results;
  auto input = Json::array(), output = Json::array(), held = Json::array();
  const auto cases = selected["cases"];
  check(cases.is_array() && cases.size() >= 2 && cases.size() <= 256, "Standard reference witness count is outside its bound");
  for (const auto &trial : cases.items()) {
    const auto id = required_text(trial, "id"), origin = required_text(trial, "origin");
    const auto locator = trial["source"];
    check(ids.insert(id).second && trial["arguments"].is_array() && trial["values"].is_array() &&
              (origin == "ansi_literal_checked_in_sbcl" || origin == "ansi_projection_checked_in_sbcl" || origin == "sbcl_variation") &&
              locator["line"].integer() > 0 && is_pin(locator["sha256"].text()) && !locator["member"].text().empty(),
          "Standard witness lacks an independent case identity");
    const auto given = object({{"id", trial["id"]}, {"arguments", trial["arguments"]}});
    const auto wanted = object({{"id", trial["id"]}, {"values", trial["values"]}});
    try {
      const auto row_ids = validate_file(QByteArray::fromStdString(canonical(wrap(input_schema, array({given})))), typed);
      (void)validate_file(QByteArray::fromStdString(canonical(wrap(output_schema, array({wanted})))), typed, &row_ids);
    } catch (const std::runtime_error &error) {
      held.push(object({{"id", trial["id"]}, {"reason", s(error.what())}, {"source", locator}}));
      continue;
    }
    distinguishing_inputs.insert(canonical(trial["arguments"]));
    results.insert(canonical(trial["values"]));
    input.push(given);
    output.push(wanted);
  }
  check(distinguishing_inputs.size() >= 2 && results.size() >= 2,
        "Standard scope lacks two independent distinguishing cases in the admitted profile");
  const auto inputs = wrap(input_schema, input), outputs = wrap(output_schema, output);
  auto malformed = wrap(input_schema, array({object({{"id", s("invalid")}, {"arguments", Json{}}})}));
  auto tests = array({object({{"input_bytes", s(canonical(inputs))}, {"expected", outputs}, {"witnesses", n(input.size())},
      {"format", s("standard_json")}}), object({{"input_bytes", s(canonical(malformed))}, {"refuse", b(true)}, {"witnesses", n(0)}})});
  const bool reference_domain_verified = domain["kind"].text() != "finite_witnesses" &&
      equal(domain["consumer_signature"], signature) && held.size() == 0 && domain["source"].is_object() &&
      is_pin(domain["source"]["sha256"].text()) && domain["source"]["line"].integer() > 0;
  if (derived) {
    check(held.size() == 0 && results == std::set<std::string>{"[null]", "[true]"},
          "Bounded standard predicate lacks independently observed false and true results");
    tests.push(object({{"input_bytes", s(canonical(malformed))}, {"refuse", b(true)}, {"destination_present", b(false)},
        {"witnesses", n(0)}}));
  }
  const auto verified_domain = derived ? proved_domain : reference_domain_verified ? domain : Json{};
  const auto identity = object({{"reference", frozen}, {"declaration_sha256", s(digest(selected))}, {"registration", registration},
      {"native_part", service}, {"goal", goal}, {"domain", domain}, {"out_of_scope_cases", held},
      {"input_domain", verified_domain}, {"input_domain_status", s(verified_domain.null() ? "finite_grid_only" : "source_bound")},
      {"scenario", object({{"input", inputs}, {"output", outputs}})}});
  return {tests, identity, group, "structured_standard_program"};
}

Reference json_part_reference(const Json &candidate, const Json &plan) {
  const auto source = binding_admission::exact_row(plan["sources"], "package", "jq");
  const auto primary = document(source["discovery"]), repeat = document(source["repeat"]);
  const auto meaning = required_text(candidate["semantics"], "operation");
  const auto row = binding_admission::exact_row(primary["declarations"], "name", meaning);
  const auto repeated = binding_admission::exact_row(repeat["declarations"], "name", meaning);
  const auto declaration = candidate["declaration"], material = candidate["materialization"];
  check(primary["schema"].text() == "unllm.jq-program-native-parts/1" &&
            equal(primary["schema"], repeat["schema"]) && equal(primary["native_target_calls"], n(0)) &&
            equal(repeat["native_target_calls"], n(0)) &&
            row["disposition"].text() == "prepared_reference_and_native_closure" &&
            equal(row["disposition"], repeated["disposition"]) && equal(row["callback"], repeated["callback"]) &&
            equal(row["materialization"], material) && equal(row["callback"], declaration["symbol"]) &&
            equal(row["manual"], declaration["manual"]) && equal(row["definition_line"], declaration["line"]) &&
            equal(row["reference"], declaration["independent_reference"]) &&
            equal(primary["manual_member"], declaration["manual_member"]) &&
            equal(primary["manual_sha256"], declaration["manual_sha256"]) &&
            equal(primary["source_member"], declaration["member"]) &&
            equal(primary["source_member_sha256"], declaration["source_sha256"]) &&
            equal(primary["input"]["source"], candidate["source"]["archive"]) &&
            equal(candidate["source"]["signed_binary"], source["signed_jq"]) &&
            equal(primary["input"]["independent_reference"]["sha256"], repeat["input"]["independent_reference"]["sha256"]),
        "JSON program crosses the pinned declaration, oracle or source runtime");
  for (const auto *part : {"file_service", "runtime", "source", "shared_object"})
    check(equal(material[part]["sha256"], repeated["materialization"][part]["sha256"]) &&
              is_pin(material[part]["sha256"].text()), "Repeated JSON materialization differs");
  const auto independent = document(row["reference"]);
  check(independent.is_array() && independent.size() >= 2 && independent.size() <= 512 &&
            equal(n(independent.size()), row["observations"]) &&
            equal(row["reference"]["sha256"], repeated["reference"]["sha256"]),
        "JSON witnesses cross the pinned independent reference");
  auto cases = Json::array();
  std::set<std::string> inputs, outputs;
  for (const auto &item : independent.items()) {
    const auto invocation = item["case"];
    const auto input = canonical(invocation);
    check(input.size() <= 4096 && invocation.is_object() && invocation.contains("input") &&
              invocation["arguments"].is_array() && equal(n(invocation["arguments"].size()), row["arguments"]) &&
              item.contains("result") && inputs.insert(input).second, "Malformed or duplicate JSON witness");
    outputs.insert(canonical(item["result"]));
    cases.push(object({{"input_bytes", s(input)}, {"expected", item["result"]}, {"format", s("json_program")},
                       {"witnesses", n(1)}}));
  }
  check(outputs.size() >= 2, "JSON witnesses lack distinct results");
  cases.push(object({{"input_bytes", s("[]")}, {"refuse", b(true)}, {"witnesses", n(0)}}));
  return {cases, object({{"discovery", source["discovery"]}, {"oracle", row["reference"]}, {"operation", s(meaning)},
      {"callback", row["callback"]}, {"source_member_sha256", primary["source_member_sha256"]},
      {"input_domain", object({{"protocol", s("bounded-json-value-and-ordered-arguments/1")},
          {"arguments_after_input", row["arguments"]}, {"maximum_bytes", n(4096)}})}}),
      "jq." + meaning, "structured_json_program"};
}

Args json_part_runtime(const Package &package, const Json &candidate) {
  const auto material = candidate["materialization"];
  const auto service = required_text(material["file_service"], "sha256");
  check(is_pin(service), "Invalid JSON runtime directory identity");
  const auto prefix = "bundle/runtime/json-parts/" + service + "/";
  const auto file = package_file(package, prefix + "file-part.so");
  const auto runtime = package_file(package, prefix + "libjq.so.1");
  check(package.pin(prefix + "file-part.so") == service && binding_admission::file_pin(file) == service &&
            package.pin(prefix + "libjq.so.1") == material["runtime"]["sha256"].text() &&
            binding_admission::file_pin(runtime) == material["runtime"]["sha256"].text(),
        "Packaged JSON program crosses the pinned native runtime");
  return {"--dir", "/opt/brick-json", "--dir", "/opt/brick-json/" + service,
          "--ro-bind", file.string(), "/opt/brick-json/" + service + "/file-part.so",
          "--ro-bind", runtime.string(), "/opt/brick-json/" + service + "/libjq.so.1"};
}

Reference source_reference(const Json &candidate, const Json &plan) {
  const auto source = binding_admission::exact_row(plan["sources"], "package", required_text(candidate, "family"));
  check(equal(candidate["source"], source), "Selected program source differs from frozen plan");
  const auto discovery = document(source["discovery"]);
  check(discovery["schema"].text() == "unllm.program-source-discovery/1" &&
            discovery["source_archive_sha256"].text() == source["archive"]["sha256"].text(),
        "Program inventory crosses the frozen source archive");
  const auto declaration = candidate["declaration"];
  Json match;
  for (const auto &row : discovery["declarations"].items()) {
    const auto entry = row["entry"];
    if (!equal(entry["member"], declaration["member"]) || !equal(entry["symbol"], declaration["symbol"]) ||
        !equal(entry["line"], declaration["line"])) continue;
    check(match.null(), "Ambiguous frozen source declaration");
    match = row;
  }
  const auto material = candidate["materialized"], rule = match["reference"];
  const auto group = required_text(match["semantics"], "operation");
  check(!match.null() && !match["pending_reason"].is_string() &&
            match["abi"].text() == candidate["profile"]["abi"].text() && equal(match["semantics"], candidate["semantics"]) &&
            equal(match["closure"], material["original_members"]) && equal(match["semantic_evidence"], material["semantic_evidence"]) &&
            equal(rule["source"], material["reference"]) && equal(rule["origin"], material["reference_origin"]) &&
            sha256(required_text(material, "text")) == material["sha256"].text() &&
            group == candidate["profile"]["meaning"].text() &&
            equal(candidate["profile"]["from"], match["semantics"]["input_mime"]) &&
            equal(declaration["archive_sha256"], source["archive"]["sha256"]),
        "Program case/effect/closure differs from the frozen declaration");
  check(rule["origin"].text() == "independent_implementation" || rule["origin"].text() == "normative_test_corpus",
        "Program has no independent reference");
  const auto oracle = document(rule["source"]);
  check(oracle["schema"].text() == "unllm.program-independent-cases/1" &&
            equal(oracle["origin"], rule["origin"]) && equal(oracle["operations"][group], rule["cases"]),
        "Program expected bytes do not join the independent case source");
  check(!equal(rule["source"]["sha256"], source["archive"]["sha256"]),
        "Program source cannot supply its own independent reference");
  const auto &archive = archive_members(source, discovery);
  for (const auto &location : match["closure"].items()) check_location(archive, location, false);
  for (const auto &location : match["semantic_evidence"].items()) check_location(archive, location, true);
  const auto domain = match["input_domain"];
  const auto kind = domain["kind"].text();
  if (!domain.null()) {
    check(equal(domain, candidate["input_domain"]) && (kind == "octets" || kind == "ascii" || kind == "finite") &&
              domain["maximum_bytes"].is_integer() && domain["maximum_bytes"].integer() > 0 &&
              domain["maximum_bytes"].integer() <= 4096, "Unsupported or crossed source input domain");
    check_location(archive, domain["source"], true);
    if (kind == "finite") {
      const auto proof = document(domain["complete_domain_proof"]);
      check(proof["schema"].text() == "unllm.program-input-domain/1" &&
                equal(proof["source"], domain["source"]) && equal(proof["values"], domain["values"]),
            "Finite program domain lacks complete source proof");
    }
  }
  auto cases = Json::array();
  std::set<std::string> inputs, outputs;
  bool non_identity = false;
  for (const auto &row : rule["cases"].items()) {
    check(row["line"].integer() > 0 && row["input_hex"].is_string() && row["output_hex"].is_string(),
          "Witness lacks a pinned source position or bytes");
    const auto in = decode_hex(row["input_hex"].text()), out = decode_hex(row["output_hex"].text());
    check(in.size() <= 4096 && out.size() <= 4096 && inputs.insert(in).second, "Duplicate or oversized independent witness");
    check(domain.null() || domain_accepts(domain, row["input_hex"].text(), in), "Independent witness is outside the source domain");
    outputs.insert(out);
    non_identity = non_identity || in != out;
    cases.push(object({{"input_hex", row["input_hex"]}, {"expected", row["output_hex"]}, {"witnesses", n(1)}}));
  }
  check(inputs.size() >= 2 && inputs.size() <= 32 && outputs.size() >= 2 && non_identity,
        "Program witnesses do not distinguish identity and constant output");
  if (!domain.null()) {
    std::size_t refusals = 0;
    for (const auto &test : candidate["cases"].items()) {
      if (!test["refuse"].flag()) continue;
      const auto hex = test["bytes_hex"].text();
      check(!domain_accepts(domain, hex, decode_hex(hex)), "Refusal witness is inside the reviewed domain");
      cases.push(object({{"input_hex", s(hex)}, {"refuse", b(true)}, {"witnesses", n(0)}}));
      ++refusals;
    }
    check(refusals == 1, "Expected one out-of-domain preservation control");
  }
  return {cases, object({{"discovery", source["discovery"]}, {"oracle", rule["source"]},
                         {"input_domain", domain}, {"operation", s(group)}}), group, "source_module"};
}
} // namespace v5::bulk_acceptance


namespace v5::bulk_acceptance {
Reference boxed_reference(const Json &candidate, const Json &discovery, const Json &reference_pin) {
  const auto &box = candidate["boxed"];
  const auto operation = required_text(box, "operation");
  const auto descriptor = binding_admission::exact_row(discovery["declarations"], "candidate_id",
                                                       required_text(box, "discovery_candidate_id"));
  const auto standard = descriptor["standard"];
  check(discovery["schema"].text() == "unllm.program-openformula-discovery/1" &&
            discovery["counts"]["target_executions"].integer(-1) == 0 &&
            descriptor["callback_mode"].text() == "boxed_values" && descriptor["signed_descriptor_exported"].flag() &&
            descriptor["definition"].is_object() && descriptor["registration"].is_object() &&
            descriptor["abi_header"].is_object() && descriptor["cases"].is_array() &&
            descriptor["disposition"].text() == "independent_reference_prepared_runtime_and_semantic_review_pending" &&
            equal(standard["operation"], box["operation"]) && equal(standard["section"], box["standard_anchor"]) &&
            equal(standard["sha256"], box["standard_sha256"]) &&
            equal(discovery["standard"]["sha256"], box["standard_sha256"]) &&
            equal(candidate["declaration"]["symbol"], descriptor["callback"]),
        "Boxed formula scope disagrees with the pinned independent declaration");
  auto goal = object({{"version", s(boxed_goal_version)}, {"operation", box["operation"]},
                      {"signature", box["signature"]}, {"standard_sha256", box["standard_sha256"]}});
  validate_boxed_goal(goal);
  using namespace unllm::boxed_formula;
  const auto signature = parse_signature(QJsonDocument::fromJson(QByteArray::fromStdString(box["signature"].dump())).object());
  auto inputs = Json::array(), outputs = Json::array(), app_inputs = Json::array(), app_outputs = Json::array();
  std::set<std::string> seen, arguments, values;
  std::size_t outside = 0;
  for (const auto &entry : descriptor["cases"].items()) {
    const auto id = required_text(entry, "id");
    check(is_pin(id) && seen.insert(id).second && entry["arguments"].is_array() && entry.contains("expected"),
          "Malformed or duplicate independent formula case");
    const auto args = QJsonDocument::fromJson(QByteArray::fromStdString(entry["arguments"].dump())).array();
    if (args.size() < signature.required || args.size() > signature.parameters.size()) { ++outside; continue; }
    try {
      qsizetype cells = 0;
      for (qsizetype i = 0; i < args.size(); ++i) validate_cells(args.at(i), signature.parameters.at(i), cells);
    } catch (const std::runtime_error &) {
      ++outside;
      continue;
    }
    const auto expected = entry["expected"];
    const auto projected = QJsonDocument::fromJson(QByteArray::fromStdString("[" + expected.dump() + "]")).array();
    check(projected.size() == 1, "Independent formula output is not representable");
    require_result(projected.at(0), signature.result);
    const auto input = object({{"id", entry["id"]}, {"arguments", entry["arguments"]}});
    const auto output = object({{"id", entry["id"]}, {"value", expected}});
    inputs.push(input);
    outputs.push(output);
    if (app_inputs.size() < 4) {
      app_inputs.push(input);
      app_outputs.push(output);
    }
    arguments.insert(canonical(entry["arguments"]));
    if (!expected.is_object()) values.insert(canonical(expected));
  }
  check(arguments.size() >= 2 && values.size() >= 2 && inputs.size() <= 64,
        "Boxed formula lacks bounded distinguishing independent cases within its exact signature");
  const auto input = object({{"schema", s(input_schema)}, {"rows", inputs}});
  const auto output = object({{"schema", s(output_schema)}, {"rows", outputs}});
  auto cases = Json::array();
  cases.push(object({{"input_bytes", s(canonical(input))}, {"expected", output}, {"witnesses", n(inputs.size())},
                     {"format", s("boxed_json")}}));
  const auto malformed = object({{"schema", s(input_schema)}, {"rows", array({object({{"id", s("bad")}, {"arguments", Json{}}})})}});
  cases.push(object({{"input_bytes", s(canonical(malformed))}, {"refuse", b(true)}, {"witnesses", n(0)}}));
  const auto workflow = object({{"input", object({{"schema", s(input_schema)}, {"rows", app_inputs}})},
                                {"output", object({{"schema", s(output_schema)}, {"rows", app_outputs}})}});
  return {cases, object({{"discovery", reference_pin}, {"candidate_id", box["discovery_candidate_id"]},
                         {"kept_cases", n(inputs.size())}, {"out_of_signature", n(outside)}, {"goal", goal},
                         {"workflow", workflow}}), "openformula." + operation, "public_api"};
}
} // namespace v5::bulk_acceptance

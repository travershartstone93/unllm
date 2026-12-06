#pragma once

#include "qualified_binding_view.h"
#include "reviewed_bulk_frame_union.h"
#include "reviewed_scalar_file_intake.h"
#include "reviewed_word_contract.h"
#include <iomanip>
#include <sstream>

namespace v5 {

inline std::string scalar_witness_input(const Json &test) {
  if (test.contains("bytes_hex")) {
    const auto hex = test["bytes_hex"].text();
    check(hex.size() % 2 == 0, "Invalid checksum witness length");
    std::string bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
      unsigned value{};
      const auto end = hex.data() + i + 2;
      const auto parsed = std::from_chars(end - 2, end, value, 16);
      check(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid checksum witness bytes");
      bytes += static_cast<char>(value);
    }
    return bytes;
  }
  check(test["bytes"].is_string(), "Missing scalar input witness");
  return test["bytes"].text();
}

inline std::string scalar_observed_meaning(const Json &profile, const Json &direct) {
  if (profile["id"].text() == "unicode-binary") {
    const auto property = folded_name(required_text(direct, "canonical_property"));
    check(!property.empty() && direct["scalars"].integer() == 1112064 &&
              property == folded_name(required_text(profile, "meaning")),
          "Unicode property evidence differs from the reviewed scalar domain");
    return property;
  }
  check(profile["id"].text() == "checksum", "Unsupported file-report review profile");
  for (const auto &test : direct["cases"].items()) {
    if (scalar_witness_input(test) != "123456789" || !test["expected"].is_integer()) continue;
    const auto algorithm = profile["meaning"].text();
    const auto standard = std::ranges::find_if(checksum_standards, [&](const auto &value) {
      return value.qualification_profile == algorithm && value.check == test["expected"].integer();
    });
    if (standard != checksum_standards.end()) return std::string(standard->name);
  }
  throw Unsupported("No independent checksum-standard discriminator");
}

inline bool canonical_decimal_result(std::string_view value) {
  if (value.empty() || value.size() > 127) return false;
  if (value.front() == '-') {
    value.remove_prefix(1);
    if (value.empty() || value.front() == '0') return false;
  }
  return (value.size() == 1 || value.front() != '0') &&
      value.find_first_not_of("0123456789") == value.npos;
}

inline void verify_scalar_observations(const Json &direct, const Json &integration,
                                       report_intake::Kind kind) {
  const auto tests = direct["cases"], observations = integration["observations"];
  check(tests.is_array() && observations.is_array() && tests.size() >= 5 && tests.size() == observations.size(),
        "Incomplete scalar standalone and ordinary coverage");
  bool passed = false, refused = false;
  const auto standalone = direct["observations"];
  check(kind != report_intake::Kind::integer ||
            (standalone.is_array() && standalone.size() == tests.size()),
        "Incomplete standalone integer observations");
  for (std::size_t i = 0; i < tests.size(); ++i) {
    const auto test = tests.at(i), row = observations.at(i), wanted = test["expected"];
    const bool reject = test["refuse"].flag();
    const bool typed = kind == report_intake::Kind::checksum ? wanted.is_integer() && wanted.integer() >= 0 &&
          wanted.integer() <= 4294967295LL : kind == report_intake::Kind::unicode ? wanted.is_boolean() :
          wanted.is_array() && wanted.size() == 1 && wanted.at(0).is_string() &&
          canonical_decimal_result(wanted.at(0).text());
    const auto input = sha256(scalar_witness_input(test));
    const auto agrees = [&](const Json &observation) {
      return observation["input_sha256"].text() == input &&
          (reject ? observation["exit"].integer(-1) == 1 && observation["destination_preserved"].flag()
                  : observation["exit"].integer(-1) == 0 && typed && canonical(wanted) == canonical(observation["value"]));
    };
    check(agrees(row) && (kind != report_intake::Kind::integer || agrees(standalone.at(i))),
          "Ordinary scalar result differs from its standalone observation");
    passed |= !reject;
    refused |= reject;
  }
  check(passed && refused, "Scalar qualification must cover success and failure");
}

inline Json reviewed_report_cohort(const binding_admission::Package &catalog, const Json &view,
                                   const std::string &path) {
  constexpr auto schema = "unllm.bulk-qualification-catalog/1";
  check(catalog.manifest["status"].text() == "local additive staged review" &&
        (view.null() || (view["version"].text() == schema && view["record"].text() == path)),
        "Unsupported file-report qualification catalog interface");
  const auto cohort = catalog.json(path);
  check(cohort["schema"].text() == schema && cohort["production_activation"].is_boolean() &&
        !cohort["production_activation"].flag() &&
        cohort["members"].is_array() && cohort["members"].size() > 0 &&
        (view.null() || (cohort["parent"]["sha256"].text() == required_text(view, "parent_sha256") &&
                        cohort["batch"].text() == required_text(view, "batch_sha256"))),
        "File-report qualification cohort differs from its catalog");
  return cohort;
}

inline bool integer_projection_shape(const Json &profile) {
  return profile["eligibility_guard"].text() == "input domains" && profile["rounding"].is_string() &&
      profile["rounding"].text().empty() && !profile["initialized_mutable_seed"].flag(true) &&
      !profile["separate_initialized_outputs"].flag(true) &&
      !profile["comparison_or_boolean_is_normalized"].flag(true) &&
      profile["initialized_result_cells"].dump() == "1" &&
      profile["input_roles"].dump() == R"(["left","right"])" &&
      profile["input_domains"].dump() == R"(["mpz_signed64","mpz_signed64"])" &&
      profile["result_roles"].dump() == R"(["mpz_integer"])";
}

inline std::string verify_integer_projection(const Json &scope, const Json &contract, const Json &direct) {
  const auto candidate = scope["candidate"];
  const auto declaration = candidate["declaration"], profile = declaration["profile"];
  const auto operation = required_text(candidate["profile"], "meaning");
  const auto face = contract["interface"], claims = contract["claims"];
  check(unllm::file_report::integer_meaning(operation) &&
        profile["operation"].text() == operation && profile["behavior_id"].text() == operation &&
        integer_projection_shape(profile) &&
        face["semantic_input"].text() == "bounded signed-64 decimal-string operands as JSON array" &&
        face["semantic_output"].text() == "ordered decimal-string results as JSON array" &&
        claims["preconditions"]["status"].text() == "declared" &&
        claims["preconditions"]["evidence"].dump() == R"(["scope.json"])" &&
        claims["preconditions"]["detail"].text() ==
            "JSON array of canonical decimal strings, at most 128 bytes. Ordered input roles are left, right. "
            "Input domains are mpz_signed64, mpz_signed64. The callable guard is input domains." &&
        claims["refinements"]["detail"].text() ==
            "Ordered JSON array of canonical decimal strings. The result roles are mpz_integer." &&
        claims["ownership"]["status"].text() == "declared" &&
        claims["ownership"]["evidence"].dump() == R"(["scope.json"])" &&
        declaration["symbol"].text() == claims["upstream_usage"]["detail"].text() &&
        declaration["archive_sha256"].text() == contract["source"]["archive_sha256"].text() &&
        candidate["adapter_sha256"].text() == contract["source"]["implementation_sha256"].text() &&
        canonical(candidate["cases"]) == canonical(direct["cases"]),
        "Integer projection contract does not prove ordered signed-64 operands and one exact decimal result");
  return operation;
}

struct ReportCohort {
  std::string path;
  Json report;
};

inline std::vector<ReportCohort> report_cohorts(const binding_admission::Package &catalog) {
  constexpr std::string_view prefix = "evidence/bulk-qualification/", suffix = "/return.json";
  constexpr auto original = "evidence/bulk-qualification/return.json";
  const auto interfaces = catalog.manifest["interfaces"];
  const auto latest = interfaces["bulk_qualification_successor"];
  std::vector<ReportCohort> additions;
  std::size_t added = 0;
  bool found_latest = false;
  std::set<std::string> members;
  std::map<std::string, Json> exact_members;
  for (const auto &entry : catalog.json("qualified-bindings.json")["records"].items()) {
    const auto id = required_text(entry["binding"], "logical_id");
    check(exact_members.emplace(id, entry).second, "Duplicate catalog binding identity");
  }
  for (const auto &[path, pin] : catalog.manifest["files"].members()) {
    if (!path.starts_with(prefix) || !path.ends_with(suffix) ||
        path.size() != prefix.size() + 64 + suffix.size()) continue;
    const auto batch = path.substr(prefix.size(), 64);
    check(batch.find_first_not_of("0123456789abcdef") == batch.npos && !latest.null(),
          "Unregistered additive qualification record");
    const bool current = path == latest["record"].text();
    const auto report = reviewed_report_cohort(catalog, current ? latest : Json{}, path);
    const auto origin = required_text(report["parent"], "sha256");
    check(report["batch"].text() == batch && origin.size() == 64 &&
          origin.find_first_not_of("0123456789abcdef") == origin.npos,
          "Additive cohort does not bind its batch or parent");
    for (const auto &member : report["members"].items()) {
      const auto id = required_text(member["binding"], "logical_id");
      const auto manifest = required_text(member, "manifest");
      check(manifest == "evidence/retained-bindings/" + id + "/manifest.json" &&
            members.insert(id).second && member["manifest_sha256"].text() == catalog.pin(manifest) &&
            catalog.json(manifest)["catalog_sha256"].text() == origin && exact_members.contains(id) &&
            canonical(member) == canonical(exact_members.at(id)),
            "Additive cohort member differs from its retained stage origin");
      ++added;
    }
    found_latest |= current;
    additions.push_back({path, report});
  }
  check(latest.null() || found_latest, "Missing latest reviewed additive qualification");
  const auto union_review = reviewed_bulk_frame_union(catalog, added);
  const auto direct = interfaces["bulk_qualification"];
  if (!direct.null() || !union_review.null()) {
    const auto report = reviewed_report_cohort(catalog, direct, original);
    if (direct.null())
      check(canonical(report["parent"]) == canonical(union_review["live_ancestor"]) &&
            canonical(report["members"]) == canonical(union_review["members"]),
            "Inherited report qualification differs from its archived catalog review");
    for (const auto &member : report["members"].items()) {
      const auto id = required_text(member["binding"], "logical_id");
      check(members.insert(id).second && exact_members.contains(id) &&
            canonical(member) == canonical(exact_members.at(id)),
            "Inherited report qualification overlaps or differs from the current binding");
    }
    additions.insert(additions.begin(), {original, report});
  }
  return additions;
}

struct ReportBehavior {
  Json contract, direct, integration;
};

inline ReportBehavior verify_report_behavior(const binding_admission::Package &catalog, const Json &hit,
                                             const Json &member, const Json &scope, const Json &batch,
                                             const std::string &directory) {
  const auto binding = member["binding"], candidate = scope["candidate"], profile = candidate["profile"];
  const auto id = required_text(binding["key"], "binding_id");
  const auto authority = required_text(scope, "authority");
  const auto contract = catalog.json(directory + "contract.json");
  const auto direct = catalog.json(directory + "standalone.json");
  const auto integration = catalog.json(directory + "integration.json");
  check(!hit.null() && canonical(binding) == canonical(hit["record"]) &&
        member["manifest_sha256"].text() == hit["manifest_sha256"].text() &&
        authority.size() == 64 && authority.find_first_not_of("0123456789abcdef") == authority.npos &&
        candidate["operation"].text() == id && "in:" + required_text(profile, "from") == binding["key"]["from"].text() &&
        scope["batch"].text() == batch.text() && candidate["family"].text() == contract["source"]["id"].text() &&
        contract["qualification"]["independent"].text() == "standalone.json" &&
        contract["qualification"]["integration"].text() == "integration.json" &&
        direct["candidate_executed"].flag() && direct["exit"].integer(-1) == 0 &&
        direct["behavior_sha256"].text() == contract["fingerprint"]["observations_sha256"].text() &&
        canonical(integration["row"]) == canonical(hit["raw"]) &&
        integration["header_sha256"].text() == binding["header_sha256"].text() &&
        integration["ordinary_complete"].integer(-1) == 1 && integration["exact_removal_complete"].integer(-1) == 0,
        "Scalar behavior evidence crossed its approved binding or batch: " + id);
  return {contract, direct, integration};
}

struct AsciiClassifier {
  Json selection, truth_values;
};

struct AsciiClassifierCatalog {
  Json inventory = Json::array();
  std::vector<AsciiClassifier> classifiers;
};

inline std::string verify_ascii_classifier(const binding_admission::Package &catalog, const Json &candidate,
                                           const ReportBehavior &behavior, const std::string &directory,
                                           Json &truth_values, Json &runtime) {
  using binding_admission::file_pin;
  const auto declaration = candidate["declaration"], profile = candidate["profile"];
  const auto contract = behavior.contract, face = contract["interface"], claims = contract["claims"];
  const auto description = required_text(candidate, "description");
  static const std::regex classifier(R"(^true if C is an? (.+?)(?:;.*)?$)");
  std::smatch phrase;
  const auto symbol = required_text(declaration, "symbol");
  const auto member = required_text(declaration, "member");
  check(std::regex_match(description, phrase, classifier) &&
        declaration["signature"].text() == "int (int)" && declaration["result"].text() == "int" &&
        declaration["args"].dump() == R"(["int"])" && !declaration["variadic"].flag(true) &&
        profile["breadth"].dump() == "1" && profile["policy"].is_boolean() && profile["policy"].flag() &&
        profile["scope"].text() == "ASCII input byte 0..127; C locale; no Unicode, EOF or extended-byte claims; classification return projected to 0 or 1" &&
        face["semantic_input"].text() == "JSON array of bounded ascii call arguments" &&
        face["semantic_output"].text() == "ordered JSON array of native ascii results" &&
        face["callable"].text() == "brick_miner::" + required_text(candidate, "wrapper") &&
        claims["preconditions"]["status"].text() == "declared" &&
        claims["preconditions"]["evidence"].dump() == R"(["scope.json"])" &&
        claims["preconditions"]["detail"].text() ==
            "A bounded JSON array of invocation arguments. " + required_text(profile, "scope") &&
        claims["upstream_usage"]["detail"].text() == symbol &&
        claims["postconditions"]["status"].text() == "observed" &&
        claims["postconditions"]["detail"].text() == description &&
        canonical(candidate["manual"]) == canonical(declaration["selected_manual"]) &&
        declaration["archive_sha256"].text() == contract["source"]["archive_sha256"].text() &&
        candidate["adapter_sha256"].text() == contract["source"]["implementation_sha256"].text(),
        "ASCII classifier documentation, domain, ABI or retained adapter differs");
  const auto meaning = ascii_class_key(phrase[1].str());
  check(!meaning.empty(), "ASCII classifier has no documented category");

  const auto environment = catalog.json(directory + "environment.json")["runtime"];
  runtime = environment[required_text(candidate, "runtime_id")];
  const auto runtime_path = required_text(runtime, "path");
  const auto header_pin = required_text(declaration, "header_sha256");
  check(runtime_path == "/usr/lib/libc.so.6" && file_pin(runtime_path) == required_text(runtime, "sha256") &&
        member == "usr/include/ctype.h" && environment[member]["path"].text() == "/" + member &&
        environment[member]["sha256"].text() == header_pin && file_pin("/" + member) == header_pin &&
        catalog.pin(directory + "upstream/" + member) == header_pin,
        "ASCII classifier runtime or signed development header differs");

  const auto cases = behavior.direct["cases"], native = candidate["native_cases"];
  check(cases.is_array() && cases.size() == 1 && canonical(cases) == canonical(candidate["cases"]) &&
        native.is_array() && native.size() == 128, "Missing complete ASCII qualification coverage");
  const auto probe = cases.at(0);
  const auto bytes = required_text(probe, "bytes"), input_sha = sha256(bytes);
  const auto batch = Json::parse(bytes), expected = probe["expected"];
  check(batch.is_array() && batch.size() == 128 && expected.is_array() && expected.size() == 128,
        "ASCII classifier proof is not one complete 128-value batch");
  for (const auto &source : {behavior.direct, behavior.integration}) {
    const auto rows = source["observations"], row = rows.at(0);
    check(rows.is_array() && rows.size() == 1 && row["exit"].integer(-1) == 0 &&
          row["input_sha256"].text() == input_sha && row["native_cases"].integer(-1) == 128 &&
          row["native_mismatches"].is_array() && row["native_mismatches"].size() == 0 &&
          canonical(row["value"]) == canonical(expected),
          "ASCII classifier ordinary or standalone result differs from its independent model");
  }
  std::array<bool, 128> seen{};
  std::array<int, 128> results{};
  for (std::size_t i = 0; i < seen.size(); ++i) {
    const auto args = batch.at(i), result = expected.at(i), witness = native.at(i);
    const auto byte = args.at(0).integer(-1);
    const auto value = result.integer(-1);
    check(args.is_array() && args.size() == 1 && args.at(0).is_integer() &&
          byte >= 0 && byte <= 127 && !seen[byte] && result.is_integer() && (value == 0 || value == 1) &&
          canonical(args) == canonical(witness["args"]) && canonical(result) == canonical(witness["expected"]) &&
          witness["proof"]["kind"].text() == "independent_model_of_pinned_manual",
          "ASCII classifier witness has the wrong argument, projection or identity");
    seen[byte] = true;
    results[byte] = static_cast<int>(value);
  }
  truth_values = Json::array();
  for (const auto bit : results) truth_values.push(Json::number(bit));
  return meaning;
}

inline AsciiClassifierCatalog scan_ascii_classifiers(const binding_admission::Package &catalog,
                                                     const std::string &pin) {
  using namespace binding_admission;
  AsciiClassifierCatalog result;
  const auto cohorts = report_cohorts(catalog);
  if (cohorts.empty()) return result;
  verify_bundle(catalog.root, pin);
  const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
  PinnedDatabase db(catalog.root / "contracts.sqlite", catalog.pin("contracts.sqlite"));
  QualifiedBindingView view(catalog);
  for (const auto &[cohort_path, cohort] : cohorts) {
    std::string authority;
    for (const auto &member : cohort["members"].items()) {
      const auto binding = member["binding"], key = binding["key"];
      if (key["from"].text() != "in:application/json" || key["to"].text() != "out:application/json") continue;
      const auto directory = "evidence/retained-bindings/" + required_text(binding, "logical_id") + "/";
      const auto scope = catalog.json(directory + "scope.json"), candidate = scope["candidate"];
      const auto profile = candidate["profile"];
      if (profile["id"].text() != "native-abi-batch" || profile["method"].text() != "ascii") continue;
      const bool classifier = profile["policy"].is_boolean() && profile["policy"].flag();
      auto item = object({{"binding", binding}, {"profile", profile["meaning"]},
          {"classification", Json::boolean(classifier)}, {"description", candidate["description"]}});
      if (classifier) {
        const auto id = required_text(key, "binding_id");
        auto selection = view.select(db.get(), rows, id, "in:application/json", "out:application/json",
                                     {"postconditions", "refinements", "effects"});
        const auto behavior = verify_report_behavior(catalog, selection, member, scope, cohort["batch"], directory);
        const auto accepted = required_text(scope, "authority");
        check(authority.empty() || authority == accepted, "Mixed ASCII classifier qualification authority");
        authority = accepted;
        Json truth_values, runtime;
        const auto meaning = verify_ascii_classifier(catalog, candidate, behavior, directory, truth_values, runtime);
        item.set("meaning", Json::string(meaning));
        auto evidence = item.clone();
        evidence.set("scope_sha256", Json::string(catalog.pin(directory + "scope.json")));
        evidence.set("standalone_sha256", Json::string(catalog.pin(directory + "standalone.json")));
        evidence.set("integration_sha256", Json::string(catalog.pin(directory + "integration.json")));
        evidence.set("qualification_sha256", Json::string(catalog.pin(cohort_path)));
        evidence.set("runtime_symbol", candidate["declaration"]["symbol"]);
        evidence.set("provider_input", Json::string("one_ascii_octet_per_invocation"));
        evidence.set("provider_output", Json::string("ordered_zero_or_one"));
        evidence.set("verified_batch_size", Json::number(128));
        selection.set("evidence", evidence);
        selection.set("runtime", runtime);
        result.classifiers.push_back({selection, truth_values});
      }
      result.inventory.push(item);
    }
  }
  return result;
}

inline Json resolve_scalar_file(const fs::path &pkg, const std::string &pin, const Json &task) {
  using namespace binding_admission;
  validate_scalar_file(task);
  const Package catalog{pkg, pinned_json(pkg / "manifest.json", pin)};
  const auto &manifest = catalog.manifest;
  auto eligible = Json::array(), considered = Json::array();
  auto field_results = Json::array();
  const auto fields = requested_file_fields(task).items();
  std::vector<Json> matches;
  for (std::size_t i = 0; i < fields.size(); ++i) matches.push_back(Json::array());
  auto result = object({{"schema", Json::string("unllm.scalar-file-decision/1")},
      {"package", Json::string(pin)}, {"task_sha256", Json::string(digest(task))},
      {"input", task["input"]}, {"output", task["output"]}, {"file_report", task["file_report"]}});
  auto status = std::string("no_qualified_provider");
  const bool integer = task["input"]["domain"].text() == "json_integer_array";
  const bool word = task["input"]["domain"].text() == "json_unsigned_word_array";
  const bool ascii = task["input"]["domain"].text() == ascii_file_domain;
  const auto view = manifest["interfaces"]["bulk_qualification"];
  const auto successor = manifest["interfaces"]["bulk_qualification_successor"];
  const auto unavailable = [&](const std::exception &error) {
    status = "missing_evidence";
    result.set("diagnostic", Json::string(error.what()));
  };
  if (ascii) try {
    const auto classifiers = scan_ascii_classifiers(catalog, pin);
    result.set("ascii_inventory", classifiers.inventory);
    for (const auto &classifier : classifiers.classifiers) {
      auto evidence = classifier.selection["evidence"].clone();
      auto matched = Json::array();
      for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto &field = fields[i];
        if (field["meaning"].text() != evidence["meaning"].text()) continue;
        const auto assertions = field["byte_assertions"].items();
        if (!std::ranges::all_of(assertions, [&](const Json &assertion) {
              return classifier.truth_values.at(assertion["byte"].integer()).integer() ==
                     (assertion["matches"].flag() ? 1 : 0);
            })) continue;
        matched.push(field["name"]);
        matches[i].push(classifier.selection);
      }
      evidence.set("matching_fields", matched);
      considered.push(evidence);
    }
  } catch (const std::exception &error) {
    unavailable(error);
  } else if (!view.null() || !manifest["interfaces"]["bulk_frame_union"].null() || !successor.null()) try {
    const auto cohorts = report_cohorts(catalog);
    const auto input_type = required_text(task, "input_type");
    const auto from = "in:" + input_type;
    verify_bundle(pkg, pin);
    const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
    PinnedDatabase db(pkg / "contracts.sqlite", catalog.pin("contracts.sqlite"));
    QualifiedBindingView qualified(catalog);
    auto reviewed = Json::array();
    auto integer_inventory = Json::array();
    auto word_inventory = Json::array();
    for (const auto &[cohort_path, cohort] : cohorts) {
      std::string authority;
      reviewed.push(object({{"batch", cohort["batch"]}, {"sha256", Json::string(catalog.pin(cohort_path))},
                           {"parent", cohort["parent"]}}));
      for (const auto &member : cohort["members"].items()) {
        const auto binding = member["binding"], key = binding["key"];
        if (key["from"].text() != from || key["to"].text() != "out:application/json") continue;
        const auto id = required_text(key, "binding_id");
        const auto dir = "evidence/retained-bindings/" + required_text(binding, "logical_id") + "/";
        const auto scope = catalog.json(dir + "scope.json");
        const auto profile = scope["candidate"]["profile"];
        const auto profile_id = profile["id"].text();
        if (word) {
          if (profile_id != "native-abi-batch") continue;
          const bool compatible = word_projection_shape(scope["candidate"]);
          word_inventory.push(object({{"binding", binding}, {"meaning", profile["meaning"]},
            {"method", profile["method"]}, {"compatible_shape", Json::boolean(compatible)}}));
          if (!compatible || !std::ranges::any_of(fields, [&](const Json &field) {
                return field["meaning"].text() == profile["meaning"].text();
              })) continue;
        } else if (integer) {
          if (profile_id != "gmp-integer") continue;
          const bool compatible = integer_projection_shape(scope["candidate"]["declaration"]["profile"]);
          integer_inventory.push(object({{"binding", binding}, {"meaning", profile["meaning"]},
                                          {"compatible_shape", Json::boolean(compatible)}}));
          if (!compatible || !std::ranges::any_of(fields, [&](const Json &field) {
              return field["meaning"].text() == profile["meaning"].text();
            })) continue;
        } else if (profile_id != "checksum" && profile_id != "unicode-binary") {
          continue;
        }
        const auto hit = qualified.select(db.get(), rows, id, from, "out:application/json",
                                         {"postconditions", "refinements", "effects"});
        const auto [contract, direct, integration] = verify_report_behavior(catalog, hit, member, scope, cohort["batch"], dir);
        const auto family = required_text(scope["candidate"], "family");
        const auto admitted_authority = required_text(scope, "authority");
        check(authority.empty() || authority == admitted_authority, "Mixed scalar qualification authority");
        authority = admitted_authority;
        const bool candidate_checksum = profile["id"].text() == "checksum";
        const auto kind = word ? report_intake::Kind::word : integer ? report_intake::Kind::integer :
            candidate_checksum ? report_intake::Kind::checksum : report_intake::Kind::unicode;
        check(!integer || profile["id"].text() == "gmp-integer", "Missing reviewed integer operation profile");
        const auto observed = word ? verify_word_projection(scope["candidate"], contract, direct, integration) :
                              integer ? verify_integer_projection(scope, contract, direct) :
                                        scalar_observed_meaning(profile, direct);
        const auto result_bits = word ? word_result_bits(scope["candidate"]["declaration"]) : 0;
        const std::string observed_type = word && result_bits == 1 ? "boolean" : report_intake::result_type(kind);
        if (!word) verify_scalar_observations(direct, integration, kind);
        auto entry = object({{"binding", binding}, {"domain", task["input"]["domain"]},
            {"meaning", Json::string(observed)}, {"json_type", Json::string(observed_type)},
            {"qualification_sha256", Json::string(catalog.pin(cohort_path))},
            {"standalone_sha256", Json::string(catalog.pin(dir + "standalone.json"))},
            {"integration_sha256", Json::string(catalog.pin(dir + "integration.json"))},
            {"scope_sha256", Json::string(catalog.pin(dir + "scope.json"))}});
        std::vector<std::size_t> assignments;
        for (std::size_t i = 0; i < fields.size(); ++i)
          if (fields[i]["meaning"].text() == observed && fields[i]["json_type"].text() == observed_type)
            assignments.push_back(i);
        entry.set("matches", Json::boolean(!assignments.empty()));
        considered.push(entry);
        if (assignments.empty()) continue;
        const auto environment = catalog.json(dir + "environment.json");
        const auto runtime = environment["runtime"][word ? required_text(scope["candidate"], "runtime_id") : family];
        const fs::path runtime_path = required_text(runtime, "path");
        check(runtime_path.parent_path() == "/usr/lib" &&
              (word ? runtime_path.filename() == "libc.so.6" : integer || runtime_path == profile["library"].text()) &&
              file_pin(runtime_path) == required_text(runtime, "sha256"),
              "Scalar runtime differs from the reviewed file-report binding");
        if (word) {
          const auto declaration = scope["candidate"]["declaration"];
          const auto header = environment["runtime"]["usr/include/stdbit.h"];
          const fs::path header_path = required_text(header, "path");
          const auto header_pin = required_text(declaration, "header_sha256");
          check(header_path == "/usr/include/stdbit.h" && header["sha256"].text() == header_pin &&
                file_pin(header_path) == header_pin && catalog.pin(dir + "upstream/usr/include/stdbit.h") == header_pin,
                "Native word development header differs from the signed declaration");
          entry.set("operand_projection", Json::string("one_uint64_decimal_in_unary_batch"));
          entry.set("result_projection", Json::string("single_decimal_string"));
          entry.set("runtime_symbol", declaration["symbol"]);
          entry.set("development_header", header);
          entry.set("argument_abi", declaration["args"].at(0));
          entry.set("result_abi", declaration["result"]);
          entry.set("result_bits", Json::number(result_bits));
        } else if (integer) {
          const auto declaration = scope["candidate"]["declaration"];
          const auto header = environment["runtime"]["GMP header"];
          const fs::path header_path = required_text(header, "path");
          check(header_path.parent_path() == "/usr/include" &&
                header["sha256"].text() == required_text(declaration["header"], "sha256") &&
                file_pin(header_path) == header["sha256"].text(),
                "Integer development header differs from the reviewed runtime");
          entry.set("operand_projection", Json::string("ordered_signed64_decimal_strings"));
          entry.set("provider_input_max_bytes", Json::number(128));
          // Two quoted signed-64 spellings of up to 20 bytes, brackets and comma.
          entry.set("projected_input_max_bytes", Json::number(47));
          entry.set("result_projection", Json::string("single_decimal_string"));
          entry.set("runtime_symbol", declaration["symbol"]);
          entry.set("development_header", header);
        }
        auto selected = hit;
        selected.set("evidence", entry);
        selected.set("runtime", runtime);
        for (const auto i : assignments) matches[i].push(selected);
      }
    }
    result.set("qualification_cohorts", reviewed);
    if (reviewed.size()) result.set("qualification_sha256", reviewed.at(0)["sha256"]);
    if (integer) result.set("integer_inventory", integer_inventory);
    if (word) result.set("word_inventory", word_inventory);
  } catch (const std::exception &error) {
    unavailable(error);
  }
  if (status != "missing_evidence") {
    bool missing = false, ambiguous = false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
      missing |= matches[i].size() == 0;
      ambiguous |= matches[i].size() > 1;
      if (named_file_report(task)) {
        const auto count = matches[i].size();
        field_results.push(object({{"field", fields[i]}, {"matches", matches[i]},
            {"status", Json::string(count == 1 ? "selected" : count == 0 ? "no_qualified_provider" : "ambiguous")}}));
        if (count == 1) {
          auto selection = matches[i].at(0).clone();
          selection.set("field", fields[i]);
          eligible.push(selection);
        }
      }
    }
    status = missing ? "no_qualified_provider" : ambiguous ? "ambiguous" : "selected";
    if (!named_file_report(task)) eligible = matches.front();
    else if (status != "selected") eligible = Json::array();
  }
  if (named_file_report(task)) result.set("field_results", field_results);
  if (status == "no_qualified_provider")
    result.set("diagnostic", Json::string("No reviewed binding matches this input domain, operation and JSON result type."));
  if (status == "ambiguous")
    result.set("diagnostic", Json::string("More than one reviewed binding matches this operation and typed domain."));
  result.set("status", Json::string(status));
  result.set("considered", considered);
  result.set("eligible", eligible);
  return result;
}

inline constexpr char scalar_file_driver[] = R"cpp(#include "component.hpp"
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#if defined(UNLLM_INTEGER_FILE_REPORT) || defined(UNLLM_ASCII_FILE_REPORT)
#include <QJsonArray>
#include <QJsonDocument>
#endif
#include <charconv>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <unistd.h>

namespace {
#ifdef UNLLM_ASCII_FILE_REPORT
QByteArray ascii_snapshot(const QByteArray &bytes) {
    QJsonArray arguments;
    for (const unsigned char byte : bytes) {
        if (byte > 127) throw std::runtime_error("Input byte is outside ASCII");
        arguments.append(QJsonArray{QJsonValue(static_cast<int>(byte))});
    }
    return QJsonDocument(arguments).toJson(QJsonDocument::Compact);
}

QByteArray checked_ascii_total(const QString &path, qsizetype count) {
    QFile result(path);
    if (!result.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing classifier results");
    const auto limit = count * 2 + 2;
    const auto bytes = result.read(limit + 1);
    if (bytes.size() > limit || result.error() != QFile::NoError || !result.atEnd())
        throw std::runtime_error("Invalid classifier projection size");
    QJsonParseError error;
    const auto parsed = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !parsed.isArray() || parsed.array().size() != count)
        throw std::runtime_error("Expected one classification per byte");
    qsizetype total = 0;
    for (const auto value : parsed.array()) {
        const auto digit = value.toInt(-1);
        if (!value.isDouble() || (digit != 0 && digit != 1))
            throw std::runtime_error("Expected a zero-or-one classification");
        total += digit;
    }
    return QByteArray::number(static_cast<qlonglong>(total));
}
#elif defined(UNLLM_INTEGER_FILE_REPORT)
QJsonArray decimal_operands(std::string_view input) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto skip = [&] {
        const auto first = input.find_first_not_of(whitespace);
        input.remove_prefix(first == input.npos ? input.size() : first);
    };
    const auto require = [&](char token) {
        skip();
        if (input.empty() || input.front() != token) throw std::runtime_error("Invalid JSON integer array");
        input.remove_prefix(1);
    };
    QJsonArray operands;
    require('[');
    for (int i = 0; i != UNLLM_INTEGER_COUNT; ++i) {
        if (i != 0) require(',');
        skip();
        if (input.empty()) throw std::runtime_error("Missing JSON integer");
        const std::size_t sign = input.front() == '-' ? 1 : 0;
        const auto end = input.find_first_not_of("0123456789", sign);
        const auto token = input.substr(0, end);
        if (token.size() <= sign || (token[sign] == '0' && token.size() != sign + 1))
            throw std::runtime_error("Invalid JSON integer spelling");
#ifdef UNLLM_WORD_FILE_REPORT
        std::uint64_t value{};
#else
        std::int64_t value{};
#endif
        const auto last = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), last, value);
        if (parsed.ec != std::errc{} || parsed.ptr != last
#ifndef UNLLM_WORD_FILE_REPORT
            || value < UNLLM_INTEGER_MIN || value > UNLLM_INTEGER_MAX
#endif
        )
            throw std::runtime_error("JSON integer is outside the admitted range");
#ifdef UNLLM_WORD_FILE_REPORT
        operands.append(QString::number(static_cast<qulonglong>(value)));
#else
        operands.append(QString::number(static_cast<qlonglong>(value)));
#endif
        input.remove_prefix(token.size());
    }
    require(']');
    skip();
    if (!input.empty()) throw std::runtime_error("Unexpected trailing JSON input");
    return operands;
}

QByteArray decimal_snapshot(const QJsonArray &operands) {
#ifdef UNLLM_WORD_FILE_REPORT
    const auto encoded = QJsonDocument(QJsonArray{QJsonValue(operands)}).toJson(QJsonDocument::Compact);
#else
    const auto encoded = QJsonDocument(operands).toJson(QJsonDocument::Compact);
#endif
    if (encoded.size() > 128) throw std::runtime_error("Decimal projection exceeds qualified scope");
    return encoded;
}

QByteArray checked_integer_result(const QString &path, unsigned result_bits) {
    QFile result(path);
    if (!result.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing decimal projection");
    const auto bytes = result.read(257);
    if (bytes.size() > 256 || result.error() != QFile::NoError || !result.atEnd())
        throw std::runtime_error("Invalid decimal projection size");
    QJsonParseError error;
    const auto parsed = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !parsed.isArray())
        throw std::runtime_error("Expected a JSON decimal array");
    const auto fields = parsed.array();
    if (fields.size() != 1 || !fields.at(0).isString())
        throw std::runtime_error("Expected exactly one decimal-string result");
    const auto encoded = fields.at(0).toString().toUtf8();
    std::string_view value(encoded.constData(), encoded.size());
    if (value.empty() || value.size() > 127) throw std::runtime_error("Missing bounded decimal");
    if (value.front() == '-') {
        value.remove_prefix(1);
        if (value.empty() || value.front() == '0') throw std::runtime_error("Invalid negative decimal");
    }
    if ((value.size() != 1 && value.front() == '0') ||
        value.find_first_not_of("0123456789") != value.npos)
        throw std::runtime_error("Non-canonical decimal result");
#ifdef UNLLM_WORD_FILE_REPORT
    std::uint64_t result_word{};
    const auto end = encoded.constData() + encoded.size();
    const auto status = std::from_chars(encoded.constData(), end, result_word);
    if (status.ec != std::errc{} || status.ptr != end || (result_bits != 1 && result_bits != 32 && result_bits != 64) ||
        (result_bits < 64 && result_word >= (std::uint64_t{1} << result_bits)))
        throw std::runtime_error("Native result exceeds its qualified ABI");
    if (result_bits == 1) return result_word == 0 ? QByteArray("false") : QByteArray("true");
#else
    (void) result_bits;
#endif
    return encoded;
}
#else
QByteArray checked_value(const QString &path, bool boolean) {
    QFile result(path);
    if (!result.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing report result");
    const auto encoded = result.read(65);
    if (encoded.size() > 64 || result.error() != QFile::NoError || !result.atEnd())
        throw std::runtime_error("Invalid report result size");
    const std::string_view json(encoded.constData(), encoded.size());
    const auto begin = json.find_first_not_of(" \t\n\r");
    if (begin == json.npos) throw std::runtime_error("Missing JSON scalar");
    const auto value = json.substr(begin, json.find_last_not_of(" \t\n\r") - begin + 1);
    if (boolean) {
        if (value != "true" && value != "false") throw std::runtime_error("Expected a JSON boolean");
    } else {
        std::uint32_t count{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
        if (value.front() < '0' || value.front() > '9' || (value.size() > 1 && value.front() == '0') ||
            parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            throw std::runtime_error("Expected an unsigned JSON integer");
    }
    return encoded;
}
#endif
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    std::signal(SIGXFSZ, SIG_IGN);
    try {
        namespace fs = std::filesystem;
        const fs::path input_path(argv[1]), destination(argv[2]);
        const auto previous = fs::symlink_status(destination);
        if (!fs::is_regular_file(input_path) ||
            (fs::exists(previous) && (!fs::is_regular_file(previous) ||
             fs::equivalent(input_path, destination) || ::access(destination.c_str(), W_OK) != 0))) return 1;
        QFile input(QFile::decodeName(argv[1]));
        if (!input.open(QIODevice::ReadOnly)) return 1;
        const auto bytes = input.read(UNLLM_SCALAR_MAX_BYTES + 1);
        if (bytes.size() > UNLLM_SCALAR_MAX_BYTES || input.error() != QFile::NoError || !input.atEnd()) return 1;
#ifdef UNLLM_ASCII_FILE_REPORT
        const auto operands = ascii_snapshot(bytes);
#elif defined(UNLLM_INTEGER_FILE_REPORT)
        const auto values = decimal_operands(std::string_view(bytes.constData(), bytes.size()));
        const auto operands = decimal_snapshot(values);
#else
        const auto &operands = bytes;
#endif

        QTemporaryDir work;
        if (!work.isValid()) return 1;
        const auto snapshot = [&](const QString &file, const QByteArray &data) {
            QFile saved(file);
            if (!saved.open(QIODevice::WriteOnly) || saved.write(data) != data.size() || !saved.flush())
                throw std::runtime_error("Cannot save the validated report input");
            saved.close();
#ifdef UNLLM_NAMED_FILE_REPORT
            if (!saved.setPermissions(QFileDevice::ReadOwner))
                throw std::runtime_error("Cannot protect the validated report input");
#endif
            return QFile::encodeName(file);
        };
        const auto in = snapshot(work.filePath("input"), operands);
#ifdef UNLLM_REVERSED_REPORT_OPERANDS
        const auto reversed = snapshot(work.filePath("reversed"),
                                       decimal_snapshot(QJsonArray{values.at(1), values.at(0)}));
#endif
        QByteArray encoded;
#ifdef UNLLM_NAMED_FILE_REPORT
        encoded = "{";
        int index = 0;
        for (const auto &field : report_fields) {
            const auto path = work.filePath(QString::number(index));
            const auto out = QFile::encodeName(path);
#ifdef UNLLM_ASCII_FILE_REPORT
            if (!bytes.isEmpty()) field.read(in.constData(), out.constData());
            const auto value = bytes.isEmpty() ? QByteArray("0") : checked_ascii_total(path, bytes.size());
#else
#ifdef UNLLM_REVERSED_REPORT_OPERANDS
            field.read(field.reverse ? reversed.constData() : in.constData(), out.constData());
#else
            field.read(in.constData(), out.constData());
#endif
#ifdef UNLLM_INTEGER_FILE_REPORT
            const auto value = checked_integer_result(path, field.result_bits);
#else
            const auto value = checked_value(path, field.boolean).trimmed();
#endif
#endif
            if (index++) encoded += ',';
            encoded += field.json_name;
            encoded += ':';
            encoded += value;
        }
        encoded += "}\n";
#else
        const auto path = work.filePath("output");
        const auto out = QFile::encodeName(path);
        component_0(in.constData(), out.constData());
#ifdef UNLLM_SCALAR_BOOLEAN
        encoded = checked_value(path, true);
#else
        encoded = checked_value(path, false);
#endif
#endif
        QSaveFile output(QFile::decodeName(argv[2]));
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly) || output.write(encoded) != encoded.size() ||
            !output.commit()) return 1;
        return 0;
    } catch (...) {
        return 1;
    }
}
)cpp";

inline Json emit_scalar_field(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
                              const Json &task, const Json &row) {
  auto rows = Json::array();
  rows.push(row);
  const auto effect = row["effect"].text(required_text(row, "id"));
  const auto requirement = binding_admission::object({{"outcome", Json::string(effect)},
      {"parameters", Json::object()}, {"uncovered", Json::array()}});
  const auto input = task["input"]["domain"].text() == ascii_file_domain
      ? std::string("application/json") : required_text(task, "input_type");
  const auto plan = emit_requirements(bundle, bin, dir, input,
                                     required_text(task, "output_type"), requirement,
                                     rows, {}, {}, false, false)["providers"].at(0);
  const auto steps = plan["plan"]["steps"];
  check(plan["status"].text() == "complete" && plan["uncovered"].is_array() &&
        plan["uncovered"].size() == 0 && steps.size() == 1 &&
        steps.at(0)["provider"].text() == row["id"].text() &&
        steps.at(0)["from"].text() == row["from"].text() &&
        steps.at(0)["to"].text() == row["to"].text(),
        "Scalar file plan differs from the selected binding");
  return plan;
}

inline void build_named_file_report(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
                                   const Json &task, const Json &decision, Args options) {
  using binding_admission::object;
  auto fields = Json::array(), bricks = Json::array();
  std::ostringstream header, initializers;
  header << "struct ReportField { const char *json_name; bool boolean; bool reverse; unsigned result_bits; "
         << "void (*read)(const char *, const char *); };\n";
  options.push_back("-DUNLLM_NAMED_FILE_REPORT");
  const bool integer = task["input"]["domain"].text() == "json_integer_array";
  const bool word = task["input"]["domain"].text() == "json_unsigned_word_array";
  const bool ascii = task["input"]["domain"].text() == ascii_file_domain;
  if (ascii) options.push_back("-DUNLLM_ASCII_FILE_REPORT");
  if (word) {
    options.insert(options.end(), {"-DUNLLM_INTEGER_FILE_REPORT", "-DUNLLM_WORD_FILE_REPORT", "-DUNLLM_INTEGER_COUNT=1"});
  } else if (integer) {
    const auto operands = task["input"]["operands"];
    auto constant = [&](const char *name) {
      const auto value = operands[name].integer();
      return value == INT64_MIN ? std::string("(-9223372036854775807LL-1)") : std::to_string(value) + "LL";
    };
    options.insert(options.end(), {"-DUNLLM_INTEGER_FILE_REPORT",
        "-DUNLLM_INTEGER_COUNT=" + operands["count"].dump(),
        "-DUNLLM_INTEGER_MIN=" + constant("minimum"),
        "-DUNLLM_INTEGER_MAX=" + constant("maximum")});
  }
  const auto selected = decision["eligible"];
  bool reverse_operands = false;
  for (std::size_t i = 0; i < selected.size(); ++i) {
    const auto slot = selected.at(i), field = task["file_report"]["fields"].at(i);
    check(canonical(slot["field"]) == canonical(field), "File report field differs from its selection");
    const auto row = slot["raw"];
    const bool reverse = field["operand_order"].dump() == "[1,0]";
    const auto result_bits = word ? slot["evidence"]["result_bits"].integer(-1) : 0;
    check(!word || (result_bits == 1 && field["json_type"].text() == "boolean") ||
          ((result_bits == 32 || result_bits == 64) && field["json_type"].text() == "uint64"),
          "Native result ABI differs from the selected JSON field");
    reverse_operands |= reverse;
    const auto identifier = std::to_string(i);
    const auto field_dir = dir / ("field-" + identifier);
    fs::create_directory(field_dir);
    const auto plan = emit_scalar_field(bundle, bin, field_dir, task, row);
    const auto name = "read_report_field_" + identifier;
    auto source = required_text(plan, "source");
    constexpr std::string_view function = "inline void component_0";
    const auto entry = source.find(std::string(function) + '(');
    check(entry != source.npos, "Ordinary component entry missing");
    source.replace(entry, function.size(), "void " + name);
    const auto file = name + ".cpp";
    save(dir / file, source);
    options.push_back(file);
    bricks.push(row["brick"]);
    header << "void " << name << "(const char *, const char *);\n";
    initializers << "  {" << std::quoted(field["name"].dump()) << ", "
                 << (field["json_type"].text() == "boolean" ? "true" : "false") << ", "
                 << (reverse ? "true" : "false") << ", " << result_bits << ", &" << name << "},\n";
    auto projection = object({{"field", field}, {"binding", slot["record"]}, {"entry", Json::string(name)},
        {"emission_file", Json::string(field_dir.filename().string() + "/emission.json")},
        {"emission_sha256", Json::string(binding_admission::file_pin(field_dir / "emission.json"))},
        {"source_file", Json::string(file)}, {"source_sha256", Json::string(sha256(source))}});
    if (integer) projection.set("operand_order", Json::parse(reverse ? "[1,0]" : "[0,1]"));
    if (word) projection.set("result_bits", Json::number(result_bits));
    if (ascii) {
      const auto evidence = slot["evidence"];
      check(task["input"]["max_bytes"].integer() <= evidence["verified_batch_size"].integer(-1),
            "Input bound exceeds the tested classifier batch size");
      projection.set("provider_input", evidence["provider_input"]);
      projection.set("provider_output", evidence["provider_output"]);
      projection.set("verified_batch_size", evidence["verified_batch_size"]);
      projection.set("aggregation", Json::string("sum_zero_or_one"));
    }
    fields.push(projection);
  }
  if (reverse_operands) options.push_back("-DUNLLM_REVERSED_REPORT_OPERANDS");
  header << "inline constexpr ReportField report_fields[] = {\n" << initializers.str() << "};\n";
  save(dir / "projection.json", canonical(object({
      {"schema", Json::string("unllm.named-file-report-projection/1")},
      {"package", decision["package"]}, {"task_sha256", decision["task_sha256"]},
      {"input", Json::string(ascii ? "shared_checked_ascii_octet_batch" : word ? "shared_checked_native_word_batch" :
                             integer ? "shared_checked_decimal_operand_snapshot" : "shared_complete_byte_snapshot")},
      {"fields", fields}})));
  compile(bundle, dir, object({{"source", Json::string(header.str())}, {"bricks", bricks}}),
          scalar_file_driver, {"Qt6Core"}, options);
}

inline void build_scalar_file(const fs::path &pkg, const fs::path &dir,
                              const Json &task, const Json &decision) {
  check(decision["status"].text() == "selected" &&
        decision["eligible"].size() == requested_file_fields(task).size(),
        "File report emission requires one qualified binding for each requested result");
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto bundle = pkg / "bundle";
  Args options{"-DUNLLM_SCALAR_MAX_BYTES=" + task["input"]["max_bytes"].dump()};
  if (named_file_report(task)) {
    build_named_file_report(bundle, bin, dir, task, decision, options);
  } else {
    const auto plan = emit_scalar_field(bundle, bin, dir, task, decision["eligible"].at(0)["raw"]);
    if (task["output"]["json_type"].text() == "boolean") options.push_back("-DUNLLM_SCALAR_BOOLEAN");
    compile(bundle, dir, plan, scalar_file_driver, {"Qt6Core"}, options);
  }
}

} // namespace v5

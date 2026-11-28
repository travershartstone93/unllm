#pragma once

#include "file_input_evidence.h"
#include "pinned_database.h"

namespace v5 {
inline constexpr char input_claim_trial_status[] = "disposable input claim format trial";

struct InputClaimReview {
  ReaderApprovalRegistry registry;
  std::string parent_pin;
  std::string review_pin;
  std::string build_catalog_pin;
  std::string qualification_parent_pin;
};

inline InputClaimReview input_claim_review(const fs::path &path, const std::string &pin) {
  const auto settings = pinned_json(path, pin);
  fields_only(settings, {"registry", "registry_sha256", "parent_sha256", "review_sha256",
                         "build_catalog_sha256", "qualification_parent_sha256"});
  const auto registry_pin = required_text(settings, "registry_sha256");
  return {{pinned_json(required_text(settings, "registry"), registry_pin), registry_pin},
          required_text(settings, "parent_sha256"), required_text(settings, "review_sha256"),
          settings["build_catalog_sha256"].text(), settings["qualification_parent_sha256"].text()};
}

inline constexpr char input_claim_schema[] = "unllm.input-record-claims/1";
inline constexpr char input_claim_records[] = "input-record-claims.json";
inline constexpr char input_claim_review_file[] = "evidence/input-record-claims-review.json";

inline Json input_claim_parent_projection(const fs::path &package, const Json &manifest,
                                         const InputClaimReview &review) {
  constexpr auto parent_file = "evidence/input-record-claims-parent.json";
  const auto interfaces = manifest["interfaces"], files = manifest["files"];
  const auto view = interfaces["input_record_claims"];
  check(view.is_object(), "Missing input-record claims interface");
  fields_only(view, {"version", "records", "review", "parent_manifest", "parent_sha256"});
  check(manifest["status"].text() == input_claim_trial_status &&
            view["version"].text() == input_claim_schema &&
            view["records"].text() == input_claim_records &&
            view["review"].text() == input_claim_review_file &&
            view["parent_manifest"].text() == parent_file &&
            view["parent_sha256"].text() == review.parent_pin &&
            files[parent_file].text() == review.parent_pin,
        "Unsupported input-record claim trial or parent");
  const auto parent = pinned_json(package / parent_file, review.parent_pin);
  auto expected = parent.clone();
  expected.set("status", manifest["status"]);
  expected["interfaces"].set("input_record_claims", view);
  for (const auto *file : {input_claim_records, parent_file, input_claim_review_file}) {
    check(!parent["files"].contains(file), "Claim attachment replaces a parent member");
    expected["files"].set(file, files[file]);
  }
  return expected;
}

inline Json exact_input_claim(const fs::path &package, const Json &files,
                             const std::string &logical) {
  const auto document = pinned_json(package / input_claim_records,
                                    required_text(files, input_claim_records));
  fields_only(document, {"schema", "records"});
  check(document["schema"].text() == input_claim_schema && document["records"].is_array(),
        "Invalid input-record claim records");
  Json record;
  for (const auto &candidate : document["records"].items()) {
    if (candidate["binding"]["logical_id"].text() != logical) continue;
    check(record.null(), "Duplicate input-record claim for the exact reader");
    record = candidate;
  }
  check(!record.null(), "Missing input-record claim for the exact reader");
  fields_only(record, {"binding", "claims", "evidence", "qualification_manifest_sha256"});
  return record;
}

inline Json pinned_input_claim_review(const fs::path &package, const Json &files,
                                     const InputClaimReview &review) {
  check(files[input_claim_review_file].text() == review.review_pin, "Input-record claim review pin differs");
  auto reviewed = pinned_json(package / input_claim_review_file, review.review_pin);
  check(reviewed["schema"].text() == "unllm.reviewed-input-record-claims-fixture/1",
        "Unsupported input-record claim review");
  return reviewed;
}

inline Json reviewed_input_record_claim(const fs::path &package, const Json &manifest,
                                        const Json &task, const StrictReaderEvidence &reader,
                                        const InputClaimReview &review) {
  const auto files = manifest["files"];
  check(canonical(input_claim_parent_projection(package, manifest, review)) == canonical(manifest),
        "Claim attachment changes the pinned parent");

  const auto &named = reader.named;
  auto key = Json::object();
  key.set("component_id", named["brick"]);
  key.set("binding_id", named["id"]);
  key.set("from", named["from"]);
  key.set("to", named["to"]);
  const auto logical = digest(key), row_pin = digest(named);
  const auto contract_pin = required_text(reader.proof, "contract_sha256");
  auto binding = Json::object();
  binding.set("logical_id", Json::string(logical));
  binding.set("binding_sha256", Json::string(row_pin));
  binding.set("contract_sha256", Json::string(contract_pin));
  PinnedDatabase projection(package / "contracts.sqlite", required_text(files, "contracts.sqlite"));
  auto query = prepare(projection.get(), R"SQL(
    SELECT count(*) FROM binding_category WHERE view='compatibility' AND logical_id=?
      AND component_id=? AND binding_id=? AND input=? AND output=?
      AND binding_sha256=? AND contract_sha256=? AND capability=?
  )SQL");
  int column = 1;
  for (const auto &part : {logical, named["brick"].text(), named["id"].text(),
                           named["from"].text(), named["to"].text(), row_pin,
                           contract_pin, named["effect"].text()})
    bind_text(query, column++, part);
  check(sqlite3_step(query.get()) == SQLITE_ROW && sqlite3_column_int(query.get(), 0) == 1 &&
            sqlite3_step(query.get()) == SQLITE_DONE,
        "Named reader is outside the exact compatibility projection");

  const auto record = exact_input_claim(package, files, logical);
  check(canonical(record["binding"]) == canonical(binding),
        "Input-record claim binding pins differ from the approved reader");
  auto reviewed = pinned_input_claim_review(package, files, review);
  reviewed.erase("schema");
  check(canonical(reviewed) == canonical(record) &&
            record["qualification_manifest_sha256"].text() ==
                manifest["interfaces"]["reviewed_local_batch"]["qualification_sha256"].text(),
        "Input-record claim differs from its pinned review or qualification");

  auto verified_pins = Json::object();
  for (const auto &[name, path] : reader.evidence)
    verified_pins.set(path, reader.proof["evidence"][name]);
  check(canonical(record["evidence"]) == canonical(verified_pins),
        "Input-record claim witness pins differ from the verified domain evidence");
  const auto claims = record["claims"], domain = claims["domain"];
  fields_only(claims, {"domain"});
  fields_only(domain, {"value", "cases"});
  const auto cases = domain["cases"];
  check(domain["value"].text() == task["input"]["domain"].text() &&
            cases.is_array() && cases.size() > 0 && cases.size() <= reader.trials.size(),
        "Input-record domain claim differs from the requested domain");
  std::set<std::string> names;
  for (const auto &name : cases.items())
    check(name.is_string() && names.insert(name.text()).second && reader.trials.contains(name.text()),
          "Claim witness is outside the verified strict-domain observations");

  auto proof = Json::object();
  proof.set("binding", binding);
  proof.set("connector", reader.proof["connector"]);
  proof.set("named_reader", named["id"]);
  proof.set("domain", domain["value"]);
  proof.set("witness_cases", cases);
  proof.set("attachment_sha256", files[input_claim_records]);
  proof.set("review_sha256", Json::string(review.review_pin));
  proof.set("qualification_manifest_sha256", record["qualification_manifest_sha256"]);
  return proof;
}
} // namespace v5

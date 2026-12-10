#pragma once

#include "framing_claim.h"
#include "input_record_claims.h"

namespace v5 {
inline Json reviewed_lf_input_claim(const fs::path &package, const Json &manifest,
                                   const Json &task, const Json &connector,
                                   const InputClaimReview &review) {
  using binding_admission::Package;
  const auto files = manifest["files"];
  auto expected = input_claim_parent_projection(package, manifest, review);
  auto key = Json::object();
  key.set("component_id", connector["brick"]);
  key.set("binding_id", connector["id"]);
  key.set("from", connector["from"]);
  key.set("to", connector["to"]);
  const auto logical = digest(key);
  const auto attachment = exact_input_claim(package, files, logical);
  check(attachment["binding"]["binding_sha256"].text() == digest(connector),
        "Input-record claim raw binding differs from the selected reader");
  const auto prefix = "evidence/retained-bindings/" + logical + "/";
  const auto archive_path = package / prefix;
  const auto manifest_name = prefix + "manifest.json";
  const auto manifest_pin = required_text(attachment, "qualification_manifest_sha256");
  check(files[manifest_name].text() == manifest_pin &&
            fs::canonical(archive_path / "manifest.json") == archive_path / "manifest.json",
        "Detached reader qualification manifest differs");
  const Package stage{archive_path.lexically_normal(),
                      pinned_json(package / manifest_name, manifest_pin)};
  auto allow_archive_pin = [&](const std::string &path, const std::string &pin) {
    const fs::path relative(path);
    const auto member = prefix + path;
    check(!relative.empty() && !relative.is_absolute() && relative == relative.lexically_normal() &&
              *relative.begin() != ".." && path.find('\0') == path.npos &&
              !expected["files"].contains(member) && files[member].text() == pin,
          "Detached reader evidence pin or path differs: " + path);
    expected["files"].set(member, files[member]);
  };
  allow_archive_pin("manifest.json", manifest_pin);
  for (const auto &[member, pin] : stage.manifest["files"].members())
    allow_archive_pin(member, pin.text());
  check(canonical(expected) == canonical(manifest), "Claim attachment changes the pinned parent");
  check(!review.qualification_parent_pin.empty(), "Expected a pinned detached qualification parent");
  const auto record = binding_admission::qualified_binding(
      {package, manifest}, stage, connector, review.qualification_parent_pin,
      required_text(manifest, "baseline_sha256"));
  auto evidence = Json::object(), declared = attachment["evidence"];
  fields_only(declared, {prefix + "spec.json", prefix + "standalone.json", prefix + "integration.json"});
  for (const auto *member : {"spec.json", "standalone.json", "integration.json"}) {
    const auto pin = required_text(declared, prefix + member);
    check(pin == stage.pin(member), "LF claim evidence differs from the qualified archive");
    evidence.set(member, Json::string(pin));
  }
  auto fixture = attachment.clone();
  fixture.set("schema", Json::string("unllm.reviewed-input-record-claims-fixture/1"));
  fixture.set("evidence", evidence);
  auto proof = input_record_claim::verify_fixture(task, stage, manifest_pin, record, fixture);
  check(canonical(fixture) == canonical(pinned_input_claim_review(package, files, review)),
        "LF attachment differs from its pinned review");
  proof.set("connector", connector["id"]);
  proof.set("qualification_manifest_sha256", Json::string(manifest_pin));
  proof.set("attachment_sha256", files[input_claim_records]);
  proof.set("review_sha256", Json::string(review.review_pin));
  proof.set("evidence", declared);
  return proof;
}
} // namespace v5

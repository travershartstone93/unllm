// Read-only §3.2 return leg. A qualified proposal still needs an independent
// build and behavioral check; the review itself cannot close a gap.
#include "capability_gap.h"
#include "package_record.h"
#include "relational_review_return.h"
#include <iostream>
using namespace v5;
namespace {
std::set<std::string> ids(const Json &values, const char *field = nullptr) {
  check(values.is_array(), "Expected inventory array");
  std::set<std::string> names;
  for (auto v : values.items()) {
    auto id = field ? required_text(v, field) : v.text();
    check(!id.empty() && names.insert(id).second,
          "Invalid or repeated inventory identity");
  }
  return names;
}

int record_return(Json result, const Json &receipt, const std::string &pin,
                  const std::string &receipt_pin) {
  result.set("status", Json::string(receipt["proposed_providers"].size()
                                     ? "ready_for_independent_verification" : "recorded_open"));
  result.set("gap_id", receipt["gap_id"]);
  result.set("receipt_sha256", Json::string(receipt_pin));
  result.set("disposition", receipt["disposition"]);
  result.set("reviewed_catalog", Json::string(pin));
  std::cout << canonical(result) << '\n';
  return 0;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 6 || argc == 7, "Usage: v5-review-return GAP RETURN RETURN_PIN "
                                "PACKAGE PACKAGE_PIN [SELECTED_DECISION]");
  auto receipt = pinned_json(argv[2], argv[3]);
  check(receipt["schema"].text() == "unllm.acquisition-receipt/1",
        "Unsupported acquisition receipt");
  auto gap = pinned_json(argv[1], required_text(receipt, "gap_sha256"));
  const fs::path pkg = argv[4];
  const std::string pin = argv[5];
  auto manifest = pinned_json(pkg / "manifest.json", pin),
       files = manifest["files"];
  check(receipt["reviewed_catalog_sha256"].text() == pin &&
            gap["schema"].text() == "unllm.capability-gap/1",
        "Unexpected catalog or gap schema");
  auto task = replay_admission(gap);
  check(digest(admitted_identity(task)) == required_text(gap, "gap_id") &&
            receipt["typed_task_sha256"].text() == digest(gap["typed_task"]),
        "Obligations or typed goal changed");
  for (auto field : {"gap_id", "goal_id", "obligation_ids", "catalog_sha256",
                     "diagnosis", "environment"})
    check(gap.contains(field) &&
              canonical(gap[field]) == canonical(receipt[field]),
          "Return changed field: " + std::string(field));
  for (auto field : {"activated", "mining_authorized"})
    check(receipt[field].is_boolean() && !receipt[field].flag(),
          "Review-only return required");
  check(gap["mining_authorized"].is_boolean() &&
            !gap["mining_authorized"].flag() &&
            receipt["scheduled_jobs"].is_array() &&
            !receipt["scheduled_jobs"].size(),
        "Unexpected acquisition authority");
  if (relational_row_task(task) && gap["diagnosis"]["route"].text() == "catalog_review") {
    check(argc == 6, "Open relational review accepts no selected decision");
    const auto gap_path = fs::absolute(argv[1]).lexically_normal();
    auto checked = checked_relational_return(gap_path, {fs::canonical(pkg), manifest}, pin,
                                              task, gap, receipt);
    return record_return(checked, receipt, pin, argv[3]);
  }
  auto rows = pinned_json(
      pkg / "bundle/providers/contracts.json",
      required_text(files, "bundle/providers/contracts.json"))["providers"];
  auto inventory = receipt["inventory"];
  check(rows.is_array() && inventory["scanned_binding_count"].is_integer() &&
            size_t(inventory["scanned_binding_count"].integer()) == rows.size(),
        "Incomplete raw inventory");
  const auto input = task["input"]["port"].text(),
             output = task["output"]["port"].text();
  std::set<std::string> direct, readers, writers;
  for (auto row : rows.items()) {
    auto from = required_text(row, "from"), to = required_text(row, "to"),
         id = required_text(row, "id");
    if (from == input && to == output)
      direct.insert(id);
    if (from == "in:" + task["input_type"].text() && to == input)
      readers.insert(id);
    if (from == output && to == "out:" + task["output_type"].text())
      writers.insert(id);
  }
  check(direct == ids(inventory["direct"], "binding_id") &&
            readers == ids(inventory["input_readers"]) &&
            writers == ids(inventory["output_writers"]),
        "Raw direct binding or adapter inventory differs");
  auto disposition = required_text(receipt, "disposition"),
       route = gap["diagnosis"]["route"].text();
  auto proposed = receipt["proposed_providers"];
  check(proposed.is_array(), "Expected proposed providers");
  if (disposition == "qualified_provider_proposed") {
    check(argc == 7 && route == "qualification" && proposed.size() == 1 &&
              receipt["proposed_catalog_sha256"].text() == pin,
          "Expected pinned qualification proposal");
    auto decision = pinned_json(
        argv[6], required_text(receipt, "consumer_decision_sha256"));
    check(decision["package"].text() == pin &&
              decision["task_sha256"].text() == digest(task) &&
              decision["status"].text() == "selected" &&
              decision["search_complete"].flag() &&
              decision["eligible"].size() == 1,
          "Proposal differs from main selection");
    auto p = proposed.at(0), pick = decision["eligible"].at(0);
    check(p["binding_id"].text() == pick["id"].text() &&
              p["provider_id"].text() == pick["brick"].text() &&
              p["input"].text() == input && p["output"].text() == output &&
              direct.contains(pick["id"].text()) &&
              p["capability_id"].text() == pick["effect"].text(),
          "Wrong proposed implementation");
    auto contracts = pinned_json(pkg / "contracts.json",
                                 required_text(files, "contracts.json"));
    bool verified = false;
    PinnedEvidence evidence(pkg, files);
    for (auto c : contracts.items())
      if (c["provider_id"].text() == p["provider_id"].text()) {
        check(!verified &&
                  record_hash(c) == required_text(p, "contract_sha256") &&
                  c["interface"]["callable"].text() == pick["call"].text() &&
                  p["qualification"].text() == "ordinary-emission-tested" &&
                  c["qualification"]["level"].text() ==
                      p["qualification"].text() &&
                  canonical(c["source"]) == canonical(p["source"]),
              "Proposed contract or source differs");
        for (auto kind : {"independent", "integration"}) {
          const auto ref = required_text(c["qualification"], kind);
          check(required_text(p["evidence"][kind], "reference") == ref &&
                    required_text(p["evidence"][kind], "sha256") ==
                        evidence.check_reference(ref),
                "Proposed qualification evidence differs");
        }
        verified = true;
      }
    check(verified, "Proposed provider has no qualified contract");
  } else {
    check(argc == 6 && proposed.size() == 0 &&
              receipt.contains("proposed_catalog_sha256") &&
              receipt["proposed_catalog_sha256"].null(),
          "Unexpected proposal on open gap");
    if (route == "catalog_review")
      check(disposition == (direct.empty()
                                ? "no_direct_binding_in_reviewed_catalog"
                                : "direct_bindings_require_contract_review"),
            "Incorrect catalog disposition");
    else
      check(disposition == (route == "qualification"
                                ? "qualification_review_pending"
                                : "returned_to_" + route),
            "Unexpected failure routing");
  }
  return record_return(Json::object(), receipt, pin, argv[3]);
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

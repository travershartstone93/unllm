#include "harness_diagnostics.h"
#include "capability_gap.h"

namespace v5 {
Json check_semantic_refusal(const Json &task, const std::string &catalog,
                           int exit_code, const Json &decision, const Json &gap,
                           const Json &emission) {
  const auto identity = admitted_identity(task);
  check(identity.is_object() && gap["schema"].text() == "unllm.capability-gap/1" &&
            gap["catalog_sha256"].text() == catalog && decision["package"].text() == catalog &&
            decision["task_sha256"].text() == digest(replay_admission(identity)) &&
            gap["gap_id"].text() == digest(identity) && gap["mining_authorized"].is_boolean() &&
            !gap["mining_authorized"].flag(),
        "Unbound capability-gap evidence");
  for (const auto &[field, value] : identity.members())
    check(canonical(gap[field]) == canonical(value), "Changed gap identity field: " + field);

  const auto diagnosis = gap["diagnosis"], eligible = decision["eligible"],
             considered = decision["considered"], unrecognized = decision["unrecognized"];
  check(diagnosis["scope"].text() == "qualified_direct_bindings" && eligible.is_array() &&
            considered.is_array() && unrecognized.is_array() &&
            diagnosis["complete_within_scope"].is_boolean() && decision["search_complete"].is_boolean() &&
            diagnosis["complete_within_scope"].flag() == decision["search_complete"].flag() &&
            canonical(diagnosis["candidates"]) == canonical(considered) &&
            canonical(diagnosis["unrecognized"]) == canonical(unrecognized),
        "Gap differs from recorded lookup decision");

  const auto kind = required_text(diagnosis, "kind"), route = required_text(diagnosis, "route"),
             choice = required_text(decision, "status");
  auto result = Json::object();
  std::string stage, observed;
  if (route == "intake" && (kind == "unsupported_semantics" || kind == "clarify")) {
    check(exit_code == 2 && choice == kind && emission.null(), "Intake refusal crossed planning");
    if (kind == "unsupported_semantics")
      check(unrecognized.size() != 0 && eligible.size() == 0, "Unsupported meaning has no witness");
    else
      (void)required_text(decision, "question");
    stage = "intake";
    observed = kind == "clarify" ? "clarification_required" : "unsupported";
  } else if (route == "catalog_review" && kind == "no_qualified_provider") {
    check(exit_code == 2 && choice == kind && emission.null() && decision["search_complete"].flag() &&
              considered.size() == 0 && eligible.size() == 0 && unrecognized.size() == 0,
          "Missing provider lacks a complete scoped lookup");
    stage = "qualified_provider_lookup";
    observed = "construction_failure";
  } else if (route == "construction" && kind == "planning_failed") {
    check(exit_code == 1 && choice == "selected" && decision["search_complete"].flag() &&
              eligible.size() == 1 && considered.size() > 0 && unrecognized.size() == 0,
          "Planning refusal has no selected provider");
    const auto providers = emission["providers"];
    check(providers.is_array() && providers.size() == 1, "Planning refusal has no inspectable plan");
    const auto plan = providers.at(0), holes = plan["plan"]["holes"];
    check(plan["status"].text() == "partial" && holes.is_array() && holes.size() > 0 &&
              plan["typed_gaps"].is_array() && plan["typed_gaps"].size() == holes.size(),
          "Planning refusal has no typed hole");
    for (std::size_t i = 0; i < holes.size(); ++i) {
      const auto hole = holes.at(i), typed = plan["typed_gaps"].at(i);
      for (const auto *port : {"from", "to"})
        check(required_text(hole, port) == required_text(typed, port), "Inconsistent typed hole");
    }
    result.set("holes", holes);
    stage = "port_planning";
    observed = "construction_failure";
  } else {
    throw Unsupported("Unsupported or inconsistent capability-gap diagnosis");
  }
  result.set("first_failed_stage", Json::string(stage));
  result.set("observed_status", Json::string(observed));
  result.set("diagnosis", diagnosis);
  result.set("gap_id", gap["gap_id"]);
  result.set("goal_id", gap["goal_id"]);
  result.set("obligation_ids", gap["obligation_ids"]);
  result.set("application_delivered", Json::boolean(false));
  return result;
}
} // namespace v5

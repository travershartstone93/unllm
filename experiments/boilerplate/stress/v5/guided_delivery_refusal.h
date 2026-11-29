#pragma once

#include "capability_gap.h"
#include "harness_diagnostics.h"

namespace v5 {
inline constexpr char guided_delivery_refusal_schema[] = "unllm.guided-file-delivery-refusal/1";
inline constexpr int guided_delivery_refusal_exit = 2;

inline Json guided_refusal_decision(const Json &task, const Json &reply,
                                   const std::string &task_pin, const std::string &catalog_pin) {
  auto decision = reply["decision"].clone();
  check(reply["route"].text() == "confirmed_file_goal" &&
            reply["catalog_sha256"].text() == catalog_pin &&
            reply["task_bytes_sha256"].text() == task_pin &&
            decision["package"].text() == catalog_pin &&
            reply["status"].text() == decision["status"].text() &&
            reply["status"].text() != "built" && !reply.contains("program") &&
            !reply.contains("plan") && !reply.contains("source") &&
            decision["search_complete"].flag(),
        "File refusal differs from the pinned lookup or approved goal");
  classify_file_build_decision(task, decision);
  check(decision["status"].text() == "unsupported_semantics",
        "Expected a vocabulary refusal before planning");
  return decision;
}
} // namespace v5

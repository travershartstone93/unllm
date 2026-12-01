#pragma once

#include "capability_gap.h"
#include "harness_diagnostics.h"

namespace v5 {
inline constexpr char guided_delivery_refusal_schema[] = "unllm.guided-file-delivery-refusal/1";
inline constexpr int guided_delivery_refusal_exit = 2;

inline bool is_guided_file_refusal(const Json &task, const Json &reply) {
  const auto status = reply["status"].text();
  const auto decision = reply["decision"];
  return decision["search_complete"].flag() &&
         (status == "no_qualified_provider" ||
          (status == "missing_operation" && task.contains(file_operation.key)) ||
          (status == "incompatible" && task["output"].contains("role") &&
           decision["unrecognized"].size()));
}

inline Json guided_refusal_decision(const Json &task, const Json &reply,
                                   const std::string &task_pin, const std::string &catalog_pin) {
  auto decision = reply["decision"].clone();
  check(is_guided_file_refusal(task, reply) &&
            reply["route"].text() == "confirmed_file_goal" &&
            reply["catalog_sha256"].text() == catalog_pin &&
            reply["task_bytes_sha256"].text() == task_pin &&
            decision["package"].text() == catalog_pin &&
            reply["status"].text() == decision["status"].text() &&
            !reply.contains("program") && !reply.contains("plan") && !reply.contains("source"),
        "File refusal differs from the pinned lookup or approved goal");
  classify_file_build_decision(task, decision);
  const auto status = reply["status"].text();
  const auto expected = status == "incompatible" ? "unsupported_semantics" : status;
  check(decision["status"].text() == expected,
        "Expected a vocabulary, operation or direct-provider refusal before planning");
  return decision;
}
} // namespace v5

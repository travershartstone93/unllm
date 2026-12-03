#pragma once

#include "qualified_binding_view.h"
#include "semantic_task.h"

namespace v5 {
Json reviewed_run_relation(const binding_admission::Package &package, const Json &task,
                           const Json &qualified, const Json &semantics, const Json &member);

Json verify_pending_run_review(const binding_admission::Package &package, const std::string &catalog_pin,
                               const Json &task, const std::string &task_pin, const Json &review);
} // namespace v5

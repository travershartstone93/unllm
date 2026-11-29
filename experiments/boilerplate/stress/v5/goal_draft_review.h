#pragma once

#include "unllm/symbolic/common.h"

#include <functional>

namespace unllm::native::experiment {
inline constexpr char application_draft_schema[] = "unllm.application-draft/1";
inline constexpr char format_source_direction_issue[] = "file_format_source_direction";
inline constexpr std::size_t draft_file_limit = 512 * 1024;
inline constexpr std::size_t question_registry_file_limit = 65536;

// Read the submission only after the backend has established the current ticket.
using ReadSubmission = std::function<Json()>;

Json review_draft(const Json &draft);
Json decide_draft(const Json &draft, const ReadSubmission &approval = {});
Json draft_from_request(const std::string &request);
} // namespace unllm::native::experiment

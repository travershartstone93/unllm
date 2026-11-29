#pragma once

#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
bool file_format_source_conflicts(const std::string &quote, const Json &path);
Json file_format_proposals(const Json &registry, const Json &draft);
Json review_file_formats(const Json &registry, const Json &draft, const Json &selections);
} // namespace unllm::native::experiment

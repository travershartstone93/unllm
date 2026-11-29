#pragma once

#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
Json file_format_role_evidence(const std::string &quote, const std::filesystem::path &resources);
bool ace_file_format_source_conflicts(const std::string &quote, const std::string &field);
} // namespace unllm::native::experiment

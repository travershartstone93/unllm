#pragma once

#include "unllm/symbolic/semantics.h"

namespace unllm::native {
Json inspect_program_paragraphs(const std::string &source,
                                const std::filesystem::path &resources,
                                SemanticParser &parser, Deadline deadline);
} // namespace unllm::native

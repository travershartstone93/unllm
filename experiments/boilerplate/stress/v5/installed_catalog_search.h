#pragma once

#include "unllm/symbolic/common.h"

#include <filesystem>
#include <string>

namespace v5 {
int search_installed_catalog(const std::filesystem::path &package, const std::string &manifest_pin,
                             const std::string &query, bool literal);
unllm::native::Json authorize_installed_catalog_choice(const std::filesystem::path &package,
                                                       const std::string &manifest_pin,
                                                       const unllm::native::Json &choice);
}

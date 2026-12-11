#pragma once

#include <filesystem>
#include <string>

namespace v5 {
int search_installed_catalog(const std::filesystem::path &package, const std::string &manifest_pin,
                             const std::string &query, bool literal);
}

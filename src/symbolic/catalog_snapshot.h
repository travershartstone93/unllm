#pragma once

#include <filesystem>
#include <string>

namespace unllm::native {
struct ReviewedCatalogSnapshot {
  std::filesystem::path package;
  std::filesystem::path bundle;
  std::string manifest_sha256;
  std::string bundle_sha256;
};

ReviewedCatalogSnapshot capture_reviewed_catalog(const std::filesystem::path &selected);
}

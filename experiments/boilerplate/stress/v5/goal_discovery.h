#pragma once
#include "unllm/symbolic/common.h"

namespace unllm::native::experiment {
struct FeatureLinkRequest {
  std::filesystem::path path;
  std::string pin, registry_sha256;
  const Json &registry, &guidance;
};
struct CategoryQuestionRequest {
  std::filesystem::path path;
  std::string pin, registry_sha256;
  const Json &registry;
};
struct CatalogClaimRequest {
  std::filesystem::path path;
  std::string pin;
};
Json discover(const std::filesystem::path &package, const std::string &pin,
              const Json &selection, const FeatureLinkRequest *links = nullptr,
              const CategoryQuestionRequest *category_questions = nullptr,
              const CatalogClaimRequest *claim_request = nullptr);
} // namespace unllm::native::experiment

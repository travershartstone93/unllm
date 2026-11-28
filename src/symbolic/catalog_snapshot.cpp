#include "catalog_snapshot.h"

#include "unllm/symbolic/process.h"

namespace unllm::native {
ReviewedCatalogSnapshot capture_reviewed_catalog(const std::filesystem::path &selected) {
  namespace fs = std::filesystem;
  const auto package = fs::canonical(selected);
  auto read_member = [&](const char *name) {
    const auto file = package / name;
    if (!fs::is_regular_file(file) || fs::canonical(file) != file)
      throw Unsupported("Missing or redirected catalog member: " + std::string(name));
    return read_file(file, 64 * 1024 * 1024);
  };
  const auto bytes = read_member("manifest.json");
  const auto manifest = Json::parse(bytes);
  if (manifest["schema"].text() != "unllm.staged-acquisition/1" ||
      manifest["status"].text() != "local staged review" ||
      manifest["contract_version"].text() != "unllm.brick-contract/1")
    throw Unsupported("Expected a regular reviewed catalog package");
  const auto files = manifest["files"];
  const auto bundle_pin = sha256(read_member("bundle/SHA256SUMS"));
  if (bundle_pin != manifest["bundle_sha256"].text() ||
      bundle_pin != files["bundle/SHA256SUMS"].text() ||
      sha256(read_member("bundle/providers/contracts.json")) != files["bundle/providers/contracts.json"].text())
    throw Unsupported("Reviewed catalog bundle differs from its manifest");
  return {package, package / "bundle", sha256(bytes), bundle_pin};
}
}

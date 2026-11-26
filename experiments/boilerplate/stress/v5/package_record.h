#pragma once
#include "unllm/symbolic/process.h"
#include <map>

namespace v5 {
using namespace unllm::native;

class PinnedEvidence {
  std::filesystem::path package;
  Json files;
  std::map<std::string, std::string> contents;
  std::map<std::string, Json> documents;

public:
  PinnedEvidence(const std::filesystem::path &root, const Json &pins)
      : package(root), files(pins) {}
  std::string check_reference(const std::string &ref) {
    const auto hash = ref.find('#');
    const auto name = ref.substr(0, hash);
    const std::filesystem::path path = name;
    if (path.parent_path() != "evidence" || path.filename() == "." ||
        path.filename() == ".." || path.filename().empty())
      throw Unsupported("Invalid evidence file name");
    const auto pin = required_text(files, name);
    if (!contents.contains(name)) {
      auto bytes = read_file(package / path, 64 * 1024 * 1024);
      if (sha256(bytes) != pin)
        throw Unsupported("Evidence digest mismatch: " + name);
      contents.emplace(name, std::move(bytes));
    }
    if (hash != std::string::npos) {
      if (!documents.contains(name))
        documents.emplace(name, Json::parse(contents.at(name)));
      if (!documents.at(name).contains(ref.substr(hash + 1)))
        throw Unsupported("Missing named evidence in " + ref);
    }
    return pin;
  }
};

inline Json pinned_json(const std::filesystem::path &file,
                        const std::string &pin) {
  auto bytes = read_file(file, 64 * 1024 * 1024);
  if (sha256(bytes) != pin)
    throw std::runtime_error("Digest mismatch for " + file.filename().string());
  return Json::parse(bytes);
}

// The miner pins the sorted, two-space-indented JSON record with its final LF.
inline std::string record_hash(const Json &record) {
  Process format({"jq", "-S", "."});
  auto deadline = after_ms(5000);
  format.write(record.dump(), deadline);
  const auto formatted = format.finish(deadline);
  if (formatted.exit_code)
    throw Unsupported("Could not serialize package record");
  return sha256(formatted.out);
}
} // namespace v5

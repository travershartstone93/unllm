#include "category_replay_check.h"
#include "package_record.h"
#include "pinned_database.h"
#include <algorithm>
#include <map>
#include <regex>

namespace v5 {
namespace {
constexpr std::string_view index_dir = "packs/qualified-categories/tantivy/";
constexpr std::string_view query_pin = "4ff7b707889ab46f8be9f1972e18d24dce3cf924fd3e67cad0045dbc2b98dce5";
constexpr std::string_view writer_pin = "2aa7bddfaabc8a5a26740f808b62d30eaa2d65784f26d794e26b5ea39679380a";

struct Content {
  std::string header, managed, strict_managed;
  std::map<std::string, std::string> payloads;
  std::set<std::string> managed_names;
};

std::string member_bytes(const fs::path &root, const std::string &name, const std::string &pin) {
  const fs::path relative = name;
  check(!relative.empty() && relative.is_relative() && relative == relative.lexically_normal() &&
        *relative.begin() != ".." && name.find('\0') == name.npos, "Unsafe replay member path: " + name);
  const fs::path path = root / name;
  check(fs::canonical(path) == path && fs::is_regular_file(path), "Invalid replay member path: " + name);
  auto bytes = read_file(path, 64 * 1024 * 1024);
  check(sha256(bytes) == pin, "Replay member digest differs: " + name);
  return bytes;
}

Content content(const fs::path &root, const Json &manifest, Json &arm) {
  Content result;
  const auto files = manifest["files"];
  const auto header_path = std::string(index_dir) + "meta.json";
  const auto managed_path = std::string(index_dir) + ".managed.json";
  const auto producer = Json::parse(member_bytes(root, "cross-check.json", required_text(files, "cross-check.json")));
  // The source audit proved unordered managed paths for this reader and indexer pair.
  check(producer["query_library"].text() == query_pin && producer["tantivy_binary"].text() == writer_pin &&
        query_pin == UNLLM_V5_CATEGORY_SEARCH_SHA256, "Unreviewed Tantivy managed-file format");
  auto header = Json::object();
  for (const auto &[name, value] : manifest.members())
    if (name != "files") header.set(name, value);
  result.header = canonical(header);

  auto meta = member_bytes(root, header_path, required_text(files, header_path));
  result.managed = member_bytes(root, managed_path, required_text(files, managed_path));
  arm.set("managed_sha256", Json::string(sha256(result.managed)));
  arm.set("meta_sha256", Json::string(sha256(meta)));
  const auto segments = Json::parse(meta)["segments"];
  check(segments.is_array(), "Missing Tantivy segment declarations");
  static const std::regex uuid("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
  std::map<std::string, std::string> ids;
  for (const auto &segment : segments.items()) {
    const auto id = required_text(segment, "segment_id");
    const auto alias = "segment-" + std::to_string(ids.size());
    auto compact = id;
    std::erase(compact, '-');
    check(std::regex_match(id, uuid) && ids.emplace(compact, alias).second, "Invalid or duplicate Tantivy segment ID");
    const auto quoted = "\"" + id + "\"";
    const auto position = meta.find(quoted);
    check(position != std::string::npos && meta.find(quoted, position + quoted.size()) == std::string::npos,
          "Ambiguous segment ID occurrence in meta.json");
    meta.replace(position, quoted.size(), "\"" + alias + "\"");
  }

  std::set<std::string> inventory{"meta.json"}, pinned, used_ids;
  for (const auto &[name, pin] : files.members()) {
    (void)member_bytes(root, name, pin.text());
    auto key = name, digest = pin.text();
    if (name.starts_with(index_dir)) {
      const auto filename = name.substr(index_dir.size());
      pinned.insert(filename);
      if (name == managed_path) continue;
      if (name == header_path) digest = sha256(meta);
      else if (filename != ".tantivy-meta.lock" && filename != ".tantivy-writer.lock") {
        const auto dot = filename.find('.');
        const auto id = filename.substr(0, dot);
        check(dot != filename.npos && ids.contains(id), "Unmapped Tantivy payload: " + filename);
        used_ids.insert(id);
        const auto mapped = ids.at(id) + filename.substr(dot);
        inventory.insert(mapped);
        key = std::string(index_dir) + mapped;
      }
    }
    check(result.payloads.emplace(key, digest).second, "Duplicate mapped replay member: " + key);
  }
  check(used_ids.size() == ids.size(), "Declared Tantivy segment lacks pinned payloads");
  std::set<std::string> actual;
  for (const auto &entry : fs::directory_iterator(root / index_dir))
    actual.insert(entry.path().filename().string());
  check(actual == pinned, "Unpinned or missing Tantivy index files");

  const auto managed = Json::parse(result.managed);
  check(managed.is_array(), "Managed filename inventory is not an array");
  result.strict_managed = result.managed;
  for (const auto &item : managed.items()) {
    const auto name = item.text();
    check(item.is_string() && pinned.contains(name), "Managed filename lacks a pinned payload: " + name);
    const auto dot = name.find('.');
    const auto id = name.substr(0, dot);
    const auto mapped = ids.contains(id) ? ids.at(id) + name.substr(dot) : name;
    check(result.managed_names.insert(mapped).second, "Duplicate managed filename: " + name);
    if (name == mapped) continue;
    const auto quoted = "\"" + name + "\"";
    const auto pos = result.strict_managed.find(quoted);
    check(pos != std::string::npos, "Managed filename does not use literal JSON spelling: " + name);
    result.strict_managed.replace(pos, quoted.size(), "\"" + mapped + "\"");
  }
  check(result.managed_names == inventory, "Managed filename inventory omits or adds a payload");
  arm.set("managed_file_count", Json::number(result.managed_names.size()));
  arm.set("verified_file_count", Json::number(files.size()));
  arm.set("mapped_managed_sha256", Json::string(sha256(result.strict_managed)));
  return result;
}

Json compare_arm(const fs::path &root, const std::string &pin, const Content &base,
                 const Json &expected_live, const CategoryRows &bindings, const CategoryRows &facets,
                 const Json &class_contracts, const fs::path &work) {
  auto arm = Json::object();
  arm.set("catalog_sha256", Json::string(pin));
  try {
    const auto manifest = pinned_json(root / "manifest.json", pin);
    const auto current = content(root, manifest, arm);
    arm.set("strict_segment_id_only", Json::boolean(current.header == base.header && current.payloads == base.payloads &&
                                                     current.strict_managed == base.strict_managed));
    check(current.header == base.header, "Stage manifest metadata differs");
    check(current.managed_names == base.managed_names, "Mapped managed filename sets differ");
    auto a = base.payloads.cbegin(), b = current.payloads.cbegin();
    while (a != base.payloads.end() && b != current.payloads.end()) {
      check(*a == *b, "Mapped payload differs: " + std::min(a->first, b->first));
      ++a;
      ++b;
    }
    check(a == base.payloads.end() && b == current.payloads.end(), "Mapped payload inventory differs");
    arm.set("verified_payloads_match", Json::boolean(true));
    const PinnedDatabase db(root / "contracts.sqlite", required_text(manifest["files"], "contracts.sqlite"));
    check(fs::create_directory(work), "Expected a fresh category replay directory");
    const auto live = category_discovery_readback(root, manifest, db.get(), bindings, facets, class_contracts, work);
    check(live["matches"].flag(), "Replay live discovery failed: " + live["mismatch"].text());
    check(expected_live["matches"].flag() && canonical(live) == canonical(expected_live),
          "Replay live discovery differs from the pinned candidate");
    arm.set("live_observation_sha256", Json::string(digest(live)));
    arm.set("equivalent", Json::boolean(true));
  } catch (const std::exception &error) {
    arm.set("equivalent", Json::boolean(false));
    arm.set("mismatch", Json::string(error.what()));
  }
  return arm;
}
} // namespace

Json category_rebuild_comparison(const fs::path &root, const std::string &pin, const Json &manifest,
                                 const Json &discovery, const CategoryRows &bindings, const CategoryRows &facets,
                                 const Json &class_contracts, const fs::path &work, const Args &rebuilds) {
  auto result = Json::object(), base_record = Json::object();
  const auto base = content(root, manifest, base_record);
  base_record.set("catalog_sha256", Json::string(pin));
  base_record.set("live_observation_sha256", Json::string(digest(discovery)));
  result.set("candidate", base_record);
  bool equivalent = true, strict = true;
  size_t index = 0;
  for (const auto *name : {"clean", "incremental"}) {
    const auto arm = compare_arm(fs::canonical(rebuilds.at(index)), rebuilds.at(index + 1), base,
                                 discovery, bindings, facets, class_contracts, work / name);
    index += 2;
    equivalent = equivalent && arm["equivalent"].flag();
    strict = strict && arm["strict_segment_id_only"].flag();
    result.set(name, arm);
  }
  result.set("tantivy_release", Json::string("0.26.2"));
  result.set("equivalent", Json::boolean(equivalent));
  result.set("strict_segment_id_only", Json::boolean(strict));
  return result;
}
}

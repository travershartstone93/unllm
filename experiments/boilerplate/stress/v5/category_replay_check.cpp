#include "category_replay_check.h"
#include "package_record.h"
#include "pinned_database.h"
#include "projection_readback.h"
#include <algorithm>
#include <map>
#include <regex>

namespace v5 {
namespace {
constexpr std::string_view category_index = "packs/qualified-categories/tantivy/";
constexpr std::string_view compatibility_index = "packs/brickcontracts/tantivy/";
constexpr std::string_view query_pin = "4ff7b707889ab46f8be9f1972e18d24dce3cf924fd3e67cad0045dbc2b98dce5";
constexpr std::string_view writer_pin = "2aa7bddfaabc8a5a26740f808b62d30eaa2d65784f26d794e26b5ea39679380a";

using Payloads = std::map<std::string, std::string>;

struct IndexContent {
  std::string strict_managed;
  Payloads payloads;
  std::set<std::string> managed_names;
  int64_t documents = 0;
};

struct Content {
  std::string header;
  Payloads other_payloads;
  std::map<std::string_view, IndexContent> indexes;
  Json compatibility_queries;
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

IndexContent index_content(const fs::path &root, std::string_view index_dir,
                           const Json &files, Json &arm) {
  IndexContent result;
  const auto prefix = std::string(index_dir);
  const auto header_path = prefix + "meta.json", managed_path = prefix + ".managed.json";
  auto meta = member_bytes(root, header_path, required_text(files, header_path));
  const auto managed_bytes = member_bytes(root, managed_path, required_text(files, managed_path));
  arm.set("managed_sha256", Json::string(sha256(managed_bytes)));
  arm.set("meta_sha256", Json::string(sha256(meta)));
  const auto segments = Json::parse(meta)["segments"];
  check(segments.is_array(), "Missing Tantivy segment declarations");
  static const std::regex uuid("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}");
  std::map<std::string, std::string> ids;
  for (const auto &segment : segments.items()) {
    const auto maximum = segment["max_doc"], deleted = segment["deletes"]["num_deleted_docs"];
    check(maximum.is_integer() && maximum.integer() >= 0 && maximum.integer() <= UINT32_MAX &&
              (deleted.null() || (deleted.is_integer() && deleted.integer() >= 0 &&
                                  deleted.integer() <= maximum.integer())),
          "Invalid Tantivy document count: " + prefix);
    result.documents += maximum.integer() - deleted.integer(0);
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
    if (!name.starts_with(index_dir)) continue;
    const auto filename = name.substr(index_dir.size());
    pinned.insert(filename);
    if (name == managed_path) continue;
    auto key = name, digest = pin.text();
    if (name == header_path) digest = sha256(meta);
    else {
      (void)member_bytes(root, name, digest);
      if (filename != ".tantivy-meta.lock" && filename != ".tantivy-writer.lock") {
        const auto dot = filename.find('.');
        const auto id = filename.substr(0, dot);
        check(dot != filename.npos && ids.contains(id), "Unmapped Tantivy payload: " + name);
        used_ids.insert(id);
        const auto mapped = ids.at(id) + filename.substr(dot);
        inventory.insert(mapped);
        key = prefix + mapped;
      }
    }
    check(result.payloads.emplace(key, digest).second, "Duplicate mapped replay member: " + key);
  }
  check(used_ids.size() == ids.size(), "Declared Tantivy segment lacks pinned payloads: " + prefix);
  std::set<std::string> actual;
  for (const auto &entry : fs::directory_iterator(root / index_dir))
    actual.insert(entry.path().filename().string());
  check(actual == pinned, "Unpinned or missing Tantivy index files: " + prefix);

  const auto managed = Json::parse(managed_bytes);
  check(managed.is_array(), "Managed filename inventory is not an array: " + prefix);
  result.strict_managed = managed_bytes;
  for (const auto &item : managed.items()) {
    const auto name = item.text();
    check(item.is_string() && pinned.contains(name), "Managed filename lacks a pinned payload: " + prefix + name);
    const auto dot = name.find('.');
    const auto id = name.substr(0, dot);
    const auto mapped = ids.contains(id) ? ids.at(id) + name.substr(dot) : name;
    check(result.managed_names.insert(mapped).second, "Duplicate managed filename: " + prefix + name);
    if (name == mapped) continue;
    const auto quoted = "\"" + name + "\"";
    const auto pos = result.strict_managed.find(quoted);
    check(pos != std::string::npos, "Managed filename does not use literal JSON spelling: " + name);
    result.strict_managed.replace(pos, quoted.size(), "\"" + mapped + "\"");
  }
  check(result.managed_names == inventory, "Managed filename inventory omits or adds a payload: " + prefix);
  arm.set("managed_file_count", Json::number(result.managed_names.size()));
  arm.set("verified_file_count", Json::number(pinned.size()));
  arm.set("mapped_managed_sha256", Json::string(sha256(result.strict_managed)));
  return result;
}

Content content(const fs::path &root, const Json &manifest, Json &arm) {
  Content result;
  const auto files = manifest["files"];
  const auto producer = Json::parse(member_bytes(root, "cross-check.json", required_text(files, "cross-check.json")));
  // Allow filename-set comparison only for the reviewed reader and writer pair.
  check(producer["query_library"].text() == query_pin && producer["tantivy_binary"].text() == writer_pin &&
        query_pin == UNLLM_V5_CATEGORY_SEARCH_SHA256, "Unreviewed Tantivy managed-file format");
  result.compatibility_queries = producer["tantivy"];
  auto header = manifest.clone();
  header.erase("files");
  result.header = canonical(header);

  auto indexes = Json::object();
  for (const auto namespace_path : {category_index, compatibility_index}) {
    const auto prefix = std::string(namespace_path);
    if (namespace_path == compatibility_index) {
      const auto members = files.members();
      const bool present = std::ranges::any_of(members, [&](const auto &member) {
        return member.first.starts_with(namespace_path);
      });
      check(present == fs::exists(root / prefix), "Unpinned or missing Tantivy index: " + prefix);
      if (!present) continue;
    }
    auto report = Json::object();
    result.indexes.emplace(namespace_path, index_content(root, namespace_path, files, report));
    indexes.set(prefix, report);
    if (namespace_path == category_index)
      for (const auto &[name, value] : report.members()) arm.set(name, value);
  }
  arm.set("tantivy_indexes", indexes);
  for (const auto &[name, pin] : files.members()) {
    if (name.starts_with(category_index) || name.starts_with(compatibility_index)) continue;
    (void)member_bytes(root, name, pin.text());
    result.other_payloads.emplace(name, pin.text());
  }
  arm.set("verified_file_count", Json::number(files.size()));
  return result;
}

void compare_payloads(const Payloads &expected, const Payloads &actual) {
  auto a = expected.cbegin(), b = actual.cbegin();
  while (a != expected.end() && b != actual.end()) {
    check(*a == *b, "Mapped payload differs: " + std::min(a->first, b->first));
    ++a;
    ++b;
  }
  check(a == expected.end() && b == actual.end(), "Mapped payload inventory differs");
}

Json compatibility_readback(const fs::path &root, const Json &files, const Content &content,
                            const fs::path &work) {
  if (!content.indexes.contains(compatibility_index)) return {};
  const auto index = work / "tantivy";
  check(fs::create_directories(index), "Expected a fresh compatibility readback directory");
  for (const auto &[name, pin] : files.members())
    if (name.starts_with(compatibility_index))
      save(index / fs::path(name).filename(), member_bytes(root, name, pin.text()));
  const std::string shard_name = "packs/brickcontracts/shard-000.sqlite";
  const auto shard_pin = required_text(files, shard_name);
  save(work / "shard-000.sqlite", member_bytes(root, shard_name, shard_pin));
  const auto hits = check_tantivy(work, shard_pin, content.compatibility_queries);
  const PinnedDatabase shard(work / "shard-000.sqlite", shard_pin);
  std::unique_ptr<void, decltype(&us_close)> search(us_open(index.c_str()), us_close);
  check(search && us_schema(search.get()) >= 2, "Cannot open live compatibility index");
  const auto docs = prepare(shard.get(), "SELECT p.pid,d.doc_id,d.title FROM passages p JOIN docs d USING(doc_id) ORDER BY p.pid");
  const auto count = content.indexes.at(compatibility_index).documents;
  check(count > 0 && count <= 4096, "Compatibility readback exceeds lookup budget");
  Json membership = Json::array();
  int rc;
  while ((rc = sqlite3_step(docs.get())) == SQLITE_ROW) {
    const auto pid = sqlite3_column_int64(docs.get(), 0), doc = sqlite3_column_int64(docs.get(), 1);
    const auto text = reinterpret_cast<const char *>(sqlite3_column_text(docs.get(), 2));
    check(text && *text && membership.size() < static_cast<size_t>(count), "Invalid compatibility source member");
    uint32_t source_shard = 0, found_shard = 0;
    int64_t requested = doc, found_pid = 0, found_doc = 0;
    float score = 0;
    check(us_search2(search.get(), text, "contract", &source_shard, &requested, 1, 1,
                     &found_shard, &found_pid, &found_doc, &score) == 1 &&
          found_shard == source_shard && found_pid == pid && found_doc == doc,
          "Compatibility Tantivy member differs from its pinned shard: " + std::string(text));
    auto row = Json::array();
    row.push(Json::number(pid));
    row.push(Json::number(doc));
    row.push(Json::string(text));
    membership.push(row);
  }
  check(rc == SQLITE_DONE && membership.size() == static_cast<size_t>(count),
        "Compatibility index membership count differs");
  auto result = Json::object();
  result.set("membership", membership);
  result.set("queries", hits);
  return result;
}

Json compare_arm(const fs::path &root, const std::string &pin, const Content &base,
                 const Json &expected_live, const CategoryRows &bindings, const CategoryRows &facets,
                 const Json &class_contracts, const Json &expected_compatibility, const fs::path &work) {
  auto arm = Json::object();
  arm.set("catalog_sha256", Json::string(pin));
  try {
    const auto manifest = pinned_json(root / "manifest.json", pin);
    const auto current = content(root, manifest, arm);
    check(current.header == base.header, "Stage manifest metadata differs");
    check(current.indexes.size() == base.indexes.size(), "Tantivy index namespace inventory differs");
    auto strict = current.other_payloads == base.other_payloads;
    for (const auto &[path, index] : base.indexes) {
      const auto match = current.indexes.find(path);
      check(match != current.indexes.end(), "Missing Tantivy index namespace: " + std::string(path));
      strict = strict && index.payloads == match->second.payloads && index.strict_managed == match->second.strict_managed;
    }
    arm.set("strict_segment_id_only", Json::boolean(strict));
    for (const auto &[path, index] : base.indexes) {
      const auto &rebuilt = current.indexes.at(path);
      check(index.managed_names == rebuilt.managed_names, "Mapped managed filename sets differ: " + std::string(path));
      compare_payloads(index.payloads, rebuilt.payloads);
    }
    compare_payloads(base.other_payloads, current.other_payloads);
    arm.set("verified_payloads_match", Json::boolean(true));
    const PinnedDatabase db(root / "contracts.sqlite", required_text(manifest["files"], "contracts.sqlite"));
    check(fs::create_directory(work), "Expected a fresh category replay directory");
    const auto live = category_discovery_readback(root, manifest, db.get(), bindings, facets, class_contracts, work);
    check(live["matches"].flag(), "Replay live discovery failed: " + live["mismatch"].text());
    check(expected_live["matches"].flag() && canonical(live) == canonical(expected_live),
          "Replay live discovery differs from the pinned candidate");
    const auto compatibility = compatibility_readback(root, manifest["files"], current, work / "compatibility-search");
    check(canonical(compatibility) == canonical(expected_compatibility),
          "Replay live compatibility search differs from the pinned candidate");
    arm.set("live_compatibility_sha256", Json::string(digest(compatibility)));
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
  const auto compatibility = compatibility_readback(root, manifest["files"], base, work / "compatibility-search");
  base_record.set("catalog_sha256", Json::string(pin));
  base_record.set("live_observation_sha256", Json::string(digest(discovery)));
  base_record.set("live_compatibility", compatibility);
  base_record.set("live_compatibility_sha256", Json::string(digest(compatibility)));
  result.set("candidate", base_record);
  bool equivalent = true, strict = true;
  size_t index = 0;
  for (const auto *name : {"clean", "incremental"}) {
    const auto arm = compare_arm(fs::canonical(rebuilds.at(index)), rebuilds.at(index + 1), base,
                                 discovery, bindings, facets, class_contracts, compatibility, work / name);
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

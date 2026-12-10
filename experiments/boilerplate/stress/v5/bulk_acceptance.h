#pragma once

#include "projection_readback.h"
#include "qualified_binding_view.h"
#include "standard_program_evidence.h"
#include <sstream>

namespace v5::bulk_acceptance {
using binding_admission::object;
using binding_admission::Package;
using Entries = std::map<std::string, Json>;

inline Json s(const std::string &value) { return Json::string(value); }
inline Json b(bool value) { return Json::boolean(value); }
inline Json n(std::size_t value) { return Json::number(value); }

inline bool equal(const Json &left, const Json &right) {
  return canonical(left) == canonical(right);
}

inline bool is_pin(const std::string &pin) {
  return pin.size() == 64 && pin.find_first_not_of("0123456789abcdef") == pin.npos;
}

inline fs::path absolute_file(const Json &ref) {
  const fs::path path = required_text(ref, "path");
  const auto pin = required_text(ref, "sha256");
  check(path.is_absolute() && is_pin(pin) && fs::is_regular_file(path) &&
            binding_admission::file_pin(path) == pin, "File pin differs: " + path.string());
  return path;
}

inline Json document(const Json &ref) {
  return Json::parse(read_file(absolute_file(ref), 64 * 1024 * 1024));
}

inline fs::path package_file(const Package &pkg, const std::string &name) {
  const fs::path rel(name);
  check(!rel.empty() && !rel.has_root_path() && rel.lexically_normal() == rel &&
            *rel.begin() != ".." && name.find('\0') == name.npos,
        "Invalid package member: " + name);
  const auto path = pkg.root / rel;
  check(fs::is_regular_file(path) && fs::canonical(path) == path,
        "Missing or redirected package member: " + name);
  return path;
}

inline Package open_catalog(const Json &ref) {
  const auto pin = required_text(ref, "sha256");
  const fs::path root = required_text(ref, "path");
  check(root.is_absolute() && fs::canonical(root) == root && is_pin(pin) &&
            fs::canonical(root / "manifest.json") == root / "manifest.json",
        "Invalid catalog reference");
  Package pkg{root, pinned_json(root / "manifest.json", pin)};
  check(pkg.manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            pkg.manifest["files"].is_object(), "Unsupported staged catalog");
  return pkg;
}

inline void verify_catalog(const Package &pkg, const std::string &pin) {
  for (const auto &[name, hash] : pkg.manifest["files"].members()) {
    check(is_pin(hash.text()) && binding_admission::file_pin(package_file(pkg, name)) == hash.text(),
          "Staged member bytes differ: " + name);
  }
  verify_bundle(pkg.root, pin);
}

inline Entries index(const Json &rows, const std::string &key) {
  check(rows.is_array(), "Expected indexed array for " + key);
  Entries result;
  for (const auto &row : rows.items()) {
    const auto value = key == "logical_id" ? required_text(row["binding"], key) : required_text(row, key);
    check(result.emplace(value, row).second, "Duplicate " + key + ": " + value);
  }
  return result;
}

inline Entries exact_inventory(const Package &pkg) {
  return index(pkg.json("qualified-bindings.json")["records"], "logical_id");
}

inline std::string binding_id(const Json &entry) {
  return required_text(entry["binding"]["key"], "binding_id");
}

inline Json regular(const Args &args, const fs::path &dir, int seconds) {
  const auto reply = Process(args, dir).finish(after_ms(seconds * 1000));
  save(dir / "stdout", reply.out);
  save(dir / "stderr", reply.err);
  return object({{"exit", Json::number(reply.exit_code)}, {"stdout_sha256", s(sha256(reply.out))},
                 {"stderr_sha256", s(sha256(reply.err))}});
}

inline void store_json(const fs::path &path, const Json &data) {
  save(path, canonical(data) + "\n");
}

// The ordinal returned by Tantivy must resolve to the exact logical member in
// the sealed shard. Other textual matches are allowed in the bounded recall set.
class Discovery {
  PinnedDatabase shard;
  std::unique_ptr<void, decltype(&us_close)> search;

public:
  explicit Discovery(const Package &pkg)
      : shard(pkg.root / "packs/qualified-bindings/shard-000.sqlite",
              pkg.pin("packs/qualified-bindings/shard-000.sqlite")),
        search(us_open((pkg.root / "packs/qualified-bindings/tantivy").c_str()), us_close) {
    check(search && us_schema(search.get()) >= 2, "Could not open qualified binding search index");
  }

  Json recall(const Json &binding, const std::string &query) const {
    constexpr uint32_t limit = 256;
    uint32_t shards[limit]{};
    int64_t passages[limit]{}, docs[limit]{};
    float scores[limit]{};
    const auto found = us_search2(search.get(), query.c_str(), "contract", nullptr, nullptr, 0, limit,
                                  shards, passages, docs, scores);
    const auto prefix = "unllm:binding:" + required_text(binding, "logical_id") + "/" +
                        required_text(binding, "binding_sha256") + "/" +
                        required_text(binding, "contract_sha256") + "/";
    // The lexical URL ends with capability, which need not be the binding ID.
    int rank = 0;
    check(found >= 0 && found <= static_cast<int32_t>(limit), "Tantivy lookup failed");
    for (int i = 0; i < found; ++i) {
      auto doc = prepare(shard.get(), "SELECT d.url FROM docs d JOIN passages p USING(doc_id) WHERE d.doc_id=? AND p.pid=?");
      check(shards[i] == 0 && sqlite3_bind_int64(doc.get(), 1, docs[i]) == SQLITE_OK &&
                sqlite3_bind_int64(doc.get(), 2, passages[i]) == SQLITE_OK && sqlite3_step(doc.get()) == SQLITE_ROW,
            "Tantivy hit has no pinned source row");
      const auto uri = reinterpret_cast<const char *>(sqlite3_column_text(doc.get(), 0));
      check(uri, "Malformed lexical identity");
      const std::string identity(uri);
      check(sqlite3_step(doc.get()) == SQLITE_DONE, "Duplicate lexical source row");
      if (identity.starts_with(prefix)) {
        check(rank == 0, "Duplicate lexical binding");
        rank = i + 1;
      }
    }
    return object({{"query", s(query)}, {"hits", n(found)}, {"exact_rank", n(rank)}, {"limit", n(limit)}});
  }
};

inline std::set<std::string> lines(const std::string &content) {
  std::istringstream stream(content);
  std::set<std::string> result;
  for (std::string line; std::getline(stream, line);)
    check(!line.empty() && result.insert(line).second, "Empty or duplicate projection row");
  return result;
}

inline std::set<std::string> rerun_facts(const Package &pkg, const fs::path &tool, const fs::path &work) {
  fs::create_directory(work);
  const auto run_result = regular({tool, "-F", pkg.root / "binding-facts", "-D", work,
                                   pkg.root / "binding-rules.dl"}, work, 60);
  check(run_result["exit"].integer() == 0, "Souffle binding derivation failed");
  const auto snapshot = [&](const std::string &name) {
    const auto published = lines(read_file(package_file(pkg, "binding-facts/" + name)));
    const auto generated = lines(read_file(work / name));
    check(published == generated, "Souffle readback differs: " + name);
    return generated;
  };
  (void)snapshot("Qualified.csv");
  return snapshot("ResolvedEffect.csv");
}

inline std::string decode_hex(const std::string &value) {
  check(value.size() <= 2 * 1024 * 1024 && value.size() % 2 == 0 &&
            value.find_first_not_of("0123456789abcdef") == value.npos, "Invalid bounded hex witness");
  std::string bytes;
  bytes.reserve(value.size() / 2);
  const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (std::size_t i = 0; i < value.size(); i += 2)
    bytes.push_back(static_cast<char>(16 * digit(value[i]) + digit(value[i + 1])));
  return bytes;
}

struct Reference {
  Json cases;
  Json identity;
  std::string group;
  std::string route;
};

Reference source_reference(const Json &candidate, const Json &policy);
Reference standard_reference(const Json &candidate, const StandardProgramEvidence &source);
inline constexpr auto json_part_profile = "jq-json-program-file/1";
Reference json_part_reference(const Json &candidate, const Json &plan);
Args json_part_runtime(const Package &package, const Json &candidate);
Reference stdlib_reference(const Json &candidate, const Json &tests, const Json &policy);
Reference boxed_reference(const Json &candidate, const Json &discovery, const Json &reference_pin);
Json run_boxed_workflow(const Json &goal, const Json &scenario, const Json &catalog,
                        const fs::path &builder, const fs::path &work, bool development = false,
                        const Json &integration = {}, bool retain_program = false);
Json run_application_policy(const Json &policy, const Json &parent, const Json &stage,
                            const std::vector<Json> &members, const fs::path &work);
} // namespace v5::bulk_acceptance

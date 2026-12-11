#pragma once
#include "binding_qualification.h"
#include <set>

namespace v5::binding_admission {

// The compatibility lookup has a component key. This view joins the exact
// binding, its evidence and its structural ports before returning a raw row.
class QualifiedBindingView {
  const Package &package;
  Json records;
  Json registry;

  static Json view(const Package &package) {
    const auto spec = package.manifest["interfaces"]["qualified_bindings"];
    check(spec["version"].text() == "unllm.qualified-row-bindings/1" &&
              spec["records"].text() == "qualified-bindings.json" &&
              spec["review_registry"].text() == "evidence/qualified-bindings-registry.json" &&
              spec["database"].text() == "contracts.sqlite" && spec["table"].text() == "binding",
          "Missing or unsupported qualified binding view");
    const auto document = package.json("qualified-bindings.json");
    check(document["schema"].text() == spec["version"].text() &&
              document["records"].is_array(),
          "Invalid qualified binding records");
    return document["records"];
  }

  Json validate(const Json &entry, const Json &raw,
                const std::set<std::string> &properties) const {
    const auto record = entry["binding"];
    const auto logical = required_text(record, "logical_id");
    check(logical.size() == 64 &&
              logical.find_first_not_of("0123456789abcdef") == logical.npos,
          "Invalid qualified logical identity");
    const auto directory = "evidence/retained-bindings/" + logical;
    const auto prefix = directory + "/";
    const auto manifest_path = prefix + "manifest.json";
    check(entry["manifest"].text() == manifest_path &&
              entry["contract"].text() == prefix + "contract.json" &&
              entry["source_registry"].text() == prefix + "sources.json" &&
              entry["manifest_sha256"].text() == package.pin(manifest_path),
          "Qualified binding paths or manifest pin differ");
    check(fs::canonical(package.root / manifest_path) == package.root / manifest_path,
          "Qualified binding manifest crosses a symlink");
    const Package stage{package.root / directory, package.json(manifest_path)};
    for (const auto &[file, pin] : stage.manifest["files"].members()) {
      const fs::path member(file);
      check(!member.empty() && !member.is_absolute() && member == member.lexically_normal() &&
                *member.begin() != ".." && file.find('\0') == file.npos,
            "Invalid qualified binding evidence path: " + file);
      check(package.pin(prefix + file) == pin.text(), "Qualified binding outer pin differs: " + file);
    }
    const auto expected = qualified_binding(package, stage, raw,
                                            required_text(stage.manifest, "catalog_sha256"),
                                            required_text(package.manifest, "baseline_sha256"));
    check(canonical(expected) == canonical(record), "Qualified binding record differs from its evidence");
    const auto contract = stage.json("contract.json");
    const auto source = contract["source"];
    const auto source_id = required_text(source, "id");
    const auto original = exact_row(stage.json("sources.json")["sources"], "id", source_id);
    const auto approved = exact_row(registry["sources"], "id", source_id);
    check(source["source_registry_sha256"].text() == stage.pin("sources.json") &&
              source["archive_sha256"].text() == original["sha256"].text() &&
              source["revision"].text() == original["revision"].text() &&
              canonical(original) == canonical(approved),
          "Qualified binding source registry differs from its evidence");
    for (const auto &property : properties) {
      const auto claim = contract["claims"][property];
      if (claim["status"].text() != "observed") return {};
      const auto evidence = claim["evidence"];
      check(evidence.is_array() && evidence.size() > 0, "Observed claim lacks pinned evidence");
      for (const auto &reference : evidence.items()) {
        const auto name = reference.text();
        const auto hash = name.find('#');
        const auto file = name.substr(0, hash);
        stage.pin(file);
        if (hash != name.npos)
          check(stage.json(file).contains(name.substr(hash + 1)), "Observed claim evidence fragment is missing");
      }
    }
    return expected;
  }

public:
  explicit QualifiedBindingView(const Package &catalog)
      : package(catalog), records(view(package)),
        registry(package.json("evidence/qualified-bindings-registry.json")) {}

  Json select(sqlite3 *db, const Json &rows, const std::string &binding,
              const std::string &input, const std::string &output,
              const std::set<std::string> &properties, bool allow_absent = false) const {
    Json match;
    for (const auto &entry : records.items()) {
      const auto key = entry["binding"]["key"];
      if (key["binding_id"].text() != binding || key["from"].text() != input ||
          key["to"].text() != output)
        continue;
      check(match.null(), "Duplicate qualified binding identity: " + binding);
      match = entry;
    }
    if (match.null()) return {};
    const auto raw = exact_row(rows, "id", binding);
    const auto record = validate(match, raw, properties);
    if (record.null()) return {};
    if (!lookup(db, record["key"], record)) {
      check(allow_absent, "Qualified binding absent from SQLite");
      return {};
    }
    return object({{"raw", raw}, {"record", record}, {"manifest_sha256", match["manifest_sha256"]}});
  }
};
} // namespace v5::binding_admission

#pragma once
#include "binding_qualification.h"
#include <set>

namespace v5::binding_admission {

inline Json qualified_port_hits(sqlite3 *db, const std::string &input,
                                const std::string &output) {
  auto exact = prepare(db, R"SQL(
    SELECT logical_id,component_id,binding_id FROM binding
    WHERE qualification='ordinary-emission-tested' AND inport=? AND outport=?
    ORDER BY logical_id LIMIT 65
  )SQL");
  bind_text(exact, 1, input);
  bind_text(exact, 2, output);
  auto hits = Json::array();
  int step;
  while ((step = sqlite3_step(exact.get())) == SQLITE_ROW) {
    auto hit = Json::object();
    int column = 0;
    for (const auto *field : {"logical_id", "component_id", "binding_id"}) {
      const auto *value = sqlite3_column_text(exact.get(), column++);
      check(value, "Incomplete exact binding identity");
      hit.set(field, Json::string(reinterpret_cast<const char *>(value)));
    }
    hits.push(hit);
  }
  check(step == SQLITE_DONE, sqlite3_errmsg(db));
  return hits;
}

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

  Json edge(sqlite3 *db, const std::string &input, const std::string &output) const {
    const auto hits = qualified_port_hits(db, input, output);
    std::set<std::string> indexed, declared;
    for (const auto &hit : hits.items()) indexed.insert(hit["logical_id"].text());
    for (const auto &entry : records.items()) {
      const auto row = entry["binding"], key = row["key"];
      if (key["from"].text() == input && key["to"].text() == output)
        check(declared.insert(required_text(row, "logical_id")).second, "Duplicate qualified port hit");
    }
    if (hits.size() <= 64)
      check(indexed == declared && indexed.size() == hits.size(),
            "Qualified port index differs from pinned records");
    return hits;
  }

  Json select(sqlite3 *db, const Json &rows, const std::string &binding,
              const std::string &input, const std::string &output,
              const std::set<std::string> &properties) const {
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
    check(lookup(db, record["key"], record), "Qualified binding absent from SQLite");
    return object({{"raw", raw}, {"record", record}, {"manifest_sha256", match["manifest_sha256"]}});
  }
};
} // namespace v5::binding_admission

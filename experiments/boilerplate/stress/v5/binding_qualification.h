#pragma once
#include "transfer_support.h"
#include "package_record.h"
#include "pinned_database.h"
#include <set>

namespace v5::binding_admission {
inline Json object(std::initializer_list<std::pair<std::string, Json>> fields) {
  auto result = Json::object();
  for (const auto &[name, value] : fields) result.set(name, value);
  return result;
}

inline std::string file_pin(const fs::path &path) {
  return sha256(read_file(path, 64 * 1024 * 1024));
}

struct Package {
  fs::path root;
  Json manifest;

  std::string pin(const std::string &file) const {
    return required_text(manifest["files"], file);
  }
  Json json(const std::string &file) const { return pinned_json(root / file, pin(file)); }
};

inline Package open_package(const fs::path &corpus, const Json &ref) {
  const auto experiments = corpus / "experiments/brick-miner";
  const auto root = fs::canonical(corpus / required_text(ref, "path"));
  check(root.string().starts_with(experiments.string() + "/"), "Package is outside the frozen miner archive");
  return {root, pinned_json(root / "manifest.json", required_text(ref, "sha256"))};
}

inline void verify_qualification(const Package &stage, const std::string &parent_pin, const std::string &active_pin) {
  check(stage.manifest["schema"].text() == "unllm.binding-qualification-stage/1" &&
            stage.manifest["catalog_sha256"].text() == parent_pin, "Wrong reviewed stage parent");
  check(stage.manifest["active_manifest_sha256"].text() == active_pin, "Active baseline differs from qualification");
  for (const auto &[file, pin] : stage.manifest["files"].members()) {
    const auto member = stage.root / file;
    check(fs::canonical(member) == member && fs::is_regular_file(member) && file_pin(member) == pin.text(),
          "Detached qualification artifact mismatch: " + file);
  }
}

inline Json exact_row(const Json &rows, const std::string &field, const std::string &value) {
  Json result;
  for (const auto &row : rows.items()) {
    if (row[field].text() != value) continue;
    check(result.null(), "Duplicate catalog identity: " + value);
    result = row;
  }
  check(!result.null(), "Missing catalog identity: " + value);
  return result;
}

inline bool matches_arguments(const Json &raw, const Json &schema) {
  if (!schema.is_object()) return false;
  if (!raw.contains("args")) return schema.size() == 0;
  const auto args = raw["args"];
  if (!args.is_array() || args.size() != schema.size()) return false;
  std::set<std::string> names;
  for (const auto &arg : args.items())
    if (!arg.is_string() || !schema.contains(arg.text()) || !names.insert(arg.text()).second) return false;
  return true;
}

inline Json binding_record(const Package &parent, const Json &raw, const Json &contract,
                           const Json &parameters = Json::object()) {
  const auto id = required_text(raw, "id");
  const auto key = object({{"component_id", raw["brick"]}, {"binding_id", raw["id"]},
                           {"from", raw["from"]}, {"to", raw["to"]}});
  const auto face = contract["interface"];
  const auto level = contract["qualification"]["level"];
  const auto header = required_text(raw, "header");
  const auto declared = required_text(contract["source"], "header");
  const auto provider_header = "providers/" + header;
  const auto shared_header = "headers/" + header;
  const auto bundle = parent.root / "bundle";
  // The ordinary compiler searches the provider directory first.
  const auto &compiled = fs::exists(bundle / provider_header) ? provider_header : shared_header;
  const auto header_pin = required_text(contract["source"], "implementation_sha256");
  check(contract["provider_id"].text() == required_text(raw, "brick") &&
            contract["schema"].text() == "unllm.brick-contract/1" &&
            contract["capability_id"].text() == raw["effect"].text(id) && level.text() == "ordinary-emission-tested" &&
            face["callable"].text() == raw["call"].text() &&
            face["structural_input"].text() == raw["from"].text() &&
            face["structural_output"].text() == raw["to"].text() &&
            canonical(face["parameters"]) == canonical(parameters) && matches_arguments(raw, parameters) &&
            (declared == shared_header || declared == provider_header) &&
            parent.pin("bundle/" + declared) == header_pin && file_pin(bundle / declared) == header_pin &&
            parent.pin("bundle/" + compiled) == header_pin && file_pin(bundle / compiled) == header_pin,
        "Contract does not bind the exact admitted callable: " + id);
  return object({{"key", key}, {"logical_id", Json::string(digest(key))},
                 {"binding_sha256", Json::string(digest(raw))}, {"effect", raw["effect"]},
                 {"call", raw["call"]}, {"header", raw["header"]},
                 {"header_sha256", contract["source"]["implementation_sha256"]},
                 {"contract_sha256", Json::string(record_hash(contract))}, {"qualification", level}});
}

inline std::vector<Json> columns(const Json &record) {
  const auto key = record["key"];
  return {record["logical_id"], key["component_id"], key["binding_id"], key["from"], key["to"],
          record["binding_sha256"], record["effect"], record["call"], record["header"],
          record["header_sha256"], record["contract_sha256"], record["qualification"]};
}

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

inline Database writable_copy(const fs::path &original, const fs::path &copy) {
  check(fs::copy_file(original, copy), "Expected a new private SQLite copy");
  sqlite3 *handle = nullptr;
  const int rc = sqlite3_open_v2(copy.c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr);
  Database db(handle, sqlite3_close);
  check(rc == SQLITE_OK, "Cannot open private SQLite copy");
  return db;
}

inline void insert_binding(sqlite3 *db, const Json &record) {
  auto statement = prepare(db, "INSERT INTO binding VALUES(?,?,?,?,?,?,?,?,?,?,?,?)");
  int column = 1;
  for (const auto &value : columns(record)) {
    if (value.null())
      check(sqlite3_bind_null(statement.get(), column) == SQLITE_OK, "Cannot store null effect");
    else
      bind_text(statement, column, value.text());
    ++column;
  }
  check(sqlite3_step(statement.get()) == SQLITE_DONE, sqlite3_errmsg(db));
}

inline void delete_binding(sqlite3 *db, const Json &record) {
  auto erase = prepare(db, "DELETE FROM binding WHERE logical_id=?");
  bind_text(erase, 1, required_text(record, "logical_id"));
  check(sqlite3_step(erase.get()) == SQLITE_DONE && sqlite3_changes(db) == 1, "Exact binding removal failed");
}

inline bool lookup(sqlite3 *db, const Json &key, const Json &expected) {
  auto query = prepare(db, "SELECT * FROM binding WHERE component_id=? AND binding_id=? AND inport=? AND outport=?");
  int index = 1;
  for (const auto *part : {"component_id", "binding_id", "from", "to"})
    bind_text(query, index++, required_text(key, part));
  const auto rc = sqlite3_step(query.get());
  if (rc == SQLITE_DONE) return false;
  check(rc == SQLITE_ROW, "Binding lookup failed");
  const auto want = columns(expected);
  check(sqlite3_column_count(query.get()) == static_cast<int>(want.size()), "Unexpected binding projection schema");
  for (int i = 0; i < static_cast<int>(want.size()); ++i) {
    const auto type = sqlite3_column_type(query.get(), i);
    if (want[i].null()) {
      check(type == SQLITE_NULL, "Projected binding identity mismatch");
    } else {
      const auto *value = reinterpret_cast<const char *>(sqlite3_column_text(query.get(), i));
      check(type == SQLITE_TEXT && value != nullptr &&
                std::string_view(value, sqlite3_column_bytes(query.get(), i)) == want[i].text(),
            "Projected binding identity mismatch");
    }
  }
  check(sqlite3_step(query.get()) == SQLITE_DONE, "Ambiguous exact binding lookup");
  return true;
}

inline Json qualified_binding(const Package &parent, const Package &stage, const Json &raw,
                              const std::string &parent_pin, const std::string &active_pin,
                              const Json &parameters = Json::object()) {
  verify_qualification(stage, parent_pin, active_pin);
  const auto contract = stage.json("contract.json");
  const auto record = binding_record(parent, raw, contract, parameters);
  const auto id = required_text(record, "logical_id");
  const auto payload = stage.json("payload.json");
  const auto tested = stage.json("tested-programs.json");
  check(id == stage.manifest["binding_id"].text() &&
            record["contract_sha256"].text() == stage.pin("contract.json") &&
            record["header_sha256"].text() == stage.pin("original/" + required_text(contract["source"], "header")) &&
            payload["schema"].text() == "unllm.staged-binding-qualifications/1" &&
            payload["catalog_sha256"].text() == parent_pin && payload["contract_file"].text() == "contract.json" &&
            payload["qualified_logical_id"].text() == id && payload["bindings"].is_array() &&
            payload["bindings"].size() == 1 && canonical(payload["bindings"].at(0)) == canonical(record) &&
            tested["verdict"].text() == "passed" && tested["programs_sha256"].is_object() &&
            tested["programs_sha256"].size() > 0 &&
            tested["integration_sha256"].text() == stage.pin("integration.json") &&
            tested["standalone_sha256"].text() == stage.pin("standalone.json") &&
            tested["environment_sha256"].text() == stage.pin("environment.json") &&
            tested["spec_sha256"].text() == stage.pin("spec.json"),
        "Detached qualification does not match the exact binding: " + required_text(raw, "id"));
  PinnedDatabase proof(stage.root / "bindings.sqlite", stage.pin("bindings.sqlite"));
  check(lookup(proof.get(), record["key"], record), "Detached binding is absent from its projection");
  return record;
}

inline Json qualified_transform(const Package &parent, const Package &stage, const Json &raw,
                               const std::string &parent_pin, const std::string &active_pin) {
  check(raw["effect"].is_string(), "Detached transform requires a named effect");
  return qualified_binding(parent, stage, raw, parent_pin, active_pin);
}

} // namespace v5::binding_admission

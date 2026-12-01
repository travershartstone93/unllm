#define SQLITE_ENABLE_SESSION 1
#include "miner_batch_projection.h"
#include "miner_recovery_inputs.h"
#include "projection_readback.h"
#include "projection_rules.h"
#include <chrono>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <sys/resource.h>

namespace {
using namespace v5;
using Clock = std::chrono::steady_clock;
constexpr auto shard = "packs/brickcontracts/shard-000.sqlite";

std::string hash_file(const fs::path &file) {
  check(fs::is_regular_file(fs::symlink_status(file)) && fs::canonical(file) == file,
        "Missing or redirected projection input: " + file.string());
  return sha256(read_file(file, 64 * 1024 * 1024));
}

struct Stage {
  fs::path root;
  Json manifest;
  std::string pin;

  std::string verify(const std::string &name) const {
    auto expected = required_text(manifest["files"], name);
    check(hash_file(root / name) == expected, "Projection input digest mismatch: " + name);
    return expected;
  }
  Json document(const std::string &name) const {
    return pinned_json(root / name, verify(name));
  }
};

Stage stage(const fs::path &corpus, const Json &pin) {
  const auto root = miner_run(corpus, pin, "v5-queue-") / "stage/package";
  const auto expected = required_text(pin, "catalog_sha256");
  check(hash_file(root / "manifest.json") == expected, "Projection generation digest mismatch");
  auto manifest = Json::parse(read_file(root / "manifest.json", 1024 * 1024));
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" && manifest["status"].text() == "local staged review",
        "Expected a reviewed staged catalog");
  return {root, manifest, expected};
}

std::pair<Json, std::size_t> verify_additions(const Stage &parent, const Stage &target,
                                              const std::set<std::string> &providers, bool batch) {
  check(parent.verify("bundle/SHA256SUMS") == target.verify("bundle/SHA256SUMS") &&
            parent.manifest["baseline_sha256"].text() == target.manifest["baseline_sha256"].text(),
        "Projection experiment requires the same executable bundle and baseline");
  std::map<std::string, Json> previous;
  for (const auto &entry : parent.document("contracts.json").items())
    check(previous.emplace(required_text(entry, "provider_id"), entry).second, "Duplicate parent provider");
  for (const auto &id : providers)
    check(!previous.contains(id), "Expected a newly qualified provider: " + id);
  auto next = target.document("contracts.json");
  check(next.size() == previous.size() + providers.size(), "Catalog does not match the declared enrichment count");
  auto added = Json::object();
  std::size_t retained = 0;
  std::set<std::string> seen;
  for (const auto &entry : next.items()) {
    const auto id = required_text(entry, "provider_id");
    check(seen.insert(id).second, "Duplicate target provider");
    const auto source = entry["source"];
    if (providers.contains(id)) {
      const fs::path header = required_text(source, "header");
      check(header.parent_path() == "headers" && header.extension() == ".hpp", "Unsupported retained provider header");
      const auto member = "bundle/" + header.string();
      const auto retained_hash = target.verify(member);
      check(entry["qualification"]["level"].text() == "ordinary-emission-tested" &&
                parent.verify(member) == retained_hash && required_text(source, "implementation_sha256") == retained_hash,
            "Added provider must reuse the reviewed implementation bytes");
      added.set(id, Json::string(required_text(entry, "capability_id")));
    } else {
      check(previous.contains(id), "Undeclared enrichment provider: " + id);
      const auto &prior = previous.at(id);
      check((!batch || canonical(prior) == canonical(entry)) &&
                canonical(prior["interface"]) == canonical(entry["interface"]) &&
                prior["source"]["implementation_sha256"].text() == source["implementation_sha256"].text(),
            "Enrichment changed a retained callable: " + id);
      ++retained;
    }
  }
  check(added.size() == providers.size() && retained == previous.size(), "Missing enriched provider");
  return {added, retained};
}

using Records = std::map<std::string, Json>;
using Members = std::map<std::string, std::string>;

Records by_id(const Json &rows, const char *field) {
  check(rows.is_array(), "Expected catalog inventory");
  Records records;
  for (const auto &row : rows.items())
    check(records.emplace(required_text(row, field), row).second,
          "Duplicate catalog identity");
  return records;
}

Members bundle_members(const Stage &stage) {
  check(stage.verify("bundle/SHA256SUMS") ==
            required_text(stage.manifest, "bundle_sha256"),
        "Unbound executable bundle");
  std::istringstream lines(read_file(stage.root / "bundle/SHA256SUMS"));
  Members members;
  for (std::string line; std::getline(lines, line);) {
    check(line.size() > 66 && line.substr(64, 2) == "  ",
          "Invalid bundle checksum entry");
    const auto name = line.substr(66);
    const fs::path path(name);
    check(!path.has_root_path() && path.lexically_normal() == path &&
              name != "SHA256SUMS" &&
              name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-/") == name.npos &&
              std::none_of(path.begin(), path.end(), [](const auto &part) { return part == "." || part == ".."; }),
          "Invalid bundle member path");
    const auto hash = line.substr(0, 64);
    check(members.emplace(name, hash).second &&
              stage.verify("bundle/" + name) == hash,
          "Unbound executable bundle member: " + name);
  }
  const auto root = stage.root / "bundle";
  std::size_t seen = 0;
  for (const auto &entry : fs::recursive_directory_iterator(root)) {
    const auto status = entry.symlink_status();
    if (fs::is_directory(status)) continue;
    const auto name = entry.path().lexically_relative(root).generic_string();
    check(fs::is_regular_file(status) &&
              (name == "SHA256SUMS" || members.contains(name)),
          "Unlisted or redirected bundle member: " + name);
    ++seen;
  }
  const auto files = stage.manifest["files"].members();
  const auto pinned = std::count_if(files.begin(), files.end(), [](const auto &item) {
    return item.first.starts_with("bundle/");
  });
  check(!members.empty() && seen == members.size() + 1 &&
            seen == static_cast<std::size_t>(pinned), "Incomplete bundle manifest");
  return members;
}

struct Provenance {
  PinnedEvidence evidence;
  std::string source_pin;
  Records sources;

  explicit Provenance(const Stage &stage)
      : evidence(stage.root, stage.manifest["files"]),
        source_pin(stage.verify("sources.json")) {
    const auto registry = pinned_json(stage.root / "sources.json", source_pin);
    check(registry["schema"].text() == "unllm.source-registry/1", "Unsupported source registry");
    sources = by_id(registry["sources"], "id");
  }
  const Json &source(const Json &record) const {
    const auto origin = record["source"];
    const auto id = required_text(origin, "id");
    check(sources.contains(id), "Missing source registry entry: " + id);
    const auto &source = sources.at(id);
    check(origin["source_registry_sha256"].text() == source_pin &&
              required_text(source, "sha256") == required_text(origin, "archive_sha256") &&
              required_text(source, "revision") == required_text(origin, "revision") &&
              source["approval"].text() == "local-pilot" &&
              !required_text(source, "approval_reference").empty(),
          "Contract source is outside the reviewed registry: " + id);
    return source;
  }
};

Json witness(const Stage &stage, PinnedEvidence &evidence, const std::string &ref) {
  (void)evidence.check_reference(ref);
  const auto split = ref.find('#');
  const auto record = stage.document(ref.substr(0, split));
  return split == ref.npos ? record : record[ref.substr(split + 1)];
}

void verify_retained(const Stage &parent, const Stage &target,
                     Provenance &before, Provenance &after,
                     const Records &previous, const Records &next,
                     Json &changes) {
  for (const auto &[id, prior] : previous) {
    check(next.contains(id), "Implementation addition removed contract: " + id);
    const auto &current = next.at(id);
    check(canonical(before.source(prior)) == canonical(after.source(current)),
          "Implementation addition changed a retained source: " + id);
    auto fields = Json::array();
    auto a = prior.clone(), b = current.clone();
    if (a["source"]["source_registry_sha256"].text() != b["source"]["source_registry_sha256"].text())
      fields.push(Json::string("source.source_registry_sha256"));
    a["source"].erase("source_registry_sha256");
    b["source"].erase("source_registry_sha256");
    if (a["fingerprint"]["suite_sha256"].text() != b["fingerprint"]["suite_sha256"].text()) {
      check(a["fingerprint"]["suite_sha256"].text() == parent.verify("evidence/requirements.json") &&
                b["fingerprint"]["suite_sha256"].text() == target.verify("evidence/requirements.json"),
            "Unbound change to a retained probe suite: " + id);
      fields.push(Json::string("fingerprint.suite_sha256"));
      a["fingerprint"].erase("suite_sha256");
      b["fingerprint"].erase("suite_sha256");
    }
    check(canonical(a) == canonical(b), "Implementation addition changed a retained contract: " + id);
    for (const auto *key : {"independent", "integration"}) {
      const auto ref = required_text(prior["qualification"], key);
      check(canonical(witness(parent, before.evidence, ref)) ==
                canonical(witness(target, after.evidence, ref)),
            "Implementation addition changed retained qualification: " + id);
    }
    if (fields.size()) {
      auto change = Json::object();
      change.set("fields", fields);
      change.set("before_sha256", Json::string(record_hash(prior)));
      change.set("after_sha256", Json::string(record_hash(current)));
      changes.set(id, change);
    }
  }
}

bool contains_text(const Json &values, const std::string &text) {
  const auto items = values.items();
  return std::any_of(items.begin(), items.end(),
                     [&](const auto &item) { return item.is_string() && item.text() == text; });
}

Json added_adapter(const Stage &target, Provenance &provenance,
                   const Json &contract, const Json &binding, const Json &component,
                   const Members &old_members, const Members &new_members) {
  const auto origin = contract["source"];
  const auto &source = provenance.source(contract);
  const auto provider = required_text(contract, "provider_id");
  const auto header = required_text(origin, "header");
  const auto implementation = required_text(origin, "implementation_sha256");
  const auto module_origin = component["provenance"];
  check(!old_members.contains(header) && new_members.contains(header) &&
            new_members.at(header) == implementation &&
            fs::path(header).parent_path() == "headers" &&
            fs::path(header).filename() == required_text(binding, "header") &&
            component["source"].text() == header &&
            component["operation"].text() == required_text(binding, "effect") &&
            module_origin["source_id"].text() == origin["id"].text() &&
            module_origin["revision"].text() == origin["revision"].text() &&
            module_origin["implementation_sha256"].text() == implementation &&
            source["adapter_sha256"].text() == implementation &&
            source["method"].text() == "signed-local-package" &&
            source["revision"].text() == "sha256:" + required_text(source, "sha256"),
        "New binding is not a reviewed package adapter: " + provider);

  // The producer names extraction evidence in the contract. Join it by
  // provenance instead of deriving a filename from the provider or capability.
  auto traces = Json::object();
  std::set<std::string> checked_refs;
  for (const auto &[_, claim] : contract["claims"].members()) {
    for (const auto &value : claim["evidence"].items()) {
      const auto ref = value.text();
      if (!checked_refs.insert(ref).second) continue;
      const auto record = witness(target, provenance.evidence, ref);
      if (record["source_id"].text() != origin["id"].text()) continue;
      check(record["archive_sha256"].text() == origin["archive_sha256"].text() &&
                record["revision"].text() == origin["revision"].text() &&
                record["adapter_sha256"].text() == implementation &&
                source["files"].is_object() && source["files"].size() > 0 &&
                canonical(record["members"]) == canonical(source["files"]) &&
                canonical(record["pkg_config"]) == canonical(component["packages"]) &&
                canonical(record["pkg_config"]) == canonical(source["pkg_config"]) &&
                contains_text(source["symbols"], required_text(record["discovery"], "symbol")),
            "Extraction witness differs from the added binding: " + provider);
      traces.set(ref, Json::string(provenance.evidence.check_reference(ref)));
    }
  }
  const auto qualification = contract["qualification"];
  const auto independent = witness(target, provenance.evidence,
                                   required_text(qualification, "independent"));
  const auto staged = witness(target, provenance.evidence,
                              required_text(qualification, "integration"))["staged"];
  check(traces.size() &&
            required_text(independent, "original_tasks_sha256") ==
                required_text(source["tests"], "oracle_sha256") &&
            required_text(independent, "client_sha256") ==
                required_text(source["tests"], "client_sha256") &&
            staged["result"].text() == "passed" &&
            contains_text(staged["bricks"], provider) &&
            staged["probes"].is_array() && staged["probes"].size() > 0,
        "Missing extraction or ordinary build evidence: " + provider);
  for (const auto &module : component["packages"].items())
    check(contains_text(staged["packages"], module.text()),
          "Ordinary build did not link a declared dependency: " + provider);
  auto record = Json::object();
  record.set("binding", binding);
  record.set("contract_sha256", Json::string(record_hash(contract)));
  record.set("source", origin);
  record.set("extraction_evidence", traces);
  return record;
}

std::set<std::string> projected_port_meaning(const Stage &stage) {
  std::set<std::string> records;
  for (auto port : stage.document("semantic-ports.json").items()) {
    port.erase("contract_hash");
    check(records.insert(canonical(port)).second, "Duplicate semantic port");
  }
  return records;
}

void verify_planner_delta(const Json &parent, const Json &target,
                          const Json &added) {
  auto before = parent.clone(), after = target.clone();
  for (const auto *key : {"providers", "outcomes", "entry_outcomes"}) {
    before.erase(key);
    after.erase(key);
  }
  check(canonical(before) == canonical(after), "Implementation addition changed planner vocabulary");
  std::set<std::string> effects;
  for (const auto &[_, effect] : added.members()) effects.insert(effect.text());
  const auto old_outcomes = parent["outcomes"], new_outcomes = target["outcomes"];
  for (const auto &[name, outcome] : old_outcomes.members())
    check(new_outcomes.contains(name) && canonical(new_outcomes[name]) == canonical(outcome),
          "Implementation addition changed a retained outcome: " + name);
  for (const auto &[name, _] : new_outcomes.members())
    check(old_outcomes.contains(name) || effects.contains(name),
          "Undeclared planner outcome: " + name);
  const auto old_entries = parent["entry_outcomes"], new_entries = target["entry_outcomes"];
  check(old_entries.size() == new_entries.size(), "Implementation addition changed planner entry formats");
  for (const auto &[name, prior] : old_entries.members()) {
    auto preserved = Json::array();
    for (const auto &effect : new_entries[name].items())
      if (!effects.contains(effect.text()) || contains_text(prior, effect.text()))
        preserved.push(effect);
    check(canonical(preserved) == canonical(prior), "Implementation addition changed planner entry outcomes: " + name);
  }
}

Json implementation_delta(const Stage &parent, const Stage &target,
                          const Json &expected) {
  check(required_text(parent.manifest, "baseline_sha256") ==
            required_text(target.manifest, "baseline_sha256") &&
            canonical(parent.manifest["interfaces"]) == canonical(target.manifest["interfaces"]),
        "Implementation addition requires the same baseline and projection interfaces");
  const auto old_bundle = bundle_members(parent), new_bundle = bundle_members(target);
  const std::set<std::string> mutable_metadata{
      "catalog.json", "components.json", "providers/contracts.json", "reviews.json", "verification.json"};
  auto changed_files = Json::object();
  for (const auto &[name, hash] : old_bundle) {
    check(new_bundle.contains(name), "Implementation addition removed bundle member: " + name);
    if (new_bundle.at(name) == hash) continue;
    check(mutable_metadata.contains(name), "Implementation addition rewrote retained bundle bytes: " + name);
    auto change = Json::object();
    change.set("before", Json::string(hash));
    change.set("after", Json::string(new_bundle.at(name)));
    changed_files.set(name, change);
  }
  const auto previous = by_id(parent.document("contracts.json"), "provider_id");
  const auto next = by_id(target.document("contracts.json"), "provider_id");
  const auto old_classes = by_id(parent.document("class-contracts.json"), "provider_id");
  const auto new_classes = by_id(target.document("class-contracts.json"), "provider_id");
  check(next.size() > previous.size() && old_classes.size() == new_classes.size(),
        "Expected an additive row implementation stage");
  Provenance before(parent), after(target);
  auto retained_changes = Json::object();
  verify_retained(parent, target, before, after, previous, next, retained_changes);
  verify_retained(parent, target, before, after, old_classes, new_classes, retained_changes);

  const auto old_checks = parent.document("cross-check.json");
  (void)verify_batch_bindings(parent.root, parent.manifest["files"],
                              old_checks["tantivy"], old_checks["logical"]);
  auto verified = verify_batch_bindings(target.root, target.manifest["files"],
                                        expected["tantivy"], expected["logical"]);
  const auto old_ports = projected_port_meaning(parent), new_ports = projected_port_meaning(target);
  check(std::includes(new_ports.begin(), new_ports.end(), old_ports.begin(), old_ports.end()),
        "Implementation addition changed a retained semantic port");
  const auto old_planner = parent.document("bundle/providers/contracts.json");
  const auto new_planner = target.document("bundle/providers/contracts.json");
  const auto old_raw = projection_values(old_planner["providers"]);
  const auto new_raw = projection_values(new_planner["providers"]);
  check(std::includes(new_raw.begin(), new_raw.end(), old_raw.begin(), old_raw.end()),
        "Implementation addition altered a retained executable binding");
  const auto old_components = by_id(parent.document("bundle/components.json"), "id");
  const auto new_components = by_id(target.document("bundle/components.json"), "id");
  const auto old_cards = by_id(parent.document("bundle/catalog.json"), "id");
  const auto new_cards = by_id(target.document("bundle/catalog.json"), "id");
  for (const auto &[id, row] : old_components)
    check(new_components.contains(id) && canonical(new_components.at(id)) == canonical(row),
          "Implementation addition changed a retained component: " + id);
  for (const auto &[id, row] : old_cards)
    check(new_cards.contains(id) && canonical(new_cards.at(id)) == canonical(row),
          "Implementation addition changed a retained card: " + id);

  auto additions = Json::object(), providers = Json::object();
  std::set<std::string> headers;
  for (const auto &row : verified.items()) {
    const auto id = required_text(row, "provider");
    if (row["kind"].text() != "row" || previous.contains(id)) continue;
    const auto name = required_text(row, "binding");
    Json binding;
    for (const auto &raw : new_raw) {
      if (old_raw.contains(raw)) continue;
      const auto candidate = Json::parse(raw);
      if (candidate["brick"].text() == id && candidate["id"].text() == name) {
        check(binding.null(), "Ambiguous added runtime binding: " + id);
        binding = candidate;
      }
    }
    check(!binding.null() && !old_components.contains(id) && new_components.contains(id) &&
              !old_cards.contains(id) && new_cards.contains(id),
          "New qualified row is missing an added binding, component or card: " + id);
    const auto &contract = next.at(id);
    additions.set(id, added_adapter(target, after, contract, binding, new_components.at(id),
                                    old_bundle, new_bundle));
    providers.set(id, contract["capability_id"]);
    headers.insert(required_text(contract["source"], "header"));
  }
  check(additions.size() == next.size() - previous.size() &&
            additions.size() == new_raw.size() - old_raw.size() &&
            additions.size() == new_components.size() - old_components.size() &&
            additions.size() == new_cards.size() - old_cards.size(),
        "Unqualified or untracked bundle addition");
  auto added_files = Json::object();
  for (const auto &[name, hash] : new_bundle) {
    if (old_bundle.contains(name)) continue;
    check(headers.contains(name), "Unowned added executable bytes: " + name);
    added_files.set(name, Json::string(hash));
  }
  check(added_files.size() == headers.size() && added_files.size() > 0,
        "Expected new executable bundle bytes");
  verify_planner_delta(old_planner, new_planner, providers);

  auto delta = Json::object();
  delta.set("providers", providers);
  delta.set("new_bindings", additions);
  delta.set("retained_contract_changes", retained_changes);
  delta.set("retained_row_providers", Json::number(previous.size()));
  delta.set("parent_bundle_sha256", parent.manifest["bundle_sha256"]);
  delta.set("target_bundle_sha256", target.manifest["bundle_sha256"]);
  delta.set("added_bundle_members", added_files);
  delta.set("changed_bundle_metadata", changed_files);
  return delta;
}

using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
Db writable(const fs::path &path) {
  sqlite3 *handle = nullptr;
  const int status = sqlite3_open_v2(path.c_str(), &handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
  Db db(handle, sqlite3_close);
  check(status == SQLITE_OK, "Cannot open private projection database");
  return db;
}

std::string text(const Stmt &stmt, int i) {
  const auto value = reinterpret_cast<const char *>(sqlite3_column_text(stmt.get(), i));
  check(value != nullptr, "Unexpected null in projection metadata");
  return {value, static_cast<std::size_t>(sqlite3_column_bytes(stmt.get(), i))};
}

void sql(sqlite3 *db, const std::string &statement) {
  const auto status = sqlite3_exec(db, statement.c_str(), nullptr, nullptr, nullptr);
  check(status == SQLITE_OK, sqlite3_errmsg(db));
}

struct SchemaEntry { std::string type, name, statement; };
std::vector<SchemaEntry> schema(sqlite3 *db) {
  auto stmt = prepare(db, "SELECT type,name,sql FROM sqlite_schema WHERE sql IS NOT NULL ORDER BY type DESC,name");
  std::vector<SchemaEntry> list;
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    SchemaEntry entry{text(stmt, 0), text(stmt, 1), text(stmt, 2)};
    check((entry.type == "index" || entry.type == "table") && !entry.name.empty() &&
              entry.name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") == entry.name.npos && list.size() < 32,
          "Unexpected projection schema object");
    list.push_back(std::move(entry));
  }
  check(rc == SQLITE_DONE && !list.empty(), "Missing projection schema");
  return list;
}

Json snapshot(sqlite3 *db) {
  auto result = Json::object();
  for (const auto &[type, name, definition] : schema(db)) {
    auto data = Json::object();
    data.set("schema", Json::string(definition));
    if (type == "table") {
      auto stmt = prepare(db, ("SELECT * FROM " + name).c_str());
      std::vector<std::string> rows;
      int rc;
      while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
        auto row = Json::array();
        for (int i = 0; i < sqlite3_column_count(stmt.get()); ++i) {
          switch (sqlite3_column_type(stmt.get(), i)) {
          case SQLITE_NULL: row.push(Json{}); break;
          case SQLITE_INTEGER: row.push(Json::number(sqlite3_column_int64(stmt.get(), i))); break;
          case SQLITE_TEXT: row.push(Json::string(text(stmt, i))); break;
          default: throw std::runtime_error("Unexpected value in reviewed projection");
          }
        }
        check(rows.size() < 4096, "Projection table exceeds the pilot bound");
        rows.push_back(canonical(row));
      }
      check(rc == SQLITE_DONE, "Cannot read projection table");
      std::sort(rows.begin(), rows.end());
      auto values = Json::array();
      for (const auto &row : rows) values.push(Json::parse(row));
      data.set("rows", values);
    }
    result.set(name, data);
  }
  return result;
}

void clean_load(sqlite3 *source, const fs::path &path) {
  auto db = writable(path);
  sql(db.get(), "BEGIN");
  for (const auto &[type, name, definition] : schema(source)) {
    sql(db.get(), definition);
    if (type == "index") continue;
    auto stmt = prepare(source, ("SELECT * FROM " + name).c_str());
    std::string args = "?";
    for (int i = 1; i < sqlite3_column_count(stmt.get()); ++i) args += ",?";
    auto insert = prepare(db.get(), ("INSERT INTO " + name + " VALUES(" + args + ")").c_str());
    int rc;
    while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
      for (int i = 0; i < sqlite3_column_count(stmt.get()); ++i)
        check(sqlite3_bind_value(insert.get(), i + 1, sqlite3_column_value(stmt.get(), i)) == SQLITE_OK,
              "Cannot bind clean projection row");
      check(sqlite3_step(insert.get()) == SQLITE_DONE && sqlite3_reset(insert.get()) == SQLITE_OK,
            "Cannot load clean projection row");
    }
    check(rc == SQLITE_DONE, "Cannot read clean projection input");
  }
  sql(db.get(), "COMMIT");
}

int apply(sqlite3 *db, const fs::path &path) {
  auto bytes = read_file(path, 64 * 1024);
  check(!bytes.empty(), "Empty projection changeset");
  return sqlite3changeset_apply(db, static_cast<int>(bytes.size()), bytes.data(), nullptr,
                                [](void *, int, sqlite3_changeset_iter *) { return SQLITE_CHANGESET_ABORT; }, nullptr);
}

Members export_facts(sqlite3 *db, const Stage &target, const fs::path &dir) {
  fs::create_directory(dir);
  Members pins;
  for (const auto &[name, query] : std::map<std::string, const char *>{
           {"Provider", "SELECT capability,provider,level FROM provider ORDER BY 1,2"},
           {"Port", "SELECT provider,input,output FROM port ORDER BY 1"},
           {"Property", "SELECT provider,name,status FROM property ORDER BY 1,2"},
           {"ComponentInput", "SELECT * FROM component_input ORDER BY provider,event"},
           {"LifecycleStep", "SELECT * FROM lifecycle ORDER BY provider,trace,step"},
           {"ClassBinding", "SELECT provider,type,header,level FROM class_binding ORDER BY provider"},
           {"ClassMethod", "SELECT * FROM class_method ORDER BY provider,operation"},
           {"ClassValue", "SELECT * FROM class_value_type ORDER BY provider,name"},
           {"SemanticPort", "SELECT provider,binding,direction,COALESCE(role,'__absent'),role_status,"
                            "COALESCE(unit,'__absent'),unit_status,COALESCE(cardinality,'__absent'),cardinality_status "
                            "FROM semantic_port ORDER BY provider,binding,direction"}}) {
    auto stmt = prepare(db, query);
    std::string rows;
    int rc;
    while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
      for (int i = 0; i < sqlite3_column_count(stmt.get()); ++i) {
        if (i) rows += '\t';
        auto value = text(stmt, i);
        check(value.find_first_of("\t\r\n") == value.npos, "Invalid Datalog cell");
        rows += value;
      }
      rows += '\n';
    }
    const auto file = name + ".facts";
    const auto pin = target.verify("facts/" + file);
    check(rc == SQLITE_DONE && sha256(rows) == pin, "Projection fact mismatch: " + name);
    save(dir / file, rows);
    pins.emplace(name, pin);
  }
  return pins;
}

double cpu_seconds() {
  rusage self{}, child{};
  check(getrusage(RUSAGE_SELF, &self) == 0 && getrusage(RUSAGE_CHILDREN, &child) == 0, "Cannot read projection worker CPU cost");
  auto seconds = [](const timeval &t) { return double(t.tv_sec) + double(t.tv_usec) / 1000000.0; };
  return seconds(self.ru_utime) + seconds(self.ru_stime) + seconds(child.ru_utime) + seconds(child.ru_stime);
}

template <class Work> void timed(Json &costs, const char *phase, Work action) {
  const auto start = Clock::now();
  const auto cpu = cpu_seconds();
  action();
  auto value = Json::object();
  value.set("wall_ms", Json::real(std::chrono::duration<double, std::milli>(Clock::now() - start).count()));
  value.set("cpu_seconds", Json::real(cpu_seconds() - cpu));
  costs.set(phase, value);
}

Json deduction_inputs(const ProjectionRules &rules, const Members &facts, const std::string &output) {
  const auto slice = rules.slice({output});
  auto result = Json::object(), pins = Json::object();
  for (const auto &input : slice.inputs) {
    check(facts.contains(input), "Missing staged Datalog fact: " + input);
    pins.set(input, Json::string(facts.at(input)));
  }
  result.set("facts", pins);
  result.set("rules_sha256", Json::string(sha256(slice.source)));
  return result;
}

struct DeducedCache {
  fs::path directory;
  Json relations = Json::object();
};

DeducedCache parent_deductions(const Stage &parent, const ProjectionRules &rules) {
  Members fact_pins;
  for (const auto &input : rules.inputs())
    fact_pins.emplace(input, parent.verify("facts/" + input + ".facts"));
  DeducedCache cache{parent.root / "deduced"};
  for (const auto &output : rules.outputs()) {
    auto item = Json::object();
    item.set("dependencies", deduction_inputs(rules, fact_pins, output));
    item.set("output_sha256", Json::string(required_text(parent.manifest["files"], "deduced/" + output + ".csv")));
    cache.relations.set(output, item);
  }
  return cache;
}

struct Deduction {
  DeducedCache cache;
  Json work = Json::object();
  Json costs = Json::object();
};

Deduction deduce(const ProjectionRules &rules, const Members &facts, const fs::path &fact_dir,
                 const fs::path &base, const DeducedCache *prior, const std::string &complete_rules = {}) {
  Deduction result{{base / "deduced"}};
  check(fs::create_directory(result.cache.directory), "Use a fresh Datalog output directory");
  Members reused;
  std::set<std::string> recompute;
  timed(result.costs, "inspect_dependencies_and_cache", [&] {
    for (const auto &name : rules.outputs()) {
      const auto deps = deduction_inputs(rules, facts, name);
      const auto old = prior ? prior->relations[name] : Json{};
      const char *reason = prior ? "changed_dependencies" : "clean";
      auto item = Json::object();
      item.set("dependencies", deps);
      if (old.is_object()) {
        item.set("prior_dependencies", old["dependencies"]);
        item.set("prior_output_sha256", old["output_sha256"]);
      }
      if (old.is_object() && canonical(deps) == canonical(old["dependencies"])) {
        const auto path = prior->directory / (name + ".csv");
        reason = "cached_output_missing";
        if (fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path) {
          auto bytes = read_file(path, 65536);
          const auto actual = sha256(bytes);
          reason = "cached_output_digest_mismatch";
          if (actual == required_text(old, "output_sha256")) {
            reused.emplace(name, std::move(bytes));
            reason = "unchanged_dependencies_and_verified_bytes";
          } else {
            item.set("rejected_cache_sha256", Json::string(actual));
          }
        }
      }
      const bool reuse = reused.contains(name);
      if (!reuse) recompute.insert(name);
      item.set("action", Json::string(reuse ? "reused" : "recomputed"));
      item.set("reason", Json::string(reason));
      result.cache.relations.set(name, item);
    }
  });

  auto wrote = Json::array();
  if (!recompute.empty()) {
    const auto path = base / "executed.dl";
    const auto source = prior ? rules.slice(recompute).source : complete_rules;
    save(path, source);
    result.work.set("executed_rules_sha256", Json::string(sha256(source)));
    timed(result.costs, "souffle_execution", [&] {
      run({fs::path(UNLLM_SOURCE_DIR) / ".deps/bin/souffle", "--no-preprocessor",
           "-F", fact_dir, "-D", result.cache.directory, path});
    });
    std::set<std::string> written;
    for (const auto &file : fs::directory_iterator(result.cache.directory)) {
      const auto name = file.path().stem().string();
      check(file.path().extension() == ".csv" && file.is_regular_file() && recompute.contains(name),
            "Unexpected Soufflé output: " + file.path().string());
      written.insert(name);
    }
    check(written == recompute, "Missing Soufflé output");
    for (const auto &name : written) wrote.push(Json::string(name));
  }
  timed(result.costs, "materialize_and_hash", [&] {
    for (const auto &name : rules.outputs()) {
      const auto path = result.cache.directory / (name + ".csv");
      if (reused.contains(name)) save(path, reused.at(name));
      auto item = result.cache.relations[name];
      item.set("output_sha256", Json::string(hash_file(path)));
      result.cache.relations.set(name, item);
    }
  });
  result.work.set("executed_outputs", wrote);
  result.work.set("souffle_launches", Json::number(recompute.empty() ? 0 : 1));
  result.work.set("relations", result.cache.relations);
  return result;
}

struct Arm {
  Json observations = Json::object(), costs = Json::object();
  Members facts;
  Deduction deductions;
};

Arm build(const Stage &parent, const Stage &target, const Json &expected, const fs::path &base, bool delta,
          const ProjectionRules &rules, const std::string &complete_rules, const DeducedCache &cache) {
  check(fs::create_directory(base), "Use a fresh projection arm");
  fs::create_directories(base / "packs/brickcontracts");
  Arm arm;
  auto structures = Json::object(), changesets = Json::object();
  for (const std::string name : {"contracts.sqlite", shard}) {
    const auto output = base / name, patch = output.parent_path() / (output.filename().string() + ".changeset");
    const auto input = target.root / name;
    PinnedDatabase reference(input, target.verify(name));
    const auto want = snapshot(reference.get());
    if (delta) {
      const std::string phase = name == "contracts.sqlite" ? "structured" : "lexical";
      const auto make = phase + "_diff", merge = phase + "_apply";
      timed(arm.costs, make.c_str(), [&] {
        run({"/usr/bin/sqldiff", "--primarykey", "--changeset", patch, parent.root / name, input});
      });
      timed(arm.costs, merge.c_str(), [&] {
        fs::copy_file(parent.root / name, output);
        auto db = writable(output);
        check(apply(db.get(), patch) == SQLITE_OK, "Cannot apply reviewed projection delta");
      });
      const auto bytes = read_file(patch, 65536);
      auto change = Json::object();
      change.set("sha256", Json::string(sha256(bytes)));
      change.set("bytes", Json::number(bytes.size()));
      changesets.set(name, change);
    } else {
      timed(arm.costs, name == "contracts.sqlite" ? "structured_full" : "lexical_full", [&] { clean_load(reference.get(), output); });
    }
    {
      auto db = writable(output);
      const auto actual = snapshot(db.get());
      check(canonical(actual) == canonical(want), "Projection table contents differ from the reviewed export: " + name);
      structures.set(name, Json::string(digest(actual)));
      if (delta) {
        check(apply(db.get(), patch) == SQLITE_ABORT && canonical(snapshot(db.get())) == canonical(actual),
              "A conflicting replay changed verified projection rows");
      }
    }
  }
  arm.observations.set("sqlite_logical_sha256", structures);
  if (delta) save(base / "changesets.json", canonical(changesets));

  const auto pack = base / "packs/brickcontracts";
  timed(arm.costs, "tantivy_full", [&] { run({UNLLM_V5_INDEXER, pack, "--threads", "1", "--heap-mb", "32"}); });
  arm.observations.set("tantivy", check_tantivy(pack, hash_file(base / shard), expected["tantivy"]));
  timed(arm.costs, "fact_export", [&] {
    PinnedDatabase projection(base / "contracts.sqlite", hash_file(base / "contracts.sqlite"));
    arm.facts = export_facts(projection.get(), target, base / "facts");
  });
  timed(arm.costs, delta ? "souffle_incremental" : "souffle_full", [&] {
    arm.deductions = deduce(rules, arm.facts, base / "facts", base, delta ? &cache : nullptr, complete_rules);
  });
  arm.observations.set("souffle", check_deduced_relations(base / "deduced", expected["logical"], rules.outputs()));
  save(base / "observations.json", canonical(arm.observations));
  return arm;
}

Json deduction_controls(const ProjectionRules &rules, const Arm &incremental, const fs::path &work, Json &costs) {
  const auto &prior = incremental.deductions.cache;
  const auto &expected = incremental.observations["souffle"];
  const auto facts = work / "incremental/facts";
  const auto replay = [&](const std::string &name, const DeducedCache &cache) {
    check(fs::create_directory(work / name), "Use a fresh Datalog control directory");
    Deduction result;
    timed(costs, name.c_str(), [&] { result = deduce(rules, incremental.facts, facts, work / name, &cache); });
    costs.set(name + "_details", result.costs);
    check(canonical(check_deduced_relations(result.cache.directory, expected, rules.outputs())) ==
              canonical(expected), "Datalog control lost parity");
    return result;
  };
  const auto unchanged = replay("unchanged", prior);
  check(unchanged.work["souffle_launches"].integer() == 0 &&
            unchanged.work["executed_outputs"].size() == 0,
        "Unchanged Datalog replay ran Soufflé");

  const auto &stale_output = *rules.outputs().begin();
  DeducedCache corrupted{work / "stale-cache", prior.relations};
  fs::copy(prior.directory, corrupted.directory, fs::copy_options::recursive);
  save(corrupted.directory / (stale_output + ".csv"), "deliberately stale cached output\n");
  const auto repaired = replay("stale_repair", corrupted);
  const auto executed = repaired.work["executed_outputs"].items();
  check(repaired.work["souffle_launches"].integer() == 1 && executed.size() == 1 &&
            executed.front().text() == stale_output &&
            repaired.cache.relations[stale_output]["reason"].text() == "cached_output_digest_mismatch",
        "Stale Datalog cache was not selectively rebuilt");

  auto result = Json::object();
  result.set("unchanged", unchanged.work);
  result.set("stale_repair", repaired.work);
  result.set("stale_output", Json::string(stale_output));
  return result;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-miner-projection-delta CORPUS_MOUNT INPUTS NEW_DIR");
  const auto corpus = fs::canonical(argv[1]);
  const auto inputs = Json::parse(read_file(argv[2], 65536));
  const bool derive = projection_derives_additions(inputs);
  if (derive) {
    fields_only(inputs, {"parent", "target", "mode", "order", "tools"});
    check(inputs["order"].text() == "incremental_first" ||
              inputs["order"].text() == "clean_first",
          "Invalid projection comparison order");
  }
  const auto parent = stage(corpus, inputs["parent"]), target = stage(corpus, inputs["target"]);
  const bool batch = inputs.contains("enriched_providers");
  std::pair<Json, std::size_t> additions;
  Json delta, expected;
  if (derive) {
    expected = target.document("cross-check.json");
    delta = implementation_delta(parent, target, expected);
    additions = {delta["providers"],
                 static_cast<std::size_t>(delta["retained_row_providers"].integer())};
  } else {
    additions = verify_additions(parent, target, projection_additions(inputs), batch);
    expected = target.document("cross-check.json");
  }
  const auto &[added, retained] = additions;
  check(expected["query_library"].text() == UNLLM_V5_RECOVERY_SEARCH_SHA256, "Tantivy reader differs from the reviewed projection");
  const fs::path source = UNLLM_SOURCE_DIR;
  const auto tools = inputs["tools"];
  check(hash_file("/usr/bin/sqldiff") == required_text(tools, "sqldiff") &&
            hash_file(UNLLM_V5_INDEXER) == required_text(tools, "tantivy_index") &&
            expected["tantivy_binary"].text() == tools["tantivy_index"].text() &&
            hash_file(source / ".deps/bin/souffle") == required_text(tools, "souffle_launcher") &&
            hash_file(source / ".deps/native/usr/bin/souffle") == required_text(tools, "souffle"), "Projection tool pin changed");
  for (const auto *file : {"contracts.sqlite", shard}) (void)parent.verify(file);
  const fs::path work = argv[3];
  check(fs::create_directory(work), "Use a fresh projection comparison directory");
  const auto parent_rules_pin = parent.verify("facts.dl"), target_rules_pin = target.verify("facts.dl");
  const auto target_source = read_file(target.root / "facts.dl", 65536);
  const auto parent_source = read_file(parent.root / "facts.dl", 65536);
  check(sha256(target_source) == target_rules_pin && sha256(parent_source) == parent_rules_pin,
        "Staged Datalog rules changed before planning");
  auto setup = Json::object();
  std::optional<ProjectionRules> rules;
  DeducedCache parent_cache;
  timed(setup, "rule_graph_and_parent_fact_pins", [&] {
    rules.emplace(target_source);
    if (parent_rules_pin == target_rules_pin)
      parent_cache = parent_deductions(parent, *rules);
    else
      parent_cache = parent_deductions(parent, ProjectionRules(parent_source));
  });
  check(expected["logical"].is_object() && expected["logical"].size() == rules->outputs().size(),
        "Staged Datalog readback has a different output inventory");
  const bool clean_first = inputs["order"].text() == "clean_first";
  const auto project = [&](bool delta) {
    return build(parent, target, expected, work / (delta ? "incremental" : "clean"),
                 delta, *rules, target_source, parent_cache);
  };
  auto first = project(!clean_first), second = project(clean_first);
  check(canonical(first.observations) == canonical(second.observations), "Incremental and clean projections differ");
  const auto &incremental = clean_first ? second : first;
  const auto &clean = clean_first ? first : second;
  auto souffle = Json::object();
  souffle.set("parent_rules_sha256", Json::string(parent_rules_pin));
  souffle.set("target_rules_sha256", Json::string(target_rules_pin));
  souffle.set("engine_sha256", tools["souffle"]);
  souffle.set("launcher_sha256", tools["souffle_launcher"]);
  souffle.set("clean", clean.deductions.work);
  souffle.set("incremental", incremental.deductions.work);
  auto controls = Json::object();
  souffle.set("controls", deduction_controls(*rules, incremental, work, controls));
  auto receipt = Json::object(), costs = Json::object();
  costs.set(clean_first ? "clean" : "incremental", first.costs);
  costs.set(clean_first ? "incremental" : "clean", second.costs);
  setup.set("clean", clean.deductions.costs);
  setup.set("incremental", incremental.deductions.costs);
  setup.set("controls", controls);
  costs.set("souffle", setup);
  receipt.set("schema", Json::string("unllm.miner-projection-delta/1"));
  receipt.set("parent_sha256", Json::string(parent.pin));
  receipt.set("target_sha256", Json::string(target.pin));
  if (derive) {
    receipt.set("providers", added);
    delta.erase("providers");
    delta.erase("retained_row_providers");
    receipt.set("implementation_additions", delta);
  } else if (batch) {
    receipt.set("providers", added);
  } else {
    const auto id = required_text(inputs, "enriched_provider");
    receipt.set("provider", Json::string(id));
    receipt.set("capability", added[id]);
  }
  receipt.set("retained_row_providers", Json::number(retained));
  receipt.set("observations", first.observations);
  receipt.set("souffle", souffle);
  receipt.set("costs", costs);
  receipt.set("order", inputs["order"]);
  receipt.set("changesets", Json::parse(read_file(work / "incremental/changesets.json")));
  receipt.set("duplicate_changesets_refused", Json::boolean(true));
  receipt.set("activation_performed", Json::boolean(false));
  receipt.set("application_delivered", Json::boolean(false));
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Incremental and clean projections agree\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

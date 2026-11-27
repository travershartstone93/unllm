#include "job_files.h"
#include "package_record.h"
#include "projection_readback.h"
#include "qualified_binding_view.h"
#include <array>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <tuple>

namespace {
using namespace v5;
using Rows = std::vector<Json>;
using Lines = std::set<std::string>;
const fs::path source = UNLLM_SOURCE_DIR;
const auto fixtures = source / "experiments/boilerplate/stress/v5";

Json object(std::initializer_list<std::pair<std::string, Json>> fields) {
  auto result = Json::object();
  for (const auto &[name, value] : fields) result.set(name, value);
  return result;
}

std::string pin(const fs::path &path) {
  return sha256(read_file(path, 64 * 1024 * 1024));
}

std::string cell(sqlite3_stmt *stmt, int column) {
  const auto *value = reinterpret_cast<const char *>(sqlite3_column_text(stmt, column));
  check(value && sqlite3_column_type(stmt, column) == SQLITE_TEXT, "Missing projected text cell");
  std::string text(value, sqlite3_column_bytes(stmt, column));
  check(text.find('\0') == text.npos, "Unexpected NUL in projected identity");
  return text;
}

Json identity(const Json &record) {
  const auto key = record["key"];
  return object({{"logical_id", record["logical_id"]}, {"component_id", key["component_id"]},
                 {"binding_id", key["binding_id"]}, {"from", key["from"]}, {"to", key["to"]},
                 {"binding_sha256", record["binding_sha256"]}, {"contract_sha256", record["contract_sha256"]}});
}

Rows read_sqlite(const fs::path &path, const std::string &expected_pin, const Rows &expected) {
  PinnedDatabase db(path, expected_pin);
  auto query = prepare(db.get(), "SELECT logical_id,component_id,binding_id,inport,outport,"
                                 "binding_sha256,contract_sha256,qualification,effect FROM binding ORDER BY binding_id");
  constexpr std::array keys{"logical_id", "component_id", "binding_id", "from", "to", "binding_sha256", "contract_sha256"};
  Rows actual;
  int rc;
  while ((rc = sqlite3_step(query.get())) == SQLITE_ROW) {
    auto row = Json::object();
    for (std::size_t column = 0; column < keys.size(); ++column)
      row.set(keys[column], Json::string(cell(query.get(), column)));
    check(actual.size() < expected.size(), "SQLite projection contains extra binding rows");
    if (expected.at(actual.size()).contains("effect"))
      row.set("effect", Json::string(cell(query.get(), keys.size() + 1)));
    check(canonical(row) == canonical(expected.at(actual.size())) &&
              cell(query.get(), keys.size()) == "ordinary-emission-tested",
          "SQLite input differs from the reviewed binding identities");
    actual.push_back(row);
  }
  check(rc == SQLITE_DONE && actual.size() == expected.size(), "Incomplete SQLite binding input");
  return actual;
}

std::string target(const Json &row, const std::string &contract) {
  auto result = "unllm:binding:" + row["logical_id"].text() + "/" + row["binding_sha256"].text() + "/" + contract;
  if (row.contains("effect")) result += "/" + required_text(row, "effect");
  return result;
}

void commands(sqlite3 *db, const char *sql) {
  if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
}

struct ContractSwap {
  std::string binding, digest;
};

std::string projected_contract(const Json &row, const ContractSwap &swap) {
  return row["binding_id"].text() == swap.binding ? swap.digest : required_text(row, "contract_sha256");
}

void make_pack(const fs::path &pack, const fs::path &template_db, const Rows &rows,
               const Json &descriptions, const ContractSwap &swap) {
  check(fs::create_directory(pack) && fs::copy_file(template_db, pack / "shard-000.sqlite"), "Use a fresh search pack");
  sqlite3 *handle = nullptr;
  const auto rc = sqlite3_open_v2((pack / "shard-000.sqlite").c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(handle, sqlite3_close);
  check(rc == SQLITE_OK, "Cannot open private search shard");
  commands(db.get(), "BEGIN; DELETE FROM passages; DELETE FROM docs; "
                     "UPDATE meta SET value='binding-pilot' WHERE key='name';");
  auto meta = prepare(db.get(), "UPDATE meta SET value=? WHERE key='passages'");
  bind_text(meta, 1, std::to_string(rows.size()));
  check(sqlite3_step(meta.get()) == SQLITE_DONE && sqlite3_changes(db.get()) == 1, "Cannot update passage count");
  int id = 10;
  for (const auto &row : rows) {
    ++id;
    const auto name = required_text(row, "binding_id");
    auto doc = prepare(db.get(), "INSERT INTO docs(doc_id,title,url,author,license) VALUES(?,?,?,'','')");
    auto text = prepare(db.get(), "INSERT INTO passages(pid,role,text,doc_id,section,ord) VALUES(?,'body',?,?,'contract',0)");
    check(sqlite3_bind_int(doc.get(), 1, id) == SQLITE_OK && sqlite3_bind_int(text.get(), 1, id + 100) == SQLITE_OK &&
              sqlite3_bind_int(text.get(), 3, id) == SQLITE_OK, "Cannot bind search document");
    bind_text(doc, 2, name);
    bind_text(doc, 3, target(row, projected_contract(row, swap)));
    bind_text(text, 2, required_text(descriptions, name));
    check(sqlite3_step(doc.get()) == SQLITE_DONE && sqlite3_step(text.get()) == SQLITE_DONE,
          "Cannot write binding search document");
  }
  commands(db.get(), "COMMIT");
}

void build_index(const fs::path &pack) {
  const auto run = Process({UNLLM_V5_INDEXER, pack, "--threads", "1", "--heap-mb", "32"}).finish(after_ms(30000));
  save(pack.parent_path() / "index.log", run.out + run.err);
  check(run.exit_code == 0, "Tantivy index build failed: " + run.err);
}

Json search_bindings(const fs::path &pack, const std::string &shard_pin, const Rows &rows, const Json &queries) {
  const PinnedDatabase shard(pack / "shard-000.sqlite", shard_pin);
  std::unique_ptr<void, decltype(&us_close)> index(us_open((pack / "tantivy").c_str()), us_close);
  check(index && us_schema(index.get()) >= 2, "Cannot read the Tantivy projection");
  constexpr int budget = 16;
  check(rows.size() <= budget, "Binding search fixture exceeds the readback budget");
  const auto limit = static_cast<uint32_t>(std::max<std::size_t>(1, rows.size()));
  auto result = Json::object();
  for (const auto &[query, expected_names] : queries.members()) {
    uint32_t shards[budget]{};
    int64_t passages[budget]{}, documents[budget]{};
    float scores[budget]{};
    const auto count = us_search2(index.get(), query.c_str(), nullptr, nullptr, nullptr, 0, limit,
                                  shards, passages, documents, scores);
    check(count >= 0 && count <= static_cast<int32_t>(limit), "Tantivy query failed");
    std::map<std::string, Json> resolved;
    for (int i = 0; i < count; ++i) {
      auto doc = prepare(shard.get(), "SELECT d.title,d.url FROM docs d JOIN passages p USING(doc_id) WHERE d.doc_id=? AND p.pid=?");
      check(shards[i] == 0 && sqlite3_bind_int64(doc.get(), 1, documents[i]) == SQLITE_OK &&
                sqlite3_bind_int64(doc.get(), 2, passages[i]) == SQLITE_OK &&
                sqlite3_step(doc.get()) == SQLITE_ROW, "Missing Tantivy hit document");
      const auto name = cell(doc.get(), 0);
      const auto raw_target = cell(doc.get(), 1);
      const auto row = std::find_if(rows.begin(), rows.end(), [&](const Json &entry) { return entry["binding_id"].text() == name; });
      check(row != rows.end() && raw_target == target(*row, (*row)["contract_sha256"].text()) &&
                resolved.emplace(name, *row).second, "Tantivy result identity differs from SQLite");
    }
    auto hits = Json::array(), expected = Json::array();
    for (const auto &name : expected_names.items())
      for (const auto &row : rows)
        if (name.text() == row["binding_id"].text()) expected.push(name);
    for (const auto &[name, row] : resolved) hits.push(Json::string(name));
    check(canonical(hits) == canonical(expected), "Tantivy query results changed: " + query);
    auto exact = Json::array();
    for (const auto &[name, row] : resolved) exact.push(row);
    result.set(query, exact);
  }
  return result;
}

std::string line(const Json &row, std::initializer_list<const char *> fields) {
  std::string result;
  for (const auto *field : fields) {
    const auto value = required_text(row, field);
    check(value.find_first_of("\t\r\n") == value.npos, "Invalid Datalog field");
    if (!result.empty()) result += '\t';
    result += value;
  }
  return result;
}

Lines read_relation(const fs::path &path) {
  std::istringstream text(read_file(path, 65536));
  Lines lines;
  for (std::string row; std::getline(text, row);)
    check(lines.insert(row).second, "Duplicate Datalog row");
  return lines;
}

Json array(const Lines &lines) {
  auto list = Json::array();
  for (const auto &row : lines) list.push(Json::string(row));
  return list;
}

Lines effect_requests(const Rows &rows) {
  Lines requests;
  for (const auto &row : rows)
    if (row.contains("effect")) requests.insert(line(row, {"effect", "from", "to"}));
  return requests;
}

Json deduce(const fs::path &work, const Rows &rows, const ContractSwap &swap, const Lines &requests) {
  check(fs::create_directory(work), "Use a fresh Soufflé directory");
  const bool named_effect = !requests.empty();
  std::string binding, ports, qualification, effects;
  Lines expected, compatible, correct_ports, expected_effects;
  for (const auto &row : rows) {
    binding += line(row, {"logical_id", "component_id", "binding_id"}) + "\n";
    ports += line(row, {"logical_id", "from", "to"}) + "\n";
    const auto contract = projected_contract(row, swap);
    qualification += line(row, {"logical_id", "binding_sha256"}) + "\t" + contract + "\tordinary-emission-tested\n";
    expected.insert(line(row, {"logical_id", "component_id", "binding_id", "from", "to", "binding_sha256", "contract_sha256"}));
    correct_ports.insert(line(row, {"binding_id", "from", "to"}));
    if (named_effect) {
      effects += line(row, {"logical_id", "effect"}) + "\n";
      if (requests.contains(line(row, {"effect", "from", "to"})))
        expected_effects.insert(line(row, {"effect", "from", "to", "logical_id", "binding_sha256", "contract_sha256"}));
    }
    for (const auto &other : rows)
      if (row["component_id"].text() == other["component_id"].text())
        compatible.insert(row["binding_id"].text() + "\t" + line(other, {"from", "to"}));
  }
  save(work / "Binding.facts", binding);
  save(work / "Ports.facts", ports);
  save(work / "Qualification.facts", qualification);
  if (named_effect) {
    save(work / "NamedEffect.facts", effects);
    std::string request_facts;
    for (const auto &request : requests) request_facts += request + "\n";
    save(work / "EffectRequest.facts", request_facts);
  }
  const auto rules = named_effect ? "binding_effect_projection_rules.dl" : "binding_projection_rules.dl";
  run({source / ".deps/bin/souffle", "-F", work, "-D", work, fixtures / rules});
  const auto exact = read_relation(work / "Qualified.csv");
  check(exact == expected, "Soufflé binding identity differs from SQLite");
  const auto legacy = read_relation(work / "ComponentJoin.csv");
  check(legacy == compatible, "Legacy join control differs from component-keyed expectation");
  Lines false_routes;
  std::set_difference(legacy.begin(), legacy.end(), correct_ports.begin(), correct_ports.end(),
                      std::inserter(false_routes, false_routes.end()));
  auto report = object({{"qualified", array(exact)}, {"legacy_false_routes", array(false_routes)}});
  if (named_effect) {
    const auto resolved = read_relation(work / "ResolvedEffect.csv");
    check(resolved == expected_effects, "Soufflé effect routing differs from the SQLite port signatures");
    report.set("resolved_effect", array(resolved));
  }
  return report;
}

void refuse(const std::function<void()> &attempt, const std::string &diagnostic) {
  try {
    attempt();
  } catch (const std::exception &error) {
    check(error.what() == diagnostic, "Unexpected projection control failure: " + std::string(error.what()));
    return;
  }
  check(false, "Projection accepted a swapped binding contract");
}

Json project_arm(const fs::path &dir, const fs::path &template_db, const fs::path &input_db,
                 const std::string &db_pin, const Rows &expected, const Json &descriptions, const Json &queries,
                 const Lines &requests) {
  const auto rows = read_sqlite(input_db, db_pin, expected);
  check(fs::create_directory(dir), "Cannot create arm output");
  const auto pack = dir / "pack";
  make_pack(pack, template_db, rows, descriptions, {});
  const auto shard_pin = pin(pack / "shard-000.sqlite");
  build_index(pack);
  auto lexical = search_bindings(pack, shard_pin, rows, queries);
  const auto logic = deduce(dir / "logic", rows, {}, requests);
  return object({{"sqlite_sha256", Json::string(db_pin)}, {"lexical_shard_sha256", Json::string(shard_pin)},
                 {"tantivy", lexical}, {"souffle", logic}});
}

std::string project_swap(const fs::path &wrong, const fs::path &template_db, const Rows &expected, const Json &descriptions,
                         const Json &queries, const Lines &requests, const ContractSwap &swap, const Json &unmodified_shard) {
  check(fs::create_directory(wrong), "Cannot create control output");
  make_pack(wrong / "pack", template_db, expected, descriptions, swap);
  const auto wrong_shard = pin(wrong / "pack/shard-000.sqlite");
  check(wrong_shard != unmodified_shard.text(), "Search mutation did not change shard bytes");
  build_index(wrong / "pack");
  refuse([&] { (void)search_bindings(wrong / "pack", wrong_shard, expected, queries); },
         "Tantivy result identity differs from SQLite");
  refuse([&] { (void)deduce(wrong / "logic", expected, swap, requests); },
         "Soufflé binding identity differs from SQLite");
  return wrong_shard;
}

Json sqlite_effects(const fs::path &input, const std::string &db_pin, const Rows &requests) {
  PinnedDatabase db(input, db_pin);
  Lines resolved;
  for (const auto &request : requests) {
    auto query = prepare(db.get(), "SELECT effect,inport,outport,logical_id,binding_sha256,contract_sha256 "
                                    "FROM binding WHERE effect=? AND inport=? AND outport=?");
    bind_text(query, 1, required_text(request, "effect"));
    bind_text(query, 2, required_text(request, "from"));
    bind_text(query, 3, required_text(request, "to"));
    const auto rc = sqlite3_step(query.get());
    if (rc == SQLITE_DONE) continue;
    check(rc == SQLITE_ROW, "SQLite effect lookup failed");
    std::string row = cell(query.get(), 0);
    for (int i = 1; i < 6; ++i) row += "\t" + cell(query.get(), i);
    check(resolved.insert(row).second && sqlite3_step(query.get()) == SQLITE_DONE,
          "SQLite returned multiple bindings for one archive effect and port pair");
  }
  return array(resolved);
}

Json read_qualified_stage(const fs::path &work, const binding_admission::Package &stage,
                          const Rows &expected, const Rows &records,
                          const Json &queries, const Lines &requests) {
  using namespace v5::binding_admission;
  check(stage.manifest["schema"].text() == "unllm.staged-acquisition/1", "Expected a regular catalog");
  const auto spec = stage.manifest["interfaces"]["qualified_bindings"];
  const std::string pack = "packs/qualified-bindings", facts = "binding-facts",
                    rules = "binding-rules.dl";
  check(spec["lexical_pack"].text() == pack && spec["facts"].text() == facts &&
            spec["rules"].text() == rules,
        "Unexpected exact binding projection paths");
  const auto db_path = stage.root / "contracts.sqlite";
  const auto db_pin = stage.pin("contracts.sqlite");
  const auto rows = read_sqlite(db_path, db_pin, expected);
  const auto raw = stage.json("bundle/providers/contracts.json")["providers"];
  const PinnedDatabase db(db_path, db_pin);
  const QualifiedBindingView view(stage);
  for (const auto &record : records) {
    const auto key = record["key"];
    const auto selected = view.select(db.get(), raw, required_text(key, "binding_id"),
                                      required_text(key, "from"), required_text(key, "to"),
                                      {"postconditions", "invariants"});
    check(!selected.null() && canonical(selected["record"]) == canonical(record),
          "Live qualification differs from its detached control");
  }
  const auto index_dir = pack + "/tantivy/";
  for (const auto &[file, digest] : stage.manifest["files"].members())
    if (file.starts_with(index_dir))
      check(pin(stage.root / file) == digest.text(), "Tantivy stage pin differs: " + file);
  for (const auto &entry : fs::directory_iterator(stage.root / index_dir)) {
    const auto file = entry.path().lexically_relative(stage.root).string();
    check(fs::canonical(entry.path()) == entry.path() && stage.manifest["files"].contains(file),
          "Unpinned Tantivy stage file: " + file);
  }
  const auto shard_pin = stage.pin(pack + "/shard-000.sqlite");
  const PinnedDatabase shard(stage.root / pack / "shard-000.sqlite", shard_pin);
  auto docs = prepare(shard.get(), "SELECT title,url FROM docs ORDER BY title");
  for (const auto &row : rows)
    check(sqlite3_step(docs.get()) == SQLITE_ROW && cell(docs.get(), 0) == row["binding_id"].text() &&
              cell(docs.get(), 1) == target(row, row["contract_sha256"].text()),
          "Qualified lexical catalog has the wrong document identities");
  check(sqlite3_step(docs.get()) == SQLITE_DONE, "Qualified lexical catalog includes unexpected documents");
  const auto meta = stage.json(index_dir + "meta.json");
  check(meta["segments"].is_array(), "Missing qualified Tantivy segments");
  std::int64_t count = 0;
  for (const auto &segment : meta["segments"].items()) {
    const auto total = segment["max_doc"].integer(-1);
    const auto deleted = segment["deletes"]["num_deleted_docs"].integer(0);
    check(deleted >= 0 && total >= deleted && total <= static_cast<std::int64_t>(rows.size()),
          "Invalid qualified Tantivy document count");
    count += total - deleted;
  }
  check(count == static_cast<std::int64_t>(rows.size()), "Qualified Tantivy catalog includes unexpected documents");
  auto lexical = search_bindings(stage.root / pack, shard_pin, rows, queries);
  const auto logic = work / "declared-logic";
  check(fs::create_directory(logic), "Use a fresh declared rules directory");
  const auto pinned_copy = [&](const std::string &from, const std::string &to) {
    const auto bytes = read_file(stage.root / from, 65536);
    check(sha256(bytes) == stage.pin(from), "Logic stage pin differs: " + from);
    save(logic / to, bytes);
  };
  pinned_copy(rules, rules);
  // The submitted rule file may use the previously verified shared definitions.
  if (stage.manifest["files"].contains("binding_projection_rules.dl"))
    pinned_copy("binding_projection_rules.dl", "binding_projection_rules.dl");
  for (const auto *relation : {"Binding.facts", "Ports.facts", "Qualification.facts", "NamedEffect.facts"})
    pinned_copy(facts + "/" + relation, relation);
  std::string request_facts;
  for (const auto &request : requests) request_facts += request + "\n";
  save(logic / "EffectRequest.facts", request_facts);
  run({source / ".deps/bin/souffle", "-F", logic, "-D", logic, logic / rules}, logic);
  Lines identities;
  for (const auto &row : expected)
    identities.insert(line(row, {"logical_id", "component_id", "binding_id", "from", "to",
                                 "binding_sha256", "contract_sha256"}));
  check(read_relation(logic / "Qualified.csv") == identities,
        "Published Soufflé bindings differ from exact SQLite bindings");
  const auto exact = sqlite_effects(db_path, db_pin, expected);
  const auto effects = array(read_relation(logic / "ResolvedEffect.csv"));
  check(canonical(exact) == canonical(effects), "Published Soufflé effects differ from exact SQLite bindings");
  return object({{"sqlite_resolved_effect", exact}, {"souffle_resolved_effect", effects},
                 {"tantivy", lexical}});
}

Json archive_projection(const fs::path &corpus, const fs::path &work,
                        const Json &fixture, const Json &proof) {
  using namespace v5::binding_admission;
  const auto ref = fixture["admission_fixture"];
  const auto spec_pin = required_text(ref, "sha256");
  const auto spec = pinned_json(corpus / required_text(ref, "path"), spec_pin);
  const auto parent_pin = required_text(spec["catalog"], "sha256");
  const auto active = corpus / "boilerplate/active/SHA256SUMS";
  const auto active_pin = pin(active);
  const auto stages = spec["qualifications"], admitted = proof["admitted"];
  check(proof["schema"].text() == "unllm.archive-listing-trial/1" &&
            spec["schema"].text() == "unllm.archive-listing-cases/1" &&
            proof["fixture_sha256"].text() == spec_pin && proof["parent_sha256"].text() == parent_pin &&
            proof["active_sha256"].text() == active_pin && stages.is_array() && stages.size() == 4 &&
            admitted.is_array() && admitted.size() == stages.size(), "Unbound archive listing evidence");
  const auto catalog = open_package(corpus, spec["catalog"]);
  const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
  const std::string shard_name = "packs/brickcontracts/shard-000.sqlite";
  const auto template_db = catalog.root / shard_name;
  check(pin(template_db) == catalog.pin(shard_name), "Search shard template pin changed");

  auto descriptions = Json::object();
  Rows expected, records;
  fs::path first_db;
  for (std::size_t i = 0; i < stages.size(); ++i) {
    const auto stage_ref = stages.at(i), entry = admitted.at(i);
    const auto stage = open_package(corpus, stage_ref);
    const auto name = required_text(stage_ref, "binding");
    const auto record = qualified_transform(catalog, stage, exact_row(rows, "id", name), parent_pin, active_pin);
    const auto delivery = proof["results"][name]["qualified"];
    check(canonical(entry["record"]) == canonical(record) &&
              entry["stage_sha256"].text() == required_text(stage_ref, "sha256") &&
              delivery["status"].text() == "built" && delivery["steps"].at(0)["provider"].text() == name &&
              delivery["steps"].at(0)["from"].text() == record["key"]["from"].text() &&
              !descriptions.contains(name), "Archive program receipt differs from its exact qualification");
    descriptions.set(name, stage.json("contract.json")["description"]);
    auto row = identity(record);
    row.set("effect", record["effect"]);
    expected.push_back(row);
    records.push_back(record);
    if (i == 0) first_db = stage.root / "bindings.sqlite";
  }
  const auto batch_ref = fixture["additional_admission"];
  if (!batch_ref.null()) {
    check(fixture.contains("qualified_catalog"), "A batch supplement requires a staged catalog");
    const auto path = fs::canonical(corpus / required_text(batch_ref, "path"));
    check(path.parent_path().parent_path() == corpus / "experiments" && path.filename() == "receipt.json",
          "Batch proof is outside the experiment archive");
    const auto batch = pinned_json(path, required_text(batch_ref, "sha256"));
    const auto evidence = batch["evidence"];
    check(batch["schema"].text() == "unllm.qualified-batch-replay/1" &&
              batch["qualification_source"].text() == "detached" &&
              batch["active_sha256"].text() == active_pin && evidence.is_object() &&
              evidence.size() > 0 && evidence.size() <= 12, "Unbound batch qualification evidence");
    for (const auto &[name, record] : evidence.members()) {
      check(record["key"]["binding_id"].text() == name && !descriptions.contains(name),
            "Duplicate or mismatched batch proof identity");
      auto row = identity(record);
      row.set("effect", record["effect"]);
      expected.push_back(row);
      records.push_back(record);
    }
  }
  std::sort(expected.begin(), expected.end(), [](const Json &a, const Json &b) {
    return a["binding_id"].text() < b["binding_id"].text();
  });
  const auto requests = effect_requests(expected);
  const auto queries = fixture["queries"];
  check(requests.size() == records.size() && queries.is_object() && queries.size() >= 4 && queries.size() <= 16,
        "Invalid qualified binding query fixture");

  if (fixture.contains("qualified_catalog")) {
    const auto qualified = fixture["qualified_catalog"];
    auto result = read_qualified_stage(work, open_package(corpus, qualified), expected, records, queries, requests);
    check(pin(active) == active_pin, "Production catalog changed during archive projection");
    result.set("schema", Json::string(batch_ref.null() ? "unllm.archive-catalog-projection/1"
                                                       : "unllm.qualified-batch-projection/1"));
    if (!batch_ref.null()) result.set("additional_admission_sha256", batch_ref["sha256"]);
    result.set("active_sha256", Json::string(active_pin));
    result.set("catalog_sha256", qualified["sha256"]);
    return result;
  }

  const auto joined = work / "bindings.sqlite";
  {
    auto db = writable_copy(first_db, joined);
    for (std::size_t i = 1; i < records.size(); ++i) insert_binding(db.get(), records[i]);
  }
  auto arms = Json::object();
  auto project = [&](const std::string &arm_name, const fs::path &db, const Rows &visible) {
    const auto db_pin = pin(db);
    auto result = project_arm(work / arm_name, template_db, db, db_pin, visible, descriptions, queries, requests);
    auto exact = sqlite_effects(db, db_pin, expected);
    check(exact.size() == visible.size() && canonical(exact) == canonical(result["souffle"]["resolved_effect"]),
          "SQLite and Soufflé return different aliases for the same archive request");
    result.set("sqlite_resolved_effect", exact);
    arms.set(arm_name, result);
  };
  project("all", joined, expected);
  for (const auto &record : records) {
    const auto name = required_text(record["key"], "binding_id");
    const auto arm = "without_" + name;
    const auto reduced = work / (arm + ".sqlite");
    {
      auto db = writable_copy(joined, reduced);
      delete_binding(db.get(), record);
    }
    Rows visible;
    for (const auto &row : expected)
      if (row["binding_id"].text() != name) visible.push_back(row);
    project(arm, reduced, visible);
  }
  const auto &victim = expected.front();
  const auto sibling = std::find_if(expected.begin(), expected.end(), [&](const Json &row) {
    return row["component_id"].text() == victim["component_id"].text() &&
           row["effect"].text() == victim["effect"].text() && row["from"].text() != victim["from"].text();
  });
  check(sibling != expected.end(), "Missing cross-port archive control");
  const ContractSwap swap{required_text(victim, "binding_id"), required_text(*sibling, "contract_sha256")};
  const auto altered = work / "swapped.sqlite";
  {
    auto db = writable_copy(joined, altered);
    auto update = prepare(db.get(), "UPDATE binding SET contract_sha256=? WHERE logical_id=?");
    bind_text(update, 1, swap.digest);
    bind_text(update, 2, required_text(victim, "logical_id"));
    check(sqlite3_step(update.get()) == SQLITE_DONE && sqlite3_changes(db.get()) == 1, "Could not change the exact archive contract digest");
  }
  const auto modified_pin = pin(altered);
  refuse([&] { (void)read_sqlite(altered, modified_pin, expected); },
         "SQLite input differs from the reviewed binding identities");
  const auto wrong_shard = project_swap(work / "swapped", template_db, expected, descriptions, queries, requests, swap,
                                        arms["all"]["lexical_shard_sha256"]);
  check(pin(active) == active_pin, "Production catalog changed during archive projection");
  return binding_admission::object({{"schema", Json::string("unllm.archive-binding-projection/1")},
                                    {"arms", arms}, {"active_sha256", Json::string(active_pin)},
                                    {"effect_rules_sha256", Json::string(pin(fixtures / "binding_effect_projection_rules.dl"))},
                                    {"swapped_binding", Json::string(swap.binding)}, {"borrowed_from", (*sibling)["binding_id"]},
                                    {"swapped_sqlite_sha256", Json::string(modified_pin)},
                                    {"swapped_shard_sha256", Json::string(wrong_shard)},
                                    {"production_activation", Json::boolean(false)}});
}

Json detached_projection(const fs::path &corpus, const fs::path &work, const Json &fixture,
                         const fs::path &prior, const Json &proof) {
  using namespace v5::binding_admission;
  const auto spec = fixture["admission_fixture"];
  const auto spec_pin = required_text(spec, "sha256");
  const auto admission = pinned_json(corpus / required_text(spec, "path"), spec_pin);
  const auto programs = proof["programs"], removals = proof["removals"], transforms = admission["transforms"];
  const auto parent_pin = required_text(admission["catalog"], "sha256");
  const auto active_pin = pin(corpus / "boilerplate/active/SHA256SUMS");
  check(proof["schema"].text() == "unllm.private-transform-admission/1" &&
            proof["fixture_sha256"].text() == spec_pin && proof["parent_sha256"].text() == parent_pin &&
            proof["active_sha256"].text() == active_pin &&
            admission["schema"].text() == "unllm.binding-transform-cases/1" &&
            programs.is_array() && programs.size() == 2 && removals.is_array() && removals.size() == programs.size() &&
            transforms.is_array() && transforms.size() == programs.size(), "Unbound detached transform admission proof");
  const auto catalog = open_package(corpus, admission["catalog"]);
  const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
  const std::string shard_name = "packs/brickcontracts/shard-000.sqlite";
  const auto template_db = catalog.root / shard_name;
  check(pin(template_db) == catalog.pin(shard_name), "Search shard template pin changed");

  auto descriptions = Json::object();
  Rows expected;
  for (std::size_t i = 0; i < programs.size(); ++i) {
    const auto input = transforms.at(i), program = programs.at(i);
    const auto name = required_text(input, "binding");
    const auto stage = open_package(corpus, input["stage"]);
    const auto record = qualified_transform(catalog, stage, exact_row(rows, "id", name), parent_pin, active_pin);
    check(canonical(program["binding"]) == canonical(record) &&
              program["stage_sha256"].text() == required_text(input["stage"], "sha256") &&
              !descriptions.contains(name), "Admission proof differs from the exact detached binding");
    descriptions.set(name, stage.json("contract.json")["description"]);
    auto row = identity(record);
    row.set("effect", record["effect"]);
    expected.push_back(row);
  }
  std::sort(expected.begin(), expected.end(), [](const Json &a, const Json &b) {
    return a["binding_id"].text() < b["binding_id"].text();
  });
  const auto queries = fixture["queries"];
  check(queries.is_object() && queries.size() >= 3 && queries.size() <= 16, "Invalid detached search queries");
  const auto requests = effect_requests(expected);
  auto arms = Json::object();
  arms.set("both", project_arm(work / "both", template_db, prior / "bindings.sqlite",
                                required_text(proof, "projection_sha256"), expected, descriptions, queries, requests));
  for (std::size_t i = 0; i < programs.size(); ++i) {
    const auto control = removals.at(i);
    const auto removed = programs.at(i)["binding"]["key"], retained = programs.at(1 - i)["binding"]["key"];
    check(canonical(removed) == canonical(control["removed"]) && canonical(retained) == canonical(control["surviving"]) &&
              control["target_status"].text() == "no_chain", "Unbound detached removal proof");
    const auto name = required_text(removed, "binding_id");
    Rows remaining;
    for (const auto &row : expected)
      if (row["binding_id"].text() != name) remaining.push_back(row);
    const auto arm = "without_" + name;
    arms.set(arm, project_arm(work / arm, template_db, prior / ("without-" + std::to_string(i) + ".sqlite"),
                               required_text(control, "sqlite_sha256"), remaining, descriptions, queries, requests));
  }
  const ContractSwap swap{required_text(expected.front(), "binding_id"), required_text(expected.back(), "contract_sha256")};
  const auto wrong_shard = project_swap(work / "swapped", template_db, expected, descriptions, queries, requests, swap,
                                        arms["both"]["lexical_shard_sha256"]);
  check(pin(corpus / "boilerplate/active/SHA256SUMS") == active_pin, "Production catalog changed during projection");
  return binding_admission::object({{"schema", Json::string("unllm.detached-binding-projection/1")},
                                    {"active_sha256", Json::string(active_pin)}, {"arms", arms},
                                    {"effect_rules_sha256", Json::string(pin(fixtures / "binding_effect_projection_rules.dl"))},
                                    {"swapped_binding", Json::string(swap.binding)},
                                    {"swapped_shard_sha256", Json::string(wrong_shard)},
                                    {"swap_refused_by_tantivy_consumer", Json::boolean(true)},
                                    {"swap_refused_by_souffle_consumer", Json::boolean(true)},
                                    {"production_activation", Json::boolean(false)}});
}

void save_receipt(const fs::path &work, const Json &result) {
  save(work / "receipt.json", canonical(result) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-binding-projection-trial CORPUS_MOUNT FIXTURE NEW_DIRECTORY");
  const auto corpus = fs::canonical(argv[1]) / "unllm", work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh projection directory on the corpus volume");
  const auto input = read_file(argv[2], 65536);
  const auto fixture = Json::parse(input), tools = fixture["tools"];
  const bool detached_pair = fixture["schema"].text() == "unllm.detached-projection-cases/1";
  const bool archive = fixture["schema"].text() == "unllm.archive-projection-cases/1";
  check((detached_pair || archive || fixture["schema"].text() == "unllm.binding-projection-cases/1") &&
            pin(UNLLM_V5_INDEXER) == required_text(tools, "tantivy_index") &&
            UNLLM_V5_SEARCH_SHA256 == required_text(tools, "tantivy_search") &&
            pin(source / ".deps/bin/souffle") == required_text(tools, "souffle_launcher") &&
            pin(source / ".deps/native/usr/bin/souffle") == required_text(tools, "souffle"), "Projection tools differ from the fixture");
  const auto prior = fs::canonical(corpus / required_text(fixture, "admission_run"));
  check(prior.parent_path() == corpus / "experiments", "Admission receipt is outside the corpus archive");
  const auto proof_pin = required_text(fixture, "admission_receipt_sha256");
  const auto proof = pinned_json(prior / "receipt.json", proof_pin);
  if (detached_pair || archive) {
    auto result = archive ? archive_projection(corpus, work, fixture, proof)
                          : detached_projection(corpus, work, fixture, prior, proof);
    result.set("fixture_sha256", Json::string(sha256(input)));
    result.set("admission_sha256", Json::string(proof_pin));
    result.set("rules_sha256", Json::string(pin(fixtures / "binding_projection_rules.dl")));
    save_receipt(work, result);
    std::cout << (archive ? "Qualified" : "Both detached")
              << " bindings agreed across SQLite, Tantivy and Soufflé\n";
    return 0;
  }
  const bool reversal = proof["schema"].text() == "unllm.private-reversal-admission/1";
  check((reversal || proof["schema"].text() == "unllm.private-binding-admission/1") &&
            proof["projection_sha256"].text() == fixture["inputs"]["both"].text(), "Unbound admission proof");
  const auto admission = Json::parse(read_file(fixtures / (reversal ? "binding_reversal_cases.json" : "binding_admission_cases.json")));
  const char *detached_name = reversal ? "reverse_groups" : "read_lines";
  const char *regular_name = reversal ? "reverse_order" : "sort_lines";
  const auto detached_record = proof[reversal ? "nested" : "reader"], regular_record = proof[reversal ? "flat" : "sorter"];
  const auto catalog = corpus / required_text(admission["catalog"], "path");
  const auto reader_stage = corpus / required_text(admission[reversal ? "nested_stage" : "reader_stage"], "path");
  const auto parent = pinned_json(catalog / "manifest.json", required_text(proof, "parent_sha256")),
             detached = pinned_json(reader_stage / "manifest.json", required_text(proof, reversal ? "nested_stage_sha256" : "reader_stage_sha256"));
  const auto reader = pinned_json(reader_stage / "contract.json", required_text(detached["files"], "contract.json"));
  const auto contracts = pinned_json(catalog / "contracts.json", required_text(parent["files"], "contracts.json"));
  Json sorter;
  for (const auto &contract : contracts.items())
    if (contract["provider_id"].text() == regular_record["key"]["component_id"].text() && contract["capability_id"].text() == regular_name)
      sorter = contract;
  check(record_hash(reader) == detached_record["contract_sha256"].text() &&
            record_hash(sorter) == regular_record["contract_sha256"].text(), "Search text came from a different contract");
  auto descriptions = object({{detached_name, reader["description"]}, {regular_name, sorter["description"]}});
  const std::string shard_name = "packs/brickcontracts/shard-000.sqlite";
  const auto template_db = catalog / shard_name;
  check(pin(template_db) == required_text(parent["files"], shard_name), "Search shard template pin changed");
  auto reader_id = identity(detached_record), sorter_id = identity(regular_record);
  if (reversal) {
    reader_id.set("effect", detached_record["effect"]);
    sorter_id.set("effect", regular_record["effect"]);
    check(reader_id["effect"].text() == "reverse_order" && sorter_id["effect"].text() == "reverse_order",
          "Expected two bindings of the reversal effect");
  }
  const bool with_writer = proof["writer"].is_object();
  Rows expected{reader_id, sorter_id};
  if (with_writer) {
    const auto writer_fixture = read_file(fixtures / "binding_writer_cases.json");
    check(sha256(writer_fixture) == proof["writer_fixture_sha256"].text(), "Writer qualification fixture changed");
    const auto info = Json::parse(writer_fixture)["writer_stage"];
    const auto root = corpus / required_text(info, "path");
    const auto manifest = pinned_json(root / "manifest.json", required_text(proof, "writer_stage_sha256"));
    check(manifest["catalog_sha256"].text() == proof["parent_sha256"].text() &&
              manifest["binding_id"].text() == proof["writer"]["logical_id"].text(),
          "Writer qualification is outside the reviewed generation");
    const auto writer = pinned_json(root / "contract.json", required_text(manifest["files"], "contract.json"));
    check(record_hash(writer) == proof["writer"]["contract_sha256"].text(), "Writer description came from another contract");
    descriptions.set("write_lines", writer["description"]);
    expected.push_back(identity(proof["writer"]));
  }
  const auto queries = fixture["queries"];
  check(queries.is_object() && queries.size() == (with_writer ? 5 : 4), "Wrong frozen search-query set");
  const auto requests = effect_requests(expected);

  const std::vector<std::tuple<std::string, std::string, std::string>> trials = reversal
      ? std::vector<std::tuple<std::string, std::string, std::string>>{
          {"both", "bindings.sqlite", ""}, {"without_flat", "without-flat.sqlite", "reverse_order"},
          {"without_nested", "without-nested.sqlite", "reverse_groups"}}
      : std::vector<std::tuple<std::string, std::string, std::string>>{
      {"both", "bindings.sqlite", ""}, {"without_reader", "without-read_lines.sqlite", "read_lines"},
      {"without_sorter", "without-sort_lines.sqlite", "sort_lines"},
      {"without_writer", "without-write_lines.sqlite", "write_lines"}};
  auto arms = Json::object();
  for (const auto &[name, file, removed] : trials) {
    if (!with_writer && name == "without_writer") continue;
    Rows want;
    for (const auto &row : expected)
      if (row["binding_id"].text() != removed) want.push_back(row);
    const auto db_pin = required_text(fixture["inputs"], name);
    const auto arm = project_arm(work / name, template_db, prior / file, db_pin, want, descriptions, queries, requests);
    check(arm["souffle"]["legacy_false_routes"].size() == want.size() * (want.size() - 1),
          "Same-component join did not expose the expected false port pairings");
    arms.set(name, arm);
  }

  const ContractSwap swap{with_writer ? "write_lines" : detached_name, required_text(sorter_id, "contract_sha256")};
  const auto wrong_shard = project_swap(work / "swapped", template_db, expected, descriptions, queries, requests, swap,
                                        arms["both"]["lexical_shard_sha256"]);
  const auto active_pin = pin(corpus / "boilerplate/active/SHA256SUMS");
  check(active_pin == proof["active_sha256"].text(), "Production catalog differs from the admission baseline");
  auto result = object({{"schema", Json::string("unllm.private-binding-projection/1")},
                              {"fixture_sha256", Json::string(sha256(input))},
                              {"admission_sha256", Json::string(proof_pin)},
                              {"rules_sha256", Json::string(pin(fixtures / "binding_projection_rules.dl"))},
                              {"arms", arms}, {"swap_refused_by_tantivy_consumer", Json::boolean(true)},
                              {"swap_refused_by_souffle_consumer", Json::boolean(true)},
                              {"swapped_shard_sha256", Json::string(wrong_shard)},
                              {"active_sha256", Json::string(active_pin)},
                              {"production_activation", Json::boolean(false)}});
  if (with_writer) result.set("swapped_binding", Json::string(swap.binding));
  if (reversal) {
    result.set("effect_rules_sha256", Json::string(pin(fixtures / "binding_effect_projection_rules.dl")));
    result.set("swapped_binding", Json::string(swap.binding));
  }
  save_receipt(work, result);
  std::cout << (with_writer ? "Three" : "Both") << " bindings round-tripped through SQLite, Tantivy and Soufflé\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

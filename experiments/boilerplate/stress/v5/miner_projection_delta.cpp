#define SQLITE_ENABLE_SESSION 1
#include "miner_recovery_inputs.h"
#include "package_record.h"
#include "projection_readback.h"
#include <chrono>
#include <iostream>
#include <set>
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

void export_facts(sqlite3 *db, const Stage &target, const fs::path &dir) {
  fs::create_directory(dir);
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
    check(rc == SQLITE_DONE && sha256(rows) == target.verify("facts/" + file), "Projection fact mismatch: " + name);
    save(dir / file, rows);
  }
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

struct Arm { Json observations = Json::object(), costs = Json::object(); };
Arm build(const Stage &parent, const Stage &target, const Json &expected, const fs::path &base, bool delta) {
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

  const fs::path source = UNLLM_SOURCE_DIR;
  const auto pack = base / "packs/brickcontracts";
  timed(arm.costs, "tantivy_full", [&] { run({UNLLM_V5_INDEXER, pack, "--threads", "1", "--heap-mb", "32"}); });
  arm.observations.set("tantivy", check_tantivy(pack, hash_file(base / shard), expected["tantivy"]));
  timed(arm.costs, "souffle_full", [&] {
    PinnedDatabase projection(base / "contracts.sqlite", hash_file(base / "contracts.sqlite"));
    export_facts(projection.get(), target, base / "facts");
    fs::create_directory(base / "deduced");
    run({source / ".deps/bin/souffle", "-F", base / "facts", "-D", base / "deduced", target.root / "facts.dl"});
  });
  arm.observations.set("souffle", check_deduced_relations(base / "deduced", expected["logical"]));
  save(base / "observations.json", canonical(arm.observations));
  return arm;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-miner-projection-delta CORPUS_MOUNT INPUTS NEW_DIR");
  const auto corpus = fs::canonical(argv[1]);
  const auto inputs = Json::parse(read_file(argv[2], 65536));
  const auto parent = stage(corpus, inputs["parent"]), target = stage(corpus, inputs["target"]);
  const bool batch = inputs.contains("enriched_providers");
  const auto requested = projection_additions(inputs);
  const auto [added, retained] = verify_additions(parent, target, requested, batch);
  const auto expected = target.document("cross-check.json");
  check(expected["query_library"].text() == UNLLM_V5_RECOVERY_SEARCH_SHA256, "Tantivy reader differs from the reviewed projection");
  const fs::path source = UNLLM_SOURCE_DIR;
  const auto tools = inputs["tools"];
  check(hash_file("/usr/bin/sqldiff") == required_text(tools, "sqldiff") &&
            hash_file(UNLLM_V5_INDEXER) == required_text(tools, "tantivy_index") &&
            expected["tantivy_binary"].text() == tools["tantivy_index"].text() &&
            hash_file(source / ".deps/bin/souffle") == required_text(tools, "souffle_launcher") &&
            hash_file(source / ".deps/native/usr/bin/souffle") == required_text(tools, "souffle"), "Projection tool pin changed");
  for (const auto *file : {"contracts.sqlite", shard}) (void)parent.verify(file);
  (void)target.verify("facts.dl");
  const fs::path work = argv[3];
  check(fs::create_directory(work), "Use a fresh projection comparison directory");
  const bool clean_first = inputs["order"].text() == "clean_first";
  auto first = build(parent, target, expected, work / (clean_first ? "clean" : "incremental"), !clean_first);
  auto second = build(parent, target, expected, work / (clean_first ? "incremental" : "clean"), clean_first);
  check(canonical(first.observations) == canonical(second.observations), "Incremental and clean projections differ");
  auto receipt = Json::object(), costs = Json::object();
  costs.set(clean_first ? "clean" : "incremental", first.costs);
  costs.set(clean_first ? "incremental" : "clean", second.costs);
  receipt.set("schema", Json::string("unllm.miner-projection-delta/1"));
  receipt.set("parent_sha256", Json::string(parent.pin));
  receipt.set("target_sha256", Json::string(target.pin));
  if (batch) {
    receipt.set("providers", added);
  } else {
    const auto &id = *requested.begin();
    receipt.set("provider", Json::string(id));
    receipt.set("capability", added[id]);
  }
  receipt.set("retained_row_providers", Json::number(retained));
  receipt.set("observations", first.observations);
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

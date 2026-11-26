// Controlled retrieval arms for fixed behavioral goals. Natural-language
// phrases affect retrieval only; emitted programs still face the same checks.
#include "package_record.h"
#include "pinned_database.h"
#include "sequence_domain.h"
#include "transfer_support.h"
#include <chrono>
#include <iostream>
#include <set>
#include <sstream>
extern "C" {
void *us_open(const char *);
uint32_t us_schema(const void *);
int us_search2(const void *, const char *, const char *, const uint32_t *,
               const int64_t *, uint32_t, uint32_t, uint32_t *, int64_t *,
               int64_t *, float *);
void us_close(void *);
}
using namespace v5;
namespace {
using Names = std::set<std::string>;
Json array(const Names &names) {
  auto result = Json::array();
  for (const auto &id : names)
    result.push(Json::string(id));
  return result;
}
struct Edge {
  std::string id, from, to;
};
Names reachable(const std::vector<Edge> &edges, std::string seed,
                bool backward) {
  Names ports{seed};
  size_t before;
  do {
    before = ports.size();
    for (const auto &edge : edges)
      if (ports.contains(backward ? edge.to : edge.from))
        ports.insert(backward ? edge.from : edge.to);
  } while (ports.size() != before);
  return ports;
}
Names route_check(const fs::path &dir, const std::vector<Edge> &edges) {
  auto forward = reachable(edges, "in:text/plain", false),
       backward = reachable(edges, "out:text/plain", true);
  Names native;
  std::ostringstream facts;
  for (const auto &e : edges) {
    facts << e.id << '\t' << e.from << '\t' << e.to << '\n';
    if (forward.contains(e.from) && backward.contains(e.to))
      native.insert(e.id);
  }
  save(dir / "Edge.facts", facts.str());
  save(dir / "Source.facts", "in:text/plain\n");
  save(dir / "Sink.facts", "out:text/plain\n");
  const fs::path root = UNLLM_SOURCE_DIR;
  run({root / ".deps/bin/souffle", "-F", dir, "-D", dir,
       root / "experiments/boilerplate/stress/v5/compose_routes.dl"});
  std::istringstream lines(read_file(dir / "OnRoute.csv"));
  Names inferred;
  for (std::string id; std::getline(lines, id);)
    inferred.insert(id);
  check(inferred == native,
        "Backward prerequisite inference differs from native traversal");
  return inferred;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 6 || argc == 7,
        "Usage: v5-compose-retrieval PACKAGE PIN PHRASE LEGACY_PICKER NEW_DIR "
        "[EXCLUDED_BINDING]");
  const fs::path pkg = fs::canonical(argv[1]),
                 bin = fs::canonical("/proc/self/exe").parent_path(),
                 dir = fs::absolute(argv[5]);
  const std::string pin = argv[2], phrase = read_file(argv[3], 4096),
                    excluded = argc == 7 ? argv[6] : "";
  check(fs::create_directory(dir), "Use a fresh retrieval directory");
  const auto manifest = pinned_json(pkg / "manifest.json", pin),
             files = manifest["files"];
  const auto catalog =
      pinned_json(pkg / "bundle/providers/contracts.json",
                  required_text(files, "bundle/providers/contracts.json"));
  const auto cards = pinned_json(pkg / "bundle/catalog.json",
                                 required_text(files, "bundle/catalog.json"));
  const auto qualified =
      Json::parse(run({bin / "v5-contract-lookup", pkg, pin, "strings",
                       "strings", "postconditions", "invariants"}));
  const auto contracts = pinned_json(pkg / "contracts.json",
                                     required_text(files, "contracts.json"));
  Names stateless, eligible;
  for (auto c : contracts.items())
    if (c["claims"]["state_protocol"]["status"].text() == "not-applicable")
      stateless.insert(c["capability_id"].text());
  for (auto row : qualified.items())
    if (row["id"].text() != excluded && sequence_candidate(row) &&
        row["when"].null() && stateless.contains(row["effect"].text()))
      eligible.insert(row["id"].text());
  auto role = Json::object(), roles = Json::array();
  role.set("id", Json::string("goal"));
  role.set("text", Json::string(phrase));
  roles.push(role);
  save(dir / "roles.json", roles.dump());
  auto legacy =
      Json::parse(run({fs::absolute(argv[4]), "bm25-capped",
                       pkg / "bundle/catalog.json", dir / "roles.json"}));
  save(dir / "legacy.json", canonical(legacy));
  Names r0;
  for (auto component : legacy["selected"].items())
    for (auto row : qualified.items())
      if (component.text() == row["brick"].text() &&
          eligible.contains(row["id"].text()))
        r0.insert(row["id"].text());

  const std::string prefix = "packs/brickcontracts/";
  const auto index = pkg / prefix / "tantivy";
  // Tantivy opens a directory. Check its actual files against the stage
  // manifest, including extra segment files, before opening it.
  size_t actual = 0, registered = 0;
  for (const auto &entry : fs::directory_iterator(index)) {
    if (!entry.is_regular_file() ||
        entry.path().filename() == ".tantivy-meta.lock" ||
        entry.path().filename() == ".tantivy-writer.lock")
      continue;
    const auto rel = entry.path().lexically_relative(pkg).string();
    check(sha256(read_file(entry.path())) == required_text(files, rel),
          "Search index file digest mismatch");
    ++actual;
  }
  for (auto [n, v] : files.members())
    if (n.starts_with(prefix + "tantivy/") &&
        !fs::path(n).filename().string().starts_with(".tantivy-"))
      ++registered;
  check(actual && actual == registered, "Search index inventory differs");
  PinnedDatabase db(pkg / prefix / "shard-000.sqlite",
                    required_text(files, prefix + "shard-000.sqlite"));
  std::unique_ptr<void, decltype(&us_close)> search(us_open(index.c_str()),
                                                    us_close);
  check(search && us_schema(search.get()) >= 2,
        "Expected a readable Rust Tantivy index");
  constexpr int k = 3;
  uint32_t shards[k]{};
  int64_t passages[k]{}, documents[k]{};
  float scores[k]{};
  const int count =
      us_search2(search.get(), phrase.c_str(), nullptr, nullptr, nullptr, 0, k,
                 shards, passages, documents, scores);
  check(count >= 0 && count <= k, "Search failed");
  auto hits = Json::array();
  Names r1 = r0;
  for (int i = 0; i < count; ++i) {
    check(!shards[i], "Unknown pack shard");
    auto query = prepare(db.get(), "SELECT title FROM docs WHERE doc_id=?");
    check(sqlite3_bind_int64(query.get(), 1, documents[i]) == SQLITE_OK &&
              sqlite3_step(query.get()) == SQLITE_ROW,
          "Missing search result document");
    std::string title =
        reinterpret_cast<const char *>(sqlite3_column_text(query.get(), 0));
    hits.push(Json::string(title));
    for (auto row : qualified.items())
      if (row["effect"].text() == title && eligible.contains(row["id"].text()))
        r1.insert(row["id"].text());
  }
  std::vector<Edge> edges;
  for (auto row : catalog["providers"].items()) {
    Edge e{required_text(row, "id"), required_text(row, "from"),
           required_text(row, "to")};
    if (e.id == excluded)
      continue;
    const bool wire = row["effect"].null() && !row["args"].size() &&
                      row["when"].null() &&
                      ((e.from == "in:text/plain" && e.to == "strings") ||
                       (e.from == "strings" && e.to == "out:text/plain"));
    if (wire || eligible.contains(e.id))
      edges.push_back(e);
  }
  auto routed = route_check(dir, edges);
  Names r3;
  for (auto &id : eligible)
    if (routed.contains(id))
      r3.insert(id);
  auto receipt = Json::object();
  auto pool = [&](const char *name, const Names &ids) {
    auto v = array(ids);
    receipt.set(name, v);
    save(dir / (std::string(name) + ".json"), canonical(v));
  };
  pool("R0", r0);
  pool("R1", r1);
  pool("R2", eligible);
  pool("R3", r3);
  pool("R3-native", r3);
  receipt.set("route_bindings", array(routed));
  receipt.set("lexical_hits", hits);
  receipt.set("legacy_components", legacy["selected"]);
  receipt.set("package", Json::string(pin));
  receipt.set("phrase_sha256", Json::string(sha256(phrase)));
  const char *threshold = std::getenv("UNLLM_MIN_MATCH");
  receipt.set("lexical_min_match",
              Json::string(threshold ? threshold : "default"));
  receipt.set("R4", Json::string(
                        "No reviewed sequence recipe view in this generation"));
  save(dir / "retrieval.json", canonical(receipt));
  std::cout << canonical(receipt) << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

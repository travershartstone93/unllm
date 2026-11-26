// Lookup never invokes a provider. Evidence for each requested example has
// three states.
#include "pinned_database.h"
#include "sequence_domain.h"
#include <iostream>
#include <map>
using namespace unllm::native;
using namespace v5;
namespace {
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
Stmt prepare(sqlite3 *db, const char *sql) {
  sqlite3_stmt *raw = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &raw, nullptr) != SQLITE_OK)
    throw std::runtime_error(sqlite3_errmsg(db));
  return Stmt(raw, sqlite3_finalize);
}
void bind_text(Stmt &s, int n, const std::string &value) {
  if (sqlite3_bind_text(s.get(), n, value.c_str(), -1, SQLITE_TRANSIENT) !=
      SQLITE_OK)
    throw std::runtime_error("Cannot bind query parameter");
}
Json result(const char *status, const Json &matched = Json::array(),
            const Json &unknown = Json::array(),
            const Json &contradicted = Json::array()) {
  auto r = Json::object();
  r.set("status", Json::string(status));
  r.set("matched", matched);
  r.set("unknown", unknown);
  r.set("contradicted", contradicted);
  return r;
}
Json lookup(sqlite3 *db, const std::string &pin, const Json &request) {
  auto meta = prepare(db, "SELECT package,family FROM meta");
  if (sqlite3_step(meta.get()) != SQLITE_ROW ||
      pin !=
          reinterpret_cast<const char *>(sqlite3_column_text(meta.get(), 0)) ||
      std::string(family) !=
          reinterpret_cast<const char *>(sqlite3_column_text(meta.get(), 1)) ||
      sqlite3_step(meta.get()) != SQLITE_DONE)
    throw std::runtime_error("Projection generation or family mismatch");
  fields_only(request, {"examples"});
  const auto examples = request["examples"];
  if (!examples.is_array() || !examples.size() || examples.size() > 32)
    throw std::runtime_error("Expected 1-32 examples");
  std::map<std::string, std::string> values;
  auto keys = Json::array();
  for (const auto &e : examples.items()) {
    fields_only(e, {"input", "output"});
    if (!in_domain(e["input"]) || !in_domain(e["output"]))
      return result("unsupported_domain");
    auto i = digest(e["input"]), o = digest(e["output"]);
    auto [it, added] = values.emplace(i, o);
    if (!added && it->second != o)
      return result("inconsistent_examples");
    if (added) {
      auto k = Json::array();
      k.push(Json::string(i));
      k.push(Json::string(o));
      keys.push(k);
    }
  }
  auto q = prepare(db, R"SQL(
    WITH q(i,o) AS (SELECT value->>0,value->>1 FROM json_each(?))
    SELECT c.id, COUNT(*) FILTER(WHERE a.output IS NULL) AS missing,
           COUNT(*) FILTER(WHERE a.output<>q.o) AS conflict,c.binding
    FROM candidate c CROSS JOIN q LEFT JOIN observation a ON a.id=c.id AND a.input=q.i
    GROUP BY c.id ORDER BY c.id
  )SQL");
  bind_text(q, 1, keys.dump());
  auto matched = Json::array(), unknown = Json::array(),
       contradicted = Json::array();
  auto population = Json::object();
  int rc;
  while ((rc = sqlite3_step(q.get())) == SQLITE_ROW) {
    auto id = Json::string(
        reinterpret_cast<const char *>(sqlite3_column_text(q.get(), 0)));
    population.set(id.text(), Json::string(reinterpret_cast<const char *>(
                                  sqlite3_column_text(q.get(), 3))));
    if (sqlite3_column_int(q.get(), 2))
      contradicted.push(id);
    else if (sqlite3_column_int(q.get(), 1))
      unknown.push(id);
    else
      matched.push(id);
  }
  if (rc != SQLITE_DONE)
    throw std::runtime_error(sqlite3_errmsg(db));
  const char *status = "no_observed_match";
  if (unknown.size())
    status = "insufficient_evidence";
  else if (matched.size() == 1)
    status = "selected";
  else if (matched.size() > 1)
    status = "ambiguous";
  auto answer = result(status, matched, unknown, contradicted);
  answer.set("population_digest", Json::string(digest(population)));
  return answer;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 5)
    throw std::runtime_error("Usage: v5-sequence-lookup SQLITE SQLITE_SHA256 "
                             "PACKAGE_SHA256 EXAMPLES_JSON");
  PinnedDatabase db(argv[1], argv[2]);
  std::cout << lookup(db.get(), argv[3],
                      Json::parse(read_file(argv[4], 1024 * 1024)))
                   .dump()
            << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

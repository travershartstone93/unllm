#pragma once
#include "pinned_database.h"
#include "transfer_support.h"
#include <algorithm>
#include <sstream>

extern "C" {
void *us_open(const char *);
uint32_t us_schema(const void *);
int32_t us_search2(const void *, const char *, const char *, const uint32_t *, const int64_t *,
                   uint32_t, uint32_t, uint32_t *, int64_t *, int64_t *, float *);
void us_close(void *);
}

namespace v5 {
inline Json check_tantivy(const fs::path &pack, const std::string &shard_sha, const Json &expected) {
  PinnedDatabase docs(pack / "shard-000.sqlite", shard_sha);
  std::unique_ptr<void, decltype(&us_close)> search(us_open((pack / "tantivy").c_str()), us_close);
  check(search && us_schema(search.get()) >= 2, "Cannot read the staged Tantivy projection");
  check(expected.is_object() && expected.size() > 0 && expected.size() <= 32, "Missing pinned lexical queries");
  auto hits = Json::object();
  for (const auto &[query, want] : expected.members()) {
    uint32_t shard = 0;
    int64_t passage = 0, document = 0;
    float score = 0;
    check(us_search2(search.get(), query.c_str(), nullptr, nullptr, nullptr, 0, 1,
                     &shard, &passage, &document, &score) == 1 && shard == 0,
          "Tantivy query did not return a title: " + query);
    auto doc = prepare(docs.get(), "SELECT d.title FROM docs d JOIN passages p USING(doc_id) WHERE d.doc_id=? AND p.pid=?");
    check(sqlite3_bind_int64(doc.get(), 1, document) == SQLITE_OK &&
              sqlite3_bind_int64(doc.get(), 2, passage) == SQLITE_OK && sqlite3_step(doc.get()) == SQLITE_ROW,
          "Missing Tantivy result document: " + query);
    const auto text = reinterpret_cast<const char *>(sqlite3_column_text(doc.get(), 0));
    check(text && want.text() == text && sqlite3_step(doc.get()) == SQLITE_DONE, "Tantivy title mismatch: " + query);
    hits.set(query, want);
  }
  return hits;
}

template <class Names>
Json check_deduced_relations(const fs::path &dir, const Json &expected, const Names &relations) {
  auto actual = Json::object();
  for (const auto &name : relations) {
    const std::string relation(name);
    std::istringstream lines(read_file(dir / (relation + ".csv"), 65536));
    std::vector<std::string> rows;
    for (std::string line; std::getline(lines, line);) rows.push_back(line);
    std::sort(rows.begin(), rows.end());
    auto sorted = Json::array();
    for (const auto &row : rows) sorted.push(Json::string(row));
    check(canonical(sorted) == canonical(expected[relation]), "Deduced catalog relation changed: " + relation);
    actual.set(relation, sorted);
  }
  return actual;
}

inline Json check_deduced_relations(const fs::path &dir, const Json &expected) {
  return check_deduced_relations(dir, expected,
                                std::initializer_list<const char *>{
                                    "Observed", "ObservedEvent", "TestedMethod", "TestedTransform", "MeasuredOutput"});
}
} // namespace v5

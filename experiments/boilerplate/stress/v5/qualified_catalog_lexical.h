#pragma once

#include "binding_qualification.h"
#include "projection_readback.h"
#include <cctype>

namespace v5::qualified_catalog {
using binding_admission::Package;
using binding_admission::object;
inline Json s(const std::string &value) { return Json::string(value); }
inline Json n(std::size_t size) { return Json::number(size); }
inline Json b(bool value) { return Json::boolean(value); }

using Columns = std::vector<std::string>;
using Rows = std::set<Columns>;

inline Rows select(sqlite3 *db, const char *sql, const Columns &arguments = {}) {
  auto stmt = prepare(db, sql);
  for (std::size_t i = 0; i < arguments.size(); ++i)
    check(sqlite3_bind_text(stmt.get(), i + 1, arguments[i].c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK,
          "Cannot bind projection query");
  Rows rows;
  int status{};
  while ((status = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    Columns cells;
    for (int i = 0; i < sqlite3_column_count(stmt.get()); ++i) {
      const auto *value = reinterpret_cast<const char *>(sqlite3_column_text(stmt.get(), i));
      cells.emplace_back(value ? value : "");
    }
    check(rows.insert(std::move(cells)).second, "Duplicate projection query row");
  }
  check(status == SQLITE_DONE, "Projection query failed");
  return rows;
}

inline Json cells_json(const Rows &rows) {
  auto out = Json::array();
  for (const auto &row : rows) {
    auto values = Json::array();
    for (const auto &cell : row) values.push(s(cell));
    out.push(values);
  }
  return out;
}

inline Columns terms(const std::string &query) {
  static const std::set<std::string> stop{"about","and","are","between","for","from","give","have","how",
      "into","its","many","of","that","the","this","through","turn","two","was","what","with"};
  std::set<std::string> seen;
  Columns found;
  for (std::size_t i = 0; i < query.size() && found.size() < 12;) {
    std::string word;
    while (i < query.size() && std::isalnum(static_cast<unsigned char>(query[i])))
      word.push_back(std::tolower(static_cast<unsigned char>(query[i++])));
    if (i < query.size()) ++i;
    if (word.size() >= 3 && !stop.contains(word) && seen.insert(word).second) found.push_back(word);
  }
  return found;
}

class Lexical {
  PinnedDatabase shard;
  std::unique_ptr<void, decltype(&us_close)> search;

  static fs::path copy_pack(const Package &pkg, const fs::path &index) {
    check(fs::create_directory(index), "Tantivy readback requires a fresh directory");
    constexpr std::string_view prefix = "packs/qualified-bindings/tantivy/";
    for (const auto &[name, hash] : pkg.manifest["files"].members()) {
      if (!name.starts_with(prefix)) continue;
      const auto source = pkg.root / name;
      check(fs::is_regular_file(source) && fs::canonical(source) == source, "Redirected Tantivy catalog member");
      const auto target = index / source.filename();
      check(fs::copy_file(source,target) && binding_admission::file_pin(target)==hash.text(),
            "Tantivy payload differs from the sealed index");
    }
    return index;
  }
public:
  explicit Lexical(const Package &pkg, const fs::path &index)
      : shard(pkg.root / "packs/qualified-bindings/shard-000.sqlite", pkg.pin("packs/qualified-bindings/shard-000.sqlite")),
        search(us_open(copy_pack(pkg,index).c_str()), us_close) {
    check(search && us_schema(search.get()) >= 2, "Cannot open ordinary Tantivy binding reader");
  }
  Rows document(const std::string &prefix) const {
    return select(shard.get(), "SELECT title,url,text,role FROM docs JOIN passages USING(doc_id) WHERE url LIKE ?", {prefix + "%"});
  }
  std::vector<Json> hits(const std::string &query) const {
    constexpr auto limit = 64;
    uint32_t shards[limit]{};
    int64_t passages[limit]{}, docs[limit]{};
    float scores[limit]{};
    const auto found = us_search2(search.get(), query.c_str(), "contract", nullptr, nullptr, 0, limit,
                                  shards, passages, docs, scores);
    check(found >= 0 && found <= limit, "Ordinary Tantivy query failed");
    std::vector<Json> out;
    for (int i = 0; i < found; ++i) {
      const auto rows = select(shard.get(), "SELECT title,url,text FROM docs JOIN passages USING(doc_id) WHERE doc_id=? AND pid=?",
                               {std::to_string(docs[i]), std::to_string(passages[i])});
      check(shards[i] == 0 && rows.size() == 1, "Tantivy hit does not join its pinned passage");
      const auto &row = *rows.begin();
      out.push_back(object({{"rank", n(i+1)}, {"title", s(row[0])}, {"url", s(row[1])}, {"claim", s(row[2])}}));
    }
    return out;
  }
  Json query(const std::string &value) const {
    auto direct = Json::array(), expansion = Json::array(), candidates = Json::array();
    for (const auto &hit : hits(value)) direct.push(hit);
    // Rank bounded union by term support, then prefer rarer evidence and stable URI order.
    struct Recall { Json hit; Json terms = Json::array(); int rarity = 0; };
    std::map<std::string, Recall> merged;
    for (const auto &term : terms(value)) {
      const auto found = hits(term);
      expansion.push(object({{"term", s(term)}, {"hits", n(found.size())}}));
      for (const auto &hit : found) {
        auto &candidate = merged[hit["url"].text()];
        candidate.hit = hit;
        candidate.terms.push(s(term));
        candidate.rarity += 64 - static_cast<int>(found.size());
      }
    }
    std::vector<const Recall *> ranked;
    for (const auto &[uri, row] : merged) ranked.push_back(&row);
    std::stable_sort(ranked.begin(), ranked.end(), [](auto *a, auto *b) {
      return std::pair(a->terms.size(), a->rarity) > std::pair(b->terms.size(), b->rarity);
    });
    for (const auto *row : ranked) {
      auto hit = row->hit;
      hit.set("rank", n(candidates.size()+1));
      hit.set("terms", row->terms);
      candidates.push(hit);
    }
    return object({{"direct", direct}, {"term_searches", expansion}, {"bounded_union", candidates},
                   {"limit_per_search", n(64)}, {"semantics_proved", b(false)}});
  }
};

inline std::string prefix(const Json &binding) {
  return "unllm:binding:" + required_text(binding,"logical_id") + "/" + required_text(binding,"binding_sha256") +
         "/" + required_text(binding,"contract_sha256") + "/";
}

} // namespace v5::qualified_catalog

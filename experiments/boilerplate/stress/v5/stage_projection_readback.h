#pragma once

#include "bulk_acceptance.h"
#include <cctype>

namespace v5::bulk_acceptance::stage_projection {
using Columns = std::vector<std::string>;
using Rows = std::set<Columns>;
using PortIndex = std::map<std::pair<std::string,std::string>, Json>;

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
      const auto source = package_file(pkg,name);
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

inline PortIndex semantic_ports(const Package &pkg) {
  const auto interface = pkg.manifest["interfaces"]["semantic_ports"];
  check(interface["version"].text()=="unllm.semantic-ports/1" &&
            interface["contracts"].text()=="semantic-ports.json", "Unsupported semantic-port projection");
  PortIndex index;
  for (const auto &port : pkg.json("semantic-ports.json").items()) {
    auto &group = index[{required_text(port,"provider"),required_text(port,"binding")}];
    if (group.null()) group = Json::array();
    group.push(port);
  }
  return index;
}

inline Json audit_member(const Package &pkg, const Json &entry, const Json &item, sqlite3 *db,
                         const Lexical &lexical, const Json &coverage, const PortIndex &port_index,
                         const std::set<std::string> &facts) {
  const auto identity = item["binding"], key = identity["key"];
  const auto logical = required_text(identity,"logical_id"), component = required_text(key,"component_id");
  const auto binding = required_text(key,"binding_id");
  const auto directory = fs::path(required_text(entry,"manifest")).parent_path();
  const auto contract_file = required_text(entry,"contract");
  const Package proof{pkg.root / directory, pkg.json(required_text(entry,"manifest"))};
  const auto contract = pkg.json(contract_file), standalone = proof.json("standalone.json"), native = item["candidate"];
  const auto descriptor = item["descriptor"];
  auto tests = Json::object(), gaps = Json::array();
  const auto record = [&](const std::string &field, bool ok) {
    tests.set(field, s(ok ? "verified" : "crossed_or_missing"));
    if (!ok) gaps.push(s(field));
  };
  const auto manifest_id = required_text(identity,"contract_sha256"), raw_pin = required_text(identity,"binding_sha256");
  const auto sql_identity = select(db, "SELECT component_id,binding_id,inport,outport,binding_sha256,contract_sha256,qualification FROM binding WHERE logical_id=?", {logical});
  const auto in = required_text(key,"from"), out = required_text(key,"to"), level = required_text(identity,"qualification");
  record("sqlite_exact_binding", sql_identity == Rows{{component,binding,in,out,raw_pin,manifest_id,level}});
  const auto canonical_source = contract["source"];
  const auto sources = proof.json("sources.json")["sources"];
  bool source_join = false;
  for (const auto &source : sources.items()) {
    source_join |= equal(source["sha256"],canonical_source["archive_sha256"]) &&
        equal(source["sha256"],native["source"]["archive"]["sha256"]) &&
        equal(source["signer"],native["source"]["signer"]) && !source["signer"].text().empty();
  }
  auto retained = Json::array();
  for (const auto &[name, hash] : proof.manifest["files"].members()) if (name.starts_with("upstream/"))
    retained.push(object({{"path",s(name)},{"sha256",hash}}));
  const auto forms = contract["facets"]["implementation_form"];
  record("signed_source_projection", source_join && forms.is_array() && forms.size() > 0 && retained.size() > 0 &&
      canonical_source["implementation_sha256"].text() == identity["header_sha256"].text());
  const auto fp = contract["fingerprint"];
  record("fingerprint_witness", equal(fp["observations_sha256"],standalone["behavior_sha256"]) &&
      fp["suite_sha256"].text() == proof.pin("spec.json") && standalone["observations"].size() > 0);
  const auto fact = identity["effect"].text() + "\t" + in + "\t" + out + "\t" + logical + "\t" + raw_pin + "\t" + manifest_id;
  record("deductive_qualified_effect",facts.contains(fact));
  auto claims = Json::object(), observed_names = Json::array();
  Rows expected_properties;
  bool evidence_join = true;
  for (const auto &[name, claim] : contract["claims"].members()) {
    auto evidence = Json::array();
    for (const auto &path : claim["evidence"].items()) {
      const auto name = path.text();
      if (!proof.manifest["files"].contains(name)) { evidence_join = false; continue; }
      evidence.push(object({{"path", s((directory/name).generic_string())}, {"sha256", s(proof.pin(name))}}));
    }
    const auto status = claim["status"].text();
    if (status == "observed") {
      observed_names.push(s(name));
      if (evidence.size() == 0) evidence_join = false;
    }
    claims.set(name,object({{"status",claim["status"]},{"detail",claim["detail"]},{"evidence",evidence}}));
    expected_properties.insert({name,status,claim["detail"].text()});
  }
  for (const auto *field : {"effects","invariants","preconditions","postconditions","state_protocol","specification_question","upstream_usage"})
    if (!claims.contains(field)) claims.set(field,object({{"status",s("absent")}}));
  record("claim_evidence_links",evidence_join);
  record("sqlite_property_status_and_detail", select(db, "SELECT name,status,detail FROM property WHERE provider=?", {component}) == expected_properties);
  const auto compact = contract["property_signature"];
  const auto set_names = [](const Json &names) {
    std::set<std::string> set;
    for (const auto &name : names.items()) set.insert(name.text());
    return set;
  };
  record("compact_property_signature", set_names(compact)==set_names(observed_names));
  const auto scope = native["profile"]["scope"];
  const auto ports = select(db, "SELECT direction,role,role_status,unit,unit_status,cardinality,cardinality_status,contract_hash FROM semantic_port WHERE provider=? AND binding=?",
                            {component,binding});
  record("sqlite_port_contract_links", ports.size() == 2 && std::ranges::all_of(ports,[&](const auto &row){return row[7]==manifest_id;}));
  const auto port_source = port_index.find({component,binding});
  const auto declared_ports = port_source == port_index.end() ? Json{} : port_source->second;
  Rows expected_ports;
  for (const auto &port : declared_ports.items())
    expected_ports.insert({port["direction"].text(),port["role"].text(),port["role_status"].text(),
        port["unit"].text(),port["unit_status"].text(),port["cardinality"].text(),
        port["cardinality_status"].text(),port["contract_hash"].text()});
  record("sqlite_port_statuses",declared_ports.is_array() && expected_ports.size()==declared_ports.size() && ports==expected_ports);
  auto meanings = Json::array();
  for (const auto &row : ports) meanings.push(object({{"direction",s(row[0])},{"role",s(row[1])},{"role_status",s(row[2])},
      {"unit",s(row[3])},{"unit_status",s(row[4])},{"cardinality",s(row[5])},{"cardinality_status",s(row[6])}}));
  const auto iface = contract["interface"];
  const auto signature = descriptor["signature"];
  bool typed_link = !signature.null() && equal(signature,native["standard_program"]["signature"]) &&
      iface["structural_input"].text() == in && iface["structural_output"].text() == out;
  if (signature["schema"].text()=="unllm.relational-sql-signature/1") {
    try {
      typed_link &= equal(Json::parse(iface["semantic_input"].text()),signature["arguments"]) &&
          equal(iface["semantic_output"],signature["result"]["type"]);
    } catch (const std::exception &) { typed_link = false; }
  }
  record("typed_contract_and_ports", typed_link);
  const auto primary = required_text(contract,"primary_family"), capability = required_text(contract,"capability_id");
  const auto categories = select(db,"SELECT view,component_id,binding_id,input,output,binding_sha256,contract_sha256,capability,primary_family FROM binding_category WHERE logical_id=?", {logical});
  Rows want_categories, want_facets;
  for (const auto *view : {"opt-in","compatibility"}) {
    want_categories.insert({view,component,binding,in,out,raw_pin,manifest_id,capability,primary});
    for (const auto &[field,values] : contract["facets"].members())
      for (const auto &value : values.items()) want_facets.insert({view,field,value.text()});
  }
  record("category_identity_and_facets", categories == want_categories &&
      select(db,"SELECT view,name,value FROM binding_facet WHERE logical_id=?", {logical}) == want_facets);
  const auto category_paths = select(db,"SELECT view,category,binding_sha256,contract_sha256 FROM category_membership WHERE logical_id=?", {logical});
  const auto directs = select(db,"SELECT view,category FROM category_direct WHERE logical_id=?", {logical});
  record("category_coverage", !directs.empty() && !category_paths.empty() &&
      set_names(coverage["families"][primary]["staged_capabilities"]).contains(capability));
  const auto doc = lexical.document(prefix(identity));
  record("lexical_exact_identity", doc.size() == 1 && doc.begin()->at(0) == binding && doc.begin()->at(3) == "contract");
  const auto source_text = doc.empty() ? "" : doc.begin()->at(2);
  const auto lexical_claim = contract["claims"]["postconditions"]["detail"].text();
  record("lexical_claim_text", source_text == lexical_claim && !source_text.empty());
  int rank = 0;
  for (const auto &hit : lexical.hits(lexical_claim)) if (hit["url"].text().starts_with(prefix(identity))) rank = hit["rank"].integer();
  return object({{"logical_id",s(logical)},{"job",item["job"]},{"binding",identity},{"family",native["family"]},
      {"contract",s(contract_file)},{"implementation_form",forms},{"source",canonical_source},{"retained_source",retained},
      {"behavior_fingerprint",fp},{"typed_signature",signature},{"scope",scope},{"claims",claims},{"physical_roles",meanings},
      {"semantic_port_source",declared_ports},
      {"library_class_applicability",s("inapplicable_to_row_binding")},{"primary_family",s(primary)},{"direct_categories",cells_json(directs)},
      {"category_membership",cells_json(category_paths)},{"lexical_indexed_text",s(source_text)},
      {"own_claim_query_rank_top64",n(rank)},{"checks",tests},{"gaps",gaps},{"contract_round_trip",b(gaps.size()==0)}});
}
} // namespace v5::bulk_acceptance::stage_projection

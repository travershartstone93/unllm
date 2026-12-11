#pragma once

#include "bulk_acceptance.h"
#include "qualified_catalog_lexical.h"
#include <cctype>

namespace v5::bulk_acceptance::stage_projection {
using qualified_catalog::Columns;
using qualified_catalog::Rows;
using qualified_catalog::Lexical;
using qualified_catalog::cells_json;
using qualified_catalog::prefix;
using qualified_catalog::select;
using PortIndex = std::map<std::pair<std::string,std::string>, Json>;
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

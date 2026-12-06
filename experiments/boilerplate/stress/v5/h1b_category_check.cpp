#include "package_record.h"
#include "pinned_database.h"
#include "contract_compatibility_lookup.h"
#include "qualified_binding_view.h"
#include "transfer_support.h"
#ifdef UNLLM_V5_CATEGORY_SEARCH_SHA256
#include "category_discovery_readback.h"
#include "category_replay_check.h"
#endif
#include <algorithm>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>

namespace {
using namespace v5;
using Members = std::set<Args>;

Json members_json(const Members &members) {
  auto result = Json::array();
  for (const auto &member : members) {
    auto row = Json::array();
    for (const auto &column : member) row.push(Json::string(column));
    result.push(row);
  }
  return result;
}

class Comparison {
  Members actual, duplicates;
  const Members &expected;

public:
  explicit Comparison(const Members &expect) : expected(expect) {}
  void add(Args row) {
    if (!actual.insert(row).second) duplicates.insert(std::move(row));
  }
  size_t distinct_at(size_t column) const {
    std::set<std::string> values;
    for (const auto &row : actual) values.insert(row.at(column));
    return values.size();
  }
  Json result() const {
    Members missing, unexpected;
    std::ranges::set_difference(expected, actual, std::inserter(missing, missing.end()));
    std::ranges::set_difference(actual, expected, std::inserter(unexpected, unexpected.end()));
    auto out = Json::object();
    out.set("expected", Json::number(expected.size()));
    out.set("reported", Json::number(actual.size()));
    out.set("missing", members_json(missing));
    out.set("unexpected", members_json(unexpected));
    out.set("duplicates", members_json(duplicates));
    out.set("matches", Json::boolean(missing.empty() && unexpected.empty() && duplicates.empty()));
    return out;
  }
};

void read_projection(sqlite3 *db, const char *sql, Comparison &comparison) {
  auto statement = prepare(db, sql);
  int rc;
  while ((rc = sqlite3_step(statement.get())) == SQLITE_ROW) {
    Args columns;
    for (int i = 0; i < sqlite3_column_count(statement.get()); ++i) {
      check(sqlite3_column_type(statement.get(), i) == SQLITE_TEXT, "Invalid SQLite category column");
      const auto *s = reinterpret_cast<const char *>(sqlite3_column_text(statement.get(), i));
      columns.emplace_back(s, sqlite3_column_bytes(statement.get(), i));
    }
    comparison.add(std::move(columns));
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(db));
}

bool has_table(sqlite3 *db, const std::string &name) {
  auto q = prepare(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?");
  bind_text(q, 1, name);
  const auto rc = sqlite3_step(q.get());
  check(rc == SQLITE_ROW || rc == SQLITE_DONE, sqlite3_errmsg(db));
  return rc == SQLITE_ROW;
}

struct Candidate {
  fs::path root;
  Json manifest;

  std::string pin(const std::string &member) const { return required_text(manifest["files"], member); }
  Json json(const std::string &member) const {
    const fs::path rel = member;
    check(!rel.empty() && !rel.is_absolute() && rel == rel.lexically_normal() && *rel.begin() != ".." &&
              member.find('\0') == member.npos && fs::canonical(root / rel) == root / rel,
          "Unsafe category input path: " + member);
    return pinned_json(root / rel, pin(member));
  }
};

void add_facets(Members &facets, const Args &key, const Json &contract) {
  const auto &id = key.back();
  const auto values_by_facet = contract["facets"];
  check(values_by_facet.is_object() && values_by_facet.size() > 0, "Missing contract facets: " + id);
  for (const auto &[dimension, values] : values_by_facet.members()) {
    check(!dimension.empty() && values.is_array() && values.size() > 0, "Invalid contract facet: " + id);
    for (const auto &value : values.items()) {
      auto row = key;
      row.insert(row.end(), {dimension, value.text()});
      check(value.is_string() && !value.text().empty() && facets.insert(std::move(row)).second,
            "Duplicate or empty contract facet: " + id);
    }
  }
}

void family_members(const Json &report, Comparison &capabilities, Comparison &classes) {
  const auto families = report["families"];
  check(families.is_object() && families.size() > 0, "Expected the staged family report");
  for (const auto &[family, records] : families.members()) {
    for (const auto *field : {"staged_capabilities", "retained_class_providers"}) {
      const auto values = records[field];
      check(values.is_array(), "Invalid published family list: " + family);
      auto &comparison = std::string_view(field) == "staged_capabilities" ? capabilities : classes;
      for (const auto &value : values.items()) {
        check(value.is_string() && !value.text().empty(), "Invalid family member");
        comparison.add({family, value.text()});
      }
    }
  }
}

std::string compatibility_binding(const std::map<std::string, Json> &raw, const Json &contract) {
  const auto provider = required_text(contract, "provider_id"), capability = required_text(contract, "capability_id");
  const auto face = contract["interface"];
  std::string binding;
  for (const auto &[name, row] : raw) {
    if (row["brick"].text() == provider && row["effect"].text() == capability &&
        row["from"].text() == face["structural_input"].text() && row["to"].text() == face["structural_output"].text()) {
      check(binding.empty(), "Ambiguous compatibility binding: " + provider);
      binding = name;
    }
  }
  check(!binding.empty(), "Compatibility contract has no raw binding: " + provider);
  return binding;
}

bool record_lookup(const Json &raw, const Json &hits, Comparison &comparison) {
  const auto id = required_text(raw, "id");
  check(hits.is_array() && hits.size() <= 1, "Ambiguous category lookup: " + id);
  if (hits.size() == 1) {
    check(canonical(hits.at(0)) == canonical(raw), "Lookup changed the raw binding: " + id);
    comparison.add({id});
  }
  return hits.size() == 1;
}

} // namespace

int main(int argc, char **argv) try {
  check(argc == 4 || argc == 8,
        "Usage: v5-h1b-category-check PACKAGE SHA NEW_DIR [CLEAN SHA INCREMENTAL SHA]");
  const auto root = fs::canonical(argv[1]);
  const std::string pin = argv[2];
  const fs::path work = argv[3];
  const Candidate package{root, pinned_json(root / "manifest.json", pin)};
  check(package.manifest["schema"].text() == "unllm.staged-acquisition/1", "Unknown staged package");
  const auto compat = package.json("contracts.json");
  const auto raw_rows = package.json("bundle/providers/contracts.json")["providers"];
  const auto spec = package.manifest["interfaces"]["qualified_bindings"];
  const auto category = package.manifest["interfaces"]["category_coverage"];
  const bool has_exact = !spec.null();
  const bool has_category = !category.null();
  const auto rows = has_exact ? package.json(required_text(spec, "records"))["records"] : Json::array();
  check(compat.is_array() && raw_rows.is_array() && rows.is_array() &&
            (!has_exact || spec["version"].text() == "unllm.qualified-row-bindings/1"),
        "Unsupported qualified contract views");
  check(!has_category || (has_exact && category["version"].text() == "unllm.qualified-category-coverage/1" &&
            category["coverage"].text() == "coverage.json" && category["database"].text() == "contracts.sqlite" &&
            category["categories"].text() == "binding_category" && category["facets"].text() == "binding_facet"),
        "Unsupported category coverage interface");

  std::map<std::string, Json> raw;
  for (const auto &row : raw_rows.items())
    check(raw.emplace(required_text(row, "id"), row).second, "Duplicate raw identity");
  Members families, legacy_families, classes, compat_categories, compat_facets,
          binding_categories, binding_facets, legacy_bindings, opt_in_bindings;
  std::map<std::string, std::string> capability_families;
  std::map<std::string, size_t> capability_copies, family_binding_counts;
  std::map<std::string, std::string> counted_contracts;
  std::map<std::string, Json> exact_keys;
  auto classify = [&](const std::string &binding, const Json &contract, const std::string &pin) {
    const auto id = required_text(contract, "capability_id");
    const auto family = required_text(contract, "primary_family");
    const auto [entry, added] = capability_families.emplace(id, family);
    check(added || entry->second == family, "Conflicting primary families: " + id);
    families.insert({family, id});
    const auto [seen, first_view] = counted_contracts.emplace(binding, pin);
    check(first_view || seen->second == pin, "Binding contract differs between category views: " + binding);
    if (first_view) {
      ++capability_copies[id];
      ++family_binding_counts[family];
    }
  };
  auto add_binding = [&](const std::string &view, const Json &row, const Json &contract,
                         const std::string &contract_pin) {
    auto key = Json::object();
    key.set("component_id", row["brick"]);
    key.set("binding_id", row["id"]);
    key.set("from", row["from"]);
    key.set("to", row["to"]);
    const auto logical = digest(key);
    check(binding_categories.insert({view, logical, row["brick"].text(), row["id"].text(), row["from"].text(),
             row["to"].text(), digest(row), contract_pin, contract["capability_id"].text(),
             contract["primary_family"].text()}).second, "Repeated category binding: " + logical);
    add_facets(binding_facets, {view, logical}, contract);
  };
  for (const auto &contract : compat.items()) {
    check(contract["qualification"]["level"].text() == "ordinary-emission-tested", "Invalid compatibility level");
    const auto id = compatibility_binding(raw, contract);
    check(legacy_bindings.insert({id}).second, "Duplicate compatibility binding: " + id);
    const auto pin = has_exact ? record_hash(contract) : std::string{};
    classify(id, contract, pin);
    const auto provider = required_text(contract, "provider_id");
    compat_categories.insert({provider, required_text(contract, "capability_id"), required_text(contract, "primary_family")});
    add_facets(compat_facets, {provider}, contract);
    if (has_exact) add_binding("compatibility", raw.at(id), contract, pin);
  }
  legacy_families = families;
  for (const auto &entry : rows.items()) {
    const auto binding = entry["binding"], key = binding["key"];
    const auto id = required_text(key, "binding_id"), logical = required_text(binding, "logical_id");
    const auto contract_path = required_text(entry, "contract");
    const auto contract = package.json(contract_path);
    check(raw.contains(id), "Opt-in contract has no raw binding: " + id);
    const auto row = raw.at(id), face = contract["interface"];
    check(digest(key) == logical && binding["contract_sha256"].text() == package.pin(contract_path) &&
              key["component_id"].text() == row["brick"].text() &&
              key["from"].text() == row["from"].text() && key["to"].text() == row["to"].text() &&
              binding["binding_sha256"].text() == digest(row) && contract["provider_id"].text() == row["brick"].text() &&
              contract["capability_id"].text() == row["effect"].text(id) &&
              face["structural_input"].text() == row["from"].text() && face["structural_output"].text() == row["to"].text() &&
              contract["qualification"]["level"].text() == "ordinary-emission-tested" &&
              opt_in_bindings.insert({id}).second && exact_keys.emplace(logical, key).second,
          "Invalid or duplicate exact category binding: " + id);
    classify(id, contract, package.pin(contract_path));
    add_binding("opt-in", row, contract, package.pin(contract_path));
  }
  const auto library = package.manifest["interfaces"]["library_class"];
  auto class_contracts = Json::array();
  if (!library.null()) {
    class_contracts = package.json(required_text(library, "contracts"));
    check(class_contracts.is_array(), "Invalid class category records");
    for (const auto &contract : class_contracts.items()) {
      const auto id = required_text(contract, "provider_id");
      check(classes.insert({required_text(contract, "primary_family"), id}).second, "Duplicate class identity: " + id);
      add_facets(compat_facets, {id}, contract);
    }
  }

  Comparison family_comparison(families), class_comparison(classes);
  const auto report = package.json("coverage.json");
  family_members(report, family_comparison, class_comparison);
  Members family_totals;
  Comparison retained_capabilities(legacy_families), retained_classes(classes), counts(family_totals);
  if (has_category) {
    family_members(package.json(required_text(category, "compatibility_coverage")), retained_capabilities, retained_classes);
    const auto vocabulary = package.json("vocabulary.json")["primary_families"];
    check(vocabulary.is_object(), "Missing category vocabulary");
    for (const auto &[family, _] : vocabulary.members())
      family_totals.insert({family, std::to_string(family_binding_counts[family])});
    for (const auto &[family, count] : family_binding_counts)
      if (count > 0) check(vocabulary.contains(family), "Unknown primary family: " + family);
    for (const auto &[family, detail] : report["families"].members()) {
      const auto count = detail["qualified_row_bindings"];
      counts.add({family, count.is_integer() ? std::to_string(count.integer()) : "missing"});
    }
    const auto scope = report["exact_binding_scope"];
    const std::map<std::string, size_t> totals{{"distinct_row_capabilities", families.size()},
        {"compatibility_row_bindings", legacy_bindings.size()}, {"opt_in_row_bindings", opt_in_bindings.size()},
        {"library_class_providers", classes.size()}};
    for (const auto &[name, expected] : totals) {
      family_totals.insert({"scope/" + name, std::to_string(expected)});
      const auto n = scope[name];
      counts.add({"scope/" + name, n.is_integer() ? std::to_string(n.integer()) : "missing"});
    }
    check(scope["schema"].text() == category["version"].text(), "Category scope version does not match the interface");
  }

  const auto database_path = root / "contracts.sqlite";
  check(fs::canonical(database_path) == database_path, "Redirected category SQLite input");
  const PinnedDatabase db(database_path, package.pin("contracts.sqlite"));
  Comparison legacy_categories(compat_categories), legacy_facets(compat_facets),
      published_categories(binding_categories), published_facets(binding_facets);
  read_projection(db.get(), "SELECT provider,capability,family FROM provider", legacy_categories);
  read_projection(db.get(), "SELECT provider,name,value FROM facet", legacy_facets);
  const bool exact_facet_table = has_table(db.get(), "binding_facet");
  if (exact_facet_table)
    read_projection(db.get(), "SELECT view,logical_id,name,value FROM binding_facet", published_facets);
  if (has_table(db.get(), "binding_category"))
    read_projection(db.get(), "SELECT view,logical_id,component_id,binding_id,input,output,binding_sha256,contract_sha256,capability,primary_family FROM binding_category",
                    published_categories);

  Members exact_ids;
  for (const auto &[logical, key] : exact_keys)
    exact_ids.insert({logical, key["component_id"].text(), key["binding_id"].text(), key["from"].text(), key["to"].text()});
  Comparison sql_bindings(exact_ids), legacy_lookup(legacy_bindings), exact_lookup(opt_in_bindings);
  if (has_exact)
    read_projection(db.get(), "SELECT logical_id,component_id,binding_id,inport,outport FROM binding", sql_bindings);
  const binding_admission::Package catalog{root, package.manifest};
  std::optional<binding_admission::QualifiedBindingView> qualified;
  if (has_exact) qualified.emplace(catalog);
  size_t excluded = 0, leaks = 0;
  for (const auto &[id, row] : raw) {
    const bool legacy = legacy_bindings.contains({id}), exact = opt_in_bindings.contains({id});
    if (!legacy && !exact) ++excluded;
    const auto input = required_text(row, "from"), output = required_text(row, "to");
    const bool legacy_hit = record_lookup(row, compatibility_lookup(db.get(), raw_rows, input, output, {}, id),
                                          legacy_lookup);
    auto hits = Json::array();
    if (qualified) {
      const auto selected = qualified->select(db.get(), raw_rows, id, input, output, {});
      if (!selected.null()) hits.push(selected["raw"]);
    }
    const bool exact_hit = record_lookup(row, hits, exact_lookup);
    if (!legacy && !exact && (legacy_hit || exact_hit)) ++leaks;
  }
  auto comparisons = Json::object();
  comparisons.set("family_capabilities", family_comparison.result());
  comparisons.set("family_classes", class_comparison.result());
  comparisons.set("compatibility_categories", legacy_categories.result());
  comparisons.set("compatibility_facets", legacy_facets.result());
  comparisons.set("binding_categories", published_categories.result());
  comparisons.set("binding_facets", published_facets.result());
  comparisons.set("binding_keys", sql_bindings.result());
  comparisons.set("compatibility_lookup", legacy_lookup.result());
  comparisons.set("exact_lookup", exact_lookup.result());
  const Members category_expected = has_exact ? Members{{"unllm.qualified-category-coverage/1"}} : Members{};
  Comparison category_interface(category_expected);
  if (has_category) category_interface.add({required_text(category, "version")});
  comparisons.set("category_interface", category_interface.result());
  if (has_category) {
    comparisons.set("retained_family_capabilities", retained_capabilities.result());
    comparisons.set("retained_family_classes", retained_classes.result());
    comparisons.set("family_binding_totals", counts.result());
  }
  auto aliased_capabilities = Json::object();
  for (const auto &[id, count] : capability_copies)
    if (count > 1) aliased_capabilities.set(id, Json::number(count));
  bool passed = leaks == 0;
  for (const auto &[_, comparison] : comparisons.members())
    passed = passed && comparison["matches"].flag();

  check(fs::create_directory(work), "Expected a fresh category verification directory");
  auto discovery = Json::object();
  const auto discovery_spec = package.manifest["interfaces"]["category_discovery"];
  if (!discovery_spec.null()) {
#ifdef UNLLM_V5_CATEGORY_SEARCH_SHA256
    discovery = category_discovery_readback(root, package.manifest, db.get(), binding_categories, binding_facets,
                                            class_contracts, work);
#else
    throw Unsupported("Category discovery readback requires the pinned Tantivy reference library");
#endif
  } else {
    discovery.set("matches", Json::boolean(!has_exact));
    if (has_exact) discovery.set("mismatch", Json::string("Missing lexical and deductive category discovery"));
  }
  passed = passed && discovery["matches"].flag();

  auto witnesses = Json::array();
  const auto missing = comparisons["binding_facets"]["missing"];
  std::map<std::string, size_t> missing_facets;
  for (const auto &row : missing.items())
    if (row.at(0).text() == "opt-in") ++missing_facets[row.at(1).text()];
  for (const auto &[logical, count] : missing_facets) {
    auto detail = exact_keys.at(logical).clone();
    detail.set("logical_id", Json::string(logical));
    detail.set("missing_facets", Json::number(count));
    witnesses.push(detail);
  }
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.h1b-category-readback/1"));
  receipt.set("candidate_sha256", Json::string(pin));
  receipt.set("passed", Json::boolean(passed));
  receipt.set("expected_distinct_row_capabilities", Json::number(capability_families.size()));
  receipt.set("published_distinct_row_capabilities", Json::number(family_comparison.distinct_at(1)));
  receipt.set("multi_binding_capabilities", aliased_capabilities);
  receipt.set("exact_facet_table_present", Json::boolean(exact_facet_table));
  receipt.set("category_interface_present", Json::boolean(has_category));
  receipt.set("bindings_with_missing_facets", witnesses);
  receipt.set("unqualified_raw_bindings", Json::number(excluded));
  receipt.set("unqualified_lookup_hits", Json::number(leaks));
  receipt.set("comparisons", comparisons);
  receipt.set("discovery", discovery);
#ifdef UNLLM_V5_CATEGORY_SEARCH_SHA256
  if (has_category)
    receipt.set("class_category_expectations",
                class_category_expectations(class_contracts, package.json("vocabulary.json")["primary_families"]));
  if (argc == 8) {
    check(!discovery_spec.null(), "Rebuild comparison requires category discovery");
    const auto comparison = category_rebuild_comparison(root, pin, package.manifest, discovery,
                                                        binding_categories, binding_facets, class_contracts,
                                                        work, Args(argv + 4, argv + 8));
    receipt.set("rebuild_comparison", comparison);
    passed = passed && comparison["equivalent"].flag();
    receipt.set("passed", Json::boolean(passed));
  }
#else
  check(argc == 4, "Rebuild comparison requires the pinned Tantivy reference library");
#endif
  save(work / "receipt.json", canonical(receipt) + "\n");
  return passed ? 0 : 3;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}

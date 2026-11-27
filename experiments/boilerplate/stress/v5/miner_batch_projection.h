#pragma once
#include "transfer_support.h"
#include "package_record.h"
#include "pinned_database.h"
#include <set>

namespace v5 {
inline std::set<std::string> projection_values(const Json &values) {
  check(values.is_array(), "Expected projection rows");
  std::set<std::string> result;
  for (const auto &value : values.items())
    check(result.insert(canonical(value)).second, "Duplicate projection row");
  return result;
}

inline Json projection_row(std::initializer_list<Json> cells) {
  auto row = Json::array();
  for (const auto &cell : cells) row.push(cell);
  return row;
}

inline void batch_sql_matches(sqlite3 *db, const char *statement, const Json &expected) {
  auto stmt = prepare(db, statement);
  auto rows = Json::array();
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    auto row = Json::array();
    for (int c = 0; c < sqlite3_column_count(stmt.get()); ++c) {
      const auto type = sqlite3_column_type(stmt.get(), c);
      check(type == SQLITE_TEXT || type == SQLITE_NULL, "Unexpected projected cell type");
      if (type == SQLITE_NULL) {
        row.push(Json{});
      } else {
        const auto *data = reinterpret_cast<const char *>(sqlite3_column_text(stmt.get(), c));
        check(data != nullptr, "Unable to read projected text");
        const std::string_view value(data, sqlite3_column_bytes(stmt.get(), c));
        check(value.find('\0') == std::string_view::npos, "Unexpected NUL in projected text");
        row.push(Json::string(std::string(value)));
      }
    }
    check(rows.size() < 512, "Batch exceeds the SQLite check bound");
    rows.push(row);
  }
  check(rc == SQLITE_DONE && projection_values(rows) == projection_values(expected),
        "Batch SQLite projection mismatch for " + std::string(statement));
}

inline Json verify_batch_bindings(const fs::path &package, const Json &files, const Json &lexical, const Json &logic) {
  const auto load = [&](const std::string &name) { return pinned_json(package / name, required_text(files, name)); };
  PinnedEvidence evidence(package, files);
  const auto contracts = load("contracts.json"), classes = load("class-contracts.json"), ports = load("semantic-ports.json");
  const auto available = load("bundle/providers/contracts.json")["providers"], library = load("bundle/providers/library.json");
  check(contracts.is_array() && classes.is_array() && contracts.size() > 0 && classes.size() > 0 &&
            contracts.size() + classes.size() <= 32 && ports.size() == 2 * contracts.size(), "Invalid admitted batch inventory");
  PinnedDatabase db(package / "contracts.sqlite", required_text(files, "contracts.sqlite"));
  auto provider_rows = Json::array(), port_rows = Json::array(), semantic_rows = Json::array(), class_rows = Json::array();
  auto methods = Json::array(), value_types = Json::array(), tested_transforms = Json::array(), tested_methods = Json::array();
  auto titles = Json::array(), report = Json::array();
  std::set<std::string> seen;
  using S = Json;
  auto verify_evidence = [&](const Json &qualification) {
    (void)evidence.check_reference(required_text(qualification, "independent"));
    const auto ref = required_text(qualification, "integration");
    (void)evidence.check_reference(ref);
    auto data = load(ref.substr(0, ref.find('#')));
    if (ref.find('#') != ref.npos) return data[ref.substr(ref.find('#') + 1)];
    return data;
  };
  auto verify_header = [&](const Json &source, const Json &relative) {
    const fs::path path = required_text(source, "header");
    check((path.parent_path() == "headers" || path.parent_path() == "providers") && path.filename() == relative.text() &&
              source["implementation_sha256"].text() == required_text(files, "bundle/" + path.string()),
          "Unbound runtime header: " + path.string());
  };
  for (const auto &entry : contracts.items()) {
    const auto id = required_text(entry, "provider_id"), cap = required_text(entry, "capability_id");
    check(seen.insert(id).second, "Duplicate admitted provider");
    const auto face = entry["interface"], qualification = entry["qualification"];
    const auto hash = S::string(record_hash(entry));
    const auto from = required_text(face, "structural_input"), to = required_text(face, "structural_output");
    check(qualification["level"].text() == "ordinary-emission-tested" && verify_evidence(qualification)["staged"]["result"].text() == "passed",
          "Missing passing ordinary qualification: " + cap);
    std::string binding;
    std::set<std::string> directions;
    for (const auto &fact : ports.items()) {
      if (fact["provider"].text() != id) continue;
      const auto name = required_text(fact, "binding"), direction = required_text(fact, "direction");
      if (binding.empty()) binding = name;
      check(binding == name && (direction == "input" || direction == "output") && directions.insert(direction).second &&
                fact["contract_hash"].text() == hash.text(), "Inconsistent semantic port identity: " + cap);
      auto row = S::array();
      for (const auto *field : {"provider", "binding", "direction", "role", "role_status", "unit", "unit_status",
                                "cardinality", "cardinality_status", "contract_hash"}) {
        check(fact.contains(field), "Incomplete semantic port projection: " + cap);
        row.push(fact[field]);
      }
      semantic_rows.push(row);
    }
    check(directions.size() == 2, "Incomplete binding directions: " + cap);
    std::size_t matching = 0;
    for (const auto &candidate : available.items()) {
      if (candidate["id"].text() != binding || candidate["brick"].text() != id) continue;
      ++matching;
      check(candidate["effect"].text() == cap && candidate["from"].text() == from && candidate["to"].text() == to &&
                candidate["call"].text() == face["callable"].text(), "Wrong executable binding: " + cap);
      verify_header(entry["source"], candidate["header"]);
      auto parameters = S::array();
      for (const auto &[name, type] : face["parameters"].members()) parameters.push(S::string(name));
      check(projection_values(parameters) == projection_values(candidate["args"]), "Binding parameter mismatch: " + cap);
    }
    check(matching == 1, "Missing or ambiguous archived binding: " + cap);
    provider_rows.push(projection_row({entry["capability_id"], entry["provider_id"], hash, entry["primary_family"], qualification["level"]}));
    port_rows.push(projection_row({entry["provider_id"], face["structural_input"], face["structural_output"], face["semantic_input"], face["semantic_output"]}));
    titles.push(S::string(cap));
    tested_transforms.push(S::string(cap + '\t' + from + '\t' + to));
    auto saved = S::object();
    saved.set("provider", S::string(id));
    saved.set("capability", S::string(cap));
    saved.set("binding", S::string(binding));
    saved.set("contract_sha256", hash);
    saved.set("kind", S::string("row"));
    report.push(saved);
  }
  for (const auto &entry : classes.items()) {
    const auto id = required_text(entry, "provider_id");
    check(seen.insert(id).second, "Duplicate admitted class");
    const auto face = entry["interface"], qualification = entry["qualification"], integration = verify_evidence(qualification);
    check(qualification["level"].text() == "ordinary-header-tested", "Missing passing header qualification: " + id);
    const auto hash = S::string(record_hash(entry));
    std::size_t matching = 0;
    for (const auto &candidate : library["classes"].items()) {
      if (candidate["brick"].text() != id) continue;
      ++matching;
      for (const auto *field : {"type", "header", "methods"})
        check(canonical(candidate[field]) == canonical(face[field]), "Mismatched executable class: " + id);
      verify_header(entry["source"], candidate["header"]);
    }
    check(matching == 1, "Missing or ambiguous archived class: " + id);
    class_rows.push(projection_row({entry["provider_id"], face["type"], face["header"], qualification["level"], hash}));
    for (const auto &[op, method] : face["methods"].members()) {
      methods.push(projection_row({S::string(id), S::string(op), method["member"], method["parameter"], method["result"]}));
      for (const auto &[value, cpp] : face["value_types"].members())
        tested_methods.push(S::string(id + '\t' + op + '\t' + value));
    }
    for (const auto &[value, cpp] : face["value_types"].members()) {
      check(cpp.text() == library["value_types"][value].text() && integration[value]["staged"]["executions"].integer() > 0,
            "Unqualified class value type: " + id);
      value_types.push(projection_row({S::string(id), S::string(value), cpp}));
    }
    titles.push(S::string(id));
    auto saved = S::object();
    saved.set("provider", S::string(id));
    saved.set("capability", S::string(id));
    saved.set("contract_sha256", hash);
    saved.set("kind", S::string("class"));
    report.push(saved);
  }
  batch_sql_matches(db.get(), "SELECT * FROM provider", provider_rows);
  batch_sql_matches(db.get(), "SELECT * FROM port", port_rows);
  batch_sql_matches(db.get(), "SELECT * FROM semantic_port", semantic_rows);
  batch_sql_matches(db.get(), "SELECT * FROM class_binding", class_rows);
  batch_sql_matches(db.get(), "SELECT * FROM class_method", methods);
  batch_sql_matches(db.get(), "SELECT * FROM class_value_type", value_types);
  check(projection_values(logic["TestedTransform"]) == projection_values(tested_transforms) &&
            projection_values(logic["TestedMethod"]) == projection_values(tested_methods), "Deductive qualification is incomplete");
  constexpr auto shard = "packs/brickcontracts/shard-000.sqlite";
  PinnedDatabase docs(package / shard, required_text(files, shard));
  auto doc_rows = S::array(), hits = S::array();
  for (const auto &title : titles.items()) doc_rows.push(projection_row({title}));
  for (const auto &[phrase, title] : lexical.members()) hits.push(title);
  batch_sql_matches(docs.get(), "SELECT title FROM docs", doc_rows);
  check(projection_values(titles) == projection_values(hits), "Lexical probes did not address every admitted entry");
  return report;
}
} // namespace v5

#include "sequence_evidence.h"
#include <set>
#include <sstream>

namespace v5 {
SequenceEvidence::SequenceEvidence(std::string mode, std::string goal_hash,
                                   Json scope)
    : arm(std::move(mode)), goal(std::move(goal_hash)),
      context(std::move(scope)) {
  check(arm == "reference" || arm == "fingerprint" || arm == "property" ||
            arm == "ledger" || arm == "combined",
        "Unknown evidence arm");
}

std::optional<Json> SequenceEvidence::evaluate(const std::string &binding,
                                               const Json &inputs,
                                               const Json &expected,
                                               bool terminal,
                                               const Evaluate &run) {
  if (arm == "reference") {
    ++probes;
    cases += inputs.size();
    return run(inputs, false);
  }
  const bool fp = arm == "fingerprint" || arm == "combined";
  const bool prop = arm == "property" || arm == "combined";
  const bool ledger = arm == "ledger" || arm == "combined";
  std::vector<Key> keys;
  for (const auto &input : inputs.items())
    keys.emplace_back(binding, input.dump());
  if (terminal) {
    for (size_t i = 0; i < expected.size(); ++i) {
      auto e = expected.at(i);
      if (ledger &&
          reproduced.contains({goal, binding, keys[i].second, e.dump()})) {
        ++negative_rejections;
        return {};
      }
      auto it = observations.find(keys[i]);
      if (prop && it != observations.end() && it->second.size() != e.size()) {
        ++length_rejections;
        return {};
      }
    }
  }
  auto missing = Json::array(), values = Json::array();
  std::set<Key> pending;
  for (size_t i = 0; i < keys.size(); ++i) {
    if (fp &&
        (observations.contains(keys[i]) || !pending.insert(keys[i]).second)) {
      ++exact_hits;
      continue;
    }
    missing.push(inputs.at(i));
  }
  if (missing.size()) {
    ++probes;
    cases += missing.size();
    values = run(missing, false);
    check(values.is_array() && values.size() == missing.size(),
          "Invalid observation batch");
    if (fp || prop) {
      for (size_t i = 0; i < missing.size(); ++i) {
        Key k{binding, missing.at(i).dump()};
        auto [pos, inserted] = observations.emplace(k, values.at(i));
        check(inserted || pos->second.dump() == values.at(i).dump(),
              "Conflicting observations for a stateless binding");
      }
    }
  }
  auto result = Json::array();
  if (fp) {
    for (const auto &k : keys)
      result.push(observations.at(k));
  } else
    result = values;
  if (ledger && terminal) {
    for (size_t i = 0; i < expected.size(); ++i) {
      auto e = expected.at(i), actual = result.at(i);
      if (e.dump() == actual.dump())
        continue;
      auto one = Json::array();
      one.push(inputs.at(i));
      ++confirmations;
      ++probes;
      ++cases;
      auto again = run(one, true);
      check(again.is_array() && again.size() == 1 &&
                again.at(0).dump() == actual.dump(),
            "Counterexample did not reproduce; evidence cannot be published");
      reproduced.emplace(Failure{goal, binding, keys[i].second, e.dump()},
                         Witness{actual, again.at(0)});
      break;
    }
  }
  return result;
}

Json SequenceEvidence::metrics() const {
  auto m = Json::object();
  m.set("arm", Json::string(arm));
  m.set("prior", Json::string(prior_status));
  m.set("provider_cases", Json::number(cases));
  m.set("probe_batches", Json::number(probes));
  m.set("confirmation_cases", Json::number(confirmations));
  m.set("exact_hits", Json::number(exact_hits));
  m.set("property_rejections", Json::number(length_rejections));
  m.set("ledger_rejections", Json::number(negative_rejections));
  m.set("context_sha256", Json::string(digest(context)));
  return m;
}

void SequenceEvidence::import_snapshot(const fs::path &file,
                                       const std::string &hash,
                                       const fs::path &dir) {
  // Copy and check the same bytes that SQLite will read. Each run has a fresh
  // directory.
  auto bytes = read_file(file, 64 * 1024 * 1024);
  check(sha256(bytes) == hash, "Evidence snapshot digest mismatch");
  const auto copy = dir / "prior.sqlite";
  save(copy, bytes);
  auto query = [&](const char *sql) {
    return Json::parse(
        run({"sqlite3", "-batch", "-bail", "-readonly", "-json", copy,
             std::string("PRAGMA trusted_schema=OFF; ") + sql}));
  };
  const auto meta = query("SELECT scope FROM metadata");
  check(meta.size() == 1, "Invalid evidence metadata");
  if (meta.at(0)["scope"].text() != canonical(context)) {
    prior_status = "context_miss";
    return;
  }
  auto rows = [&](const char *table, const char *columns) {
    // json_group_array returns an empty array even for an empty relation.
    auto sql = std::string("SELECT json_group_array(json_array(") + columns +
               ")) AS payload FROM " + table;
    return Json::parse(query(sql.c_str()).at(0)["payload"].text());
  };
  if (arm == "fingerprint" || arm == "property" || arm == "combined")
    for (const auto &r : rows("observation", "binding,input,output").items()) {
      auto x = Json::parse(r.at(1).text()), y = Json::parse(r.at(2).text());
      check(in_domain(x) && in_domain(y), "Invalid prior observation domain");
      observations.emplace(Key{r.at(0).text(), x.dump()}, y);
    }
  if (arm == "ledger" || arm == "combined")
    for (const auto &r :
         rows("counterexample", "goal,binding,input,expected,actual,confirmed")
             .items()) {
      if (r.at(0).text() != goal)
        continue;
      auto x = Json::parse(r.at(2).text()), e = Json::parse(r.at(3).text()),
           y = Json::parse(r.at(4).text());
      check(in_domain(x) && in_domain(e) && in_domain(y) &&
                e.dump() != y.dump() && y.dump() == r.at(5).text(),
            "Invalid reproduced counterexample");
      reproduced.emplace(Failure{goal, r.at(1).text(), x.dump(), e.dump()},
                         Witness{y, Json::parse(r.at(5).text())});
    }
  prior_status = "scope_match";
}

std::string SequenceEvidence::publish(const fs::path &dir) const {
  auto doc = Json::object(), obs = Json::array(), neg = Json::array();
  doc.set("scope", Json::string(canonical(context)));
  for (const auto &[k, y] : observations) {
    auto r = Json::array();
    for (const auto &s : {k.first, k.second, y.dump()})
      r.push(Json::string(s));
    obs.push(r);
  }
  for (const auto &[k, y] : reproduced) {
    const auto &[g, b, x, e] = k;
    auto r = Json::array();
    for (const auto &s : {g, b, x, e, y.observed.dump(), y.confirmed.dump()})
      r.push(Json::string(s));
    neg.push(r);
  }
  doc.set("observations", obs);
  doc.set("counterexamples", neg);
  save(dir / "evidence-records.json", canonical(doc));
  run({"sqlite3", "-batch", "-bail", "partial.sqlite", R"SQL(
BEGIN;
CREATE TABLE metadata(scope TEXT NOT NULL);
CREATE TABLE observation(binding TEXT,input TEXT,output TEXT NOT NULL,PRIMARY KEY(binding,input)) WITHOUT ROWID;
CREATE TABLE counterexample(goal TEXT,binding TEXT,input TEXT,expected TEXT,actual TEXT NOT NULL,confirmed TEXT NOT NULL,PRIMARY KEY(goal,binding,input,expected),CHECK(actual=confirmed AND actual<>expected)) WITHOUT ROWID;
CREATE TEMP TABLE raw AS SELECT CAST(readfile('evidence-records.json') AS TEXT) AS doc;
INSERT INTO metadata SELECT doc->>'scope' FROM raw;
INSERT INTO observation SELECT value->>0,value->>1,value->>2 FROM raw,json_each(doc,'$.observations');
INSERT INTO counterexample SELECT value->>0,value->>1,value->>2,value->>3,value->>4,value->>5 FROM raw,json_each(doc,'$.counterexamples');
COMMIT;
)SQL"},
      dir);
  const auto partial = dir / "partial.sqlite";
  const auto hash = sha256(read_file(partial, 64 * 1024 * 1024));
  fs::rename(partial, dir / "evidence.sqlite");
  return hash;
}

Json sequence_context(const fs::path &probe, const std::string &catalog,
                      const Json &manifest, const Json &bindings,
                      const Json &witnesses) {
  auto c = Json::object();
  c.set("schema", Json::string("unllm.sequence-evidence/1"));
  c.set("catalog", Json::string(catalog));
  c.set("contract_sha256", manifest["files"]["contracts.json"]);
  c.set("bindings_sha256", Json::string(digest(bindings)));
  c.set("witnesses_sha256", Json::string(digest(witnesses)));
  c.set("family", Json::string(family));
  c.set("probe_sha256", Json::string(sha256(read_file(probe))));
  c.set("rules_sha256",
        Json::string(sha256(read_file("/proc/self/exe", 128 * 1024 * 1024))));
  c.set("platform", Json::string(run({"uname", "-srm"})));
  c.set("compiler", Json::string(run({"c++", "--version"})));
  // ldd includes load addresses. Pin only the actual dynamic library files.
  std::istringstream linked(run({"ldd", probe}));
  std::string token;
  auto libs = Json::object();
  while (linked >> token)
    if (token.starts_with('/')) {
      auto path = fs::canonical(token);
      libs.set(path.string(),
               Json::string(sha256(read_file(path, 128 * 1024 * 1024))));
    }
  check(libs.size() > 0, "No probe library identity");
  c.set("libraries", libs);
  return c;
}
} // namespace v5

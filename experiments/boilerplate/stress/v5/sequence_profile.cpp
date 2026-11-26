// Offline H1 observation collection. This experiment is restricted to reviewed
// staged code.
#include "sequence_domain.h"
#include "transfer_support.h"
#include <iostream>
using namespace v5;
namespace {
constexpr char original_bundle[] =
    "d88d72aadba97c0ed0acd2775d6a1def3a7343abad945774ee8a9ff9620a7340";
constexpr char reviewed_xxhash_bundle[] =
    "436db92629463daee559de2cbbc1c81519e12306d5bf01cc6d2883f3140e779c";
void project(const fs::path &dir) {
  // A failed run leaves its evidence directory, but never a finished
  // projection.
  run({"sqlite3", "-batch", "-bail", "partial.sqlite", R"SQL(
    BEGIN;
    CREATE TABLE meta(package TEXT NOT NULL, family TEXT NOT NULL, context TEXT NOT NULL);
    CREATE TABLE candidate(id TEXT PRIMARY KEY, binding TEXT NOT NULL) WITHOUT ROWID;
    CREATE TABLE observation(id TEXT REFERENCES candidate, input TEXT, output TEXT NOT NULL,
                             PRIMARY KEY(id,input)) WITHOUT ROWID;
    CREATE TEMP TABLE raw AS SELECT CAST(readfile('observations.json') AS TEXT) AS doc;
    INSERT INTO meta SELECT doc->>'package', doc->>'family', doc->>'context_hash' FROM raw;
    INSERT INTO candidate SELECT p.value->>'id',p.value->>'binding' FROM raw,json_each(doc,'$.candidates') p;
    INSERT INTO observation SELECT p.value->>'id',o.value->>'input_hash',o.value->>'output_hash'
       FROM raw,json_each(doc,'$.candidates') p,json_each(p.value,'$.observations') o;
    COMMIT;
  )SQL"},
      dir);
  fs::rename(dir / "partial.sqlite", dir / "observations.sqlite");
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 5,
        "Usage: v5-sequence-profile REVIEWED_PACKAGE PIN PROBES NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), bundle = pkg / "bundle";
  verify_bundle(pkg, argv[2]);
  const auto implementation = sha256(read_file(bundle / "SHA256SUMS"));
  check(implementation == original_bundle ||
            implementation == reviewed_xxhash_bundle,
        "Unreviewed implementation bundle");
  const auto probes = Json::parse(read_file(argv[3]));
  const auto inputs = probes["inputs"];
  check(probes["family"].text() == family && inputs.is_array() &&
            inputs.size() && inputs.size() <= 32,
        "Unsupported probe family or budget");
  for (const auto &input : inputs.items())
    check(in_domain(input), "Invalid probe input");
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             dir = fs::absolute(argv[4]);
  check(fs::create_directory(dir), "Use a fresh profile directory");
  auto context = Json::object();
  context.set("probe_digest", Json::string(digest(probes)));
  context.set("compiler", Json::string(run({"c++", "--version"})));
  context.set("platform", Json::string(run({"uname", "-srm"})));
  context.set("libraries", Json::string(run({"pkg-config", "--modversion",
                                             "Qt6Core", "json-c", "pugixml"})));
  for (auto exe :
       {"v5-sequence-profile", "brick-provider-plan", "unllm_logic_worker"})
    context.set(exe,
                Json::string(sha256(read_file(bin / exe, 128 * 1024 * 1024))));
  auto ledger = Json::object(), candidates = Json::array();
  ledger.set("package", Json::string(argv[2]));
  ledger.set("family", Json::string(family));
  ledger.set("context_hash", Json::string(digest(context)));
  ledger.set("context", context);
  auto catalog = Json::parse(read_file(bundle / "providers/contracts.json"));
  for (const auto &row : catalog["providers"].items()) {
    if (!sequence_candidate(row))
      continue;
    auto id = required_text(row, "id");
    const auto provider = dir / id;
    check(fs::create_directory(provider), "Duplicate candidate");
    auto selected = Json::array();
    selected.push(row);
    const auto plan = emit(bundle, bin, provider, "text/plain", "text/plain",
                           required_text(row, "effect"), Json::object(),
                           selected)["providers"]
                          .at(0);
    check(plan["status"].text() == "complete",
          "Cannot profile incomplete candidate " + id);
    compile(bundle, provider, plan);
    auto record = Json::object(), observations = Json::array();
    record.set("id", Json::string(id));
    record.set("binding", Json::string(digest(row)));
    record.set("binary", Json::string(sha256(read_file(provider / "program"))));
    for (const auto &input : inputs.items()) {
      auto probe = provider / std::to_string(observations.size());
      check(fs::create_directory(probe), "Duplicate probe");
      auto sample = [&](const std::string &name) {
        check(fs::create_directory(probe / name), "Duplicate observation");
        return decode(
            execute(provider / "program", probe / name, encode(input)));
      };
      auto output = sample("first");
      check(canonical(output) == canonical(sample("repeat")),
            "Conflicting repeated observation for " + id);
      auto obs = Json::object();
      obs.set("input", input);
      obs.set("output", output);
      obs.set("input_hash", Json::string(digest(input)));
      obs.set("output_hash", Json::string(digest(output)));
      observations.push(obs);
    }
    record.set("observations", observations);
    candidates.push(record);
  }
  check(candidates.size() > 0 && candidates.size() <= 16,
        "Pilot candidate budget exceeded or empty");
  ledger.set("candidates", candidates);
  save(dir / "observations.json", canonical(ledger));
  project(dir);
  std::cout << sha256(read_file(dir / "observations.sqlite")) << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

// Development protocol: the builder only receives the public typed task.
// This process owns expected outputs and checks refusal routes independently.
#include "transfer_support.h"
#include <iostream>
using namespace v5;
namespace {
Json read_json(const fs::path &file) { return Json::parse(read_file(file)); }
class Trial {
  fs::path builder, root;

public:
  Json results = Json::object();
  Trial(fs::path path, fs::path out)
      : builder(std::move(path)), root(std::move(out)) {}
  Json run_case(const std::string &name, const fs::path &pkg,
                const std::string &pin, const Json &task, int code,
                const std::string &route = {}, const std::string &kind = {}) {
    auto dir = root / name;
    check(fs::create_directory(dir), "Use a fresh case directory");
    save(dir / "task.json", canonical(task));
    auto result =
        Process({builder, "build", pkg, pin, dir / "task.json", dir / "build"})
            .finish(after_ms(60000));
    save(dir / "stderr.log", result.err);
    check(result.exit_code == code &&
              fs::exists(dir / "build/program") == (code == 0),
          name + " unexpected materialization or exit: " + result.err);
    const auto gap = dir / "build/gap.json";
    check(fs::exists(gap) == !route.empty(),
          name + " unexpected receipt disposition");
    if (route.empty()) {
      results.set(name, Json::string(code == 0 ? "built" : "no export"));
      return {};
    }
    const auto r = read_json(gap);
    check(r["schema"].text() == "unllm.capability-gap/1" &&
              r["catalog_sha256"].text() == pin &&
              r["diagnosis"]["route"].text() == route &&
              r["diagnosis"]["kind"].text() == kind &&
              r["mining_authorized"].is_boolean() &&
              !r["mining_authorized"].flag(),
          name + " misrouted");
    auto public_task = task.clone();
    public_task.erase("admission");
    check(canonical(r["typed_task"]) == canonical(public_task),
          name + " task changed on export");
    auto identity = Json::object();
    for (auto field : {"goal_id", "obligation_ids", "typed_task"})
      identity.set(field, r[field]);
    check(r["gap_id"].text() == digest(identity),
          name + " invalid gap identity");
    results.set(name, Json::string(route + "/" + kind));
    return r;
  }
};

Json package_copy(const fs::path &source, const fs::path &copy) {
  fs::create_directory(copy);
  for (auto name : {"contracts.sqlite", "contracts.json",
                    "semantic-vocabulary.json", "semantic-ports.json"})
    fs::copy_file(source / name, copy / name);
  fs::copy(source / "evidence", copy / "evidence", fs::copy_options::recursive);
  fs::create_directory_symlink(source / "bundle", copy / "bundle");
  return read_json(source / "manifest.json");
}
void repin(Json &manifest, const fs::path &copy, const std::string &file) {
  manifest["files"].set(file, Json::string(sha256(read_file(copy / file))));
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 8, "Usage: v5-feedback-verify OLD_PACKAGE PIN PACKAGE PIN "
                   "FIXTURE ADMITTED_TASK NEW_DIRECTORY");
  const auto old = fs::canonical(argv[1]), pkg = fs::canonical(argv[3]),
             dir = fs::absolute(argv[7]);
  check(fs::create_directory(dir), "Use a fresh output directory");
  const std::string old_pin = argv[2], pin = argv[4];
  auto task = read_json(argv[6]), fixture = read_json(argv[5]);
  Trial t(fs::canonical("/proc/self/exe").parent_path() / "v5-semantic-build",
          dir);
  const auto original = t.run_case("old-view", old, old_pin, task, 2,
                                   "qualification", "view_unavailable");
  t.run_case("successor", pkg, pin, task, 0);
  check(!original["diagnosis"]["complete_within_scope"].flag(),
        "Missing view recorded a complete search");
  auto closure = Json::object(), witness = Json::array();
  const auto program = dir / "successor/build/program";
  for (const auto &probe : fixture["fixtures"].items()) {
    const auto path = dir / ("transfer-" + std::to_string(witness.size()));
    fs::create_directory(path);
    auto actual = Json::parse(execute(program, path, probe["file"].text()));
    check(canonical(actual) == canonical(probe["expected"].at(0)),
          "Closure failed on " + probe["name"].text());
    witness.push(actual);
  }
  closure.set("gap_id", original["gap_id"]);
  closure.set("previous_catalog", Json::string(old_pin));
  closure.set("proposed_catalog", Json::string(pin));
  closure.set("program_sha256", Json::string(sha256(read_file(program))));
  closure.set("observed", witness);
  closure.set("typed_task_sha256",
              Json::string(digest(original["typed_task"])));
  auto q = task.clone();
  q.set("input",
        Json::parse(R"({"port":"integers","cardinality":"sequence"})"));
  q.set("input_type", Json::string("application/json"));
  q.set("output", fixture["goals"].at(1)["output"]);
  q["admission"].set("goal_id", Json::string("dev.integer-sequence-count"));
  auto miss = t.run_case("direct-miss", pkg, pin, q, 2, "catalog_review",
                         "no_qualified_provider");
  check(miss["diagnosis"]["complete_within_scope"].flag() &&
            !miss["diagnosis"]["candidates"].size(),
        "Unexpected direct-binding search evidence");
  auto q2 = q.clone();
  q2["admission"].set("obligation_ids", Json::parse(R"(["R2","R1"])"));
  auto ordered = t.run_case("two-obligations", pkg, pin, q2, 2,
                            "catalog_review", "no_qualified_provider");
  q2["admission"].set("obligation_ids", Json::parse(R"(["R1","R2"])"));
  auto reversed = t.run_case("obligations-reordered", pkg, pin, q2, 2,
                             "catalog_review", "no_qualified_provider");
  check(ordered["gap_id"].text() == reversed["gap_id"].text() &&
            ordered["gap_id"].text() != miss["gap_id"].text(),
        "Obligation identity unstable");
  q.erase("admission");
  t.run_case("unadmitted", pkg, pin, q, 2);
  q = task.clone();
  q["output"].set("role", Json::string("record_character_length"));
  t.run_case("unsupported", pkg, pin, q, 2, "intake", "unsupported_semantics");
  q = task.clone();
  q["output"].erase("role");
  t.run_case("implicit-role", pkg, pin, q, 2, "intake", "clarify");
  q = task.clone();
  q.set("input_type", Json::string("application/x-unavailable-reader"));
  auto plan = t.run_case("missing-wire", pkg, pin, q, 1, "construction",
                         "planning_failed");
  check(plan["diagnosis"]["candidates"].size() == 2,
        "Lost direct-provider trace");
  q = task.clone();
  q.set("expected", Json::array());
  t.run_case("private-field", pkg, pin, q, 1);
  q = task.clone();
  q["admission"].set("obligation_ids", Json::parse(R"(["R1","R1"])"));
  t.run_case("duplicate-obligation", pkg, pin, q, 1);
  // Each control changes a private copy. The qualified package is never edited.
  for (std::string fault :
       {"evidence-bytes", "absent-fragment", "missing-rival", "wrong-hash",
        "unknown-role", "wrong-sql-unit"}) {
    auto copy = dir / ("package-" + fault);
    auto m = package_copy(pkg, copy);
    if (fault == "evidence-bytes")
      save(copy / "evidence/measure-source.json", "{}");
    else if (fault == "missing-rival" || fault == "wrong-hash" ||
             fault == "wrong-sql-unit") {
      std::string sql = fault == "missing-rival"
                            ? "DELETE FROM provider WHERE provider='x20'"
                        : fault == "wrong-hash"
                            ? "UPDATE semantic_port SET contract_hash='wrong' "
                              "WHERE provider='x19'"
                            : "UPDATE semantic_port SET unit='unitless' WHERE "
                              "provider='x19' AND direction='output'";
      run({"sqlite3", copy / "contracts.sqlite", sql});
      repin(m, copy, "contracts.sqlite");
    } else {
      auto facts = read_json(copy / "semantic-ports.json");
      for (auto fact : facts.items())
        if (fact["provider"].text() == "x19" &&
            fact["direction"].text() == "output") {
          if (fault == "absent-fragment")
            fact.set("evidence",
                     Json::parse(R"(["evidence/standalone.json#absent"])"));
          else {
            fact.set("role", {});
            fact.set("role_status", Json::string("unknown"));
            run({"sqlite3", copy / "contracts.sqlite",
                 "UPDATE semantic_port SET role=NULL,role_status='unknown' "
                 "WHERE provider='x19' AND direction='output'"});
            repin(m, copy, "contracts.sqlite");
          }
        }
      save(copy / "semantic-ports.json", canonical(facts));
      repin(m, copy, "semantic-ports.json");
    }
    save(copy / "manifest.json", canonical(m));
    if (fault == "unknown-role") {
      auto incomplete = t.run_case(fault, copy, digest(m), task, 2,
                                   "qualification", "missing_evidence");
      check(incomplete["gap_id"].text() == original["gap_id"].text(),
            "Catalog changed the gap identity");
    } else
      t.run_case(fault, copy, digest(m), task, 1);
  }
  auto summary = Json::object();
  summary.set("cases", t.results);
  summary.set("qualification_closure", closure);
  save(dir / "summary.json", canonical(summary));
  fs::remove(program);
  std::cout << t.results.size() << " feedback cases; " << witness.size()
            << " closure checks passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

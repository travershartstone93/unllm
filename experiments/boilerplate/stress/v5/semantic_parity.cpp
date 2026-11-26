// Independently replay public queries from a scored SQLite transfer against
// the miner's original Soufflé projection. No provider hint enters the queries.
#include "package_record.h"
#include "transfer_support.h"
#include <iostream>
#include <set>
#include <sstream>
using namespace v5;
namespace {
std::string symbol(const Json &v) {
  auto s = v.text();
  check(!s.empty() && s.find_first_of("\n\r\t") == std::string::npos,
        "Invalid TSV symbol");
  return s;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 5,
        "Usage: v5-semantic-parity PACKAGE PIN MEASUREMENT_RUN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), source = fs::canonical(argv[3]),
             dir = fs::absolute(argv[4]);
  const fs::path repo = UNLLM_SOURCE_DIR;
  auto manifest = pinned_json(pkg / "manifest.json", argv[2]);
  auto summary = Json::parse(read_file(source / "summary.json"));
  check(summary["arm"].text() == "projected" &&
            summary["package"].text() == argv[2],
        "Wrong transfer arm or generation");
  check(fs::create_directory(dir), "Use a fresh parity directory");
  for (std::string name : {"Provider", "Port", "SemanticPort"}) {
    auto f = name + ".facts";
    auto bytes = read_file(pkg / "facts" / f);
    check(sha256(bytes) == required_text(manifest["files"], "facts/" + f),
          "Stale Soufflé fact file");
    save(dir / f, bytes);
  }
  std::ostringstream queries, needs;
  std::set<std::string> expected;
  const auto programs = summary["programs"].size(),
             n = programs + summary["controls"].size();
  check(n > 0 && n <= 1024, "Unexpected query count");
  for (size_t i = 0; i < n; ++i) {
    auto path = source / std::to_string(i);
    auto task = Json::parse(read_file(path / "task.json"));
    auto decision = Json::parse(read_file(
        path / (i < programs ? "build/decision.json" : "decision.json")));
    check(decision["task_sha256"].text() == digest(task) &&
              decision["package"].text() == argv[2],
          "Mismatched SQL decision");
    queries << i << '\t' << symbol(task["input"]["port"]) << '\t'
            << symbol(task["output"]["port"]) << '\n';
    for (std::string d : {"input", "output"}) {
      auto spec = task[d];
      for (std::string f : {"role", "unit", "cardinality"})
        if (spec.contains(f))
          needs << i << '\t' << d << '\t' << f << "\tobserved\t"
                << symbol(spec[f]) << '\n';
      if (spec.contains("unit_status"))
        needs << i << '\t' << d << "\tunit\t" << symbol(spec["unit_status"])
              << "\t__absent\n";
    }
    for (auto p : decision["eligible"].items())
      expected.insert(std::to_string(i) + "\t" + required_text(p, "id"));
  }
  save(dir / "Query.facts", queries.str());
  save(dir / "Need.facts", needs.str());
  run({repo / ".deps/bin/souffle", "-F", dir, "-D", dir,
       repo / "experiments/boilerplate/stress/v5/semantic_ports.dl"});
  std::istringstream rows(read_file(dir / "Eligible.csv"));
  std::set<std::string> got;
  for (std::string row; std::getline(rows, row);)
    got.insert(row);
  check(got == expected,
        "Soufflé eligible sets differ from the reviewed SQLite transfer");
  auto result = Json::object();
  result.set("package", Json::string(argv[2]));
  result.set("queries", Json::number(n));
  result.set("matches", Json::number(got.size()));
  result.set("transfer_sha256",
             Json::string(sha256(read_file(source / "summary.json"))));
  save(dir / "summary.json", canonical(result));
  std::cout << n << " candidate sets agreed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

// Fixed typed H1 controls through the production provider planner and native
// compiler.
#include "transfer_support.h"
#include <iostream>
using namespace v5;
namespace {
struct Probe {
  std::string input, output, in_port, out_port, goal, data, want;
  Json params;
};
void exercise(const Probe &p, const fs::path &pkg, const std::string &pin,
              const fs::path &out, const fs::path &bin) {
  const auto bundle = pkg / "bundle";
  for (bool negative : {false, true}) {
    auto dir = out / (p.goal + (negative ? "-unknown" : "-observed"));
    check(fs::create_directory(dir), "Use a fresh run directory");
    auto candidates = Json::parse(
        run({bin / "v5-contract-lookup", pkg, pin, p.in_port, p.out_port,
             "invariants", negative ? "concurrency" : "postconditions"}));
    size_t matching = 0;
    for (const auto &row : candidates.items())
      if (row["effect"].text() == p.goal)
        ++matching;
    check(matching == (negative ? 0u : 1u),
          "Unexpected qualification for requested effect " + p.goal);
    save(dir / "candidates.json", candidates.dump());
    auto planned =
        emit(bundle, bin, dir, p.input, p.output, p.goal, p.params, candidates);
    auto plans = planned["providers"];
    bool complete =
        plans.size() == 1 && plans.at(0)["status"].text() == "complete";
    check(complete != negative, "Unexpected planner decision");
    if (negative)
      continue;
    const auto &plan = plans.at(0);
    compile(bundle, dir, plan);
    const auto actual = execute(dir / "program", dir, p.data);
    check(p.output == "application/json"
              ? canonical(Json::parse(actual)) == canonical(Json::parse(p.want))
              : actual == p.want,
          "Transfer output differs");
    std::cout << p.goal << " passed; binary "
              << sha256(read_file(dir / "program")) << '\n';
  }
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-contract-transfer PACKAGE PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]),
             bin = fs::canonical("/proc/self/exe").parent_path(),
             out = fs::absolute(argv[3]);
  check(fs::create_directory(out), "Use a fresh output directory");
  verify_bundle(pkg, argv[2]);
  exercise({"text/plain", "text/plain", "strings", "strings",
            "reverse_record_bytes", "abb\nbat\nbat\n", "bba\ntab\ntab\n",
            Json::object()},
           pkg, argv[2], out, bin);
  exercise({"text/tab-separated-values", "application/json", "rows", "integers",
            "number_option_prefix",
            "ignored\tINF\nA\t+8\nB\t.0\nC\t--\nD\t3kg\n", "[1,0,1,0,1]",
            Json::parse(R"({"column_1":1})")},
           pkg, argv[2], out, bin);
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

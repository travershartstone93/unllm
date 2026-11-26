#include "transfer_support.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
using namespace v5;
namespace {
using Names = std::set<std::string>;
Names names(const Json &values) {
  Names result;
  for (const auto &v : values.items())
    result.insert(v.text());
  return result;
}
struct Entry {
  std::string output;
  Names needs;
};
using Graph = std::map<std::string, Entry>;
// Exhaustively enumerate legal firing orders on the small reference graph.
void enumerate(const Graph &graph, Names available, Names used,
               Names &possible) {
  for (const auto &[id, p] : graph) {
    if (used.contains(id) || !std::includes(available.begin(), available.end(),
                                            p.needs.begin(), p.needs.end()))
      continue;
    possible.insert(id);
    auto next = available, fired = used;
    next.insert(p.output);
    fired.insert(id);
    enumerate(graph, next, fired, possible);
  }
}
} // namespace
int main(int argc, char **argv) try {
  check(
      argc == 5,
      "Usage: v5-prerequisite-verify PACKAGE PACKAGE_PIN CASES NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), dir = fs::absolute(argv[4]),
             repo = fs::path(UNLLM_SOURCE_DIR);
  verify_bundle(pkg, argv[2]);
  check(fs::create_directory(dir), "Use a fresh prerequisite directory");
  const auto fixture = Json::parse(read_file(argv[3]));
  const auto allowed = names(fixture["providers"]);
  check(!allowed.empty() && allowed.size() <= 8,
        "Reference search is bounded to eight providers");
  auto catalog =
      Json::parse(read_file(pkg / "bundle/providers/contracts.json"));
  Graph graph;
  std::ostringstream providers, needs;
  for (const auto &row : catalog["providers"].items()) {
    auto id = required_text(row, "id");
    if (!allowed.contains(id))
      continue;
    check(row["when"].null(), "Conditional provider outside this projection");
    std::vector<std::string> slots{required_text(row, "from")};
    const auto effect = row["effect"].text();
    const auto types = catalog["outcomes"][effect]["parameters"];
    for (const auto &arg : row["args"].items()) {
      const auto name = arg.text();
      slots.push_back(effect + "/" + name + "/" + required_text(types, name));
    }
    const auto output = required_text(row, "to");
    graph.emplace(id, Entry{output, Names(slots.begin(), slots.end())});
    providers << id << '\t' << output << '\t' << slots.size() << '\n';
    for (size_t i = 0; i < slots.size(); ++i)
      needs << id << '\t' << i << '\t' << i + 1 << '\t' << slots[i] << '\n';
  }
  check(graph.size() == allowed.size(), "Provider missing from pinned package");
  const auto rules =
      repo / "experiments/boilerplate/stress/v5/prerequisites.dl";
  auto observations = Json::object();
  for (const auto &item : fixture["cases"].items()) {
    auto label = item.at(0).text();
    const auto work = dir / std::to_string(observations.size());
    check(fs::create_directory(work), "Duplicate control");
    const auto seeds = names(item.at(1)), expected = names(item.at(2));
    save(work / "Provider.facts", providers.str());
    save(work / "Need.facts", needs.str());
    std::ostringstream s;
    for (const auto &seed : seeds)
      s << seed << '\n';
    save(work / "Seed.facts", s.str());
    run({repo / ".deps/bin/souffle", "-F", work, "-D", work, rules});
    Names actual, exhaustive;
    std::istringstream result(read_file(work / "Enabled.csv"));
    for (std::string id; std::getline(result, id);)
      actual.insert(id);
    enumerate(graph, seeds, {}, exhaustive);
    check(actual == expected && actual == exhaustive,
          "Prerequisite mismatch on " + label);
    auto enabled = Json::array();
    for (const auto &id : actual)
      enabled.push(Json::string(id));
    observations.set(label, enabled);
  }
  auto receipt = Json::object();
  receipt.set("package", Json::string(argv[2]));
  receipt.set("cases", observations);
  receipt.set("fixture", Json::string(digest(fixture)));
  receipt.set("rules", Json::string(sha256(read_file(rules))));
  save(dir / "summary.json", canonical(receipt));
  std::cout << observations.size()
            << " controls agreed with expected sets and exhaustive native "
               "search over "
            << graph.size() << " providers\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

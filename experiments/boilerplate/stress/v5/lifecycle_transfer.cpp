// A separate development trace for the per-invocation keyed latch binding.
#include "sequence_domain.h"
#include "transfer_support.h"
#include <iostream>
#include <set>
using namespace v5;
int main(int argc, char **argv) try {
  check(argc == 6, "Usage: v5-lifecycle-transfer PACKAGE PIN FIXTURE "
                   "NEW_DIRECTORY reference|projected");
  const auto pkg = fs::canonical(argv[1]), bundle = pkg / "bundle",
             bin = fs::canonical("/proc/self/exe").parent_path();
  const auto dir = fs::absolute(argv[4]);
  const std::string mode = argv[5];
  check(mode == "projected" || mode == "reference", "Unknown arm");
  verify_bundle(pkg, argv[2]);
  check(fs::create_directory(dir), "Use a fresh directory");
  auto pool = mode == "projected"
                  ? Json::parse(run({bin / "v5-contract-lookup", pkg, argv[2],
                                     "rows", "strings", "postconditions",
                                     "invariants", "state_protocol"}))
                  : Json::parse(read_file(
                        bundle / "providers/contracts.json"))["providers"];
  auto candidates = Json::array();
  for (const auto &row : pool.items()) {
    if (row["brick"].text() == "k42" &&
        row["effect"].text() == "threshold_entries" &&
        row["from"].text() == "rows" && row["to"].text() == "strings" &&
        row["when"]["emit"].text() == "key")
      candidates.push(row);
  }
  save(dir / "candidates.json", canonical(candidates));
  if (!candidates.size()) {
    std::cout << "No qualified key-output latch in this view\n";
    return 2;
  }
  check(candidates.size() == 1, "Ambiguous lifecycle binding");
  const auto fixture = Json::parse(read_file(argv[3]));
  auto plan =
      emit(bundle, bin, dir, "text/tab-separated-values", "text/plain",
           "threshold_entries", fixture["parameters"], candidates)["providers"]
          .at(0);
  check(plan["status"].text() == "complete", "Incomplete lifecycle plan");
  compile(bundle, dir, plan, R"CPP(#include "component.hpp"
#include <string>
int main(int argc,char **argv) {
  if(argc!=3) return 2;
  try {
    component_0(argv[1],argv[2]);
    component_0(argv[1],(std::string(argv[2])+".repeat").c_str());
  } catch(...) {return 1;}
}
)CPP");
  std::string data;
  std::set<size_t> firings;
  for (const auto &index : fixture["emit_at_event_indices"].items())
    firings.insert(index.integer());
  auto events = fixture["events"], expected = Json::array(),
       trace = Json::array();
  for (size_t i = 0; i <= events.size(); ++i) {
    if (i) {
      const auto event = events.at(i - 1);
      data += std::to_string(event.at(0).integer()) + "\tignored\t" +
              event.at(1).text() + "\n";
      if (firings.contains(i - 1))
        expected.push(event.at(1));
    }
    const auto probe = dir / std::to_string(i);
    fs::create_directory(probe);
    const auto actual = decode(execute(dir / "program", probe, data));
    const auto repeat = decode(read_file(probe / "output/actual.repeat"));
    check(canonical(actual) == canonical(expected) &&
              canonical(repeat) == canonical(expected),
          "Lifecycle trace differs after " + std::to_string(i) + " events");
    auto observation = Json::object();
    observation.set("first", actual);
    observation.set("repeat", repeat);
    trace.push(observation);
  }
  check(canonical(expected) == canonical(fixture["expected_emissions"]) &&
            canonical(expected) == canonical(fixture["repeat_in_same_process"]),
        "Inconsistent oracle");
  auto receipt = Json::object();
  receipt.set("arm", Json::string(mode));
  receipt.set("package", Json::string(argv[2]));
  receipt.set("fixture", Json::string(digest(fixture)));
  receipt.set("prefixes", trace);
  receipt.set("program", Json::string(sha256(read_file(dir / "program"))));
  save(dir / "summary.json", canonical(receipt));
  std::cout << trace.size() << " prefixes passed twice per process\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

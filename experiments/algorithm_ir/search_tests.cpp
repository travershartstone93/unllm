#include "search.h"
#include <iostream>
using namespace unllm::algorithm;
int main() {
  try {
    auto contract = Json::parse(
        R"({"input":"ints","output":"ints","examples":[{"input":[],"output":[]},{"input":["2","3","-8"],"output":["2","5","-3"]}]})");
    auto r = synthesize(contract);
    if (r["status"].text() != "candidate" || !r["counterexamples"].size())
      throw std::runtime_error("Construction failed");
    if (interpret(decode(r["ir"]), {Sequence{9, -2, 3}}) !=
        Value(Sequence{9, 7, 10}))
      throw std::runtime_error("Constructed scan failed on new input");
    auto before = r["ir"].clone();
    contract["examples"].push(Json::parse(R"({"input":[],"output":["0"]})"));
    if (synthesize(contract, before)["status"].text() != "inconsistent")
      throw std::runtime_error("Contradiction accepted");
    const auto fragment_goal = Json::parse(
        R"({"input":"ints","output":"ints","examples":[{"input":[],"output":[]},{"input":["2","-3","4"],"output":["4","13","29"]},{"input":["3"],"output":["9"]}]})");
    const FragmentSource squares = [](const Json &) {
      return std::vector{Json::parse(
          R"(["mul",["var","element"],["var","element"]])")};
    };
    const auto now = std::chrono::steady_clock::now();
    for (const auto &stopped : {
             synthesize_fragments_bounded(fragment_goal, 0, now + std::chrono::seconds(5), squares),
             synthesize_fragments_bounded(fragment_goal, 32, now, squares)}) {
      if (stopped["status"].text() != "exhausted" || stopped.contains("ir") ||
          stopped["candidates"].integer() != 0)
        throw std::runtime_error("Fragment search ignored a shared cap");
    }
    const auto fragment_result =
        synthesize_fragments_bounded(fragment_goal, 32, now + std::chrono::seconds(5), squares);
    if (fragment_result["status"].text() != "candidate" ||
        fragment_result["method"].text() != "fragment_search")
      throw std::runtime_error("Bounded fragment search did not admit the recurrence");
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}

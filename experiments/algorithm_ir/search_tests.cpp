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
    const auto recurrence_goal = Json::parse(
        R"({"input":"ints","output":"ints","examples":[{"input":[],"output":[]},{"input":["2","-3","4"],"output":["4","-24","-192"]},{"input":["3"],"output":["6"]},{"input":["1","1","1"],"output":["2","4","8"]}]})");
    const auto doubled = Json::parse(
        R"(["add",["var","element"],["var","element"]])");
    const auto stopped_recurrence = synthesize_recurrence_bounded(
        recurrence_goal, 0, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        doubled);
    if (stopped_recurrence["status"].text() != "exhausted" ||
        stopped_recurrence.contains("ir"))
      throw std::runtime_error("Recurrence search ignored the visit cap");
    const auto recurrence = synthesize_recurrence_bounded(
        recurrence_goal, 100, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        doubled);
    if (recurrence["status"].text() != "candidate" ||
        recurrence["method"].text() != "recurrence_search" ||
        recurrence["recurrence"]["operation"].text() != "mul" ||
        recurrence["recurrence"]["initial"].integer() != 1 ||
        interpret(decode(recurrence["ir"]), {Sequence{-3, 0, 2}}) !=
            Value(Sequence{-6, 0, 0}))
      throw std::runtime_error("Typed recurrence search selected an incorrect fold");
    const std::vector<Json> ordered_terms{
        Json::parse(R"(["var","element"])"), doubled};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    const auto shared_cap = synthesize_recurrences_bounded(
        recurrence_goal, 100, deadline, ordered_terms, 1);
    if (shared_cap["status"].text() != "exhausted" || shared_cap.contains("ir") ||
        shared_cap["example_checks"].integer() != 1)
      throw std::runtime_error("Ordered recurrence search exceeded its shared example cap");
    const auto ordered = synthesize_recurrences_bounded(
        recurrence_goal, 100, deadline, ordered_terms, 1000);
    if (ordered["status"].text() != "candidate" ||
        ordered["ir_sha256"].text() != recurrence["ir_sha256"].text() ||
        ordered["candidates"].integer() <= recurrence["candidates"].integer())
      throw std::runtime_error("Ordered recurrence search skipped the first term or lost the second");
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}

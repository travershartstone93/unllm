#include "../transfer_support.h"
#include "search.h"

#include <iostream>
#include <map>

namespace {
using namespace v5;
namespace alg = unllm::algorithm;

const fs::path fixtures = fs::path(UNLLM_SOURCE_DIR) /
                          "experiments/boilerplate/stress/v5/missing_logic";

struct Budget {
  std::size_t visits;
  std::size_t examples;
  Deadline deadline;
  std::size_t used_visits = 0, used_examples = 0;

  Json search(const Json &contract, const alg::FragmentSource &propose = {}) {
    auto result =
        propose
            ? alg::synthesize_fragments_bounded(contract, visits - used_visits,
                                                deadline, propose,
                                                examples - used_examples)
            : alg::synthesize_bounded(contract, visits - used_visits, deadline,
                                      examples - used_examples);
    if (result.contains("candidates")) {
      used_visits += result["candidates"].integer();
      used_examples += result["example_checks"].integer();
    }
    check(used_visits <= visits && used_examples <= examples,
          "Search exceeded its arm budget");
    return result;
  }
};

// Transfer only arithmetic over the current input from failed map candidates.
bool element_term(const Json &term) {
  if (!term.is_array())
    return false;
  if (term.size() == 2)
    return term.at(0).text() == "int" ||
           (term.at(0).text() == "var" && term.at(1).text() == "element");
  if (term.size() != 3)
    return false;
  const auto op = term.at(0).text();
  return (op == "add" || op == "sub" || op == "mul") &&
         element_term(term.at(1)) && element_term(term.at(2));
}

Json map_term(const Json &ir) {
  const auto functions = ir["functions"];
  if (functions.size() != 1)
    return {};
  const auto fn = functions.at(0);
  const auto body = fn["body"];
  if (body.size() != 1)
    return {};
  const auto loop = body.at(0);
  if (loop.size() != 4 || loop.at(0).text() != "each" ||
      loop.at(1).text() != "element" ||
      canonical(loop.at(2)) != R"(["var","values"])" || loop.at(3).size() != 1)
    return {};
  const auto update = loop.at(3).at(0);
  if (update.size() != 3 || update.at(0).text() != "set" ||
      update.at(1).text() != "out" ||
      canonical(fn["return"]) != R"(["var","out"])")
    return {};
  const auto append = update.at(2);
  if (append.size() != 3 || append.at(0).text() != "append" ||
      canonical(append.at(1)) != R"(["var","out"])" ||
      !element_term(append.at(2)))
    return {};
  return append.at(2);
}

std::vector<Json> trace_terms(const Json &trace) {
  std::map<std::string, Json> unique;
  for (const auto &record : trace["counterexamples"].items()) {
    const auto term = map_term(record["rejected_ir"]);
    if (!term.null())
      unique.emplace(canonical(term), term);
  }
  std::vector<Json> terms;
  for (const auto &[key, term] : unique)
    terms.push_back(term);
  return terms;
}

Json singleton_contract(const Json &contract) {
  auto rows = Json::array();
  for (const auto &row : contract["examples"].items())
    if (row["input"].size() <= 1)
      rows.push(row);
  auto subset = contract.clone();
  subset.set("examples", rows);
  return subset;
}

alg::Program checked_candidate(const Json &answer) {
  check(answer["status"].text() == "candidate",
        "No admitted candidate to emit");
  auto program = alg::decode(answer["ir"]);
  const auto &entry = program.functions.back();
  check(entry.parameters == 1 && entry.slots.front() == alg::Type::sequence &&
            entry.result == alg::Type::sequence,
        "Candidate ABI does not match the integer sequence ports");
  return program;
}

Json run_arm(const std::string &name, Budget budget, const Json &examples,
             const fs::path &dir, const fs::path &bundle, const Json &spine) {
  check(fs::create_directory(dir), "Arm output already exists");
  const auto first = budget.search(
      name == "decomposition" ? singleton_contract(examples) : examples);
  save(dir / "first-search.json", canonical(first));
  auto result = first;
  auto proposed = Json::array();
  if (name != "stock") {
    std::vector<Json> terms;
    if (name == "fragments" &&
        first["reason"].text() == "bounded grammar exhausted")
      terms = trace_terms(first);
    if (name == "decomposition" && first["status"].text() == "candidate") {
      const auto term = map_term(first["ir"]);
      if (!term.null())
        terms.push_back(term);
    }
    result = Json::object();
    result.set("status", Json::string("no_composable_fragment"));
    if (!terms.empty()) {
      for (const auto &term : terms)
        proposed.push(term);
      result = budget.search(examples, [&](const Json &) { return terms; });
    }
  }
  save(dir / "final-search.json", canonical(result));
  auto receipt = Json::object();
  receipt.set("outcome", result["status"]);
  receipt.set("reason", result["reason"]);
  receipt.set("candidate_visits", Json::number(budget.used_visits));
  receipt.set("example_evaluations", Json::number(budget.used_examples));
  receipt.set("candidate_builds", Json::number(0));
  receipt.set("proposed_terms", proposed);
  if (result["status"].text() != "candidate")
    return receipt;
  const auto program = checked_candidate(result);
  const auto generated = alg::emit(program, false);
  save(dir / "generated.hpp", generated);
  const auto driver = read_file(fixtures / "file_driver.cpp");
  compile(bundle, dir, spine, driver, {}, {}, budget.deadline);
  check(std::chrono::steady_clock::now() < budget.deadline,
        "Arm deadline exceeded");
  receipt.set("candidate_builds", Json::number(1));
  receipt.set("ir_sha256", result["ir_sha256"]);
  receipt.set("generated_sha256", Json::string(sha256(generated)));
  receipt.set("executable_sha256",
              Json::string(sha256(read_file(dir / "program"))));
  return receipt;
}

void check_rejected(const Json &answer, const std::string &expected) {
  check(answer["status"].text() == expected && answer["ir"].null(),
        "An unsupported or incomplete search produced an admitted candidate");
}

void search_controls(const Json &examples) {
  const auto deadline = after_ms(3000);
  check_rejected(alg::synthesize_bounded(examples, 0, deadline), "exhausted");
  check_rejected(alg::synthesize_bounded(examples, 16384, Deadline::min()),
                 "exhausted");
  const auto example_limit =
      alg::synthesize_bounded(examples, 16384, deadline, 1);
  check_rejected(example_limit, "exhausted");
  check(example_limit["example_checks"].integer() == 1 &&
            example_limit["reason"].text() == "search budget reached",
        "Example limit did not stop at the requested count");
  auto unsupported = examples.clone();
  unsupported.set("input", Json::string("text"));
  check_rejected(alg::synthesize_bounded(unsupported, 16384, deadline),
                 "unsupported");
  const auto prefix = Json::parse(
      read_file(fs::path(UNLLM_SOURCE_DIR) /
                "experiments/algorithm_ir/evaluation/prefix-example.json"));
  check(alg::synthesize_bounded(prefix, 16384, deadline)["status"].text() ==
            "candidate",
        "Existing prefix-sum control regressed");
  auto invalid = Json::parse(
      R"({"status":"candidate","ir":{"version":1,"functions":[]}})");
  try {
    checked_candidate(invalid);
  } catch (const Unsupported &) {
    return;
  }
  throw std::runtime_error("Malformed result passed validation");
}

Json resolve_spine(const fs::path &package, const std::string &pin,
                   const fs::path &work) {
  const auto runner =
      fs::canonical("/proc/self/exe").parent_path() / "v5-semantic-build";
  run({runner, "build", package, pin,
       fixtures.parent_path() / "admitted_measurement.json", work});
  const auto plan =
      Json::parse(read_file(work / "emission.json"))["providers"].at(0);
  check(
      plan["status"].text() == "complete" &&
          canonical(plan["plan"]["steps"]) ==
              R"([{"from":"in:text/plain","provider":"read_lines","to":"strings"},{"from":"strings","provider":"byte_lengths","to":"integers"},{"from":"integers","provider":"write_numbers","to":"out:application/json"}])",
      "Stored provider chain changed");
  return plan;
}
} // namespace

int main(int argc, char **argv) try {
  using namespace v5;
  check(argc == 3, "Usage: v5-missing-logic-trial PACKAGE NEW_DIRECTORY");
  const auto study = Json::parse(read_file(fixtures / "study.json"));
  const auto pin = required_text(study["catalog"], "manifest_sha256");
  const auto package = fs::canonical(argv[1]), bundle = package / "bundle";
  const auto dir = fs::absolute(argv[2]);
  auto inputs = read_file(fixtures / "examples.json");
  const auto examples = Json::parse(inputs);
  check(fs::create_directory(dir), "Use a fresh run directory");
  const auto spine = resolve_spine(package, pin, dir / "provider-control");
  check(sha256(read_file(bundle / "providers/contracts.json")) ==
            required_text(study["catalog"], "provider_table_sha256"),
        "Provider table differs from the study");
  search_controls(examples);
  const auto limits = study["budget_per_arm"];
  check(limits["candidate_builds"].integer() == 1,
        "Unexpected candidate build limit");
  auto arms = Json::object();
  for (const std::string name : {"stock", "fragments", "decomposition"}) {
    const Budget budget{
        static_cast<std::size_t>(limits["candidate_visits"].integer()),
        static_cast<std::size_t>(limits["example_evaluations"].integer()),
        after_ms(limits["wall_ms"].integer())};
    arms.set(name, run_arm(name, budget, examples, dir / name, bundle, spine));
  }
  auto receipt = Json::object();
  receipt.set("catalog_sha256", Json::string(pin));
  receipt.set("examples_sha256", Json::string(sha256(inputs)));
  receipt.set("budget_per_arm", limits);
  receipt.set("search_controls_passed", Json::number(6));
  receipt.set("arms", arms);
  save(dir / "results.json", canonical(receipt) + "\n");
  std::cout << canonical(receipt) << '\n';
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

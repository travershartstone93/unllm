#include "../transfer_support.h"
#include "search.h"

#include <array>
#include <iostream>
#include <set>

namespace {
using namespace v5;
namespace alg = unllm::algorithm;
using Clock = std::chrono::steady_clock;

Json apply(const char *op, const Json &left, const Json &right) {
  auto term = Json::array();
  term.push(Json::string(op));
  term.push(left);
  term.push(right);
  return term;
}

std::vector<Json> element_grammar() {
  const auto atoms =
      Json::parse(R"([["var","element"],["int","0"],["int","1"],["int","-1"]])")
          .items();
  constexpr std::array operations{"add", "sub", "mul"};
  auto terms = atoms;
  std::vector<Json> binary;
  for (const auto *op : operations)
    for (const auto &left : atoms)
      for (const auto &right : atoms)
        binary.push_back(apply(op, left, right));
  terms.insert(terms.end(), binary.begin(), binary.end());
  // Enumerate both operand orders. Checked arithmetic retains overflow
  // behavior.
  for (const auto *op : operations)
    for (const auto &atom : atoms)
      for (const auto &pair : binary) {
        terms.push_back(apply(op, atom, pair));
        terms.push_back(apply(op, pair, atom));
      }
  return terms;
}

std::string pinned_bytes(const fs::path &path, const std::string &pin) {
  auto bytes = read_file(path, 65536);
  check(sha256(bytes) == pin, "Artifact pin mismatch");
  return bytes;
}

std::size_t prioritize(std::vector<Json> &grammar, const Json &package,
                       const std::string &study_pin) {
  fields_only(package, {"schema", "study_sha256", "programs_sha256",
                        "private_suite_sha256", "proposals"});
  check(package["schema"].text() == "unllm.checked-recurrence-proposals/1" &&
            package["study_sha256"].text() == study_pin,
        "Proposal manifest version or study mismatch");
  const auto proposals = package["proposals"];
  check(proposals.is_array() && proposals.size() <= 32,
        "Invalid proposal shortlist size");
  std::set<std::string> eligible, selected;
  for (const auto &term : grammar)
    eligible.insert(canonical(term));
  std::vector<Json> ordered;
  ordered.reserve(grammar.size());
  for (const auto &entry : proposals.items()) {
    fields_only(entry, {"term", "training_forms"});
    const auto term = entry["term"];
    const auto key = canonical(term);
    check(eligible.contains(key) && selected.insert(key).second,
          "Proposal is outside the shared element grammar or duplicated");
    check(entry["training_forms"].is_array() && entry["training_forms"].size(),
          "Missing proposal provenance");
    ordered.push_back(term);
  }
  for (const auto &term : grammar)
    if (!selected.contains(canonical(term)))
      ordered.push_back(term);
  grammar = std::move(ordered);
  return selected.size();
}

double elapsed_ms(Clock::time_point since) {
  return std::chrono::duration<double, std::milli>(Clock::now() - since)
      .count();
}
} // namespace

int main(int argc, char **argv) try {
  using namespace v5;
  const std::string mode = argc > 1 ? argv[1] : "";
  const bool learned = mode == "recipes";
  check((learned && argc == 8) ||
            ((mode == "stock" || mode == "task-local") && argc == 6),
        "Usage: v5-recipe-transfer ARM ADAPTER SHA256 CONTRACT NEW_DIR "
        "[PROPOSALS SHA256 for recipes]");
  const auto started = Clock::now();
  const auto study_path =
      fs::path(UNLLM_SOURCE_DIR) /
      "experiments/boilerplate/stress/v5/recipe_learning/study.json";
  const auto study = read_file(study_path);
  const auto study_pin = sha256(study);
  const auto limits = Json::parse(study)["budget_per_task_arm"];
  check(limits["candidate_builds"].integer() == 1, "Invalid study build limit");
  const auto deadline =
      started + std::chrono::milliseconds(limits["wall_ms"].integer());
  const auto visits = limits["candidate_visits"].integer();
  const auto evaluations = limits["example_evaluations"].integer();
  const auto adapter = pinned_bytes(argv[2], argv[3]);
  const auto input = read_file(argv[4], 65536);
  const auto contract = Json::parse(input);
  const auto dir = fs::absolute(argv[5]);

  auto grammar = mode == "stock" ? std::vector<Json>{} : element_grammar();
  std::size_t promoted = 0;
  if (learned)
    promoted = prioritize(grammar, Json::parse(pinned_bytes(argv[6], argv[7])),
                          study_pin);
  const auto result =
      mode == "stock"
          ? alg::synthesize_bounded(contract, visits, deadline, evaluations)
          : alg::synthesize_recurrences_bounded(contract, visits, deadline,
                                                grammar, evaluations);
  check(result["candidates"].integer() <= visits &&
            result["example_checks"].integer() <= evaluations,
        "Search exceeded an arm budget");
  check(fs::create_directory(dir), "Use a fresh trial directory");
  save(dir / "search.json", canonical(result) + "\n");

  auto report = Json::object();
  report.set("mode", Json::string(mode));
  report.set("study_sha256", Json::string(study_pin));
  report.set("contract_sha256", Json::string(sha256(input)));
  report.set("adapter_sha256", Json::string(argv[3]));
  if (learned)
    report.set("proposals_sha256", Json::string(argv[7]));
  report.set("promoted_terms", Json::number(promoted));
  report.set("grammar_terms", Json::number(grammar.size()));
  report.set("outcome", result["status"]);
  report.set("reason", result["reason"]);
  for (const auto *field : {"candidates", "example_checks", "unique_candidates",
                            "search_ms", "ir_sha256"})
    if (result.contains(field))
      report.set(field, result[field]);
  report.set("build_attempts", Json::number(0));
  if (result["status"].text() == "candidate" && Clock::now() < deadline) {
    const auto generated = alg::emit(alg::decode(result["ir"]), false);
    save(dir / "generated.hpp", generated);
    save(dir / "main.cpp", adapter);
    report.set("generated_sha256", Json::string(sha256(generated)));
    const auto build_started = Clock::now();
    report.set("build_attempts", Json::number(1));
    try {
      const auto build = Process({"/usr/bin/c++", "-std=c++17", "-O2",
                                  R"(-DALGORITHM_SOURCE="generated.hpp")",
                                  "main.cpp", "-ljson-c", "-o", "program"},
                                 dir)
                             .finish(deadline);
      save(dir / "build.log", build.out + build.err);
      if (build.exit_code == 0 && Clock::now() < deadline) {
        report.set("outcome", Json::string("built"));
        report.set("executable_sha256",
                   Json::string(sha256(read_file(dir / "program"))));
      } else {
        report.set("outcome", Json::string("build_failed"));
      }
    } catch (const ProcessDeadlineExceeded &error) {
      save(dir / "build.log", error.what());
      report.set("outcome", Json::string("deadline"));
    }
    report.set("compile_ms", Json::real(elapsed_ms(build_started)));
  } else if (result["status"].text() == "candidate") {
    report.set("outcome", Json::string("deadline"));
  }
  report.set("elapsed_ms", Json::real(elapsed_ms(started)));
  report.set("runtime_model_calls", Json::number(0));
  save(dir / "report.json", canonical(report) + "\n");
  std::cout << canonical(report) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

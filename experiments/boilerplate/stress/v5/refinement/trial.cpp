#include "../transfer_support.h"
#include "count_oracle.h"
#include "search.h"
#include <iostream>
#include <sstream>

namespace {
using namespace v5;
namespace algo = unllm::algorithm;
using refinement::integer;
using Clock = std::chrono::steady_clock;

const fs::path repo = UNLLM_SOURCE_DIR;
const auto driver =
    repo / "experiments/boilerplate/stress/v5/refinement/driver.cpp";
const std::string study_pin =
    "58467e105f54d7cbe07ed1b5047a2b2c109a8136d3e71d522c5548216e418c83";
const std::string seed_pin =
    "51365deac44f9b5f2ad7d9f4e2e55bf0aa9487a90e2bb75da7316be9735fa08b";

Json load_pinned(const fs::path &file, const std::string &pin) {
  const auto bytes = read_file(file);
  check(sha256(bytes) == pin, "Frozen input digest mismatch: " + file.string());
  return Json::parse(bytes);
}

struct Limits {
  std::size_t visits, evaluations, builds;
  std::int64_t wall_ms;
};

struct Study {
  refinement::CountDomain domain;
  Json seed;
  Limits limits;
};

Study load_study(const fs::path &file, const fs::path &seed) {
  const auto definition = load_pinned(file, study_pin);
  const auto limits = definition["budget"];
  return {
      refinement::count_domain(definition),
      load_pinned(seed, seed_pin),
      {static_cast<std::size_t>(limits["candidate_visits_total"].integer()),
       static_cast<std::size_t>(
           limits["public_case_evaluations_total"].integer()),
       static_cast<std::size_t>(limits["maximum_candidate_builds"].integer()),
       limits["wall_ms_total"].integer()}};
}

struct Meter {
  Limits limits;
  Clock::time_point start = Clock::now();
  Deadline deadline = start + std::chrono::milliseconds(limits.wall_ms);
  std::size_t visits = 0, example_checks = 0, builds = 0;
  std::size_t labels = 0, interpreted = 0, executed = 0;

  void time_left() const {
    if (Clock::now() >= deadline)
      throw ResourceLimit("Wall-clock budget exhausted");
  }
  void evaluation(std::size_t &counter) {
    time_left();
    if (labels + interpreted + executed >= limits.evaluations)
      throw ResourceLimit("Public evaluation budget exhausted");
    ++counter;
  }
  std::int64_t expected(const Study &study, const Json &input) {
    evaluation(labels);
    return refinement::count_above(input, study.domain.threshold);
  }
  void build_available() const {
    time_left();
    if (builds >= limits.builds)
      throw ResourceLimit("Candidate build budget exhausted");
  }
  Json report() const {
    auto usage = Json::object();
    usage.set("candidate_visits", Json::number(visits));
    usage.set("search_example_checks", Json::number(example_checks));
    usage.set("oracle_queries", Json::number(labels));
    usage.set("interpreted_observations", Json::number(interpreted));
    usage.set("compiled_observations", Json::number(executed));
    usage.set("public_evaluations",
              Json::number(labels + interpreted + executed));
    usage.set("builds", Json::number(builds));
    return usage;
  }
};

struct Candidate {
  fs::path directory;
  algo::Program ir;
  std::string ir_pin, program_pin;
};

Candidate read_candidate(const fs::path &dir, const std::string &ir_pin,
                         const std::string &program_pin) {
  const auto ir = load_pinned(dir / "ir.json", ir_pin);
  check(sha256(read_file(dir / "program")) == program_pin,
        "Candidate executable digest mismatch");
  return {dir, algo::decode(ir), ir_pin, program_pin};
}

Candidate build_candidate(const Json &search, const fs::path &dir,
                          Meter &meter) {
  meter.build_available();
  ++meter.builds;
  const auto tree = search["ir"];
  const auto ir_pin = required_text(search, "ir_sha256");
  check(digest(tree) == ir_pin, "Search IR digest mismatch");
  const auto program = algo::decode(tree);
  save(dir / "ir.json", canonical(tree));
  save(dir / "algorithm.cpp", algo::emit(program, false));
  const auto flags = Process({"pkg-config", "--cflags", "--libs", "json-c"})
                         .finish(meter.deadline);
  check(!flags.exit_code, "Cannot resolve the installed JSON C++ adapter");
  Args command{"/usr/bin/clang++",
               "-std=c++20",
               "-O1",
               "-fsanitize=address,undefined",
               "-fno-sanitize-recover=all",
               "-I" + (repo / "include").string(),
               "algorithm.cpp",
               driver,
               "-o",
               "program"};
  std::istringstream flag_stream(flags.out);
  for (std::string flag; flag_stream >> flag;)
    command.push_back(flag);
  const auto build = Process(command, dir).finish(meter.deadline);
  save(dir / "compile.log", build.out + build.err);
  check(!build.exit_code, "C++ candidate compilation failed");
  return {dir, program, ir_pin, sha256(read_file(dir / "program"))};
}

std::int64_t observe(const Candidate &candidate, const Json &input,
                     const fs::path &dir, Meter &meter) {
  meter.evaluation(meter.interpreted);
  const auto code =
      algo::interpret(candidate.ir, {refinement::input_values(input)});
  const auto value = std::get<std::int64_t>(code);
  meter.evaluation(meter.executed);
  check(fs::create_directory(dir), "Use a fresh observation directory");
  const auto actual = execute(candidate.directory / "program", dir,
                              canonical(input), meter.deadline, true);
  check(integer(Json::parse(actual)) == value,
        "Interpreter and C++ candidate disagree");
  return value;
}

void append_example(Json &contract, const Json &input, std::int64_t expected) {
  auto examples = contract["examples"];
  for (auto row : examples.items()) {
    if (canonical(row["input"]) != canonical(input))
      continue;
    check(integer(row["output"]) == expected, "Contradictory public example");
    return;
  }
  examples.push(refinement::example(input, expected));
}

Json witness_for(std::size_t index, const Json &input, std::int64_t expected,
                 std::int64_t actual, const Candidate &candidate) {
  auto row = refinement::example(input, expected);
  row.set("case_index", Json::number(index));
  row.set("observed", Json::string(std::to_string(actual)));
  row.set("study_sha256", Json::string(study_pin));
  row.set("candidate_ir_sha256", Json::string(candidate.ir_pin));
  row.set("candidate_program_sha256", Json::string(candidate.program_pin));
  return row;
}

void verify_witness(const Study &study, const Json &witness,
                    const Candidate &candidate, const fs::path &dir,
                    Meter &meter) {
  const auto index = witness["case_index"].integer(-1);
  check(witness["case_index"].is_integer() && index >= 0 &&
            static_cast<std::size_t>(index) < study.domain.inputs.size() &&
            canonical(witness["input"]) ==
                canonical(study.domain.inputs.at(index)),
        "Witness does not match the registered input");
  check(witness["study_sha256"].text() == study_pin &&
            witness["candidate_ir_sha256"].text() == candidate.ir_pin &&
            witness["candidate_program_sha256"].text() == candidate.program_pin,
        "Witness candidate or study digest mismatch");
  const auto pinned = read_candidate(candidate.directory, candidate.ir_pin,
                                     candidate.program_pin);
  const auto input = study.domain.inputs.at(index);
  const auto expected = meter.expected(study, input);
  check(expected == integer(witness["output"]),
        "Witness normative output mismatch");
  const auto actual = observe(pinned, input, dir, meter);
  check(actual == integer(witness["observed"]),
        "Witness observed output mismatch");
  check(actual != expected, "Witness does not distinguish candidate and goal");
}

struct Scan {
  std::size_t observed = 0;
  Json witness;
  std::string incomplete;
};

Scan verify_public(const Study &study, const Candidate &candidate,
                   const std::vector<std::int64_t> &batch_labels,
                   Meter &meter) {
  Scan scan;
  const auto dir = candidate.directory / "public";
  check(fs::create_directory(dir), "Use a fresh public scan");
  try {
    for (auto input : study.domain.inputs.items()) {
      const auto index = scan.observed;
      const auto expected = batch_labels.empty() ? meter.expected(study, input)
                                                 : batch_labels.at(index);
      const auto actual =
          observe(candidate, input, dir / std::to_string(index), meter);
      ++scan.observed;
      if (actual != expected) {
        scan.witness = witness_for(index, input, expected, actual, candidate);
        break;
      }
    }
  } catch (const ResourceLimit &error) {
    scan.incomplete = error.what();
  }
  return scan;
}

Json run_arm(const std::string &mode, const Study &study, const Limits &limits,
             const fs::path &work) {
  check(fs::create_directory(work), "Use a fresh trial directory");
  Meter meter{limits};
  auto report = Json::object(), attempts = Json::array();
  report.set("schema", Json::string("unllm.h4a-refinement-result/1"));
  report.set("mode", Json::string(mode));
  report.set("study_sha256", Json::string(study_pin));
  report.set("seed_sha256", Json::string(seed_pin));
  report.set("runtime_model_calls", Json::number(0));
  std::string status = "failed", diagnostic;
  try {
    refinement::check_seed(
        study.seed, [&](auto input) { return meter.expected(study, input); });
    auto active = study.seed.clone();
    std::vector<std::int64_t> batch_labels;
    if (mode == "batch")
      for (auto input : study.domain.inputs.items()) {
        const auto expected = meter.expected(study, input);
        batch_labels.push_back(expected);
        append_example(active, input, expected);
      }
    for (;;) {
      meter.build_available();
      const auto name = "attempt-" + std::to_string(attempts.size() + 1);
      const auto dir = work / name;
      check(fs::create_directory(dir), "Use a fresh candidate directory");
      auto entry = Json::object();
      entry.set("directory", Json::string(name));
      entry.set("active_example_count",
                Json::number(active["examples"].size()));
      attempts.push(entry);
      save(dir / "contract.json", canonical(active));

      const auto search = algo::synthesize_bounded(
          active, meter.limits.visits - meter.visits, meter.deadline);
      meter.visits += search["candidates"].integer();
      meter.example_checks += search["example_checks"].integer();
      save(dir / "search.json", canonical(search));
      entry.set("search_status", search["status"]);
      if (search["status"].text() != "candidate") {
        diagnostic = search["reason"].text();
        status = diagnostic == "search budget reached"
                     ? "budget_exhausted"
                     : search["status"].text();
        break;
      }
      const auto candidate = build_candidate(search, dir, meter);
      entry.set("ir_sha256", Json::string(candidate.ir_pin));
      entry.set("program_sha256", Json::string(candidate.program_pin));
      entry.set("source_sha256",
                Json::string(sha256(read_file(dir / "algorithm.cpp"))));
      const auto seed_dir = dir / "seed";
      check(fs::create_directory(seed_dir),
            "Use a fresh seed validation directory");
      std::size_t seed_checks = 0;
      for (auto row : study.seed["examples"].items()) {
        check(observe(candidate, row["input"],
                      seed_dir / std::to_string(seed_checks),
                      meter) == integer(row["output"]),
              "Candidate failed an original seed example");
        ++seed_checks;
      }
      entry.set("original_seed_checks", Json::number(seed_checks));

      const auto scan = verify_public(study, candidate, batch_labels, meter);
      entry.set("public_cases_observed", Json::number(scan.observed));
      if (!scan.incomplete.empty()) {
        status = "unknown";
        diagnostic = scan.incomplete;
        break;
      }
      if (scan.witness.null()) {
        check(scan.observed == study.domain.inputs.size(),
              "Public acceptance requires a complete scan");
        report.set("accepted_candidate", Json::string(name));
        status = "accepted_public";
        break;
      }
      save(dir / "witness-observed.json", canonical(scan.witness));
      verify_witness(study, scan.witness, candidate, dir / "confirm", meter);
      save(dir / "witness-verified.json", canonical(scan.witness));
      entry.set("verified_witness", scan.witness);
      check(mode == "guided",
            "Batch candidate disagrees with its public examples");
      const auto count = active["examples"].size();
      append_example(active, scan.witness["input"],
                     integer(scan.witness["output"]));
      check(active["examples"].size() == count + 1,
            "Witness did not refine examples");
    }
  } catch (const ResourceLimit &error) {
    status = "budget_exhausted";
    diagnostic = error.what();
  } catch (const std::exception &error) {
    diagnostic = error.what();
  }
  report.set("status", Json::string(status));
  if (!diagnostic.empty())
    report.set("diagnostic", Json::string(diagnostic));
  report.set("attempts", attempts);
  report.set("cost", meter.report());
  report.set("elapsed_ms",
             Json::number(std::chrono::duration_cast<std::chrono::milliseconds>(
                              Clock::now() - meter.start)
                              .count()));
  save(work / "report.json", canonical(report));
  return report;
}

void isolation_control(const fs::path &dir, Meter &meter) {
  check(fs::create_directory(dir), "Use a fresh isolation control");
  const auto sentinel = dir / "host-only";
  save(sentinel, "public isolation marker");
  const auto probe = dir / "probe.cpp";
  save(probe, R"cpp(#include <filesystem>
#include <fstream>
#include <string>
int main(int argc, char **argv) {
  if (argc != 3) return 1;
  std::ifstream input(argv[1]);
  std::string host_path;
  if (!std::getline(input, host_path) || std::filesystem::exists(host_path))
    return 2;
  std::ofstream output(argv[2]);
  output << "isolated";
  return output ? 0 : 3;
}
)cpp");
  auto compilation =
      Process({"/usr/bin/clang++", "-std=c++20", probe, "-o", dir / "probe"})
          .finish(meter.deadline);
  check(!compilation.exit_code, "Cannot build isolation control");
  const auto observation = dir / "case";
  check(fs::create_directory(observation), "Use a fresh isolation case");
  check(execute(dir / "probe", observation, sentinel.string(), meter.deadline,
                false) == "isolated",
        "Public candidate namespace exposes an unmounted host file");
}

Json run_controls(const Study &study, const fs::path &guided,
                  const fs::path &work) {
  check(fs::create_directory(work), "Use a fresh controls directory");
  const auto report = Json::parse(read_file(guided / "report.json"));
  check(report["mode"].text() == "guided" &&
            report["status"].text() == "accepted_public" &&
            report["study_sha256"].text() == study_pin,
        "Controls require a completed guided arm");
  const auto first = report["attempts"].at(0);
  const auto candidate =
      read_candidate(guided / "attempt-1", required_text(first, "ir_sha256"),
                     required_text(first, "program_sha256"));
  const auto witness = first["verified_witness"];
  Meter meter{study.limits};
  Json results = Json::object();
  auto reject = [&](const std::string &name, const Json &altered,
                    const std::string &diagnostic) {
    try {
      verify_witness(study, altered, candidate, work / name, meter);
    } catch (const std::runtime_error &error) {
      check(error.what() == diagnostic,
            "Unexpected control diagnostic: " + std::string(error.what()));
      results.set(name, Json::string(error.what()));
      return;
    }
    throw std::runtime_error("Invalid witness accepted: " + name);
  };
  auto altered = witness.clone();
  altered.set("candidate_ir_sha256", Json::string(std::string(64, '0')));
  reject("stale_candidate", altered,
         "Witness candidate or study digest mismatch");
  altered = witness.clone();
  altered.set("input", Json::array());
  reject("unregistered_input", altered,
         "Witness does not match the registered input");
  altered = witness.clone();
  altered.set("output", Json::string("2"));
  reject("tampered_expected", altered, "Witness normative output mismatch");
  altered = witness.clone();
  altered.set("observed", Json::string("2"));
  reject("tampered_observed", altered, "Witness observed output mismatch");
  reject("matching_input",
         witness_for(0, study.domain.inputs.at(0), 0, 0, candidate),
         "Witness does not distinguish candidate and goal");

  auto limits = study.limits;
  limits.evaluations = 3 * study.seed["examples"].size() + 6;
  const auto partial = run_arm("guided", study, limits, work / "partial");
  check(partial["status"].text() == "unknown" &&
            !partial.contains("accepted_candidate") &&
            partial["attempts"].at(0)["public_cases_observed"].integer() == 2,
        "Incomplete public scan must return unknown");
  results.set("partial_scan", partial["status"]);

  limits = study.limits;
  limits.builds = 1;
  const auto iteration =
      run_arm("guided", study, limits, work / "build-budget");
  check(iteration["status"].text() == "budget_exhausted" &&
            iteration["diagnostic"].text() ==
                "Candidate build budget exhausted" &&
            iteration["cost"]["builds"].integer() == 1 &&
            !iteration.contains("accepted_candidate"),
        "Build budget control failed");
  results.set("build_budget", iteration["status"]);

  limits = study.limits;
  const auto first_search =
      Json::parse(read_file(candidate.directory / "search.json"));
  limits.visits = first_search["candidates"].integer() + 5;
  const auto expansion =
      run_arm("guided", study, limits, work / "visit-budget");
  check(expansion["status"].text() == "budget_exhausted" &&
            expansion["cost"]["candidate_visits"].integer() ==
                static_cast<std::int64_t>(limits.visits) &&
            expansion["attempts"].size() == 2 &&
            !expansion.contains("accepted_candidate"),
        "Shared visit budget control failed");
  results.set("shared_visit_budget", expansion["status"]);
  isolation_control(work / "isolation", meter);
  results.set("isolated_public_namespace", Json::boolean(true));
  save(work / "report.json", canonical(results));
  return results;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 5 && argc != 6)
    throw Unsupported(
        "Usage: v5-refinement-trial batch|guided STUDY SEED NEW_DIR; "
        "or controls STUDY SEED NEW_DIR GUIDED_DIR");
  const std::string mode = argv[1];
  const auto study = load_study(argv[2], argv[3]);
  const auto work = fs::absolute(argv[4]);
  if (mode == "controls" && argc == 6) {
    std::cout << canonical(run_controls(study, fs::absolute(argv[5]), work))
              << '\n';
    return 0;
  }
  if (argc != 5 || (mode != "batch" && mode != "guided"))
    throw Unsupported("Unknown refinement trial arm");
  const auto result = run_arm(mode, study, study.limits, work);
  std::cout << canonical(result) << '\n';
  return result["status"].text() == "accepted_public" ? 0 : 2;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

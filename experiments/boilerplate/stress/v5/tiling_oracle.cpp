#include "assembly_build.h"
#include "package_record.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <iostream>
#include <optional>

namespace {
using namespace v5;
const fs::path domain =
    fs::path(UNLLM_SOURCE_DIR) / "experiments/boilerplate/stress/v5/tiling";

struct Rectangle {
  std::int64_t x, y, w, h;
};

struct Step {
  std::string command;
  Args expected;
};

struct Scenario {
  std::string name;
  std::vector<Step> steps;
  std::string input, expected;
};

struct Failure {
  std::size_t step;
  std::string reason;
};

std::string geometry_error(const std::string &command, const Args &rows) {
  std::string operation;
  Rectangle area{};
  std::istringstream input(command);
  input >> operation >> area.x >> area.y >> area.w >> area.h;
  check(input && operation == "layout", "Invalid layout command in oracle");
  constexpr std::int64_t limit = 1000000;
  if (area.x < -limit || area.x > limit || area.y < -limit || area.y > limit ||
      area.w <= 0 || area.w > limit || area.h <= 0 || area.h > limit)
    return "accepted_invalid_bounds";
  std::int64_t prior_id = 0, covered_area = 0;
  std::vector<Rectangle> tiles;
  for (std::size_t i = 1; i < rows.size(); ++i) {
    std::istringstream row(rows[i]);
    std::string kind;
    std::int64_t id = 0;
    Rectangle r{};
    if (!(row >> kind >> id >> r.x >> r.y >> r.w >> r.h) || kind != "tile" ||
        !(row >> std::ws).eof())
      return "malformed_tile";
    if (id <= prior_id || id > 2147483647)
      return "unsorted_or_duplicate_id";
    prior_id = id;
    if (r.x < area.x || r.x >= area.x + area.w || r.y < area.y ||
        r.y >= area.y + area.h || r.w <= 0 || r.w > area.x + area.w - r.x ||
        r.h <= 0 || r.h > area.y + area.h - r.y)
      return "outside_layout_bounds";
    for (const auto &other : tiles)
      if (r.x < other.x + other.w && other.x < r.x + r.w &&
          r.y < other.y + other.h && other.y < r.y + r.h)
        return "overlapping_tiles";
    tiles.push_back(r);
    covered_area += r.w * r.h;
  }
  if (!tiles.empty() && covered_area != area.w * area.h)
    return "incomplete_coverage";
  return {};
}

std::optional<Failure> score(const Scenario &scenario, const std::string &out) {
  std::istringstream stream(out);
  for (std::size_t i = 0; i < scenario.steps.size(); ++i) {
    const auto &step = scenario.steps[i];
    std::string line;
    if (!std::getline(stream, line))
      return Failure{i, "missing_response"};
    Args rows{line};
    if (step.command.starts_with("layout ") && line.starts_with("ok ")) {
      const auto *end = line.data() + line.size();
      std::size_t count = 0;
      const auto parsed = std::from_chars(line.data() + 3, end, count);
      if (parsed.ec != std::errc{} || parsed.ptr != end || count > 512)
        return Failure{i, "invalid_tile_count"};
      for (std::size_t j = 0; j < count; ++j) {
        if (!std::getline(stream, line))
          return Failure{i, "missing_tile"};
        rows.push_back(line);
      }
      const auto reason = geometry_error(step.command, rows);
      if (!reason.empty())
        return Failure{i, reason};
    }
    if (rows != step.expected)
      return Failure{i, "response_mismatch"};
  }
  std::string extra;
  if (std::getline(stream, extra))
    return Failure{scenario.steps.size(), "extra_output"};
  if (out.empty() || out.back() != '\n')
    return Failure{scenario.steps.size(), "unterminated_response"};
  return std::nullopt;
}

std::vector<Scenario> scenarios(const Json &oracle) {
  check(oracle["schema"].text() == "unllm.tiling-tree-development-oracle/1" &&
            oracle["cases"].is_array() && oracle["cases"].size() > 0,
        "Incompatible tiling-tree oracle");
  std::vector<Scenario> result;
  for (const auto &item : oracle["cases"].items()) {
    Scenario scenario;
    scenario.name = required_text(item, "name");
    check(scenario.name.find_first_not_of(
              "abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos &&
              !std::ranges::any_of(result,
                                   [&](const Scenario &prior) {
                                     return prior.name == scenario.name;
                                   }) &&
              item["steps"].is_array() && item["steps"].size() > 0,
          "Invalid or duplicate oracle case");
    for (const auto &entry : item["steps"].items()) {
      Step step{required_text(entry, "command"), {}};
      check(step.command.find_first_of("\r\n") == std::string::npos &&
                entry["expect"].is_array() && entry["expect"].size() > 0,
            "Invalid oracle step");
      scenario.input += step.command + '\n';
      for (const auto &line : entry["expect"].items()) {
        check(line.is_string() && !line.text().empty() &&
                  line.text().find_first_of("\r\n") == std::string::npos,
              "Invalid oracle response");
        step.expected.push_back(line.text());
        scenario.expected += line.text() + '\n';
      }
      scenario.steps.push_back(std::move(step));
    }
    check(!score(scenario, scenario.expected),
          "Oracle expectations failed the geometry check for " + scenario.name);
    result.push_back(std::move(scenario));
  }
  return result;
}

struct Mutant {
  const char *name, *anchor, *replacement, *witness;
};

constexpr std::array mutants{
    Mutant{"ignore-duplicate-check", "if (find(root_, added))", "if (false)",
           "response_mismatch"},
    Mutant{"lose-promoted-subtree", "tree = std::move(sibling);",
           "tree = std::move(sibling->left);", "response_mismatch"},
    Mutant{"round-to-nearest", "extent * node.ratio / 10000",
           "(extent * node.ratio + 5000) / 10000", "response_mismatch"},
    Mutant{"leave-gap", "second.w -= cut;", "second.w -= cut + 1;",
           "incomplete_coverage"},
    Mutant{"overlap-tiles", "second.x += cut;", "second.x += cut - 1;",
           "overlapping_tiles"},
    Mutant{"skip-swap", "std::swap((*left)->id, (*right)->id);", "(void)0;",
           "response_mismatch"},
    Mutant{"allow-endpoint-ratios", "ratio >= 1 && ratio <= 9999",
           "ratio >= 0 && ratio <= 10000", "response_mismatch"},
    Mutant{"skip-flip", "node->axis = node->axis == 'x' ? 'y' : 'x';",
           "(void)0;", "response_mismatch"},
    Mutant{"equalize-root-only",
           "equalize(*node.left);\n  equalize(*node.right);", "(void)0;",
           "response_mismatch"}};

fs::path build_reference(const fs::path &dir, std::string source,
                         const Mutant *mutation = nullptr) {
  check(fs::create_directory(dir), "Use a fresh reference build directory");
  if (mutation) {
    const auto at = source.find(mutation->anchor);
    check(at != source.npos &&
              source.find(mutation->anchor, at + 1) == source.npos,
          "Mutation anchor missing or repeated: " +
              std::string(mutation->name));
    source.replace(at, std::string_view(mutation->anchor).size(),
                   mutation->replacement);
  }
  save(dir / "reference.cpp", source);
  Build build{dir, {}, {}};
  compiler_check(
      dir / "compile.log",
      build.compile_unit("reference.cpp", "reference.o",
                         {"-std=c++20", "-Wall", "-Wextra", "-Werror"}));
  compiler_check(dir / "link.log", build.link("program", {"reference.o"}));
  return dir / "program";
}

Json evaluate(const fs::path &program, const fs::path &dir,
              const std::vector<Scenario> &cases, bool require_exit) {
  check(fs::create_directory(dir), "Use a fresh tiling evaluation directory");
  auto verdicts = Json::object();
  for (const auto &scenario : cases) {
    const auto path = dir / scenario.name;
    fs::create_directory(path);
    save(path / "input", scenario.input);
    save(path / "expected", scenario.expected);
    auto verdict = Json::object();
    verdict.set("steps", Json::number(scenario.steps.size()));
    try {
      Process child({"bwrap",      "--unshare-all", "--die-with-parent",
                     "--clearenv", "--ro-bind",     "/usr",
                     "/usr",       "--symlink",     "usr/lib",
                     "/lib",       "--symlink",     "usr/lib",
                     "/lib64",     "--dev",         "/dev",
                     "--tmpfs",    "/tmp",          "--ro-bind",
                     program,      "/program",      "--chdir",
                     "/tmp",       "/program"},
                    {}, 65536);
      const auto deadline = after_ms(5000);
      child.write(scenario.input, deadline);
      const auto observed = child.finish(deadline);
      save(path / "actual", observed.out);
      save(path / "stderr.log", observed.err);
      check(!require_exit || observed.exit_code == 0,
            "Reference or mutant failed to execute");
      const auto mismatch = score(scenario, observed.out);
      verdict.set("exit", Json::number(observed.exit_code));
      verdict.set("passed",
                  Json::boolean(observed.exit_code == 0 && !mismatch));
      if (mismatch) {
        verdict.set("first_failed_step", Json::number(mismatch->step + 1));
        verdict.set("reason", Json::string(mismatch->reason));
      }
    } catch (const ResourceLimit &error) {
      if (require_exit)
        throw;
      save(path / "limit.log", error.what());
      verdict.set("passed", Json::boolean(false));
      verdict.set("reason", Json::string("resource_limit"));
    }
    verdict.set("input_sha256", Json::string(sha256(scenario.input)));
    verdict.set("expected_sha256", Json::string(sha256(scenario.expected)));
    verdicts.set(scenario.name, verdict);
  }
  return verdicts;
}

bool all_passed(const Json &verdicts) {
  for (const auto &[name, verdict] : verdicts.members())
    if (!verdict["passed"].flag())
      return false;
  return true;
}

bool run_controls(const fs::path &work, const std::vector<Scenario> &cases,
                  Json &receipt) {
  const auto source = read_file(domain / "reference.cpp");
  const auto ref = build_reference(work / "reference", source);
  const auto reference =
      evaluate(ref, work / "reference" / "checks", cases, true);
  receipt.set("reference_source_sha256", Json::string(sha256(source)));
  receipt.set("reference_executable_sha256",
              Json::string(sha256(read_file(ref))));
  receipt.set("reference", reference);
  if (!all_passed(reference))
    return false;
  auto negatives = Json::object();
  fs::create_directory(work / "mutants");
  for (const auto &mutation : mutants) {
    const auto dir = work / "mutants" / mutation.name;
    const auto program = build_reference(dir, source, &mutation);
    const auto verdicts = evaluate(program, dir / "checks", cases, true);
    auto witnesses = Json::array();
    for (const auto &[name, verdict] : verdicts.members())
      if (verdict["reason"].text() == mutation.witness)
        witnesses.push(Json::string(name));
    auto result = Json::object();
    result.set("program_sha256", Json::string(sha256(read_file(program))));
    result.set("expected_failure", Json::string(mutation.witness));
    result.set("witnesses", witnesses);
    result.set("verdicts", verdicts);
    negatives.set(mutation.name, result);
  }
  receipt.set("mutants", negatives);
  for (const auto &[name, result] : negatives.members())
    if (result["witnesses"].size() == 0)
      return false;
  return true;
}
} // namespace

int main(int argc, char **argv) try {
  const bool custom = argc == 6 && std::string_view(argv[1]) == "--verify-from";
  const bool external =
      custom || (argc == 5 && std::string_view(argv[1]) == "--verify");
  check(argc == 3 || external,
        "Usage: v5-tiling-oracle ORACLE_SHA NEW_DIR or "
        "--verify ORACLE_SHA PROGRAM NEW_DIR or "
        "--verify-from ORACLE_FILE ORACLE_SHA PROGRAM NEW_DIR");
  const int pin_arg = custom ? 3 : external ? 2 : 1;
  const std::string pin = argv[pin_arg];
  const auto oracle = custom ? fs::canonical(argv[2]) : domain / "oracle.json";
  const auto cases = scenarios(pinned_json(oracle, pin));
  const auto work = fs::absolute(argv[argc - 1]);
  check(fs::create_directory(work), "Use a fresh tiling trial directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.tiling-oracle-result/1"));
  receipt.set("oracle_sha256", Json::string(pin));
  receipt.set("contract_sha256",
              Json::string(sha256(read_file(domain / "CONTRACT.md"))));
  std::size_t steps = 0;
  for (const auto &scenario : cases)
    steps += scenario.steps.size();
  receipt.set("steps", Json::number(steps));
  bool pass = false;
  if (external) {
    const auto executable = work / "candidate";
    fs::copy_file(fs::canonical(argv[pin_arg + 1]), executable);
    receipt.set("candidate_sha256",
                Json::string(sha256(read_file(executable))));
    const auto verdicts = evaluate(executable, work / "checks", cases, false);
    receipt.set("candidate", verdicts);
    pass = all_passed(verdicts);
  } else {
    pass = run_controls(work, cases, receipt);
  }
  receipt.set("passed", Json::boolean(pass));
  save(work / "receipt.json", canonical(receipt));
  std::cout << (pass ? "Passed" : "Failed") << " on " << cases.size()
            << " tiling scenarios with " << steps << " commands.\n";
  return pass ? 0 : 1;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}

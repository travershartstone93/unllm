#include "bulk_acceptance.h"
#include "boxed_formula_build.h"
#include <algorithm>

namespace v5::bulk_acceptance {
namespace {
fs::path profile_root(const Json &policy, const Json &catalog, const fs::path &work) {
  const auto pin = required_text(catalog, "sha256");
  const auto corpus = work / "corpus";
  const auto root = corpus / "boilerplate";
  const auto profiles = root / "file-build" / pin;
  fs::create_directories(profiles);
  fs::create_directory_symlink(required_text(catalog, "path"), root / "active");
  const auto profile = policy["profile"];
  check(profile["files"].is_object() && profile["files"].size() > 0 && profile["files"].size() <= 128,
        "Invalid frozen file-build profile inventory");
  for (const auto &[name, ref] : profile["files"].members()) {
    const fs::path relative(name);
    check(!relative.empty() && !relative.is_absolute() && relative.lexically_normal() == relative &&
              *relative.begin() != "..", "Invalid relative profile member");
    const auto original = absolute_file(ref), target = profiles / relative;
    fs::create_directories(target.parent_path());
    if (relative == "profile.json") {
      auto settings = Json::parse(read_file(original));
      check(settings["schema"].text() == "unllm.file-build-profile/1", "Invalid product profile");
      settings.set("catalog_sha256", s(pin));
      store_json(target, settings);
    } else {
      fs::copy_file(original, target);
    }
  }
  (void)binding_admission::file_pin(profiles / "profile.json");
  return corpus;
}

Json application_case(const Json &test, const fs::path &program, const fs::path &dir,
                      const Args &runtime = {}, double tolerance = 0) {
  fs::create_directory(dir);
  const auto expected = absolute_file(test["expected"]);
  const bool alias = test["output_alias"].flag();
  const auto input = test["input"].null() ? fs::path{} : absolute_file(test["input"]);
  if (!input.empty()) fs::copy_file(input, dir / "input");
  const auto before = test["initial_output"];
  if (!before.null()) fs::copy_file(absolute_file(before), dir / "output");
  Args command{"/usr/bin/bwrap", "--unshare-all", "--new-session", "--die-with-parent", "--clearenv"};
  command.insert(command.end(), runtime.begin(), runtime.end());
  command.insert(command.end(), {
    "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
    "--dev", "/dev", "--proc", "/proc", "--tmpfs", "/tmp", "--ro-bind", program, "/program",
    "--bind", dir, "/work", "--chdir", "/work",
    "--", "/usr/bin/prlimit", "--core=0", "--fsize=1048576:1048576", "--", "/program", "/work/input",
    alias ? "/work/input" : "/work/output"});
  auto result = regular(command, dir, 10);
  bool matched = false;
  const auto destination = dir / (alias ? "input" : "output");
  const bool unchanged_input = input.empty() ? !fs::exists(dir / "input") :
      fs::is_regular_file(dir / "input") && binding_admission::file_pin(dir / "input") == test["input"]["sha256"].text();
  if (unchanged_input && equal(result["exit"], test["exit"]) && fs::is_regular_file(destination)) {
    if (test["format"].text() == "bytes")
      matched = binding_admission::file_pin(destination) == test["expected"]["sha256"].text();
    else if (test["format"].text() == "json")
      matched = equal(Json::parse(read_file(destination)), Json::parse(read_file(expected)));
    else if (test["format"].text() == "boxed_json")
      matched = boxed_formula_equal(Json::parse(read_file(destination)), Json::parse(read_file(expected)), tolerance);
  }
  result.set("matched", b(matched));
  result.set("input", test["input"]);
  result.set("expected", test["expected"]);
  return result;
}

Json application_arm(const Json &workflow, const Json &catalog, const fs::path &cli,
                     const fs::path &corpus, const fs::path &dir) {
  auto result = object({{"catalog_sha256", catalog["sha256"]}, {"cases", Json::array()}, {"passed", n(0)},
                         {"status", s("unrun")}, {"request", workflow["request"]}});
  fs::create_directory(dir);
  fs::path consumed_program;
  try {
    const auto source = absolute_file(workflow["request"]);
    const auto route = required_text(workflow, "route");
    Args cmd{"/usr/bin/bwrap", "--unshare-all", "--new-session", "--die-with-parent", "--clearenv",
      "--ro-bind", "/", "/", "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
      "--bind", dir, dir, "--chdir", dir, "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8",
      "--setenv", "HOME", "/tmp", "--setenv", "UNLLM_NO_SERVER", "1", "--setenv", "UNLLM_MODEL", "off",
      "--setenv", "CORPUS_ROOT", corpus, "--", cli, "--json", "--code", "cpp"};
    if (route == "english") {
      cmd.push_back("--");
      cmd.push_back(read_file(source));
    } else {
      check(route == "structured", "Unknown application entry route");
      cmd.insert(cmd.end(), {"--spec", source});
    }
    result.set("route", s(route));
    result.set("process", regular(cmd, dir, 120));
    const auto reply = Json::parse(read_file(dir / "stdout"));
    result.set("status", reply["status"]);
    result.set("questions", reply["questions"]);
    result.set("review_answers_supplied", n(0));
    result.set("diagnostic", reply["diagnostic"].text().empty() ? reply["text"] : reply["diagnostic"]);
    if (reply["catalog_sha256"].is_string())
      check(equal(reply["catalog_sha256"], catalog["sha256"]), "Application reply crosses the trial catalog");
    if (reply["program"].is_string()) {
      const auto program = fs::canonical(required_text(reply, "program"));
      check(program.string().starts_with(dir.string() + "/") &&
                equal(reply["catalog_sha256"], catalog["sha256"]) &&
                reply["program_sha256"].text() == binding_admission::file_pin(program) &&
                equal(reply["arguments"], Json::parse(R"(["INPUT","OUTPUT"])")), "Application executable is unbound");
      result.set("program_sha256", reply["program_sha256"]);
      result.set("arguments", reply["arguments"]);
      if (reply["decision"].is_string()) {
        const auto decision = fs::canonical(required_text(reply, "decision"));
        check(decision.string().starts_with(dir.string() + "/"), "Application decision is outside job");
        result.set("decision_sha256", s(binding_admission::file_pin(decision)));
        const auto data = Json::parse(read_file(decision));
        result.set("selected", object({{"eligible", data["eligible"]}, {"bindings", data["bindings"]},
                                       {"considered", data["considered"]}}));
      }
      std::size_t passed = 0;
      auto cases = Json::array();
      for (const auto &test : workflow["cases"].items()) {
        auto score = application_case(test, program, dir / ("case-" + std::to_string(cases.size())));
        passed += score["matched"].flag();
        cases.push(score);
      }
      result.set("cases", cases);
      result.set("passed", n(passed));
      const bool verified = workflow["cases"].size() > 0 && passed == workflow["cases"].size();
      result.set("status", s(verified ? "delivered" : "score_failed"));
      if (verified) consumed_program = program;
    }
  } catch (const std::exception &error) {
    result.set("status", s("held"));
    result.set("diagnostic", s(error.what()));
  }
  store_json(dir / "observation.json", result);
  if (!consumed_program.empty()) fs::remove(consumed_program);
  return result;
}
} // namespace

Json run_boxed_workflow(const Json &goal, const Json &scenario, const Json &catalog,
                        const fs::path &builder, const fs::path &work, bool development,
                        const Json &integration, bool retain_program) {
  const auto goal_path = work / "goal.json", build = work / "build";
  fs::create_directories(work);
  store_json(goal_path, goal);
  const auto pin = required_text(catalog, "sha256");
  auto result = object({{"route", s("structured_boxed_file")}, {"catalog_sha256", catalog["sha256"]},
                         {"goal_sha256", s(binding_admission::file_pin(goal_path))}, {"cases", n(0)},
                         {"passed", n(0)}, {"status", s("held")}});
  fs::path consumed;
  try {
    const auto command = development ? "build-boxed-development" : "build";
    const auto run = regular({builder, command, required_text(catalog, "path"), pin, goal_path, build}, work, 120);
    result.set("build", run);
    if (fs::is_regular_file(build / "decision.json")) {
      const auto decision = Json::parse(read_file(build / "decision.json"));
      check(decision["catalog_sha256"].text() == pin && decision["goal_sha256"].text() == digest(goal),
            "Boxed file workflow crosses its build decision");
      result.set("selected", decision["selected"]);
      result.set("decision_sha256", s(binding_admission::file_pin(build / "decision.json")));
      result.set("status", decision["status"]);
    }
    if (run["exit"].integer() == 0) {
      const auto fixture = work / "input.json", expected = work / "expected.json";
      const auto program = build / "program";
      check(fs::is_regular_file(program), "Boxed file builder returned no runnable program");
      result.set("program_sha256", s(binding_admission::file_pin(program)));
      result.set("arguments", Json::parse(R"(["INPUT","OUTPUT"])"));
      store_json(fixture, scenario["input"]);
      store_json(expected, scenario["output"]);
      auto ref = [](const fs::path &path) {
        return object({{"path", s(path.string())}, {"sha256", s(binding_admission::file_pin(path))}});
      };
      const auto runtime = boxed_formula_runtime(required_text(catalog, "path"), pin, integration);
      const auto tolerance = boxed_formula_tolerance(integration);
      const auto score = application_case(object({{"input", ref(fixture)}, {"expected", ref(expected)},
          {"format", s("boxed_json")}, {"exit", n(0)}}), program, work / "score", runtime, tolerance);
      const auto wants = scenario["output"]["rows"];
      auto rows = Json::array(), observed = Json::array();
      const auto output = work / "score/output";
      if (score["exit"].integer(-1) == 0 && fs::is_regular_file(output))
        observed = Json::parse(read_file(output))["rows"];
      std::size_t matched = 0;
      for (std::size_t i = 0; i < wants.size(); ++i) {
        const auto want = wants.at(i), actual = i < observed.size() ? observed.at(i) : Json{};
        const bool strict = boxed_formula_equal(want, actual);
        const bool ok = boxed_formula_equal(want, actual, tolerance);
        matched += ok;
        rows.push(object({{"expected", want}, {"observed", actual}, {"matched", b(ok)}, {"strict_match", b(strict)}}));
      }
      const bool passed = wants.size() > 0 && score["matched"].flag();
      result.set("scenario", score);
      result.set("rows", rows);
      result.set("cases", n(wants.size()));
      result.set("passed", n(matched));
      result.set("status", s(passed ? "delivered" : "score_failed"));
      if (passed) consumed = program;
    } else if (result["status"].text() == "selected") {
      result.set("status", s("build_failed"));
      result.set("diagnostic", s(read_file(work / "stderr")));
    }
  } catch (const std::exception &error) {
    result.set("status", s("held"));
    result.set("diagnostic", s(error.what()));
  }
  store_json(work / "observation.json", result);
  if (!retain_program && !consumed.empty()) fs::remove(consumed);
  return result;
}

Json run_application_policy(const Json &policy, const Json &parent, const Json &stage,
                            const std::vector<Json> &members, const fs::path &work) {
  const auto scope = document(policy["applications"]);
  check(scope["schema"].text() == "unllm.bulk-application-policy/1" &&
            scope["sample_rule"].text() == "family-profile-round-robin-sha256/1" &&
            scope["maximum"].integer() == 24 && scope["protected"].is_array() && scope["workflows"].is_array(),
        "Application denominator policy differs");
  const auto cli = absolute_file(scope["cli"]);
  for (const auto &tool : scope["dependencies"].items()) (void)absolute_file(tool);
  fs::create_directory(work);
  const auto previous = profile_root(scope, parent, work / "parent");
  const auto successor = profile_root(scope, stage, work / "stage");
  using Sample = std::pair<std::string, Json>;
  std::map<std::pair<std::string, std::string>, std::vector<Sample>> buckets;
  std::set<std::string> seen;
  const std::map<std::string, std::string> strata{{"number", "0"}, {"text", "1"},
                                                  {"range", "2"}, {"logical_or_other", "3"}};
  for (const auto &member : members) {
    const auto group = member["group"].text(member["binding"]["logical_id"].text());
    if (seen.insert(group).second) {
      const auto shape = strata.find(member["boxed_shape"].text());
      const auto bucket = shape == strata.end()
          ? std::pair{"4/" + member["family"].text(), member["profile"].text()}
          : std::pair{shape->second, std::string{}};
      buckets[bucket].emplace_back(
          sha256("unllm-autonomous-200/applications/1\n" + group), member);
    }
  }
  for (auto &[_, bucket] : buckets)
    std::ranges::sort(bucket, {}, &Sample::first);
  auto protected_results = Json::array(), sample = Json::array();
  bool protected_pass = scope["protected"].size() >= 2;
  for (const auto &task : scope["protected"].items()) {
    const auto name = std::to_string(protected_results.size());
    const auto a = application_arm(task, parent, cli, previous, work / "parent" / ("protected-" + name));
    const auto z = application_arm(task, stage, cli, successor, work / "stage" / ("protected-" + name));
    protected_pass = protected_pass && a["status"].text() == "delivered" && z["status"].text() == "delivered";
    protected_results.push(object({{"id", task["id"]}, {"parent", a}, {"stage", z}}));
  }
  std::size_t improvements = 0, exercised = 0;
  for (std::size_t round = 0; sample.size() < std::min<std::size_t>(24, seen.size()); ++round) {
    for (const auto &[bucket, rows] : buckets) {
      if (round >= rows.size() || sample.size() == 24) continue;
      const auto &[hash, member] = rows[round];
      const auto group = member["group"].text(member["binding"]["logical_id"].text());
      auto row = object({{"group", s(group)}, {"ordering_sha256", s(hash)}, {"family", member["family"]},
                         {"profile", member["profile"]}, {"binding", member["binding"]["logical_id"]},
                         {"member_disposition", member["disposition"]}, {"status", s("no_frozen_application")}});
      auto routes = Json::array();
      std::set<std::string> kinds;
      bool improved = false;
      if (member["boxed_shape"].is_string()) {
        row.set("boxed_shape", member["boxed_shape"]);
        if (member["disposition"].text() != "verified_source_domain") {
          row.set("status", s("held_member"));
          row.set("reason", member["reason"]);
        } else if (!member["boxed_workflow"].is_object()) {
          row.set("status", s("no_frozen_application"));
        } else {
          const auto label = "sample-" + std::to_string(sample.size()) + "-boxed";
          const auto builder = absolute_file(policy["tools"]["boxed_builder"]);
          const auto goal = member["reference"]["goal"], scenario = member["boxed_workflow"];
          const auto integration = document(policy["boxed_integration"]);
          const auto a = run_boxed_workflow(goal, scenario, parent, builder, work / "parent" / label, false, integration);
          const auto z = run_boxed_workflow(goal, scenario, stage, builder, work / "stage" / label, false, integration);
          improved = a["status"].text() == "no_qualified_provider" && z["status"].text() == "delivered" &&
                     equal(z["selected"]["qualified"]["logical_id"], member["binding"]["logical_id"]);
          routes.push(object({{"route", s("structured_boxed_file")}, {"parent", a}, {"stage", z}}));
        }
      }
      for (const auto &candidate : scope["workflows"].items()) {
        if (candidate["group"].text() != group) continue;
        const auto route = required_text(candidate, "route");
        check(kinds.insert(route).second, "Ambiguous frozen application entry");
        const auto label = "sample-" + std::to_string(sample.size()) + "-" + std::to_string(routes.size());
        const auto a = application_arm(candidate, parent, cli, previous, work / "parent" / label);
        const auto z = application_arm(candidate, stage, cli, successor, work / "stage" / label);
        improved = improved || (a["status"].text() != "delivered" && z["status"].text() == "delivered");
        routes.push(object({{"route", s(route)}, {"parent", a}, {"stage", z}}));
      }
      if (routes.size() > 0) {
        row.set("status", s(improved ? "improved" : "compared"));
        row.set("routes", routes);
        ++exercised;
        improvements += improved;
      }
      sample.push(row);
    }
  }
  return object({{"policy", policy["applications"]}, {"all_group_denominator", n(seen.size())},
                 {"sample_denominator", n(sample.size())}, {"sample", sample}, {"sample_exercised", n(exercised)},
                 {"improved", n(improvements)}, {"protected", protected_results}, {"protected_pass", b(protected_pass)}});
}
} // namespace v5::bulk_acceptance

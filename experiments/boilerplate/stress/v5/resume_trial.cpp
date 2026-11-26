#include "incremental_trial_support.h"
#include "object_job.h"
#include <charconv>
#include <csignal>
#include <iostream>

namespace {
using namespace v5;
using namespace v5::incremental_fixture;

struct Launch {
  fs::path origin, rules, executable;
  std::string pin;
};

Json job_request(const Launch &launch, const Project &project,
                 const Build &build, const std::string &rule_bytes, int limit) {
  auto request = Json::object(), sources = Json::object(),
       units = Json::array();
  for (auto [file, _] : project.file_pins.members())
    sources.set(file, Json::string(sha256(read_file(build.dir / file))));
  for (const auto &unit : project.units) {
    auto entry = Json::object();
    entry.set("object", Json::string(unit.object));
    entry.set("inputs_sha256",
              Json::string(digest(
                  scan_inputs(build, unit, project.environment,
                              build.compiler_command(unit.flags), false))));
    units.push(entry);
  }
  request.set("reference_sha256", Json::string(launch.pin));
  request.set("rule_sha256", Json::string(sha256(rule_bytes)));
  request.set("worker_sha256",
              Json::string(sha256(read_file(launch.executable))));
  request.set("environment_sha256", Json::string(digest(project.environment)));
  request.set("attempt_limit", Json::number(limit));
  request.set("sources", sources);
  request.set("units", units);
  return request;
}

void pause_for_parent(const std::string &point) {
  std::cout << point << '\n' << std::flush;
  std::cin.get();
  throw std::runtime_error(
      "Expected the trial supervisor to interrupt the worker");
}

void worker(const Launch &launch, const fs::path &job_dir, int limit,
            const std::string &checkpoint_pin, const std::string &pause) {
  const auto project = admit(launch.origin, launch.pin);
  const auto staged = job_dir / "staged";
  const auto rule_bytes = read_file(launch.rules);
  const auto rules = Json::parse(rule_bytes);
  if (checkpoint_pin.empty()) {
    check(rules["version"].integer() == 1 &&
              rules["revision"].text() == "shared-header-capacity-trim" &&
              rules["compile_accounting"].text() == "reserve-before-compile" &&
              rules["max_verification_attempts"].integer() == 2,
          "Unsupported build job rules");
    check(fs::create_directory(job_dir), "Use a fresh build job directory");
    prepare_tree(project, staged, Revision::reserve_less);
    for (auto [name, _] : project.file_pins.members())
      flush_job_path(staged / name);
    flush_job_path(staged / "bricks", true);
    flush_job_path(staged, true);
    flush_job_path(job_dir.parent_path(), true);
  }
  Build build{staged, project.modules, {}};
  auto request = job_request(launch, project, build, rule_bytes, limit);
  ObjectJob job(job_dir, request, checkpoint_pin);
  auto actions = Json::object();
  for (const auto &unit : project.units) {
    auto action = Json::object();
    const auto record = materialize_object(build, unit, project.environment,
                                           job.prior(), action, [&] {
                                             job.reserve(unit.object);
                                             if (pause == "reserved")
                                               pause_for_parent(pause);
                                           });
    check(record["inputs_sha256"].text() ==
              request["units"].at(build.objects.size())["inputs_sha256"].text(),
          "Job inputs changed while building");
    actions.set(unit.source, action);
    build.objects.push_back(unit.object);
    job.complete(unit.object, record);
    if (pause == "completed")
      pause_for_parent(pause);
  }
  const auto candidate = job.start_verification();
  finish_generation(project, build, candidate, job.snapshot()["objects"],
                    actions);
  if (pause == "before-publish")
    pause_for_parent(pause);
  job.verified(candidate);
}

Args command(const Launch &launch, const fs::path &job, int limit,
             const std::string &checkpoint = {},
             const std::string &pause = "none") {
  return {launch.executable,
          "--worker",
          launch.origin,
          launch.pin,
          launch.rules,
          job,
          std::to_string(limit),
          checkpoint.empty() ? "-" : checkpoint,
          pause};
}

Json checkpoint(const fs::path &job) {
  return Json::parse(read_file(job / "checkpoint.json"));
}

std::string checkpoint_pin(const fs::path &job) {
  return sha256(read_file(job / "checkpoint.json"));
}

void expect_refusal(const Args &args, const fs::path &job,
                    const std::string &diagnostic) {
  const auto before = checkpoint_pin(job);
  const auto result = Process(args).finish(after_ms(60000));
  check(result.exit_code == 1 &&
            result.err.find(diagnostic) != result.err.npos &&
            checkpoint_pin(job) == before && !fs::exists(job / "candidate-1"),
        "Resume refusal did not preserve the checkpoint: " + result.err);
}

std::string interrupt(const Launch &launch, const fs::path &job,
                      const std::string &point, bool check_contention) {
  Process child(command(launch, job, 5, {}, point));
  check(child.line(after_ms(60000)) == point,
        "Worker missed the interruption point");
  const auto pin = checkpoint_pin(job);
  if (check_contention)
    expect_refusal(command(launch, job, 5, pin), job, "already has a writer");
  check(::kill(-child.pid(), SIGKILL) == 0, "Cannot interrupt owned worker");
  const auto result = child.finish(after_ms(5000));
  check(result.exit_code == 128 + SIGKILL && checkpoint_pin(job) == pin,
        "Expected a real process kill with an intact checkpoint");
  return pin;
}

Json run_trial(const Launch &launch, const fs::path &work) {
  const auto project = admit(launch.origin, launch.pin);
  check(fs::create_directory(work), "Use a fresh experiment directory");
  const auto accepted_dir = work / "accepted";
  build_generation(project, accepted_dir, Revision::original);
  const auto accepted = open_prior(accepted_dir);
  const auto accepted_binary = read_file(accepted_dir / "program");
  save(accepted_dir / "user-notes.txt", "user-authored test note\n");

  const auto job = work / "interrupted";
  const auto pin = interrupt(launch, job, "completed", true);
  const auto paused = checkpoint(job);
  check(paused["attempts_spent"].integer() == 1 &&
            paused["objects"].size() == 1 && !fs::exists(job / "candidate-1"),
        "Wrong first checkpoint");
  save(work / "stopped-checkpoint.json", canonical(paused));

  auto changed_rules = launch;
  changed_rules.rules = work / "changed-rules.json";
  auto replacement = Json::parse(read_file(launch.rules));
  replacement.set("version", Json::number(2));
  save(changed_rules.rules, canonical(replacement));
  expect_refusal(command(changed_rules, job, 5, pin), job,
                 "Checkpoint inputs or rules are incompatible");
  expect_refusal(command(launch, job, 6, pin), job,
                 "Checkpoint inputs or rules are incompatible");

  const auto wrong_source = work / "changed-source";
  fs::copy(job, wrong_source, fs::copy_options::recursive);
  const auto header = wrong_source / "staged" / shared_header;
  save(header, read_file(header) + "\n// incompatible source fixture\n");
  expect_refusal(command(launch, wrong_source, 5, pin), wrong_source,
                 "Checkpoint inputs or rules are incompatible");

  const auto wrong_checkpoint = work / "changed-checkpoint";
  fs::copy(job, wrong_checkpoint, fs::copy_options::recursive);
  auto edited = checkpoint(wrong_checkpoint);
  edited.set("attempts_spent", Json::number(0));
  save(wrong_checkpoint / "checkpoint.json", canonical(edited));
  expect_refusal(command(launch, wrong_checkpoint, 5, pin), wrong_checkpoint,
                 "Digest mismatch");

  run(command(launch, job, 5, pin));
  const auto finished = checkpoint(job);
  const auto ready = job / required_text(finished, "verified_candidate");
  check(finished["status"].text() == "verified" &&
            finished["attempts_spent"].integer() == 5 &&
            finished["verification_attempts"].integer() == 1 &&
            finished["verified_manifest_sha256"].text() ==
                sha256(read_file(ready / "manifest.json")),
        "Resumed job published an invalid state");
  const auto resume_actions = Json::parse(read_file(ready / "actions.json"));
  check_compiled(resume_actions,
                 {"step_1.cpp", "step_2.cpp", "step_3.cpp", "app.cpp"});
  check(resume_actions["step_0.cpp"]["action"].text() == "reused",
        "Checkpoint object did not survive");
  build_generation(project, work / "clean", Revision::reserve_less);
  same_build(open_prior(ready), open_prior(work / "clean"));

  const auto publish_job = work / "interrupted-publication";
  const auto publish_pin =
      interrupt(launch, publish_job, "before-publish", false);
  const auto staged = checkpoint(publish_job);
  check(staged["status"].text() == "running" &&
            staged["verified_candidate"].null() &&
            staged["verification_attempts"].integer() == 1 &&
            fs::is_regular_file(publish_job / "candidate-1/manifest.json"),
        "The pre-publication candidate appeared as accepted");
  save(work / "pre-publication-checkpoint.json", canonical(staged));
  run(command(launch, publish_job, 5, publish_pin));
  const auto published = checkpoint(publish_job);
  check(published["status"].text() == "verified" &&
            published["attempts_spent"].integer() == 5 &&
            published["verification_attempts"].integer() == 2 &&
            published["verified_candidate"].text() == "candidate-2",
        "Could not publish from verified objects after interruption");
  const auto published_dir = publish_job / "candidate-2";
  check_compiled(Json::parse(read_file(published_dir / "actions.json")), {});
  same_build(open_prior(published_dir), open_prior(ready));

  const auto spent_job = work / "interrupted-reservation";
  const auto spent_pin = interrupt(launch, spent_job, "reserved", false);
  const auto reserved = checkpoint(spent_job);
  check(reserved["attempts_spent"].integer() == 1 &&
            reserved["objects"].size() == 0,
        "In-flight reservation was not durable");
  save(work / "reserved-checkpoint.json", canonical(reserved));
  const auto exhausted =
      Process(command(launch, spent_job, 5, spent_pin)).finish(after_ms(60000));
  const auto spent = checkpoint(spent_job);
  check(exhausted.exit_code == 3 && spent["status"].text() == "exhausted" &&
            spent["attempts_spent"].integer() == 5 &&
            spent["objects"].size() == 4 &&
            spent["verification_attempts"].integer() == 0 &&
            !fs::exists(spent_job / "candidate-1"),
        "Restart reset the compile budget");
  check(accepted_binary == read_file(accepted_dir / "program") &&
            canonical(accepted.manifest) ==
                read_file(accepted_dir / "manifest.json") &&
            read_file(accepted_dir / "user-notes.txt") ==
                "user-authored test note\n",
        "Resuming or failing the job changed accepted artifacts");

  auto receipt = Json::object();
  receipt.set("interruption_signal", Json::number(SIGKILL));
  receipt.set("checkpoint_completed_objects",
              Json::number(paused["objects"].size()));
  receipt.set("resumed_actions", resume_actions);
  receipt.set("resumed_total_compile_attempts", finished["attempts_spent"]);
  receipt.set("publication_resume_compiles", Json::number(0));
  receipt.set("publication_verification_attempts",
              published["verification_attempts"]);
  receipt.set("reservation_control_attempts", spent["attempts_spent"]);
  receipt.set("reservation_control_completed",
              Json::number(spent["objects"].size()));
  receipt.set("verification_manifest_sha256",
              finished["verified_manifest_sha256"]);
  receipt.set("executable_sha256",
              open_prior(ready).manifest["executable_sha256"]);
  receipt.set(
      "refused",
      Json::parse(
          R"(["concurrent_writer","changed_rules","changed_budget","changed_source","changed_checkpoint"])"));
  receipt.set("accepted_and_user_sources_preserved", Json::boolean(true));
  return receipt;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 9 && std::string_view(argv[1]) == "--worker") {
    const Launch launch{fs::canonical(argv[2]), fs::canonical(argv[4]),
                        fs::canonical("/proc/self/exe"), argv[3]};
    const std::string budget = argv[6], pin = argv[7], pause = argv[8];
    int value = 0;
    const auto [end, err] =
        std::from_chars(budget.data(), budget.data() + budget.size(), value);
    check(err == std::errc{} && end == budget.data() + budget.size() &&
              value >= 1 && value <= 32,
          "Invalid compile attempt budget");
    check(pause == "none" || pause == "completed" || pause == "reserved" ||
              pause == "before-publish",
          "Invalid interruption control");
    worker(launch, fs::absolute(argv[5]), value, pin == "-" ? "" : pin, pause);
    return 0;
  }
  check(argc == 4,
        "Usage: v5-resume-trial H3_INPUT_DIR RECEIPT_SHA NEW_DIRECTORY");
  const Launch launch{
      fs::canonical(argv[1]),
      fs::path(UNLLM_SOURCE_DIR) /
          "experiments/boilerplate/stress/v5/h3a_checkpoint_rules.json",
      fs::canonical("/proc/self/exe"), argv[2]};
  const auto work = fs::absolute(argv[3]);
  const auto receipt = run_trial(launch, work);
  save(work / "receipt.json", canonical(receipt));
  std::cout
      << "Resumed after SIGKILL with one object reused and four compiled. "
      << "Clean build matched, five refusal controls passed, and an in-flight "
         "charge survived.\n";
  return 0;
} catch (const BuildBudgetExhausted &error) {
  std::cerr << error.what() << '\n';
  return 3;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

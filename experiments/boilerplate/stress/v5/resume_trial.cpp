#include "incremental_trial_support.h"
#include "object_job.h"
#include <charconv>
#include <csignal>
#include <fstream>
#include <iostream>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>

namespace {
using namespace v5;
using namespace v5::incremental_fixture;

volatile std::sig_atomic_t cancellation_signal = 0;

void signal_cancellation(int) { cancellation_signal = 1; }
bool cancelled() { return cancellation_signal != 0; }

void check_cancellation() {
  if (cancelled())
    throw ProcessCancelled("Build job cancelled");
}

void install_cancellation() {
  struct sigaction handler{};
  handler.sa_handler = signal_cancellation;
  sigemptyset(&handler.sa_mask);
  check(sigaction(SIGTERM, &handler, nullptr) == 0 &&
            sigaction(SIGINT, &handler, nullptr) == 0 &&
            prctl(PR_SET_CHILD_SUBREAPER, 1L, 0L, 0L, 0L) == 0,
        "Cannot install worker cancellation");
}

void reap_compiler_children() {
  // Process terminates the compiler group and reaps its leader. The worker
  // owns any reparented frontends or assemblers as a Linux subreaper.
  const auto deadline = after_ms(3000);
  while (std::chrono::steady_clock::now() < deadline) {
    const auto pid = waitpid(-1, nullptr, WNOHANG);
    if (pid < 0 && errno == ECHILD)
      return;
    check(pid >= 0 || errno == EINTR, "Cannot reap compiler subprocesses");
    if (pid == 0)
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  throw std::runtime_error("Compiler subprocesses did not stop");
}

constexpr char gate_name[] = "cancellation-gate.hpp";

ProcessResult compile_with_limits(Args args, const fs::path &directory,
                                  int timeout_ms, bool hold_frontend) {
  if (hold_frontend) {
    check(::mkfifo((directory / gate_name).c_str(), 0600) == 0,
          "Cannot create compiler fixture gate");
    args.insert(args.end(), {"-include", gate_name});
  }
  try {
    const auto deadline = after_ms(timeout_ms);
    Process compiler(args, directory);
    if (hold_frontend)
      std::cout << "compiler " << compiler.pid() << '\n' << std::flush;
    auto result = compiler.finish(deadline, cancelled);
    check(!hold_frontend, "Compiler passed the interruption fixture gate");
    return result;
  } catch (...) {
    if (hold_frontend)
      fs::remove(directory / gate_name);
    throw;
  }
}

struct Launch {
  fs::path origin, rules, executable;
  std::string pin;
};

Json job_request(const Launch &launch, const Project &project,
                 const Build &build, const std::string &rule_bytes, int limit,
                 int failure_limit, int timeout_ms) {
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
  request.set("identical_compile_failure_limit", Json::number(failure_limit));
  request.set("compile_timeout_ms", Json::number(timeout_ms));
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
  if (!checkpoint_pin.empty())
    resumable_checkpoint(job_dir, checkpoint_pin);
  const auto project = admit(launch.origin, launch.pin);
  const auto staged = job_dir / "staged";
  const auto rule_bytes = read_file(launch.rules);
  const auto rules = Json::parse(rule_bytes);
  const auto failure_limit = rules["identical_compile_failure_limit"].integer();
  check(failure_limit >= 1 && failure_limit <= 8,
        "Invalid repeated compile failure limit");
  const auto timeout_ms = rules["compile_timeout_ms"].integer();
  check(timeout_ms >= 1 && timeout_ms <= 60000, "Invalid compiler deadline");
  if (checkpoint_pin.empty()) {
    const auto revision = rules["revision"].text();
    check(rules["version"].integer() == 1 &&
              (revision == "shared-header-capacity-trim" ||
               revision == "shared-header-seeded-failure") &&
              rules["compile_accounting"].text() == "reserve-before-compile" &&
              rules["max_verification_attempts"].integer() == 2,
          "Unsupported build job rules");
    check(fs::create_directory(job_dir), "Use a fresh build job directory");
    prepare_tree(project, staged,
                 revision == "shared-header-seeded-failure"
                     ? Revision::deliberately_invalid
                     : Revision::reserve_less);
    for (auto [name, _] : project.file_pins.members())
      flush_job_path(staged / name);
    flush_job_path(staged / "bricks", true);
    flush_job_path(staged, true);
    flush_job_path(job_dir.parent_path(), true);
  }
  Build build{staged, project.modules, {}};
  auto request = job_request(launch, project, build, rule_bytes, limit,
                             static_cast<int>(failure_limit),
                             static_cast<int>(timeout_ms));
  ObjectJob job(job_dir, request, checkpoint_pin);
  auto actions = Json::object();
  try {
    for (const auto &unit : project.units) {
      check_cancellation();
      auto action = Json::object();
      const auto record = materialize_object(
          build, unit, project.environment, job.prior(), action,
          [&] {
            check_cancellation();
            job.reserve(unit.object);
            if (pause == "reserved")
              pause_for_parent(pause);
          },
          [&](Args args, const fs::path &directory) {
            return compile_with_limits(
                std::move(args), directory, static_cast<int>(timeout_ms),
                pause == "active-compile" && unit.object == "step_1.o");
          });
      check(
          record["inputs_sha256"].text() ==
              request["units"].at(build.objects.size())["inputs_sha256"].text(),
          "Job inputs changed while building");
      actions.set(unit.source, action);
      build.objects.push_back(unit.object);
      job.complete(unit.object, record);
      if (pause == "completed")
        pause_for_parent(pause);
    }
    check_cancellation();
    const auto candidate = job.start_verification();
    finish_generation(project, build, candidate, job.snapshot()["objects"],
                      actions);
    if (pause == "before-publish")
      pause_for_parent(pause);
    check_cancellation();
    job.verified(candidate);
  } catch (const ObjectBuildDeadline &error) {
    const auto unit = request["units"].at(build.objects.size());
    check(error.inputs_sha256 == unit["inputs_sha256"].text(),
          "Job inputs changed before the compile deadline");
    reap_compiler_children();
    flush_job_path(staged, true);
    job.compile_timed_out(required_text(unit, "object"), error.inputs_sha256);
    throw;
  } catch (const ProcessCancelled &) {
    reap_compiler_children();
    flush_job_path(staged, true);
    job.cancel();
    throw;
  } catch (const ObjectBuildFailure &error) {
    const auto unit = request["units"].at(build.objects.size());
    check(error.inputs_sha256 == unit["inputs_sha256"].text(),
          "Job inputs changed before the failed compile");
    flush_job_path(staged, true);
    job.compile_failed(required_text(unit, "object"), error.inputs_sha256,
                       error.exit_code, error.what());
    throw;
  }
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
struct FrontendGate {
  int writer = -1;
  pid_t frontend = -1;
  ~FrontendGate() {
    if (writer >= 0)
      ::close(writer);
  }
};

pid_t compiler_pid(const std::string &line) {
  constexpr std::string_view prefix = "compiler ";
  pid_t compiler = 0;
  check(line.starts_with(prefix), "Missing owned compiler notification");
  const auto [end, error] = std::from_chars(
      line.data() + prefix.size(), line.data() + line.size(), compiler);
  check(error == std::errc{} && end == line.data() + line.size() &&
            compiler > 0 && getpgid(compiler) == compiler,
        "Expected an owned compiler process group");
  return compiler;
}

void hold_active_frontend(const fs::path &gate_path, pid_t compiler,
                          const fs::path &expected_frontend,
                          FrontendGate &gate) {
  const auto id = std::to_string(compiler);
  const auto children = "/proc/" + id + "/task/" + id + "/children";
  const auto deadline = after_ms(5000);
  while (std::chrono::steady_clock::now() < deadline) {
    if (gate.writer < 0) {
      // An open writer with no data keeps the real frontend waiting for input.
      gate.writer =
          ::open(gate_path.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
      check(gate.writer >= 0 || errno == ENXIO, "Cannot hold compiler input");
    }
    if (gate.writer >= 0) {
      std::ifstream child_list(children);
      for (pid_t pid; child_list >> pid;) {
        std::error_code error;
        if (getpgid(pid) == compiler &&
            fs::equivalent("/proc/" + std::to_string(pid) + "/exe",
                           expected_frontend, error)) {
          gate.frontend = pid;
          return;
        }
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  throw std::runtime_error("The GCC frontend never reached the gate");
}

bool process_gone(pid_t pid) { return ::kill(pid, 0) == -1 && errno == ESRCH; }

Json interrupted_compile_trial(const Launch &launch, const fs::path &work,
                               bool deadline_trial) {
  const auto project = admit(launch.origin, launch.pin);
  check(fs::create_directory(work),
        "Use a fresh compiler interruption directory");
  const auto accepted = work / "accepted";
  build_generation(project, accepted, Revision::original);
  const auto previous = open_prior(accepted);
  const auto previous_binary = read_file(accepted / "program");
  const std::string user_note = deadline_trial
                                    ? "user-authored deadline note\n"
                                    : "user-authored cancellation note\n";
  save(accepted / "user-notes.txt", user_note);

  constexpr int timeout_ms = 5000;
  const int limit = deadline_trial ? 7 : 6;
  auto trial = launch;
  if (deadline_trial) {
    trial.rules = work / "deadline-rules.json";
    auto rules = Json::parse(read_file(launch.rules));
    rules.set("compile_timeout_ms", Json::number(timeout_ms));
    save(trial.rules, canonical(rules));
  }

  auto frontend_path = run({"c++", "-print-prog-name=cc1plus"});
  check(!frontend_path.empty() && frontend_path.back() == '\n',
        "Missing GCC frontend path");
  frontend_path.pop_back();
  const auto job = work / "job";
  const auto staged = job / "staged";
  const std::string reason = deadline_trial ? "deadline" : "cancelled";
  auto stop_compile = [&](const std::string &prefix, int spent,
                          const std::string &pin = {}) {
    Process child(command(trial, job, limit, pin, "active-compile"));
    const auto compiler = compiler_pid(child.line(after_ms(60000)));
    const auto observed = std::chrono::steady_clock::now();
    check(compiler != child.pid(), "Worker and compiler groups coincide");
    FrontendGate gate;
    hold_active_frontend(staged / gate_name, compiler, frontend_path, gate);
    const auto active = checkpoint(job);
    check(active["status"].text() == "running" &&
              active["attempts_spent"].integer() == spent &&
              active["objects"].size() == 1 &&
              active["active_object"].text() == "step_1.o",
          "Expected one completed object and one live compile reservation");
    save(work / (prefix + "active-checkpoint.json"), canonical(active));
    const auto unfinished = staged / "step_1.o.pending";
    check(!fs::exists(unfinished),
          "Expected no object output at the input gate");
    save(unfinished, "seeded incomplete object\n");

    if (!deadline_trial)
      check(::kill(child.pid(), SIGTERM) == 0, "Cannot request cancellation");
    const auto stopped = child.finish(after_ms(10000));
    const auto saved = checkpoint(job);
    check(stopped.exit_code == (deadline_trial ? 6 : 4) &&
              process_gone(compiler) && process_gone(gate.frontend) &&
              saved["attempts_spent"].integer() == spent &&
              saved["active_object"].null() && saved["objects"].size() == 1 &&
              !saved["objects"].contains("step_1.o") &&
              !fs::exists(unfinished) && !fs::exists(staged / "step_1.o") &&
              !fs::exists(staged / gate_name) &&
              !fs::exists(job / "candidate-1"),
          "Compiler interruption did not stop the process or seal the staged "
          "state: " +
              stopped.err);
    if (deadline_trial) {
      const auto event = saved["last_compile_timeout"];
      check(saved["status"].text() == "paused" &&
                saved["stop_reason"].text() == "compile_deadline" &&
                saved["compile_failure"].null() &&
                event["object"].text() == "step_1.o" &&
                event["inputs_sha256"].text() ==
                    saved["request"]["units"].at(1)["inputs_sha256"].text() &&
                event["attempt"].integer() == spent &&
                event["timeout_ms"].integer() == timeout_ms,
            "A compiler deadline was recorded as a compiler diagnostic");
      const auto wall_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now() - observed)
              .count();
      save(work / (prefix + "observed-ms.txt"), std::to_string(wall_ms) + "\n");
    } else {
      check(saved["status"].text() == "cancelled" &&
                saved["cancelled_object"].text() == "step_1.o",
            "Worker did not save a cancelled checkpoint");
    }
    save(work / (prefix + reason + "-checkpoint.json"), canonical(saved));
    save(work / (prefix + "worker-" + reason + ".stderr"), stopped.err);
    return saved;
  };
  const auto first = stop_compile("", 2);
  if (deadline_trial) {
    auto changed = trial;
    changed.rules = work / "changed-deadline-rules.json";
    auto rule = Json::parse(read_file(trial.rules));
    rule.set("compile_timeout_ms", Json::number(timeout_ms + 1000));
    save(changed.rules, canonical(rule));
    expect_refusal(command(changed, job, limit, checkpoint_pin(job)), job,
                   "Checkpoint inputs or rules are incompatible");
    stop_compile("repeat-", 3, checkpoint_pin(job));
  }

  run(command(trial, job, limit, checkpoint_pin(job)));
  const auto finished = checkpoint(job);
  check(finished["status"].text() == "verified" &&
            finished["attempts_spent"].integer() == limit &&
            finished["verification_attempts"].integer() == 1,
        "Resume lost a charged attempt or failed to verify");
  if (deadline_trial)
    check(
        finished["compile_failure"].null() && finished["stop_reason"].null() &&
            finished["last_compile_timeout"]["attempt"].integer() == 3,
        "Successful resume lost the timeout record or retained a stop reason");
  const auto publish = job / required_text(finished, "verified_candidate");
  const auto actions = Json::parse(read_file(publish / "actions.json"));
  check_compiled(actions,
                 {"step_1.cpp", "step_2.cpp", "step_3.cpp", "app.cpp"});
  const auto clean = work / "clean";
  build_generation(project, clean, Revision::reserve_less);
  same_build(open_prior(publish), open_prior(clean));
  check(previous_binary == read_file(accepted / "program") &&
            canonical(previous.manifest) ==
                read_file(accepted / "manifest.json") &&
            read_file(accepted / "user-notes.txt") == user_note,
        "Compiler interruption or resume changed the accepted generation");

  auto receipt = Json::object();
  if (deadline_trial) {
    receipt.set("compile_timeout_ms", Json::number(timeout_ms));
    receipt.set("deadlines", Json::number(2));
    receipt.set("attempts_at_first_deadline", first["attempts_spent"]);
    receipt.set("last_compile_timeout", finished["last_compile_timeout"]);
    receipt.set("changed_deadline_refused", Json::boolean(true));
    receipt.set("compile_diagnostic_counter_untouched", Json::boolean(true));
  } else {
    receipt.set("signal", Json::number(SIGTERM));
    receipt.set("attempts_at_cancel", first["attempts_spent"]);
  }
  receipt.set("worker_exit", Json::number(deadline_trial ? 6 : 4));
  receipt.set("owned_gcc_driver_and_frontend_reaped", Json::boolean(true));
  receipt.set("seeded_incomplete_object_discarded", Json::boolean(true));
  receipt.set("total_attempts", finished["attempts_spent"]);
  receipt.set("resumed_actions", actions);
  receipt.set("manifest_sha256", finished["verified_manifest_sha256"]);
  receipt.set("executable_sha256",
              open_prior(publish).manifest["executable_sha256"]);
  receipt.set("accepted_and_user_notes_preserved", Json::boolean(true));
  return receipt;
}

Json no_progress_trial(const Launch &launch, const fs::path &work) {
  const auto project = admit(launch.origin, launch.pin);
  check(fs::create_directory(work), "Use a fresh no-progress directory");
  const auto accepted_dir = work / "accepted";
  build_generation(project, accepted_dir, Revision::original);
  const auto accepted = open_prior(accepted_dir);
  const auto accepted_binary = read_file(accepted_dir / "program");
  save(accepted_dir / "user-notes.txt", "user-authored no-progress note\n");

  auto invalid = launch;
  invalid.rules = work / "failure-rules.json";
  auto rules = Json::parse(read_file(launch.rules));
  rules.set("revision", Json::string("shared-header-seeded-failure"));
  rules.set("identical_compile_failure_limit", Json::number(2));
  save(invalid.rules, canonical(rules));

  const auto job = work / "job";
  auto expect_failure = [&](const fs::path &path, int limit) {
    const auto result =
        Process(command(invalid, path, limit)).finish(after_ms(60000));
    const auto saved = checkpoint(path);
    const auto failure = saved["compile_failure"];
    check(result.exit_code == 1 && saved["status"].text() == "running" &&
              saved["attempts_spent"].integer() == 2 &&
              saved["objects"].size() == 1 &&
              saved["objects"].contains("step_0.o") &&
              saved["active_object"].null() &&
              failure["object"].text() == "step_1.o" &&
              failure["exit_code"].integer() == 1 &&
              failure["consecutive"].integer() == 1 &&
              failure["inputs_sha256"].text() ==
                  saved["request"]["units"].at(1)["inputs_sha256"].text() &&
              failure["diagnostic"].text().find("H3a seeded compile failure") !=
                  std::string::npos &&
              failure["diagnostic_sha256"].text() ==
                  sha256(failure["diagnostic"].text()) &&
              !fs::exists(path / "staged/step_1.o.pending"),
          "Initial compiler failure did not retain a resumable diagnostic");
    return saved;
  };
  constexpr int limit = 8;
  const auto first = expect_failure(job, limit);
  save(work / "first-failure-checkpoint.json", canonical(first));
  const auto again = Process(command(invalid, job, limit, checkpoint_pin(job)))
                         .finish(after_ms(60000));
  const auto blocked = checkpoint(job);
  const auto failure = blocked["compile_failure"];
  check(again.exit_code == 5 && blocked["status"].text() == "blocked" &&
            blocked["stop_reason"].text() ==
                "identical_compile_failure_limit" &&
            blocked["attempts_spent"].integer() == 3 &&
            blocked["verification_attempts"].integer() == 0 &&
            blocked["active_object"].null() &&
            failure["consecutive"].integer() == 2 &&
            failure["key_sha256"].text() ==
                first["compile_failure"]["key_sha256"].text() &&
            failure["diagnostic"].text() ==
                first["compile_failure"]["diagnostic"].text() &&
            canonical(blocked["objects"]) == canonical(first["objects"]) &&
            !fs::exists(job / "staged/step_1.o") &&
            !fs::exists(job / "staged/step_1.o.pending") &&
            !fs::exists(job / "candidate-1"),
        "Repeated compiler failure did not block the job before its budget "
        "expired");
  save(work / "second-failure.stderr", again.err);

  const auto pin = checkpoint_pin(job);
  auto reopen = command(invalid, job, limit, pin);
  // The executable is absolute. A missing compiler on PATH confirms that
  // reopening an already blocked job never reaches toolchain probing.
  reopen.insert(reopen.begin(),
                {"/usr/bin/env", "PATH=/no-compiler-for-blocked-control"});
  const auto refused = Process(reopen).finish(after_ms(10000));
  check(refused.exit_code == 5 &&
            refused.err.starts_with("Build checkpoint blocked") &&
            checkpoint_pin(job) == pin,
        "A blocked job accepted another try");
  save(work / "blocked-resume.stderr", refused.err);

  const auto limited = work / "limited-job";
  const auto limited_first = expect_failure(limited, 2);
  const auto exhausted =
      Process(command(invalid, limited, 2, checkpoint_pin(limited)))
          .finish(after_ms(60000));
  const auto limited_state = checkpoint(limited);
  check(exhausted.exit_code == 3 &&
            limited_state["status"].text() == "exhausted" &&
            limited_state["attempts_spent"].integer() == 2 &&
            canonical(limited_state["compile_failure"]) ==
                canonical(limited_first["compile_failure"]) &&
            !fs::exists(limited / "candidate-1"),
        "Resume exceeded its original compile budget");
  check(accepted_binary == read_file(accepted_dir / "program") &&
            canonical(accepted.manifest) ==
                read_file(accepted_dir / "manifest.json") &&
            read_file(accepted_dir / "user-notes.txt") ==
                "user-authored no-progress note\n",
        "Blocked job changed the accepted generation");

  auto receipt = Json::object();
  receipt.set("first_failure_attempts", first["attempts_spent"]);
  receipt.set("blocked_attempts", blocked["attempts_spent"]);
  receipt.set("compile_attempt_limit", Json::number(limit));
  receipt.set("consecutive", failure["consecutive"]);
  receipt.set("failure_key_sha256", failure["key_sha256"]);
  receipt.set("diagnostic_sha256", failure["diagnostic_sha256"]);
  receipt.set("blocked_resume_exit", Json::number(refused.exit_code));
  receipt.set("budget_control_attempts", limited_state["attempts_spent"]);
  receipt.set("accepted_and_user_notes_preserved", Json::boolean(true));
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
              pause == "before-publish" || pause == "active-compile",
          "Invalid interruption control");
    install_cancellation();
    worker(launch, fs::absolute(argv[5]), value, pin == "-" ? "" : pin, pause);
    return 0;
  }
  const bool cancel_trial =
      argc == 5 && std::string_view(argv[1]) == "--cancel-trial";
  const bool failure_trial =
      argc == 5 && std::string_view(argv[1]) == "--no-progress-trial";
  const bool deadline_trial =
      argc == 5 && std::string_view(argv[1]) == "--deadline-trial";
  if (cancel_trial || failure_trial || deadline_trial) {
    --argc;
    ++argv;
  }
  check(argc == 4,
        "Usage: v5-resume-trial "
        "[--cancel-trial|--deadline-trial|--no-progress-trial] H3_INPUT_DIR "
        "RECEIPT_SHA NEW_DIRECTORY");
  const Launch launch{
      fs::canonical(argv[1]),
      fs::path(UNLLM_SOURCE_DIR) /
          "experiments/boilerplate/stress/v5/h3a_checkpoint_rules.json",
      fs::canonical("/proc/self/exe"), argv[2]};
  const auto work = fs::absolute(argv[3]);
  const auto receipt =
      failure_trial ? no_progress_trial(launch, work)
      : (cancel_trial || deadline_trial)
          ? interrupted_compile_trial(launch, work, deadline_trial)
          : run_trial(launch, work);
  save(work / "receipt.json", canonical(receipt));
  if (failure_trial)
    std::cout << "Blocked the job after two identical compiler diagnostics. "
                 "Accepted build and attempt accounting remained intact.\n";
  else if (deadline_trial)
    std::cout
        << "Two compiler deadlines paused the job. Both charges survived, "
           "and the resumed build matched clean output.\n";
  else if (cancel_trial)
    std::cout
        << "Cancelled a live GCC driver and frontend, retained the charge, "
           "and resumed to an exact clean-build match.\n";
  else
    std::cout
        << "Resumed after SIGKILL with one object reused and four compiled. "
        << "Clean build matched, five refusal controls passed, and an "
           "in-flight "
           "charge survived.\n";
  return 0;
} catch (const ObjectBuildDeadline &error) {
  std::cerr << error.what() << '\n';
  return 6;
} catch (const BuildNoProgress &error) {
  std::cerr << error.what() << '\n';
  return 5;
} catch (const ProcessCancelled &error) {
  std::cerr << error.what() << '\n';
  return 4;
} catch (const BuildBudgetExhausted &error) {
  std::cerr << error.what() << '\n';
  return 3;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

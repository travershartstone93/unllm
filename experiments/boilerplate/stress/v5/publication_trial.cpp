#include "project_revision.h"
#include <csignal>
#include <iostream>
#include <string_view>

namespace {
using namespace v5;

struct Trial {
  fs::path archive, work, executable;
  std::string parent, candidate;
};

void initialize(const Trial &trial, const fs::path &root) {
  const auto source = trial.archive / "generated-project";
  ProjectRevisionStore from(source), target(root);
  fs::copy(from.directory(trial.parent), target.directory(trial.parent),
           fs::copy_options::recursive);
  fs::copy(from.directory(trial.candidate), root / "staged/ready",
           fs::copy_options::recursive);
  fs::copy_file(source / "current.json", root / "current.json");
  fs::copy_file(source / "user-notes.txt", root / "user-notes.txt");
}

Args publish_command(const Trial &trial, const fs::path &root,
                     std::string_view point) {
  return {trial.executable, "--publish",     root,
          trial.parent,     trial.candidate, std::string(point)};
}

Args resume_command(const Trial &trial, const fs::path &root,
                    const std::string &intent) {
  return {"/usr/bin/env",
          "PATH=" + (trial.work / "empty-path").string(),
          trial.executable,
          "--activate",
          root,
          intent};
}

void refused(const Trial &trial, const fs::path &root,
             const std::string &intent, const std::string &diagnostic) {
  const auto previous = read_file(root / "current.json");
  const auto result =
      Process(resume_command(trial, root, intent)).finish(after_ms(5000));
  check(result.exit_code == 1 && result.err == diagnostic + "\n" &&
            read_file(root / "current.json") == previous,
        "Expected publication refusal: " + diagnostic + "\n" + result.err);
}

Json verify_behavior(const fs::path &exe, const fs::path &dir,
                     const Json &fixture, const std::string &setting) {
  fs::create_directory(dir);
  auto verdicts = Json::object();
  for (auto file : fixture["fixtures"].items()) {
    const auto name = required_text(file, "name");
    const auto path = dir / name;
    fs::create_directory(path);
    const auto actual = execute(exe, path, file["input"].text());
    check(file[setting].is_string() && actual == file[setting].text(),
          "Active program differs from the fixed file oracle: " + setting);
    verdicts.set(name, Json::string(sha256(actual)));
  }
  return verdicts;
}

Json run_trial(const Trial &trial, const Json &fixture) {
  const auto live = trial.work / "interrupted";
  const auto clean = trial.work / "clean";
  initialize(trial, live);
  initialize(trial, clean);
  fs::create_directory(trial.work / "empty-path");
  ProjectRevisionStore store(live);
  const auto before = read_file(live / "current.json");
  const auto note = read_file(live / "user-notes.txt");

  Process publisher(publish_command(trial, live, "hold"));
  const auto intent = publisher.line(after_ms(5000));
  check(intent.size() == 64 &&
            intent.find_first_not_of("0123456789abcdef") == std::string::npos,
        "Publisher did not reach the sealed checkpoint");
  const auto intent_file = fs::path("publications") / (intent + ".json");
  const auto pending = pinned_json(live / intent_file, intent);
  const auto sealed = store.directory(trial.candidate);
  check(pending["previous_pointer_sha256"].text() == sha256(before) &&
            pending["parent_revision_sha256"].text() == trial.parent &&
            pending["revision_sha256"].text() == trial.candidate &&
            store.current() == trial.parent &&
            !fs::exists(live / "staged/ready") &&
            fs::exists(sealed / "revision.json"),
        "Publisher did not leave a sealed candidate and the original pointer");
  store.open(trial.candidate);
  refused(trial, live, intent, "Build job already has a writer");
  check(::kill(-publisher.pid(), SIGKILL) == 0, "Cannot stop owned publisher");
  const auto killed = publisher.finish(after_ms(5000));
  check(killed.exit_code == 128 + SIGKILL &&
            read_file(live / "current.json") == before,
        "Unexpected publisher exit or pointer change");
  const auto parent_checks =
      verify_behavior(store.directory(trial.parent) / "project/program",
                      trial.work / "while-interrupted", fixture, "empty");

  const auto bad_intent = trial.work / "changed-intent";
  fs::copy(live, bad_intent, fs::copy_options::recursive);
  const auto edited = bad_intent / intent_file;
  save(edited, read_file(edited) + " ");
  refused(trial, bad_intent, intent,
          "Digest mismatch for " + intent_file.filename().string());

  const auto missing = trial.work / "missing-artifact";
  fs::copy(live, missing, fs::copy_options::recursive);
  fs::rename(missing / "revisions" / trial.candidate / "project/program",
             missing / "withheld-program");
  refused(trial, missing, intent, "Missing revision artifact: project/program");

  const auto unsealed = trial.work / "missing-candidate";
  fs::copy(live, unsealed, fs::copy_options::recursive);
  fs::rename(unsealed / "revisions" / trial.candidate,
             unsealed / "staged/ready");
  refused(trial, unsealed, intent,
          "Verified publication candidate is not sealed");

  check(run(resume_command(trial, live, intent)) == "activated\n",
        "Fresh worker could not finish publication");
  const auto active = read_file(live / "current.json");
  check(run(publish_command(trial, clean, "complete")) ==
                trial.candidate + "\n" &&
            active == read_file(clean / "current.json") &&
            read_file(live / intent_file) == read_file(clean / intent_file) &&
            store.current() == trial.candidate &&
            read_file(sealed / "revision.json") ==
                read_file(clean / "revisions" / trial.candidate /
                          "revision.json"),
        "Recovered publication differs from uninterrupted publication");
  const auto revised_checks =
      verify_behavior(sealed / "project/program", trial.work / "after-restart",
                      fixture, "literal");
  check(run(resume_command(trial, live, intent)) == "already-active\n" &&
            read_file(live / "current.json") == active,
        "Repeating a completed publication changed the pointer");
  check(store.rollback(trial.candidate) == trial.parent &&
            store.current() == trial.parent,
        "Could not roll back recovered publication");
  refused(trial, live, intent, "Publication intent is stale");
  const auto restored_checks =
      verify_behavior(store.directory(trial.parent) / "project/program",
                      trial.work / "after-rollback", fixture, "empty");
  check(canonical(restored_checks) == canonical(parent_checks) &&
            read_file(live / "user-notes.txt") == note,
        "Rollback changed behavior or user-owned files");

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.publication-recovery-trial/1"));
  receipt.set("intent_sha256", Json::string(intent));
  receipt.set("intent", pending);
  receipt.set("signal", Json::number(SIGKILL));
  receipt.set("worker_exit", Json::number(killed.exit_code));
  receipt.set("recovered_pointer", Json::parse(active));
  receipt.set("rolled_back_pointer",
              Json::parse(read_file(live / "current.json")));
  receipt.set("clean_pointer_match", Json::boolean(true));
  receipt.set("already_active_retry", Json::string("no_change"));
  receipt.set("resume_without_compiler_on_path", Json::boolean(true));
  receipt.set(
      "refused",
      Json::parse(
          R"(["concurrent_writer","changed_intent","missing_artifact","unsealed_candidate","intent_after_rollback"])"));
  receipt.set("parent_checks", parent_checks);
  receipt.set("revised_checks", revised_checks);
  receipt.set("restored_checks", restored_checks);
  receipt.set("user_file_sha256", Json::string(sha256(note)));
  return receipt;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 6 && std::string_view(argv[1]) == "--publish") {
    const auto root = fs::canonical(argv[2]);
    const auto stage = root / "staged/ready";
    ProjectRevisionStore store(root);
    const auto record = pinned_json(stage / "revision.json", argv[4]);
    const auto mode = std::string_view(argv[5]);
    check(mode == "hold" || mode == "complete",
          "Invalid publication test mode");
    std::function<void(const std::string &)> after_seal;
    if (mode == "hold")
      after_seal = [](const std::string &pin) {
        std::cout << pin << '\n' << std::flush;
        ::pause();
        throw std::runtime_error("Interrupted publisher must not continue");
      };
    std::cout << store.publish(stage, record, argv[3], after_seal) << '\n';
    return 0;
  }
  if (argc == 4 && std::string_view(argv[1]) == "--activate") {
    ProjectRevisionStore store(fs::canonical(argv[2]));
    std::cout << (store.resume_publication(argv[3]) ? "activated\n"
                                                    : "already-active\n");
    return 0;
  }
  check(argc == 4,
        "Usage: v5-publication-trial ARCHIVE RECEIPT_SHA NEW_DIRECTORY");
  const auto archive = fs::canonical(argv[1]), work = fs::absolute(argv[3]);
  const auto prior = pinned_json(archive / "receipt.json", argv[2]);
  check(prior["schema"].text() == "unllm.configuration-revision-trial/1" &&
            prior["clean_match"].flag(),
        "Expected the verified H3a configuration revision");
  const Trial trial{archive, work, fs::canonical("/proc/self/exe"),
                    required_text(prior, "parent_revision"),
                    required_text(prior, "revised_revision")};
  ProjectRevisionStore source(archive / "generated-project");
  check(source.current() == trial.parent &&
            source.open(trial.candidate)["parent_revision_sha256"].text() ==
                trial.parent &&
            sha256(read_file(archive / "generated-project/user-notes.txt")) ==
                prior["user_file_sha256"].text(),
        "Saved project differs from its revision receipt");
  source.open(trial.parent);
  const auto fixture = pinned_json(
      fs::path(UNLLM_SOURCE_DIR) /
          "experiments/boilerplate/stress/v5/h3_configuration_cases.json",
      required_text(prior, "fixture_sha256"));
  check(fs::create_directory(work),
        "Use a fresh publication experiment directory");
  auto receipt = run_trial(trial, fixture);
  receipt.set("reference_sha256", Json::string(argv[2]));
  receipt.set("fixture_sha256", prior["fixture_sha256"]);
  save(work / "receipt.json", canonical(receipt));
  std::cout << "Sealed revision recovered in a fresh process. "
               "Clean pointer, file checks and refusal controls matched.\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

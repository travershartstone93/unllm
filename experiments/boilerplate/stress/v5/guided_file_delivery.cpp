#include "project_revision.h"
#include "semantic_task.h"

#include <iostream>

namespace {
using namespace v5;

fs::path pinned_file(const Json &profile, const std::string &name) {
  const auto ref = profile[name];
  fields_only(ref, {"path", "sha256"});
  const auto path = fs::canonical(required_text(ref, "path"));
  check(fs::is_regular_file(path) && sha256(read_file(path)) == required_text(ref, "sha256"),
        "Delivery profile member differs: " + name);
  return path;
}

void run_stage(const Args &args, const fs::path &directory, Deadline deadline) {
  const auto result = Process(args, directory.string(), 1024 * 1024).finish(deadline);
  check(result.exit_code == 0, "Delivery stage failed: " + result.err);
}

void add_artifact(Json &files, const std::string &name, const fs::path &candidate,
                  const fs::path &local_root) {
  const auto path = fs::canonical(candidate);
  check(path == candidate && path.string().starts_with(local_root.string() + "/") &&
            fs::is_regular_file(path),
        "Delivery artifact is outside the build job: " + name);
  auto ref = Json::object();
  ref.set("path", Json::string(path.string()));
  ref.set("sha256", Json::string(sha256(read_file(path))));
  files.set(name, ref);
}
} // namespace

int main(int argc, char **argv) try {
  using namespace v5;
  check(argc == 5, "Usage: v5-guided-file-delivery PROFILE PIN JOB APPROVED_TASK_PIN");
  const auto deadline = after_ms(90000);
  const auto profile = pinned_json(argv[1], argv[2]);
  fields_only(profile, {"schema", "cli_runner", "install", "bridge", "runtime",
                        "scorer", "fixtures"});
  check(profile["schema"].text() == "unllm.guided-file-delivery-profile/1",
        "Unsupported verified delivery profile");
  const auto job = fs::canonical(argv[3]);
  const std::string goal_pin = argv[4];
  const auto task_path = job / "approved.json";
  const auto goal = pinned_json(task_path, goal_pin);
  validate_semantic_envelope(goal);
  check(semantic_ports_resolved(goal) && !admitted_identity(goal).null(),
        "Delivery needs an approved, resolved file goal");
  const auto runner = pinned_file(profile, "cli_runner"), scorer = pinned_file(profile, "scorer");
  const auto bridge_file = pinned_file(profile, "bridge");
  const auto bridge = Json::parse(read_file(bridge_file));
  const auto install = fs::canonical(required_text(profile, "install"));
  const auto runtime = pinned_file(profile, "runtime"), fixture_pins = pinned_file(profile, "fixtures");
  const auto fixtures = fixture_pins.parent_path();
  run_stage({"/usr/bin/sha256sum", "--strict", "--quiet", "-c", runtime.string()}, job, deadline);
  run_stage({"/usr/bin/sha256sum", "--strict", "--quiet", "-c", fixture_pins.string()}, fixtures, deadline);
  const auto cases = Json::parse(read_file(fixtures / "oracle/cases.json"))["cases"];
  check(cases.is_array() && cases.size() != 0, "Expected frozen behavior checks");
  const auto cli = job / "cli";
  run_stage({"/usr/bin/bash", runner.string(), "spec", cli.string(), install.string(),
             bridge_file.string(), task_path.string(), goal_pin, fixtures.string()}, job, deadline);
  const auto reply_file = cli / "reply.json";
  check(read_file(cli / "exit") == "0\n", "File CLI exited unsuccessfully");
  const auto reply = Json::parse(read_file(reply_file));
  check(reply["status"].text() == "built",
        "File build did not deliver: " + reply["text"].text(reply["status"].text()));
  check(reply["route"].text() == "confirmed_file_goal" &&
            reply["catalog_sha256"].text() == required_text(bridge, "catalog_sha256") &&
            reply["task_bytes_sha256"].text() == goal_pin,
        "File build differs from the pinned catalog or approved goal");

  const auto work = fs::canonical(required_text(reply, "job"));
  const auto program = work / "build/program";
  check(work.string().starts_with(cli.string() + "/artifacts/") &&
            required_text(reply, "program") == program.string() &&
            sha256(read_file(program)) == required_text(reply, "program_sha256"),
        "Built program differs from the verified CLI job");
  const auto scored = job / "scored";
  run_stage({"/usr/bin/bash", scorer.string(), program.string(),
             required_text(reply, "program_sha256"), (fixtures / "oracle").string(),
             scored.string()}, job, deadline);
  const auto score_file = scored / "receipt.json";
  const auto score = Json::parse(read_file(score_file));
  check(score["executed"].is_integer() && score["executed"].integer() == static_cast<std::int64_t>(cases.size()) &&
            score["passed"].is_integer() && score["passed"].integer() == score["executed"].integer(),
        "Verified delivery requires every frozen behavior check to pass");

  auto files = Json::object();
  add_artifact(files, "requirements.json", work / "task.json", job);
  add_artifact(files, "emission.json", work / "build/emission.json", job);
  add_artifact(files, "delivery.json", reply_file, job);
  add_artifact(files, "score.json", score_file, job);
  add_artifact(files, "project/program", program, job);
  for (const auto *name : {"main.cpp", "component.hpp", "link-packages.json"})
    add_artifact(files, std::string("project/") + name, work / "build" / name, job);
  auto descriptor = Json::object();
  descriptor.set("schema", Json::string("unllm.file-goal-delivery-import/1"));
  descriptor.set("files", files);
  const auto bytes = canonical(descriptor);
  const auto import = job / "delivery-import.json", project = job / "project";
  save(import, bytes);
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  run_stage({(bin / "v5-file-delivery-project").string(), import.string(), sha256(bytes),
             project.string()}, job, deadline);
  ProjectRevisionStore store(project);
  const auto revision = store.current();
  const auto published = store.open(revision);
  check(published["artifacts"]["requirements.json"].text() == goal_pin &&
            published["artifacts"]["project/program"].text() == reply["program_sha256"].text(),
        "Published revision differs from the scored build");

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.guided-file-delivery/1"));
  receipt.set("revision_sha256", Json::string(revision));
  receipt.set("task_sha256", Json::string(goal_pin));
  receipt.set("program_sha256", reply["program_sha256"]);
  receipt.set("project", Json::string(project.string()));
  save(job / "handoff.json", canonical(receipt));
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

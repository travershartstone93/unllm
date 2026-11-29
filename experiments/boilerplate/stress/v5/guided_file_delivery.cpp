#include "goal_citation_validation.h"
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

struct CheckedLauncher {
  fs::path runner, install, bridge, fixtures;
};

CheckedLauncher checked_launcher(const Json &profile, const fs::path &job, Deadline deadline) {
  const auto runtime = pinned_file(profile, "runtime"), fixture_pins = pinned_file(profile, "fixtures");
  CheckedLauncher launcher{pinned_file(profile, "cli_runner"),
                           fs::canonical(required_text(profile, "install")),
                           pinned_file(profile, "bridge"), fixture_pins.parent_path()};
  run_stage({"/usr/bin/sha256sum", "--strict", "--quiet", "-c", runtime.string()}, job, deadline);
  run_stage({"/usr/bin/sha256sum", "--strict", "--quiet", "-c", fixture_pins.string()},
            launcher.fixtures, deadline);
  return launcher;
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

Json publish_quick_stream(const fs::path &job, const fs::path &reply_file, const Json &reply,
                          const std::string &request_pin, Deadline deadline) {
  const auto attempt = verified_stream_attempt(reply);
  const auto program_pin = required_text(attempt, "binary_sha256");
  const auto native_job = fs::canonical(required_text(reply, "job"));
  check(native_job.parent_path() == job / "cli/artifacts" &&
            native_job.filename().string().starts_with("job-") &&
            reply["source"].text() == (native_job / "program.cpp").string(),
        "Quick delivery refers to a different native build");
  const auto requirements = job / "stream-requirements.json";
  save(requirements, canonical(reply["specification"]));
  auto files = Json::object();
  add_artifact(files, "request.txt", job / "request.txt", job);
  add_artifact(files, "requirements.json", requirements, job);
  add_artifact(files, "emission.json", native_job / "report.json", job);
  add_artifact(files, "project/main.cpp", native_job / "program.cpp", job);
  add_artifact(files, "project/program", native_job / "program", job);
  add_artifact(files, "delivery.json", reply_file, job);
  check(files["request.txt"]["sha256"].text() == request_pin &&
            files["project/program"]["sha256"].text() == program_pin,
        "Quick request or validated executable changed before publication");
  auto descriptor = Json::object();
  descriptor.set("schema", Json::string("unllm.quick-stream-delivery-import/1"));
  descriptor.set("files", files);
  const auto bytes = canonical(descriptor);
  const auto import = job / "delivery-import.json", project = job / "project";
  save(import, bytes);
  const auto publisher = fs::canonical("/proc/self/exe").parent_path() / "v5-file-delivery-project";
  run_stage({publisher.string(), import.string(), sha256(bytes), project.string()}, job, deadline);
  ProjectRevisionStore store(project);
  const auto revision = store.current();
  const auto verified = store.open(revision);
  check(verified["artifact_profile"].text() == quick_stream_profile &&
            verified["artifacts"]["request.txt"].text() == request_pin &&
            verified["artifacts"]["delivery.json"].text() == files["delivery.json"]["sha256"].text() &&
            verified["artifacts"]["project/program"].text() == program_pin,
        "Published Quick revision differs from the verified build");
  auto handoff = Json::object();
  handoff.set("project", Json::string(project.string()));
  handoff.set("revision_sha256", Json::string(revision));
  handoff.set("program_sha256", Json::string(program_pin));
  return handoff;
}

void quick_attempt(const CheckedLauncher &launcher, const fs::path &job, const std::string &pin,
                   const Json &limits, Deadline deadline) {
  const auto request = job / "request.txt";
  check(sha256(read_file(request, unllm::native::experiment::goal_request_byte_limit)) == pin,
        "Quick request differs from the selected request");
  const auto cli = job / "cli";
  Args command{"/usr/bin/bash", launcher.runner.string(), "native", cli.string(),
               launcher.install.string(), launcher.bridge.string(), request.string(), pin,
               launcher.fixtures.string()};
  if (!limits.null()) {
    constexpr std::int64_t mib = 1024 * 1024;
    fields_only(limits, {"build_file_bytes", "execution_file_bytes"});
    const auto build = limits["build_file_bytes"], execution = limits["execution_file_bytes"];
    check(build.is_integer() && build.integer() >= mib && build.integer() <= 8 * mib &&
              execution.is_integer() && execution.integer() == mib,
          "Invalid Quick build or execution file-size limit");
    command[2] = "native-limits";
    command.push_back(std::to_string(build.integer()));
    command.push_back(std::to_string(execution.integer()));
  }
  run_stage(command, job, deadline);
  check(read_file(cli / "exit") == "0\n", "Quick CLI exited unsuccessfully");
  const auto reply_file = cli / "reply.json";
  const auto bytes = read_file(reply_file, 1024 * 1024);
  const auto reply = Json::parse(bytes);
  const auto status = required_text(reply, "status");
  const auto detail = reply["text"].text();
  const bool incomplete = status == "resource_limit" || status == "unsupported" ||
      status == "clarify" || (status == "error" && detail.starts_with("ACE program parser error:"));
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.quick-file-attempt/1"));
  receipt.set("request_sha256", Json::string(pin));
  receipt.set("reply_sha256", Json::string(sha256(bytes)));
  receipt.set("status", reply["status"]);
  receipt.set("offer_guided", Json::boolean(incomplete && !reply.contains("program") &&
                                           !reply.contains("program_sha256")));
  if (!limits.null()) {
    receipt.set("configured_file_limits", limits);
    if (reply.contains("job")) {
      const auto actual = reply["file_limits"];
      check(canonical(actual) == canonical(limits), "Quick worker did not apply the pinned file-size limits");
      receipt.set("observed_file_limits", actual);
      const auto attempts = reply["attempts"];
      if (status == "failed" && attempts.is_array() && attempts.size() != 0) {
        const auto attempt = attempts.at(attempts.size() - 1);
        const auto phase = attempt["resource_phase"].text();
        if (attempt["resource_limit"].text() == "file_size" && (phase == "link" || phase == "compile")) {
          auto failure = Json::object();
          failure.set("stage", attempt["resource_phase"]);
          failure.set("resource", attempt["resource_limit"]);
          failure.set("limit_bytes", actual["build_file_bytes"]);
          receipt.set("failure", failure);
        }
      }
    }
    if (status == "validated")
      receipt.set("delivery", publish_quick_stream(job, reply_file, reply, pin, deadline));
  }
  save(job / "quick.json", canonical(receipt));
}

Json prepare_revision(const fs::path &project, const std::string &parent,
                      const std::string &request_pin, const fs::path &edit_path,
                      const std::string &edit_pin, const fs::path &task_path) {
  ProjectRevisionStore store(project);
  check(store.current() == parent, "Project version changed before revision build");
  const auto previous = store.open(parent);
  const auto request = store.open_request(request_pin);
  const auto base_pin = required_text(previous["artifacts"], "requirements.json");
  check(previous["artifact_profile"].text() == file_delivery_profile &&
            request["parent_revision_sha256"].text() == parent &&
            request["project_sha256"].text() == previous["project_sha256"].text() &&
            request["base_requirements_sha256"].text() == base_pin,
        "Revision request belongs to a different file-goal version");
  auto edit = pinned_json(edit_path, edit_pin);
  fields_only(edit, {"schema", "confirmation", "revision_request_sha256", "output"});
  check(edit["schema"].text() == file_revision_edit_schema &&
            edit["confirmation"].text() == "confirmed" &&
            edit["revision_request_sha256"].text() == request_pin,
        "Expected an explicitly confirmed edit for this revision request");
  fields_only(edit["output"], {output_write_failure.key});
  const auto policy = required_text(edit["output"], output_write_failure.key);
  check(policy == preserve_on_write_failure, "Unsupported revision write-failure policy");

  auto goal = pinned_json(store.directory(parent) / "requirements.json", base_pin);
  validate_semantic_envelope(goal);
  check(semantic_ports_resolved(goal) && !admitted_identity(goal).null(),
        "Revision needs a confirmed parent file goal");
  auto output = goal["output"];
  check(!output.contains(output_write_failure.key), "Parent already requires this output policy");
  output.set(output_write_failure.key, Json::string(policy));
  auto admission = goal["admission"], ids = admission["obligation_ids"];
  const auto obligation = Json::string("revision." + request_pin);
  ids.push(obligation);
  auto linked = Json::array();
  linked.push(obligation);
  admission.set(output_write_failure.obligations, linked);
  check(semantic_ports_resolved(goal) && !admitted_identity(goal).null(),
        "Revised file obligations are unresolved");
  check(!fs::exists(task_path), "Use a fresh revision build job");
  save(task_path, canonical(goal));
  edit.set("edit_sha256", Json::string(edit_pin));
  return edit;
}
} // namespace

int main(int argc, char **argv) try {
  using namespace v5;
  const bool revise = argc == 10 && std::string_view(argv[1]) == "--revise";
  const bool quick = argc == 6 && std::string_view(argv[1]) == "--quick";
  check(argc == 5 || revise || quick,
        "Usage: v5-guided-file-delivery PROFILE PIN JOB APPROVED_TASK_PIN | "
        "--revise PROFILE PIN JOB PROJECT EXPECTED_PARENT REQUEST_PIN EDIT EDIT_PIN | "
        "--quick PROFILE PIN JOB REQUEST_PIN");
  const int first = revise || quick ? 2 : 1;
  const auto deadline = after_ms(90000);
  const auto profile = pinned_json(argv[first], argv[first + 1]);
  fields_only(profile, {"schema", "cli_runner", "install", "bridge", "runtime",
                        "scorer", "fixtures", "quick_file_limits"});
  check(profile["schema"].text() == "unllm.guided-file-delivery-profile/1",
        "Unsupported verified delivery profile");
  const auto job = fs::canonical(argv[first + 2]);
  if (quick) {
    quick_attempt(checked_launcher(profile, job, deadline), job, argv[first + 3],
                  profile["quick_file_limits"], deadline);
    return 0;
  }
  const auto task_path = job / "approved.json";
  const auto project = revise ? fs::canonical(argv[5]) : job / "project";
  const std::string parent = revise ? argv[6] : "", request = revise ? argv[7] : "";
  const auto edit = revise ? prepare_revision(project, parent, request, argv[8], argv[9],
                                               task_path) : Json{};
  const std::string goal_pin = revise ? sha256(read_file(task_path)) : argv[4];
  const auto goal = pinned_json(task_path, goal_pin);
  validate_semantic_envelope(goal);
  check(semantic_ports_resolved(goal) && !admitted_identity(goal).null(),
        "Delivery needs an approved, resolved file goal");
  const auto launcher = checked_launcher(profile, job, deadline);
  const auto scorer = pinned_file(profile, "scorer");
  const auto bridge = Json::parse(read_file(launcher.bridge));
  const auto &fixtures = launcher.fixtures;
  const auto cases = Json::parse(read_file(fixtures / "oracle/cases.json"))["cases"];
  check(cases.is_array() && cases.size() != 0, "Expected frozen behavior checks");
  const auto cli = job / "cli";
  run_stage({"/usr/bin/bash", launcher.runner.string(), "spec", cli.string(), launcher.install.string(),
             launcher.bridge.string(), task_path.string(), goal_pin, fixtures.string()}, job, deadline);
  const auto reply_file = cli / "reply.json";
  check(read_file(cli / "exit") == "0\n", "File CLI exited unsuccessfully");
  const auto reply = Json::parse(read_file(reply_file));
  check(reply["status"].text() == "built",
        "File build did not deliver: " + reply["text"].text(reply["status"].text()));
  check(reply["route"].text() == "confirmed_file_goal" &&
            reply["catalog_sha256"].text() == required_text(bridge, "catalog_sha256") &&
            reply["task_bytes_sha256"].text() == goal_pin,
        "File build differs from the pinned catalog or approved goal");
  check(reply["decision"][output_write_failure.key].text() ==
            goal["output"][output_write_failure.key].text(),
        "File build decision lost the confirmed output policy");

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
  if (revise) descriptor.set("goal_delta", edit);
  const auto bytes = canonical(descriptor);
  const auto import = job / "delivery-import.json";
  save(import, bytes);
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  Args publish{(bin / "v5-file-delivery-project").string()};
  if (revise) publish.push_back("--revise");
  publish.insert(publish.end(), {import.string(), sha256(bytes), project.string()});
  if (revise) publish.insert(publish.end(), {parent, request});
  run_stage(publish, job, deadline);
  ProjectRevisionStore store(project);
  const auto revision = store.current();
  const auto published = store.open(revision);
  check(published["artifacts"]["requirements.json"].text() == goal_pin &&
            published["artifacts"]["project/program"].text() == reply["program_sha256"].text() &&
            (!revise || (published["parent_revision_sha256"].text() == parent &&
                         published["revision_request_sha256"].text() == request)),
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

#pragma once

#include "catalog_snapshot.h"
#include "record_file_goal.h"
#include "package_record.h"
#include "reviewed_archive_intake.h"
#include "reviewed_record_intake.h"
#include "reviewed_scalar_file_intake.h"
#include "frame_inventory_support.h"
#include "reviewed_frame_intake.h"
#include <cstdlib>
#include <iostream>
#include <optional>

namespace v5 {
inline fs::path installed_catalog_directory() {
  const char *configured = std::getenv("CORPUS_ROOT");
  const fs::path root = configured && *configured ? configured : "/run/media/whisper/UNLLM_CORPUS/unllm";
  return root / "boilerplate";
}

inline fs::path installed_file_profile(const unllm::native::ReviewedCatalogSnapshot &catalog) {
  return installed_catalog_directory() / "file-build" / catalog.manifest_sha256 / "profile.json";
}

inline int build_installed_file(const std::string &task_bytes, const fs::path &resources,
                               const unllm::native::ReviewedCatalogSnapshot &catalog,
                               const Json &intake = {}) {
  const auto task = Json::parse(task_bytes);
  check(frame_inventory_task(task) || task["version"].text() == "unllm.semantic-task/1",
        "Unsupported reviewed file specification");
  if (frame_inventory_task(task)) validate_frame_inventory(task);
  else if (task.contains("file_report")) validate_scalar_file(task);
  else (void)validate_bounded_file_task(task);

  const auto profile_path = installed_file_profile(catalog);
  check(fs::is_regular_file(fs::symlink_status(profile_path)),
        "Reviewed file construction is unavailable for active catalog " + catalog.manifest_sha256);
  const auto profile = fs::canonical(profile_path);
  const auto profile_bytes = read_file(profile, 64 * 1024);
  const auto settings = Json::parse(profile_bytes);
  check(settings["schema"].text() == "unllm.file-build-profile/1" &&
            settings["catalog_sha256"].text() == catalog.manifest_sha256,
        "File-build profile belongs to a different catalog");
  const auto compiler = settings["compiler"];
  fields_only(compiler, {"path", "sha256"});
  const auto cxx = fs::canonical(required_text(compiler, "path"));
  check(cxx.parent_path() == "/usr/bin" && sha256(read_file(cxx)) == compiler["sha256"].text(),
        "File-build compiler differs from its pin");

  const auto artifact_root = fs::absolute(".artifacts");
  fs::create_directories(artifact_root);
  auto pattern = (fs::canonical(artifact_root) / "job-XXXXXX").string();
  check(::mkdtemp(pattern.data()) != nullptr, "Cannot allocate a private file build job");
  const fs::path work(pattern), job = work / "build";
  const auto saved = work / "specification.json";
  save(saved, task_bytes);
  const auto tool = fs::canonical("/proc/self/exe"), bin = tool.parent_path();
  const auto data = fs::canonical(resources);
  Args command{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
               "--ro-bind", "/usr", "/usr", "--ro-bind", "/etc", "/etc",
               "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
               "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
               "--ro-bind", cxx.string(), "/usr/bin/c++"};
  for (const auto &path : {bin, data, catalog.package, profile.parent_path()})
    command.insert(command.end(), {"--ro-bind", path.string(), path.string()});
  if (fs::exists(data / ".deps")) {
    const auto deps = fs::canonical(data / ".deps");
    if (deps != data / ".deps")
      command.insert(command.end(), {"--ro-bind", deps.string(), deps.string()});
  }
  const auto libraries = bin.parent_path() / "lib";
  if (fs::is_directory(libraries))
    command.insert(command.end(), {"--ro-bind", libraries.string(), libraries.string()});
  command.insert(command.end(), {"--bind", work.string(), work.string(), "--chdir", work.string(),
      "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8", "--setenv", "HOME", "/tmp",
      "--setenv", "UNLLM_MODEL", "off", "--setenv", "UNLLM_NO_SERVER", "1",
      "--setenv", "UNLLM_FILE_BUILD_RESOURCES", data.string(), "--",
      "/usr/bin/prlimit", "--core=0", "--cpu=60:60", "--as=1073741824:1073741824",
      "--fsize=8388608:8388608", "--", tool.string(), "build", catalog.package.string(),
      catalog.manifest_sha256, saved.string(), job.string(), "--reviewed-endpoints",
      profile.string(), sha256(profile_bytes)});

  auto report = Json::object();
  report.set("schema", Json::string("unllm.installed-file-build/1"));
  report.set("catalog_sha256", Json::string(catalog.manifest_sha256));
  report.set("profile_sha256", Json::string(sha256(profile_bytes)));
  report.set("specification_sha256", Json::string(sha256(task_bytes)));
  if (!intake.null()) {
    const auto review_path = work / "request-review.json";
    save(review_path, canonical(intake));
    report.set("intake", Json::string(review_path.string()));
    report.set("intake_sha256", Json::string(sha256(canonical(intake))));
  }
  report.set("job", Json::string(job.string()));
  ProcessResult execution{1, {}, {}};
  try {
    execution = Process(command, work.string(), 1024 * 1024).finish(after_ms(120000));
  } catch (const std::exception &error) {
    execution.err = error.what();
  }
  save(work / "stdout", execution.out);
  save(work / "stderr", execution.err);
  report.set("exit", Json::number(execution.exit_code));
  const auto decision = job / "decision.json";
  if (fs::is_regular_file(decision)) report.set("decision", Json::string(decision.string()));
  const auto program = job / "program";
  const auto frame_runtime = job / "runtime/libzstd.so.1";
  if (execution.exit_code == 0) {
    check(fs::is_regular_file(program), "File builder returned no executable");
    report.set("program", Json::string(program.string()));
    report.set("program_sha256", Json::string(sha256(read_file(program))));
    report.set("arguments", Json::parse(R"(["INPUT","OUTPUT"])"));
    if (frame_inventory_task(task)) {
      check(fs::is_regular_file(frame_runtime), "Frame build returned no pinned runtime");
      report.set("runtime", binding_admission::object({{"path", Json::string(frame_runtime.string())},
          {"sha256", Json::string(binding_admission::file_pin(frame_runtime))}}));
    }
  } else {
    const auto gap = job / "gap.json";
    if (fs::is_regular_file(gap)) report.set("gap", Json::string(gap.string()));
    if (!execution.err.empty()) report.set("diagnostic", Json::string(execution.err));
  }
  save(work / "report.json", canonical(report));
  std::cout << canonical(report) << '\n';
  return execution.exit_code;
}

inline int installed_file_build(const fs::path &specification, const fs::path &resources) {
  const auto task_bytes = read_file(specification, 64 * 1024);
  const auto catalog = capture_reviewed_catalog(installed_catalog_directory() / "active",
                                                ReviewedCatalogUse::file_construction);
  return build_installed_file(task_bytes, resources, catalog);
}

inline int review_installed_file(const std::string &request, bool archive, bool json,
                                 const fs::path &resources, const std::string &answer,
                                 std::optional<RecordIntake> prepared = {}) {
  RecordIntake intake;
  unllm::native::ReviewedCatalogSnapshot catalog;
  bool registered = false;
  try {
    catalog = capture_reviewed_catalog(installed_catalog_directory() / "active",
                                        ReviewedCatalogUse::file_construction);
    registered = fs::is_regular_file(fs::symlink_status(installed_file_profile(catalog)));
    if (prepared) {
      intake = std::move(*prepared);
    } else if (archive) {
      intake = ground_archive_record_intake(request, answer);
    } else if (frame_inventory_request(request)) {
      intake = ground_frame_inventory(request, answer);
    } else if (scalar_file_request(request)) {
      intake = ground_scalar_file(request, answer);
    } else {
      intake = ground_record_intake(request, answer, {catalog.package,
          pinned_json(catalog.package / "manifest.json", catalog.manifest_sha256)});
    }
  } catch (const std::exception &error) {
    intake.review.set("catalog_diagnostic", Json::string(error.what()));
  }
  auto &reply = intake.review;
  reply.set("schema", Json::string("unllm.installed-file-review/1"));
  reply.set("request", Json::string(request));
  reply.set("request_sha256", Json::string(sha256(request)));
  if (!catalog.manifest_sha256.empty())
    reply.set("catalog_sha256", Json::string(catalog.manifest_sha256));
  reply.set("profile_available", Json::boolean(registered));
  reply.set("questions", intake.questions);
  if (!intake.task.null() && registered) {
    reply.set("status", Json::string("grounded"));
    return build_installed_file(canonical(intake.task), resources, catalog, reply);
  }
  reply.set("status", Json::string("clarify"));
  if (!registered && !reply.contains("catalog_diagnostic"))
    reply.set("catalog_diagnostic", Json::string("The active generation has no installed file-build profile."));
  if (json) std::cout << canonical(reply) << '\n';
  else {
    for (const auto &item : intake.questions.items()) std::cout << item["question"].text() << '\n';
    if (reply.contains("catalog_diagnostic")) std::cout << reply["catalog_diagnostic"].text() << '\n';
  }
  return 2;
}

inline int reopen_installed_file_review(const fs::path &path, bool json, const fs::path &resources,
                                       const std::string &answer) try {
  const auto saved = Json::parse(read_file(path, 128 * 1024));
  check(saved["schema"].text() == "unllm.installed-file-review/1" && saved["status"].text() == "clarify",
        "Expected a saved clarification review");
  const auto request = required_text(saved, "request");
  check(request.find('\0') == request.npos && sha256(request) == saved["request_sha256"].text() &&
        scalar_file_request(request), "Saved request identity or review kind differs");
  auto answers = saved_report_answers(saved);
  auto verified = ground_scalar_file_answers(request, answers);
  for (auto key : {"source_clauses", "grounded_fields", "operation_mentions", "field_citations", "context",
                   "answer", "answers"})
    check(canonical(verified.review[key]) == canonical(saved[key]), "Saved report facts or answers differ");
  check(verified.task.null() && canonical(verified.questions) == canonical(saved["questions"]),
        "Saved report questions differ");
  if (!answer.empty()) {
    check(answers.size() < 8 && answer.size() <= 256, "Too many report answers or answer too long");
    answers.push(Json::string(answer));
    verified = ground_scalar_file_answers(request, answers);
    check(canonical(saved_report_answers(verified.review)) == canonical(answers),
          "Answer does not resolve an open typed field. Reopen the prior review and try again.");
  }
  return review_installed_file(request, false, json, resources, {}, std::move(verified));
} catch (const std::exception &error) {
  if (json) {
    std::cout << canonical(binding_admission::object({
        {"schema", Json::string("unllm.installed-file-review/1")}, {"status", Json::string("review_refused")},
        {"diagnostic", Json::string(error.what())}})) << '\n';
  } else {
    std::cerr << error.what() << '\n';
  }
  return 2;
}
} // namespace v5

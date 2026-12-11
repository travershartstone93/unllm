#pragma once

#include "catalog_snapshot.h"
#include "boxed_formula_build.h"
#include "record_file_goal.h"
#include "package_record.h"
#include "reviewed_archive_intake.h"
#include "reviewed_bitwise_intake.h"
#include "reviewed_geometry_intake.h"
#include "reviewed_record_intake.h"
#include "reviewed_row_report.h"
#include "standard_program_build.h"
#include "native_math_file.h"
#include "unllm/catalog_search_choice.h"
#ifdef UNLLM_QUALIFIED_CATALOG_SEARCH_SHA256
#include "installed_catalog_search.h"
#endif
#include <cstdlib>
#include <iostream>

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
  const auto version = task["version"].text();
  const bool standard = standard_file_goal(version);
  const bool native_math = version == unllm::native_math_goal_version;
  if (standard) validate_standard_goal(task);
  else if (native_math) validate_native_math_goal(task);
  else if (version == boxed_goal_version) validate_boxed_goal(task);
  else {
    check(version == "unllm.semantic-task/1", "Unsupported reviewed file specification");
    (void)validate_bounded_file_task(task);
  }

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
  const auto build_file_bytes = std::to_string(standard ? max_standard_artifact_bytes : 8 * 1024 * 1024);
  command.insert(command.end(), {"--bind", work.string(), work.string(), "--chdir", work.string(),
      "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8", "--setenv", "HOME", "/tmp",
      "--setenv", "UNLLM_MODEL", "off", "--setenv", "UNLLM_NO_SERVER", "1",
      "--setenv", "UNLLM_FILE_BUILD_RESOURCES", data.string(), "--",
      "/usr/bin/prlimit", "--core=0", "--cpu=60:60", "--as=1073741824:1073741824",
      "--fsize=" + build_file_bytes + ":" + build_file_bytes, "--", tool.string(), "build", catalog.package.string(),
      catalog.manifest_sha256, saved.string(), job.string()});
  if (!standard && !native_math)
    command.insert(command.end(), {"--reviewed-endpoints", profile.string(), sha256(profile_bytes)});
  if (const auto reviewed = intake["search_choice"]; !reviewed.null())
    command.insert(command.end(), {"--reviewed-selection", required_text(reviewed, "logical_id")});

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
  if (execution.exit_code == 0) {
    check(fs::is_regular_file(program), "File builder returned no executable");
    report.set("program", Json::string(program.string()));
    report.set("program_sha256", Json::string(sha256(read_file(program))));
    report.set("arguments", Json::parse(R"(["INPUT","OUTPUT"])"));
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
  const auto specification_value = Json::parse(task_bytes);
  if (specification_value["version"].text() == unllm::catalog_search_choice_version) {
#ifdef UNLLM_QUALIFIED_CATALOG_SEARCH_SHA256
    const auto approval = authorize_installed_catalog_choice(catalog.package, catalog.manifest_sha256, specification_value);
    return build_installed_file(canonical(approval["goal"]), resources, catalog, approval);
#else
    throw std::runtime_error("Qualified catalog choices are unavailable in this build");
#endif
  }
  return build_installed_file(task_bytes, resources, catalog);
}

inline RecordIntake ground_file_conversion(const std::string &request, const std::string &answer) {
  namespace conversion = unllm::file_conversion;
  RecordIntake intake;
  check(answer.empty(), "Restate the file conversion with its intended frame scope.");
  const auto wire = conversion::ground(request);
  if (!wire) {
    auto question = Json::object();
    question.set("field", Json::string("conversion"));
    question.set("question", Json::string(
        "Which format and frame scope should be converted? This route supports a single-frame GIF to PNG."));
    intake.questions.push(question);
    return intake;
  }
  intake.task = binding_admission::object({{"version", Json::string(conversion::version)},
      {"wire", Json::string(wire->id)}, {"signature", binding_admission::object({
          {"from", Json::string(wire->from)}, {"to", Json::string(wire->to)}})}});
  intake.review.set("source", Json::string(request));
  intake.review.set("admitted_scope", Json::string(wire->scope));
  intake.review.set("input_limit_bytes", Json::number(wire->input_bytes));
  intake.review.set("output_limit_bytes", Json::number(wire->output_bytes));
  return intake;
}

inline int review_installed_file(const std::string &request, std::string_view route, bool json,
                                 const fs::path &resources, const std::string &answer) {
  RecordIntake intake;
  unllm::native::ReviewedCatalogSnapshot catalog;
  bool registered = false;
  try {
    catalog = capture_reviewed_catalog(installed_catalog_directory() / "active",
                                        ReviewedCatalogUse::file_construction);
    registered = fs::is_regular_file(fs::symlink_status(installed_file_profile(catalog)));
    if (route == "conversion") {
      intake = ground_file_conversion(request, answer);
    } else if (route == "archive") {
      intake = ground_archive_record_intake(request, answer);
    } else if (unllm::row_file::signed_pair_candidate(unllm::row_file::Words(request))) {
      intake = ground_bitwise_rows(request, answer);
    } else if (const unllm::row_file::Words words(request);
        unllm::row_file::review_candidate(words) && words.any({"rectangular","rectangle"}) &&
        words.any({"length","width","height"})) {
      intake = ground_rectangular_measure(request, answer);
    } else {
      const binding_admission::Package package{catalog.package,
          pinned_json(catalog.package / "manifest.json", catalog.manifest_sha256)};
      const auto clauses = request.size() <= 8192 ? record_source_clauses(request) : std::vector<RecordSourceClause>{};
      if (std::ranges::any_of(clauses, [](const auto &clause) { return row_report::input_clause(clause.statement); }))
        intake = ground_row_report(request, answer, package, clauses);
      else
        intake = ground_record_intake(request, answer, package);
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
} // namespace v5

#pragma once

#include "catalog_snapshot.h"
#include "record_file_goal.h"
#include "package_record.h"
#include <cstdlib>
#include <iostream>

namespace v5 {
inline fs::path installed_catalog_directory() {
  const char *configured = std::getenv("CORPUS_ROOT");
  const fs::path root = configured && *configured ? configured : "/run/media/whisper/UNLLM_CORPUS/unllm";
  return root / "boilerplate";
}

inline int clarify_installed_file(const std::string &request, bool archive, bool json) {
  const auto selected = installed_catalog_directory();
  auto reply = Json::object();
  reply.set("schema", Json::string("unllm.installed-file-review/1"));
  reply.set("status", Json::string("clarify"));
  reply.set("request", Json::string(request));
  auto required = Json::array();
  auto ask = [&](const char *field, const char *question) {
    auto item = Json::object();
    item.set("field", Json::string(field));
    item.set("question", Json::string(question));
    required.push(item);
  };
  if (archive) {
    ask("input_source", "Confirm the archive member selection and name representation. The installed bounded file route handles LF byte records.");
  } else {
    ask("input", "Confirm the input media type, record separator, whether it belongs to the record, and maximum bytes per record.");
    ask("output", "Confirm the result represented by each JSON element, its type, and its order.");
  }
  try {
    const auto catalog = capture_reviewed_catalog(selected / "active", ReviewedCatalogUse::file_construction);
    reply.set("catalog_sha256", Json::string(catalog.manifest_sha256));
    const auto manifest = pinned_json(catalog.package / "manifest.json", catalog.manifest_sha256);
    const auto profile = selected / "file-build" / catalog.manifest_sha256 / "profile.json";
    const bool registered = fs::is_regular_file(fs::symlink_status(profile));
    reply.set("profile_available", Json::boolean(registered));
    if (registered && !archive) {
      const auto vocabulary = pinned_json(catalog.package / "semantic-vocabulary.json",
                                        required_text(manifest["files"], "semantic-vocabulary.json"));
      const auto ports = pinned_json(catalog.package / "semantic-ports.json",
                                      required_text(manifest["files"], "semantic-ports.json"));
      auto options = Json::object();
      for (const auto &port : ports.items()) {
        const auto role = port["role"].text();
        if (port["direction"].text() == "output" && port["role_status"].text() == "observed" &&
            vocabulary["roles"].contains(role) && port["cardinality"].text() == "per_input_item")
          options.set(role, vocabulary["roles"][role]);
      }
      reply.set("catalog_result_roles", options);
    }
  } catch (const std::exception &error) {
    reply.set("catalog_diagnostic", Json::string(error.what()));
  }
  reply.set("questions", required);
  if (!archive)
    reply.set("next", Json::string("Save the confirmed file goal as unllm.semantic-task/1 JSON and run unllm --code cpp --spec FILE. See docs/UPGRADE.md."));
  if (json) std::cout << canonical(reply) << '\n';
  else {
    for (const auto &item : required.items()) std::cout << item["question"].text() << '\n';
    if (reply.contains("catalog_diagnostic"))
      std::cout << reply["catalog_diagnostic"].text() << '\n';
    else if (!reply["profile_available"].flag())
      std::cout << "The active generation has no installed file-build profile.\n";
    if (reply.contains("next")) std::cout << reply["next"].text() << '\n';
  }
  return 2;
}

inline int installed_file_build(const fs::path &specification, const fs::path &resources) {
  const auto task_bytes = read_file(specification, 64 * 1024);
  const auto task = Json::parse(task_bytes);
  check(task["version"].text() == "unllm.semantic-task/1", "Unsupported reviewed file specification");
  (void)validate_bounded_file_task(task);

  const auto selected = installed_catalog_directory();
  const auto catalog = capture_reviewed_catalog(selected / "active", ReviewedCatalogUse::file_construction);
  const auto profile_path = selected / "file-build" / catalog.manifest_sha256 / "profile.json";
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
} // namespace v5

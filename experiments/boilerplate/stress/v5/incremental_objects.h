#pragma once
#include "assembly_build.h"
#include "dependency_search.h"
#include <cctype>
#include <functional>

namespace v5 {
inline Json tool_environment(const Args &modules) {
  auto environment = Json::object();
  auto put = [&](const char *name, const Args &command) {
    environment.set(name, Json::string(run(command)));
  };
  put("compiler", {"c++", "--version"});
  put("target", {"c++", "-dumpmachine"});
  put("assembler", {"as", "--version"});
  put("linker", {"ld", "--version"});
  auto frontend = run({"c++", "-print-prog-name=cc1plus"});
  check(!frontend.empty() && frontend.back() == '\n', "Missing GCC frontend");
  frontend.pop_back();
  check(fs::path(frontend).is_absolute(), "Expected an absolute GCC frontend");
  const auto checksum = run({"sha256sum", frontend});
  environment.set("frontend_sha256", Json::string(checksum.substr(0, 64)));
  LocalModules local;
  AppDependencies dependencies;
  for (const auto &module : modules)
    add_direct(dependencies, local, {}, module);
  environment.set("pkg_config_lock", dependency_lock(dependencies));
  return environment;
}

struct ObjectUnit {
  std::string source, object;
  Args flags;
};

struct ObjectBuildFailure : std::runtime_error {
  const int exit_code;
  const std::string inputs_sha256;
  ObjectBuildFailure(int code, const std::string &diagnostic,
                     const std::string &input_pin)
      : std::runtime_error(diagnostic), exit_code(code),
        inputs_sha256(input_pin) {}
};
struct ObjectBuildDeadline : ProcessDeadlineExceeded {
  const std::string inputs_sha256;
  ObjectBuildDeadline(const std::string &diagnostic,
                      const std::string &input_pin)
      : ProcessDeadlineExceeded(diagnostic), inputs_sha256(input_pin) {}
};
using CompileRunner = std::function<ProcessResult(Args, const fs::path &)>;

inline std::set<std::string> dependency_paths(const std::string &depfile,
                                              const std::string &target) {
  check(depfile.starts_with(target + ":"),
        "Unexpected compiler dependency target");
  std::set<std::string> paths;
  std::string word;
  auto record = [&] {
    if (word.empty())
      return;
    const fs::path path(word);
    const auto normal = path.lexically_normal();
    check(!normal.is_absolute() || normal.generic_string().starts_with("/usr/"),
          "Dependency outside the admitted include roots");
    check(std::none_of(normal.begin(), normal.end(),
                       [](const auto &part) { return part == ".."; }),
          "Dependency escapes its source tree");
    paths.insert(normal.generic_string());
    word.clear();
  };
  for (std::size_t i = target.size() + 1; i < depfile.size(); ++i) {
    const char c = depfile[i];
    if (c == '\\' && i + 1 < depfile.size() && depfile[i + 1] == '\n') {
      ++i;
      record();
    } else if (std::isspace(static_cast<unsigned char>(c))) {
      record();
    } else {
      check(std::isalnum(static_cast<unsigned char>(c)) ||
                std::string_view("/._+-").find(c) != std::string_view::npos,
            "Unsupported character in GCC dependency file");
      word += c;
    }
  }
  record();
  check(!paths.empty() && paths.size() <= 2048, "Unexpected dependency count");
  return paths;
}

inline Json dependency_digests(const fs::path &dir,
                               const std::set<std::string> &paths) {
  auto hashes = Json::object();
  for (const auto &name : paths) {
    const fs::path path(name);
    hashes.set(name, Json::string(sha256(
                         read_file(path.is_absolute() ? path : dir / path))));
  }
  return hashes;
}

inline Json scan_inputs(const Build &build, const ObjectUnit &unit,
                        const Json &environment, const Args &compiler,
                        bool record = true) {
  auto arguments = compiler;
  arguments.insert(arguments.end(), {"-M", "-MT", unit.object, unit.source});
  const auto scan = Process(arguments, build.dir).finish(after_ms(60000));
  check(scan.exit_code == 0,
        "Dependency scan failed for " + unit.source + ": " + scan.err);
  auto paths = dependency_paths(scan.out, unit.object);
  check(paths.contains(unit.source), "Dependency scan omitted the source");
  if (record)
    save(build.dir / (unit.object + ".scan"), scan.out);

  auto input = Json::object();
  input.set("compiler", strings_json(compiler));
  input.set("environment_sha256", Json::string(digest(environment)));
  input.set("dependencies", dependency_digests(build.dir, paths));
  return input;
}

struct PriorObjects {
  fs::path dir;
  Json manifest;
};

inline Json materialize_object(const Build &build, const ObjectUnit &unit,
                               const Json &environment,
                               const PriorObjects &prior, Json &action,
                               const std::function<void()> &before_compile = {},
                               const CompileRunner &run_compiler = {}) {
  auto command = build.compiler_command(unit.flags);
  const auto input = scan_inputs(build, unit, environment, command);
  const auto key = digest(input);
  const auto object = build.dir / unit.object;
  const auto candidate = prior.manifest["objects"][unit.object];
  auto entry = Json::object();
  entry.set("inputs", input);
  entry.set("inputs_sha256", Json::string(key));
  auto reason = std::string("cold");
  if (candidate.is_object()) {
    if (candidate["inputs_sha256"].text() != key ||
        digest(candidate["inputs"]) != key) {
      reason = "inputs_changed";
    } else {
      const auto old = prior.dir / unit.object;
      if (!fs::is_regular_file(old)) {
        reason = "object_missing";
      } else {
        // Hash exactly the bytes that will reach the linker.
        const auto bytes = read_file(old);
        if (sha256(bytes) == candidate["object_sha256"].text()) {
          if (old != object)
            save(object, bytes);
          action.set("action", Json::string("reused"));
          action.set("reason", Json::string("verified_inputs_and_object"));
          entry.set("object_sha256", candidate["object_sha256"]);
          return entry;
        }
        reason = "object_digest_mismatch";
      }
    }
  }

  const auto depfile = unit.object + ".d";
  const auto pending = unit.object + ".pending";
  command.insert(command.end(), {"-MD", "-MF", depfile, "-MT", unit.object,
                                 "-c", unit.source, "-o", pending});
  if (before_compile)
    before_compile();
  ProcessResult result;
  try {
    result = run_compiler ? run_compiler(std::move(command), build.dir)
                          : Process(command, build.dir).finish(after_ms(60000));
  } catch (const ProcessDeadlineExceeded &error) {
    fs::remove(build.dir / pending);
    throw ObjectBuildDeadline(error.what(), key);
  } catch (const ProcessCancelled &) {
    fs::remove(build.dir / pending);
    throw;
  }
  save(build.dir / (unit.object + ".compile.log"), result.out + result.err);
  if (result.exit_code != 0) {
    fs::remove(build.dir / pending);
    throw ObjectBuildFailure(result.exit_code, result.err, key);
  }
  const auto paths =
      dependency_paths(read_file(build.dir / depfile), unit.object);
  check(canonical(dependency_digests(build.dir, paths)) ==
            canonical(input["dependencies"]),
        "Compiler inputs changed between scan and compilation");
  entry.set("object_sha256",
            Json::string(sha256(read_file(build.dir / pending))));
  fs::rename(build.dir / pending, object);
  action.set("action", Json::string("compiled"));
  action.set("reason", Json::string(reason));
  return entry;
}
} // namespace v5

#pragma once
#include "transfer_support.h"

namespace v5 {
inline const fs::path sandbox_tool = "/usr/bin/bwrap";

inline Args harness_sandbox_base() {
  return {sandbox_tool, "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
          "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8",
          "--setenv", "HOME", "/tmp", "--setenv", "TMPDIR", "/tmp", "--ro-bind", "/usr", "/usr",
          "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib",
          "--symlink", "usr/lib", "/lib64", "--proc", "/proc", "--dev", "/dev",
          "--size", "268435456", "--tmpfs", "/tmp"};
}

inline Args harness_sandbox(const Args &command, const fs::path &source,
                            const fs::path &bin, const fs::path &work,
                            const fs::path &package, const std::vector<fs::path> &inputs = {},
                            const std::vector<fs::path> &devices = {}) {
  auto args = harness_sandbox_base();
  auto bind = [&](const char *flag, const fs::path &path) {
    args.insert(args.end(), {flag, path, path});
  };
  bind("--ro-bind", source);
  if (!bin.string().starts_with(source.string() + "/")) bind("--ro-bind", bin);
  if (!package.empty()) bind("--ro-bind", package);
  for (const auto &path : inputs) bind("--ro-bind", path);
  for (const auto &path : devices) bind("--dev-bind", path);
  bind("--bind", work);
  args.insert(args.end(), {"--chdir", work, "--", "/usr/bin/prlimit", "--core=0",
                           "--fsize=67108864:67108864", "--"});
  args.insert(args.end(), command.begin(), command.end());
  return args;
}
} // namespace v5

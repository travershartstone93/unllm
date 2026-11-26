#pragma once
#include "transfer_support.h"
#include <sstream>
namespace v5 {
struct Build {
  fs::path dir;
  Args modules, objects;

  Args compiler_command(const Args &unit_options = {}) const {
    Args command{"c++", "-std=c++17", "-fPIC", "-Ibricks"};
    Args pkg{"pkg-config", "--cflags"};
    pkg.insert(pkg.end(), modules.begin(), modules.end());
    std::istringstream flags(modules.empty() ? std::string{} : run(pkg));
    for (std::string flag; flags >> flag;)
      command.push_back(flag);
    command.insert(command.end(), unit_options.begin(), unit_options.end());
    return command;
  }

  ProcessResult compile_unit(const std::string &source,
                             const std::string &object,
                             const Args &unit_options = {}) const {
    auto command = compiler_command(unit_options);
    command.insert(command.end(), {"-c", source, "-o", object});
    return Process(command, dir).finish(after_ms(60000));
  }

  ProcessResult link(const std::string &binary, const Args &parts,
                     bool omit_hash = false) const {
    Args command{"c++", "-o", binary}, pkg{"pkg-config", "--libs"};
    command.insert(command.end(), parts.begin(), parts.end());
    for (const auto &module : modules)
      if (!omit_hash || module != "libxxhash")
        pkg.push_back(module);
    std::istringstream flags(pkg.size() == 2 ? std::string{} : run(pkg));
    for (std::string flag; flags >> flag;)
      command.push_back(flag);
    return Process(command, dir).finish(after_ms(60000));
  }
};

inline void compiler_check(const fs::path &log, const ProcessResult &result) {
  save(log, result.out + result.err);
  check(result.exit_code == 0, "Build failed. See " + log.string());
}
} // namespace v5

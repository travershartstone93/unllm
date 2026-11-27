#pragma once
#include "incremental_objects.h"

namespace v5 {
inline void append_pkg_flags(Args &args, std::string_view flags) {
  std::string word;
  char quote = 0;
  bool started = false;
  for (std::size_t i = 0; i < flags.size(); ++i) {
    const char c = flags[i];
    if (quote) {
      if (c == quote) quote = 0;
      else word += c;
    } else if (c == '\'' || c == '"') {
      quote = c;
      started = true;
    } else if (std::isspace(static_cast<unsigned char>(c))) {
      if (started) args.push_back(std::exchange(word, {}));
      started = false;
    } else {
      if (c == '\\') check(++i < flags.size(), "Truncated pkg-config flag");
      word += flags[i];
      started = true;
    }
  }
  check(!quote, "Unclosed pkg-config quote");
  if (started) args.push_back(std::move(word));
}

inline std::set<std::string> assembly_header_sources(const fs::path &bundle,
                                                     const fs::path &work,
                                                     const Json &components,
                                                     const Json &planned) {
  std::set<std::string> roots{"providers/provider_types.hpp"}, packages;
  auto root = [&](const std::string &directory, const std::string &header) {
    check(header.ends_with(".hpp") && header.size() > 4 &&
              header.substr(0, header.size() - 4).find_first_not_of(
                  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos,
          "Invalid assembly header root");
    const auto path = directory + "/" + header;
    check(fs::is_regular_file(bundle / path), "Missing assembly header root: " + path);
    roots.insert(path);
  };
  for (const auto &component : components.items()) {
    root("headers", required_text(component, "header"));
    for (const auto &package : string_list(component["packages"])) {
      check(!package.empty() && !package.starts_with('-'), "Invalid package module");
      packages.insert(package);
    }
  }
  for (const auto &provider : planned["providers"].items())
    for (const auto &header : string_list(provider["headers"]))
      root(fs::is_regular_file(bundle / "providers" / header) ? "providers" : "headers", header);

  std::string inventory, translation;
  for (const auto &path : roots) {
    inventory += path + '\n';
    translation += "#include \"" + path + "\"\n";
  }
  save(work / "header-roots.txt", inventory);
  save(work / "header-roots.cpp", translation);

  Args command{"c++", "-std=c++17", "-fPIC", "-MM", "-MG", "-MT", "roots",
               "-x", "c++", "-Iproviders", "-Iheaders"};
  for (const auto &package : packages) {
    const auto flags = Process({"pkg-config", "--cflags", package}).finish(after_ms(60000));
    if (!flags.exit_code) append_pkg_flags(command, flags.out);
  }
  command.push_back("-");
  const auto deadline = after_ms(60000);
  Process dependencies(command, bundle);
  dependencies.write(translation, deadline);
  const auto result = dependencies.finish(deadline);
  check(!result.exit_code, "Header dependency compiler failed: " + result.err);
  save(work / "header-deps.mk", result.out);

  auto paths = dependency_paths(result.out, "roots");
  std::erase_if(paths, [](const auto &path) {
    return !path.starts_with("headers/") && !path.starts_with("providers/");
  });
  std::string listed;
  for (const auto &path : paths) listed += path + '\n';
  save(work / "header-deps.txt", listed);
  return paths;
}
} // namespace v5

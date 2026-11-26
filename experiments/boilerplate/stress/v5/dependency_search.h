#pragma once
#include "transfer_support.h"
#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace v5 {
inline std::string module_name(const std::string &name) {
  check(!name.empty() && name.front() != '-' &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQ"
                                   "RSTUVWXYZ0123456789+_.-") ==
                std::string::npos,
        "Invalid pkg-config module name");
  return name;
}

inline Json strings_json(const auto &values) {
  auto output = Json::array();
  for (const auto &value : values)
    output.push(Json::string(value));
  return output;
}

inline Args string_list(const Json &value) {
  Args output;
  check(value.is_array() || value.null(), "Expected an array of names");
  for (auto item : value.items()) {
    check(item.is_string() && !item.text().empty(), "Expected a nonempty name");
    output.push_back(item.text());
  }
  return output;
}

struct DependencyRejection {
  std::string status, detail;
};

class LocalModules {
public:
  Json get(const std::string &name) {
    if (auto found = cache.find(name); found != cache.end())
      return found->second;
    module_name(name);
    if (!satisfies(name))
      throw DependencyRejection{"dependency_environment_gap", name};
    auto record = Json::object();
    auto version = line({"pkg-config", "--modversion", name});
    auto path = line({"pkg-config", "--path", name});
    record.set("version", Json::string(version));
    record.set("metadata", Json::string(path));
    record.set("metadata_sha256", Json::string(sha256(read_file(path))));
    for (const auto *kind : {"requires", "requires-private"}) {
      auto dependencies = Json::array();
      std::istringstream lines(
          run({"pkg-config", std::string("--print-") + kind, name}));
      for (std::string constraint; std::getline(lines, constraint);) {
        if (constraint.empty())
          continue;
        std::istringstream tokens(constraint);
        std::string first;
        tokens >> first;
        auto entry = Json::object();
        entry.set("name", Json::string(module_name(first)));
        entry.set("constraint", Json::string(constraint));
        dependencies.push(entry);
      }
      record.set(kind, dependencies);
    }
    cache.emplace(name, record);
    return record;
  }

  bool satisfies(const std::string &constraint) {
    const auto found = checks.find(constraint);
    if (found != checks.end())
      return found->second;
    const auto result =
        Process({"pkg-config", "--exists", constraint}).finish(after_ms(5000));
    check(result.exit_code == 0 || result.exit_code == 1,
          "pkg-config could not check the dependency");
    const bool present = result.exit_code == 0;
    checks.emplace(constraint, present);
    return present;
  }

private:
  static std::string line(const Args &command) {
    auto value = run(command);
    if (!value.empty() && value.back() == '\n')
      value.pop_back();
    check(!value.empty() && value.find('\n') == std::string::npos,
          "Expected one pkg-config value");
    return value;
  }
  std::map<std::string, Json> cache;
  std::map<std::string, bool> checks;
};

struct AppDependencies {
  std::set<std::string> direct;
  std::map<std::string, Json> closure;
  int pcre_width =
      0; // One generic PCRE2 width for the emitted translation unit.
};

struct DependencyPolicy {
  std::set<std::string> denied;
  std::map<std::string, std::string> minimum_versions;
};

inline void add_module(AppDependencies &app, LocalModules &local,
                       const DependencyPolicy &policy,
                       const std::string &name) {
  if (app.closure.contains(name))
    return;
  if (policy.denied.contains(name))
    throw DependencyRejection{"dependency_policy_rejected", name};
  if (auto min = policy.minimum_versions.find(name);
      min != policy.minimum_versions.end()) {
    const auto constraint = name + " >= " + min->second;
    if (!local.satisfies(constraint))
      throw DependencyRejection{"dependency_environment_gap", constraint};
  }
  const auto package = local.get(name);
  check(app.closure.size() < 64, "Dependency closure exceeded the trial bound");
  app.closure.emplace(name, package);
  for (auto kind : {"requires", "requires-private"})
    for (auto dependency : package[kind].items()) {
      const auto constraint = required_text(dependency, "constraint");
      if (!local.satisfies(constraint))
        throw DependencyRejection{"dependency_environment_gap", constraint};
      add_module(app, local, policy, required_text(dependency, "name"));
    }
}

inline void add_direct(AppDependencies &app, LocalModules &local,
                       const DependencyPolicy &policy,
                       const std::string &name) {
  add_module(app, local, policy, module_name(name));
  app.direct.insert(name);
}

struct DependencySelection {
  Args providers;
  AppDependencies app;
  Json trials = Json::array();
  size_t complete_paths = 0;
  std::string status;
};

inline auto marginal_cost(const AppDependencies &base,
                          const AppDependencies &app) {
  return std::pair(app.closure.size() - base.closure.size(),
                   app.direct.size() - base.direct.size());
}

inline DependencySelection
choose_dependencies(const Json &providers, const Args &effects,
                    const AppDependencies &base, LocalModules &local,
                    const DependencyPolicy &policy, bool rank, size_t budget) {
  DependencySelection result;
  result.status = "no_typed_provider";
  if (std::any_of(effects.begin(), effects.end(), [&](const auto &effect) {
        const auto rows = providers.items();
        return std::none_of(rows.begin(), rows.end(), [&](auto row) {
          return row["effect"].text() == effect;
        });
      }))
    return result;
  std::set<std::string> rejections;
  Args path;
  bool exhausted = false;
  auto visit = [&](auto &&visit, const AppDependencies &app) -> void {
    for (auto row : providers.items()) {
      if (row["effect"].text() != effects.at(path.size()))
        continue;
      if (result.trials.size() == budget) {
        exhausted = true;
        return;
      }
      auto entry = Json::object();
      auto id = required_text(row, "id");
      entry.set("prefix", strings_json(path));
      entry.set("provider", Json::string(id));
      auto next = app;
      try {
        const auto width = row["width"].integer();
        if (width && next.pcre_width && width != next.pcre_width)
          throw DependencyRejection{"dependency_conflict",
                                    "PCRE2_CODE_UNIT_WIDTH"};
        if (width)
          next.pcre_width = static_cast<int>(width);
        add_direct(next, local, policy, required_text(row, "package"));
        entry.set("status", Json::string("compatible"));
      } catch (const DependencyRejection &reason) {
        entry.set("status", Json::string(reason.status));
        entry.set("detail", Json::string(reason.detail));
        rejections.insert(reason.status);
        result.trials.push(entry);
        continue;
      }
      if (path.size() + 1 == effects.size()) {
        const auto score = marginal_cost(base, next);
        entry.set("new_closure_modules", Json::number(score.first));
        entry.set("new_direct_modules", Json::number(score.second));
      }
      result.trials.push(entry);
      path.push_back(id);
      if (path.size() < effects.size()) {
        visit(visit, next);
      } else {
        ++result.complete_paths;
        if (result.providers.empty() ||
            (rank &&
             marginal_cost(base, next) < marginal_cost(base, result.app))) {
          result.providers = path;
          result.app = std::move(next);
        }
      }
      path.pop_back();
      if (exhausted)
        return;
    }
  };
  visit(visit, base);
  if (exhausted) {
    result.status = "search_budget_exhausted";
    result.providers.clear();
  } else if (!result.providers.empty()) {
    result.status = "selected";
  } else {
    check(!rejections.empty(), "Missing dependency diagnostic");
    result.status = rejections.contains("dependency_environment_gap")
                        ? "dependency_environment_gap"
                    : rejections.contains("dependency_policy_rejected")
                        ? "dependency_policy_rejected"
                        : "dependency_conflict";
  }
  return result;
}

inline Json dependency_lock(const AppDependencies &app) {
  auto lock = Json::object(), packages = Json::object();
  lock.set("direct", strings_json(app.direct));
  for (const auto &[name, record] : app.closure)
    packages.set(name, record);
  lock.set("modules", packages);
  if (app.pcre_width)
    lock.set("PCRE2_CODE_UNIT_WIDTH", Json::number(app.pcre_width));
  return lock;
}
} // namespace v5

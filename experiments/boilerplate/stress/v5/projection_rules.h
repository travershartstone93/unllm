#pragma once

#include "transfer_support.h"
#include <map>
#include <regex>
#include <set>
#include <sstream>

namespace v5 {

// The stage exporter uses one statement per line, primitive declarations,
// default file I/O, and positive rules over flat atoms. Refuse unsupported
// syntax rather than slice a program with dependencies we cannot enumerate.
class ProjectionRules {
  struct Statement {
    std::string relation, text;
    bool output = false;
  };
  std::vector<Statement> statements_;
  std::map<std::string, std::set<std::string>> dependencies_;
  std::set<std::string> declared_, inputs_, outputs_;

public:
  explicit ProjectionRules(const std::string &source) {
    static const std::string identifier = "[A-Za-z_][A-Za-z_0-9]*";
    static const std::string column = identifier + R"(\s*:\s*(?:symbol|number))";
    static const std::string term = "(?:" + identifier + R"(|-?[0-9]+|"(?:[^"\\]|\\.)*"))";
    static const std::string atom = "(" + identifier + R"()\s*\(\s*)" +
                                    term + R"((?:\s*,\s*)" + term + R"()*\s*\))";
    static const std::regex declaration(R"(\.decl\s+()" + identifier + R"()\s*\(\s*)" +
                                        column + R"((?:\s*,\s*)" + column + R"()*\s*\))");
    static const std::regex io(R"(\.(input|output)\s+()" + identifier + ")");
    static const std::regex rule(atom + R"(\s*:-\s*(.+)\.)");
    static const std::regex body_atom(R"(\s*)" + atom + R"(\s*(,|$))");

    std::istringstream lines(source);
    for (std::string line; std::getline(lines, line);) {
      const auto first = line.find_first_not_of(" \t\r");
      if (first == line.npos) continue;
      line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
      if (line.starts_with("//")) continue;
      std::smatch match;
      if (std::regex_match(line, match, declaration)) {
        const auto name = match[1].str();
        check(declared_.insert(name).second, "Repeated Datalog declaration: " + name);
        statements_.push_back({name, line});
      } else if (std::regex_match(line, match, io)) {
        const auto name = match[2].str();
        const bool output = match[1] == "output";
        auto &relations = output ? outputs_ : inputs_;
        check(relations.insert(name).second, "Repeated Datalog I/O directive: " + name);
        statements_.push_back({name, line, output});
      } else {
        check(std::regex_match(line, match, rule), "Unsupported staged Datalog statement: " + line);
        const auto name = match[1].str();
        statements_.push_back({name, line});
        const auto body = match[2].str();
        auto &dependencies = dependencies_[name];
        auto cursor = body.cbegin();
        while (cursor != body.cend()) {
          check(std::regex_search(cursor, body.cend(), match, body_atom,
                                  std::regex_constants::match_continuous),
                "Unsupported staged Datalog rule body: " + line);
          dependencies.insert(match[1].str());
          cursor = match[0].second;
          check((cursor == body.cend()) == match[2].str().empty(),
                "Incomplete staged Datalog rule body: " + line);
        }
      }
    }
    check(!outputs_.empty(), "No staged Datalog outputs");
    for (const auto &statement : statements_)
      check(declared_.contains(statement.relation), "Undeclared Datalog relation: " + statement.relation);
    for (const auto &[name, dependencies] : dependencies_)
      for (const auto &dependency : dependencies)
        check(declared_.contains(dependency), "Undeclared Datalog dependency of " + name + ": " + dependency);
  }

  const auto &inputs() const { return inputs_; }
  const auto &outputs() const { return outputs_; }

  struct Slice {
    std::string source;
    std::set<std::string> inputs;
  };

  Slice slice(const std::set<std::string> &outputs) const {
    std::set<std::string> needed;
    std::vector<std::string> visit(outputs.begin(), outputs.end());
    for (std::size_t i = 0; i < visit.size(); ++i) {
      const auto &name = visit[i];
      if (!needed.insert(name).second) continue;
      const auto dependencies = dependencies_.find(name);
      if (dependencies != dependencies_.end())
        visit.insert(visit.end(), dependencies->second.begin(), dependencies->second.end());
    }
    Slice result;
    for (const auto &name : inputs_)
      if (needed.contains(name)) result.inputs.insert(name);
    for (const auto &statement : statements_)
      if (needed.contains(statement.relation) &&
          (!statement.output || outputs.contains(statement.relation)))
        result.source += statement.text + '\n';
    return result;
  }
};

} // namespace v5

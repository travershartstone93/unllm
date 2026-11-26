#include "group_report.h"
#include <algorithm>
#include <vector>

namespace unllm::native {
namespace {
struct Candidate {
  std::string role;
  std::size_t slot, index, width;
  Json expression;
};

Json decision(const std::string &name) {
  auto result = Json::object();
  result.set("decision", Json::string(name));
  return result;
}

std::string label(const Json &expr) {
  if (expr.is_string())
    return expr.text();
  if (expr.contains("last_position"))
    return "last input row number";
  if (expr.contains("first_position"))
    return "first input row number";
  if (expr.contains("count"))
    return "row count";
  for (const auto &[kind, name] : expr.members()) {
    if (kind == "count_distinct")
      return "number of distinct values of " + name.text();
    if (kind == "at_min" || kind == "at_max")
      return name["field"].text() + " at the " +
             (kind == "at_min" ? "minimum " : "maximum ") + name["by"].text();
    if (name.is_string())
      return kind + " " + name.text();
  }
  return expr.dump();
}

// A matching deletion must explain the whole row, including empty fields.
bool matches_row(const Json &actual, const Json &expected, const Candidate &c) {
  if (!actual.is_string() || !expected.is_string())
    return false;
  auto row = actual.text();
  if (static_cast<std::size_t>(std::count(row.begin(), row.end(), '\t')) + 1 !=
      c.width)
    return false;
  std::size_t start = 0;
  for (std::size_t i = 0; i < c.index; ++i)
    start = row.find('\t', start) + 1;
  if (c.index + 1 == c.width)
    row.erase(start - 1); // remove the preceding tab with the final field
  else
    row.erase(start, row.find('\t', start) + 1 - start);
  return row == expected.text();
}

// A single changed projection must leave every other destination identical.
bool explains(const Json &actual, const Json &expected, const Candidate &c) {
  for (std::size_t i = 0; i < actual.size(); ++i) {
    auto a = actual.at(i), e = expected.at(i);
    if (i != c.slot) {
      if (canonical(a) != canonical(e))
        return false;
      continue;
    }
    if (!a.is_array() || !e.is_array() || !a.size() || a.size() != e.size())
      return false;
    for (std::size_t row = 0; row < a.size(); ++row)
      if (!matches_row(a.at(row), e.at(row), c))
        return false;
  }
  return true;
}
} // namespace

Json check_projection(const Json &spec, const Json &requirements,
                      const Json &suite) {
  const auto roles = spec["roles"];
  std::vector<Candidate> candidates;
  for (std::size_t slot = 0; slot < roles.size(); ++slot) {
    const auto role = roles.at(slot);
    const auto id = role["id"].text();
    const auto goal = requirements[id];
    const auto report = goal["report"];
    const auto select = report["select"].items();
    const auto order = report["order_by"].items();
    if (role["output_type"].text() != "text/plain" || role["multiple"].flag() ||
        role["content"].text() != "whole" || select.size() < 2 ||
        !goal["uncovered"].is_array() || goal["uncovered"].size())
      continue;
    for (std::size_t i = 0; i < select.size(); ++i) {
      if (std::any_of(order.begin(), order.end(), [&](const Json &term) {
            return canonical(term["value"]) == canonical(select[i]);
          }))
        candidates.push_back({id, slot, i, select.size(), select[i]});
    }
  }

  bool failure = false, missing_evidence = false;
  for (const auto &[name, check] : suite["checks"].members()) {
    if (candidates.empty() || !check["pass_"].is_boolean())
      return decision("skip");
    if (check["pass_"].flag())
      continue;
    failure = true;
    if (check.contains("error") ||
        (check.contains("exit") &&
         (!check["exit"].is_integer() || check["exit"].integer() != 0)))
      return decision("skip");
    auto actual = check["observed"], expected = check["expected"];
    if (!check.contains("expected") || !check.contains("observed")) {
      missing_evidence = true;
      continue;
    }
    if (!actual.is_array() || !expected.is_array() ||
        actual.size() != roles.size() || expected.size() != roles.size())
      return decision("skip");
    std::erase_if(candidates, [&](const Candidate &c) {
      return !explains(actual, expected, c);
    });
  }
  if (!failure || candidates.empty())
    return decision("skip");
  if (candidates.size() == 1 && !missing_evidence) {
    const auto &c = candidates.front();
    auto result = decision("repair");
    result.set("role", Json::string(c.role));
    result.set("slot", Json::number(c.slot));
    result.set("index", Json::number(c.index));
    result.set("field", c.expression);
    return result;
  }
  std::vector<std::string> labels;
  for (const auto &c : candidates) {
    auto field = label(c.expression);
    if (roles.size() > 1)
      field += " in output " + c.role;
    if (std::find(labels.begin(), labels.end(), field) == labels.end())
      labels.push_back(field);
  }
  std::string names;
  for (const auto &field : labels) {
    if (!names.empty())
      names += ", ";
    names += field;
  }
  auto result = decision("clarify");
  auto question = labels.size() == 1
                      ? "Should the program print the " + names +
                            " as a column or use it only for sorting?"
                      : "Which of these sorting fields should also be printed "
                        "as columns: " +
                            names + "?";
  result.set("question", Json::string(question));
  return result;
}
} // namespace unllm::native

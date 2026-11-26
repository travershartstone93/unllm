#include "group_report.h"
#include <iostream>
#include <stdexcept>

using namespace unllm::native;

namespace {
void must_reject(const RepresentativeRows &intent, const Json &columns,
                 const Json &plan) {
  try {
    verify_representative_rows(intent, columns, plan);
  } catch (const Unsupported &) {
    return;
  }
  throw std::runtime_error("Accepted changed row behavior: " + plan.dump());
}
} // namespace

int main() try {
  // Nonconsecutive fields, a signed comparison and two same-typed output fields
  // catch index/role substitution even when every physical port still connects.
  const auto report = Json::parse(
      R"({"columns":["price","unused","batch","sku"],"group_by":["batch"],
    "select":["batch",{"at_max":{"field":"sku","by":"price"}}],
    "having":[{"value":{"at_max":{"field":"price","by":"price"}},"comparison":"ge","literal":-2}],
    "order_by":[{"value":"batch","direction":"desc"}]})");
  std::optional<RepresentativeRows> intent;
  auto ops = plan_report_rows(report, "text/plain", &intent);
  if (!intent || ops.size() != 4)
    throw std::runtime_error("Expected winner report with four primitives");
  const auto columns = report["columns"];
  auto checked = verify_representative_rows(*intent, columns, ops);
  if (checked["input"]["input"]["input"]["ties"].text() != "earliest")
    throw std::runtime_error("Earliest tie policy missing");
  // A stable numeric sort permits either encounter preference. Reversing
  // both the direction and endpoint preserves the extreme but changes ties.
  for (const auto &mode : {"at_min", "at_max"}) {
    auto ranked = report.clone();
    auto value = Json::object();
    value.set(
        mode,
        Json::parse(R"({"field":"sku","by":"price","ties":"last_in_file"})"));
    ranked.set("select", Json::array());
    ranked["select"].push(value);
    ranked.erase("having");
    std::optional<RepresentativeRows> latest;
    auto chain = plan_report_rows(ranked, "text/plain", &latest);
    if (!latest || !latest->winner.last_on_tie || latest->winner.which != mode)
      throw std::runtime_error(
          "Lost the requested numeric extreme or tie-breaker");
    verify_representative_rows(*latest, columns, chain);
    auto earliest = *latest;
    earliest.winner.last_on_tie = false;
    must_reject(earliest, columns, chain);
    auto changed = chain.clone();
    changed.at(1)["parameters"].set("which", Json::string("first"));
    must_reject(*latest, columns, changed);
  }
  auto swapped = Json::array();
  for (auto i : {2, 0, 1, 3})
    swapped.push(ops.at(i));
  must_reject(*intent, columns, swapped);
  auto mutate = [&](int index, const std::string &key, Json value) {
    auto candidate = ops.clone();
    candidate.at(index)["parameters"].set(key, value);
    must_reject(*intent, columns, candidate);
  };
  mutate(0, "keys", Json::string("3"));
  mutate(0, "group_order", Json::string("asc"));
  mutate(1, "which", Json::string("last"));
  mutate(1, "order_by", Json::string("2:num:desc"));
  mutate(1, "order_by", Json::string("0:num:asc"));
  mutate(2, "type", Json::string("text"));
  mutate(2, "value", Json::string("2"));
  mutate(2, "comparison", Json::string("gt"));
  mutate(2, "column", Json::number(1));
  mutate(3, "fields", Json::string("3,2"));
  auto unknown = ops.clone();
  unknown.at(2).set("outcome", Json::string("unique_rows"));
  must_reject(*intent, columns, unknown);
  auto duplicate = ops.clone();
  duplicate.push(ops.at(3));
  must_reject(*intent, columns, duplicate);

  auto constrained = *intent;
  auto text_test = Json::parse(R"({"outcome":"filter_records","parameters":{
        "column":0,"comparison":"eq","type":"text","value":"open"}})");
  auto with_filter = Json::array();
  with_filter.push(text_test);
  for (const auto &op : ops.items())
    with_filter.push(op);
  constrained.members.push_back({"price", "eq", "text", "open"});
  must_reject(constrained, columns, with_filter);
  for (const auto &literal : {"-02", "+04"}) {
    constrained.members.front().literal = literal;
    with_filter.at(0)["parameters"].set("value", Json::string(literal));
    verify_representative_rows(constrained, columns, with_filter);
  }

  // Sorting on a selected field requires a separate stable ordering step.
  auto sorted = report.clone();
  sorted["order_by"].at(0).set("value", report["select"].at(1));
  auto sorted_ops = plan_report_rows(sorted, "text/plain", &intent);
  if (!intent || sorted_ops.size() != 5)
    throw std::runtime_error("Expected explicit row sort");
  verify_representative_rows(*intent, columns, sorted_ops);
  auto bad = sorted_ops.clone();
  bad.at(3)["parameters"].set("order_by", Json::string("3:int:desc"));
  must_reject(*intent, columns, bad);

  auto aggregate = report.clone();
  aggregate.set("select", Json::parse(R"([{"count":"*"}])"));
  plan_report_rows(aggregate, "text/plain", &intent);
  if (intent)
    throw std::runtime_error(
        "Unexpected representative-only contract for mixed reduction");
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

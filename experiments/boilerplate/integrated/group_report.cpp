#include "group_report.h"
#include <algorithm>
#include <compare>
#include <iterator>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace unllm::native {
namespace {
struct Expr {
  std::string kind;
  int column = -1;
  int by = -1;
  bool last_on_tie = false;
  auto operator<=>(const Expr &) const = default;
};
struct GroupCondition {
  Expr value;
  std::string comparison;
  Json literal;
};
struct Order {
  Expr value;
  std::string direction, type;
};

std::string join(const std::vector<std::string> &terms) {
  std::string result;
  for (const auto &term : terms) {
    if (!result.empty())
      result += ",";
    result += term;
  }
  return result;
}

struct Report {
  std::vector<std::string> columns;
  std::vector<Expr> keys, projection, needed;
  std::vector<Order> order;
  std::vector<GroupCondition> having;

  int column(const Json &name) const {
    auto it = std::find(columns.begin(), columns.end(), name.text());
    if (it == columns.end())
      throw Unsupported("Unknown report field: " + name.dump());
    return static_cast<int>(it - columns.begin());
  }

  Expr expression(const Json &value) const {
    if (value.is_string()) {
      Expr key{"key", column(value)};
      if (std::find(keys.begin(), keys.end(), key) == keys.end())
        throw Unsupported(
            "An unaggregated report field must be a grouping key");
      return key;
    }
    if (!value.is_object() || value.size() != 1)
      throw Unsupported("Expected a report field or a single aggregate");
    auto [kind, arg] = value.members().front();
    if (kind == "first_position" || kind == "last_position") {
      if (!arg.is_boolean() || !arg.flag())
        throw Unsupported("Source position requires true");
      return {kind};
    }
    if (kind == "count" && arg.text() == "*")
      return {kind};
    if (kind == "at_min" || kind == "at_max") {
      fields_only(arg, {"field", "by", "ties"});
      const auto ties =
          arg.contains("ties") ? required_text(arg, "ties") : "first_in_file";
      if (ties != "first_in_file" && ties != "last_in_file")
        throw Unsupported("Unknown encounter-order tie-breaker");
      return {kind, column(arg["field"]), column(arg["by"]),
              ties == "last_in_file"};
    }
    if (kind == "first" || kind == "last")
      return {kind, column(arg)};
    if (kind == "min" || kind == "max" || kind == "sum" ||
        kind == "count_distinct")
      return {kind, column(arg)};
    throw Unsupported("Unknown report expression: " + value.dump());
  }

  explicit Report(const Json &goal) {
    fields_only(goal, {"columns", "group_by", "select", "order_by", "header",
                       "having"});
    for (const std::string field :
         {"columns", "group_by", "select", "order_by"}) {
      const auto list = goal[field];
      if (!list.is_array() || (field != "order_by" && !list.size()))
        throw Unsupported(std::string("Expected report array: ") + field);
    }
    for (const auto &name : goal["columns"].items()) {
      if (name.text().empty() || std::find(columns.begin(), columns.end(),
                                           name.text()) != columns.end())
        throw Unsupported(
            "Report source field names must be distinct and nonempty");
      columns.push_back(name.text());
    }
    for (const auto &name : goal["group_by"].items()) {
      Expr key{"key", column(name)};
      if (std::find(keys.begin(), keys.end(), key) != keys.end())
        throw Unsupported("Duplicate report group key");
      keys.push_back(key);
    }
    for (const auto &value : goal["select"].items())
      projection.push_back(expression(value));
    needed = projection;
    auto conditions = goal["having"];
    if (goal.contains("having") && !conditions.is_array())
      throw Unsupported("Expected report array: having");
    static const std::set<std::string> comparisons{"eq", "ne", "lt",
                                                   "le", "gt", "ge"};
    for (const auto &condition : conditions.items()) {
      fields_only(condition, {"value", "comparison", "literal"});
      auto expr = expression(condition["value"]);
      auto cmp = required_text(condition, "comparison");
      auto lit = condition["literal"];
      if (!comparisons.contains(cmp))
        throw Unsupported("Unknown group comparison: " + cmp);
      if (!lit.is_string() &&
          !(lit.is_integer() && std::to_string(lit.integer()) == lit.dump()))
        throw Unsupported(
            "Group comparison requires a string or signed integer literal");
      having.push_back({expr, cmp, lit});
      needed.push_back(expr);
    }
    for (const auto &term : goal["order_by"].items()) {
      fields_only(term, {"value", "direction", "type"});
      auto expr = expression(term["value"]);
      auto dir = required_text(term, "direction");
      const bool scalar = expr.kind == "key" || expr.kind == "first" ||
                          expr.kind == "last" || expr.by >= 0;
      auto type = term.contains("type") ? required_text(term, "type")
                                        : (scalar ? "text" : "int");
      if ((dir != "asc" && dir != "desc") ||
          (type != "text" && type != "int") || (!scalar && type != "int"))
        throw Unsupported("Invalid report ordering");
      order.push_back({expr, dir, type});
      needed.push_back(expr);
    }
  }
};

bool reduction(const Expr &e) {
  return e.kind == "count" || e.kind == "sum" || e.kind == "count_distinct";
}
bool position(const Expr &e) {
  return e.kind == "first_position" || e.kind == "last_position";
}

// Describe the requested behavior using field identities before lowering to
// any numbered physical columns. Multiple distinct winners or reductions are
// still supported by the report compiler, beyond this checker’s fragment.
std::optional<RepresentativeRows> representative_goal(const Report &r) {
  RepresentativeRows intent;
  std::optional<RowWinner> winner;
  for (const auto &e : r.needed) {
    if (e.kind == "key")
      continue;
    if (e.kind != "first" && e.kind != "last" && e.kind != "at_min" &&
        e.kind != "at_max")
      return std::nullopt;
    RowWinner next{e.kind, e.by < 0 ? std::string{} : r.columns.at(e.by),
                   e.last_on_tie};
    if (winner && *winner != next)
      return std::nullopt;
    winner = next;
  }
  if (!winner)
    return std::nullopt;
  intent.winner = *winner;
  for (const auto &key : r.keys)
    intent.keys.push_back(r.columns.at(key.column));
  for (const auto &e : r.projection)
    intent.projection.push_back(r.columns.at(e.column));
  for (const auto &t : r.having)
    intent.winners.push_back(
        {r.columns.at(t.value.column), t.comparison,
         t.literal.is_integer() ? "int" : "text",
         t.literal.is_integer() ? t.literal.dump() : t.literal.text()});
  for (const auto &t : r.order)
    intent.order.push_back({r.columns.at(t.value.column), t.type, t.direction});
  return intent;
}

using Params = std::initializer_list<std::pair<std::string, Json>>;
class Builder {
public:
  Json operations = Json::array();
  void add(const std::string &effect, Params values) {
    auto op = Json::object(), params = Json::object();
    for (const auto &[key, value] : values)
      params.set(key, value);
    op.set("outcome", Json::string(effect));
    op.set("parameters", params);
    operations.push(op);
  }
};
} // namespace

Json plan_group_report(const Json &goal, const std::string &input,
                       const std::string &output, Json &verified_rows) {
  const auto str = Json::string;
  Builder plan;

  if (input == "text/csv") {
    auto header = goal["header"].text();
    if (header != "present" && header != "absent")
      throw Unsupported("CSV reports require an explicit header setting");
    plan.add("read_csv_records", {{"header", str(header)}});
  } else {
    if (goal.contains("header"))
      throw Unsupported("Header setting applies only to CSV reports");
    if (input == "application/json")
      plan.add("read_json_records", {{"fields", str(goal["columns"].dump())}});
    else if (input != "text/tab-separated-values")
      throw Unsupported("Unsupported grouped report input");
  }

  std::optional<RepresentativeRows> intent;
  const auto begin_rows = plan.operations.size();
  for (const auto &op : plan_report_rows(goal, output, &intent).items())
    plan.operations.push(op);
  verified_rows = intent
                      ? verify_representative_rows(*intent, goal["columns"],
                                                   plan.operations, begin_rows)
                      : Json{};
  return plan.operations;
}

Json plan_report_rows(const Json &goal, const std::string &output,
                      std::optional<RepresentativeRows> *intent) {
  const Report report(goal);
  if (intent)
    *intent = representative_goal(report);
  const auto str = Json::string;
  const auto num = Json::number;
  Builder plan;
  if (output != "text/plain" &&
      !(output == "application/json" && report.projection.size() == 1))
    throw Unsupported("Unsupported grouped report output");
  // Map each requested value to a physical field. Reducing a group changes the
  // row layout, so numeric annotations must survive that projection explicitly.
  std::map<Expr, std::string> fields;
  std::vector<std::string> group_columns;
  for (const auto &key : report.keys) {
    fields[key] = std::to_string(key.column);
    group_columns.push_back(fields[key]);
  }
  const std::string partition = join(group_columns);
  std::set<Expr> values(report.needed.begin(), report.needed.end());
  std::vector<Expr> reductions, positions;
  std::copy_if(values.begin(), values.end(), std::back_inserter(reductions),
               reduction);
  std::copy_if(values.begin(), values.end(), std::back_inserter(positions),
               position);
  const bool collapse = reductions.size() == 1;
  // A representative row keeps its source position. With several cumulative
  // aggregates the representative must be the final member of its group.
  const bool keep_position =
      !collapse && positions.size() == 1 &&
      // A predicate needs a numbered field. Materialize the group's source
      // position when it would otherwise live only in row metadata.
      std::none_of(report.having.begin(), report.having.end(),
                   [](const GroupCondition &condition) {
                     return position(condition.value);
                   }) &&
      (reductions.empty() || positions.front().kind == "last_position");
  // Values taken from the same winning row can be projected directly from
  // that row. Other representatives must be materialized before reduction.
  std::set<std::tuple<std::string, int, bool>> representatives;
  for (const auto &e : values)
    if (e.kind == "first" || e.kind == "last" || e.by >= 0)
      representatives.emplace(e.kind, e.by, e.last_on_tie);
  const bool keep_representative =
      representatives.size() == 1 && reductions.empty() && positions.empty();
  int next = static_cast<int>(report.columns.size());
  int source_position = -1;
  for (const auto &e : values) {
    if (e.kind == "key" || (collapse && reduction(e)))
      continue;
    int column = e.column;
    if (position(e)) {
      if (keep_position) {
        fields[e] = "pos";
        continue;
      }
      if (source_position < 0) {
        plan.add("rank_records",
                 {{"keys", str("all")}, {"order_by", str("encounter")}});
        source_position = next++;
      }
      column = source_position;
    }
    if (e.kind == "first" || e.kind == "last" || e.by >= 0) {
      if (keep_representative) {
        fields[e] = std::to_string(e.column);
        continue;
      }
      auto order = e.by >= 0
                       ? std::to_string(e.by) +
                             (e.kind == "at_min" ? ":int:asc" : ":int:desc")
                   : e.kind == "first" ? "encounter"
                                       : "pos:int:desc";
      if (e.last_on_tie)
        order += ",pos:int:desc";
      plan.add("first_matching_field", {{"keys", str(partition)},
                                        {"order_by", str(order)},
                                        {"frame", str("whole")},
                                        {"condition", str("always")},
                                        {"value", str("")},
                                        {"field", num(e.column)}});
      ++next; // presence flag precedes the requested field
    } else if (reduction(e)) {
      if (e.kind == "count_distinct") {
        plan.add("rank_records",
                 {{"keys", str(partition + "," + std::to_string(column))},
                  {"order_by", str("encounter")}});
        plan.add("conditional_field", {{"column", num(next++)},
                                       {"comparison", str("eq")},
                                       {"type", str("int")},
                                       {"value", str("1")},
                                       {"when_true", str("text:1")},
                                       {"when_false", str("text:0")}});
        column = next++;
      }
      if (e.kind == "count")
        plan.add("rank_records",
                 {{"keys", str(partition)}, {"order_by", str("encounter")}});
      else
        plan.add("running_total",
                 {{"keys", str(partition)}, {"column", num(column)}});
    } else {
      auto measure = e.kind == "first_position"  ? "min"
                     : e.kind == "last_position" ? "max"
                                                 : e.kind;
      plan.add("annotate_group_measure", {{"measure", str(measure)},
                                          {"column", num(column)},
                                          {"keys", str(partition)},
                                          {"value", str("")}});
    }
    fields[e] = std::to_string(next++);
    if (collapse)
      group_columns.push_back(fields[e]); // constant within the original group
  }

  std::string group_order = "encounter", result_order = "group";
  std::size_t key_start = 0;
  bool natural_order = true;
  if (!report.order.empty()) {
    const auto &first = report.order.front();
    if (keep_position && position(first.value)) {
      result_order = "source_" + first.direction;
      key_start =
          report.order.size(); // distinct groups have distinct source positions
    } else if (collapse && first.value == reductions.front()) {
      result_order = "value_" + first.direction;
      key_start = 1;
    }
  }
  if (key_start < report.order.size())
    group_order = report.order[key_start].direction;
  for (std::size_t i = key_start; i < report.order.size(); ++i) {
    const auto &term = report.order[i];
    auto k = i - key_start;
    if (k >= report.keys.size() || term.value != report.keys[k] ||
        term.type != "text" || term.direction != group_order)
      natural_order = false;
  }
  plan.add("group_rows", {{"keys", str(join(group_columns))},
                          {"group_order", str(group_order)}});
  if (collapse) {
    const auto &e = reductions.front();
    plan.add(
        "aggregate_groups",
        {{"measure", str(e.kind == "count_distinct" ? "distinct" : e.kind)},
         {"value_column", num(std::max(0, e.column))},
         {"result_order", str(result_order)}});
    for (auto &[expr, index] : fields) {
      const auto it =
          std::find(group_columns.begin(), group_columns.end(), index);
      index = std::to_string(it - group_columns.begin());
    }
    fields[e] = std::to_string(group_columns.size());
  } else {
    bool last = !reductions.empty() ||
                (keep_position && positions.front().kind == "last_position");
    std::string member_order;
    if (keep_representative) {
      const auto &[kind, by, last_on_tie] = *representatives.begin();
      last = kind == "last" || last_on_tie;
      if (by >= 0) {
        // Taking the last member of the reverse sort yields the same
        // extreme, with the latest encounter among equal values.
        const bool ascending =
            last_on_tie ? kind == "at_max" : kind == "at_min";
        member_order =
            std::to_string(by) + (ascending ? ":num:asc" : ":num:desc");
      }
    }
    plan.add("select_group_row", {{"which", str(last ? "last" : "first")},
                                  {"order_by", str(member_order)},
                                  {"result_order", str(result_order)}});
  }
  for (const auto &condition : report.having) {
    const auto &literal = condition.literal;
    plan.add("filter_records",
             {{"column", num(std::stoi(fields.at(condition.value)))},
              {"comparison", str(condition.comparison)},
              {"type", str(literal.is_integer() ? "int" : "text")},
              {"value",
               str(literal.is_integer() ? literal.dump() : literal.text())}});
  }
  if (!natural_order) {
    std::vector<std::string> terms;
    for (const auto &term : report.order)
      terms.push_back(fields.at(term.value) + ":" + term.type + ":" +
                      term.direction);
    plan.add("order_records", {{"order_by", str(join(terms))}});
  }
  std::vector<std::string> projected;
  for (const auto &e : report.projection)
    projected.push_back(fields.at(e));
  if (projected.size() == 1 && projected.front() != "pos")
    plan.add("ordered_column", {{"column", num(std::stoi(projected.front()))}});
  else
    plan.add("report_fields", {{"fields", str(join(projected))}});
  return plan.operations;
}
} // namespace unllm::native

#include "row_semantics.h"
#include <algorithm>
#include <charconv>
#include <string_view>

namespace unllm::native {
namespace {
using ColumnNames = std::vector<std::string>;
enum class Relation { rows, groups, winners, strings };

bool ranking_integer(std::string_view text) {
  if (text.starts_with('+')) {
    text.remove_prefix(1);
    if (text.empty() || text.front() < '0' || text.front() > '9')
      return false;
  }
  std::int64_t value{};
  auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, value);
  return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::vector<std::string> terms(const std::string &s, char separator) {
  std::vector<std::string> result;
  std::size_t start = 0;
  while (true) {
    auto end = s.find(separator, start);
    auto term = s.substr(start, end - start);
    if (term.empty())
      throw Unsupported("Empty column or sort term");
    result.push_back(term);
    if (end == std::string::npos)
      return result;
    start = end + 1;
  }
}
const std::string &field(const ColumnNames &columns, std::string_view index) {
  std::size_t col{};
  auto [end, err] =
      std::from_chars(index.data(), index.data() + index.size(), col);
  if (err != std::errc{} || end != index.data() + index.size() ||
      col >= columns.size())
    throw Unsupported("Field index outside the bound input layout");
  return columns[col];
}
ColumnNames field_list(const ColumnNames &columns, const std::string &s) {
  ColumnNames names;
  for (const auto &index : terms(s, ','))
    names.push_back(field(columns, index));
  return names;
}
RowSort sort_term(const ColumnNames &columns, const std::string &s,
                  std::string_view numeric) {
  const auto parts = terms(s, ':');
  if (parts.size() != 3 || (parts[1] != numeric && parts[1] != "text") ||
      (parts[2] != "asc" && parts[2] != "desc"))
    throw Unsupported("Unsupported row sort contract");
  return {field(columns, parts[0]), parts[1] == numeric ? "int" : "text",
          parts[2]};
}

// Interpret the reviewed primitive effects on rows. Filtering retains encounter
// order and repeats. Group membership retains order within a key. Selecting a
// row retains the original layout. Projection preserves order and multiplicity.
RepresentativeRows interpret(const ColumnNames &columns, const Json &ops,
                             std::size_t begin) {
  if (!ops.is_array() || begin >= ops.size() || ops.size() > 32)
    throw Unsupported("Row effect budget exceeded or empty plan");
  RepresentativeRows meaning;
  Relation relation = Relation::rows;
  for (std::size_t i = begin; i < ops.size(); ++i) {
    auto op = ops.at(i), p = op["parameters"];
    const auto effect = required_text(op, "outcome");
    if (effect == "filter_records" &&
        (relation == Relation::rows || relation == Relation::winners)) {
      fields_only(p, {"column", "type", "comparison", "value"});
      if (!p["column"].is_integer() || !p["value"].is_string())
        throw Unsupported("Invalid row test");
      auto &conditions =
          relation == Relation::rows ? meaning.members : meaning.winners;
      conditions.push_back({field(columns, p["column"].dump()),
                            required_text(p, "comparison"),
                            required_text(p, "type"), p["value"].text()});
    } else if (effect == "group_rows" && relation == Relation::rows) {
      fields_only(p, {"keys", "group_order"});
      meaning.keys = field_list(columns, required_text(p, "keys"));
      auto dir = required_text(p, "group_order");
      if (dir != "asc" && dir != "desc" && dir != "encounter")
        throw Unsupported("Unknown group order");
      if (dir != "encounter")
        for (const auto &key : meaning.keys)
          meaning.order.push_back({key, "text", dir});
      relation = Relation::groups;
    } else if (effect == "select_group_row" && relation == Relation::groups) {
      fields_only(p, {"which", "order_by", "result_order"});
      auto which = required_text(p, "which"),
           result_order = required_text(p, "result_order");
      if ((which != "first" && which != "last") || !p["order_by"].is_string())
        throw Unsupported("Invalid representative selection");
      if (result_order == "source_asc" || result_order == "source_desc")
        meaning.order.clear();
      else if (result_order != "group")
        throw Unsupported("Unknown representative row order");
      meaning.winner = {which, {}};
      if (const auto ranked = p["order_by"].text(); !ranked.empty()) {
        auto sort = sort_term(columns, ranked, "num");
        if (sort.domain != "int")
          throw Unsupported("Unsupported winner tie policy");
        // The member sort is stable. Reading its last row reverses both
        // the numeric extreme and the encounter-order preference on ties.
        const bool last = which == "last";
        const bool minimum =
            last ? sort.direction == "desc" : sort.direction == "asc";
        meaning.winner = {minimum ? "at_min" : "at_max", sort.field, last};
      }
      relation = Relation::winners;
    } else if (effect == "order_records" && relation == Relation::winners) {
      fields_only(p, {"order_by"});
      std::vector<RowSort> order;
      for (const auto &t : terms(required_text(p, "order_by"), ','))
        order.push_back(sort_term(columns, t, "int"));
      order.insert(order.end(), meaning.order.begin(),
                   meaning.order.end()); // stable ties
      meaning.order = std::move(order);
    } else if ((effect == "report_fields" || effect == "ordered_column") &&
               relation == Relation::winners) {
      if (effect == "ordered_column") {
        fields_only(p, {"column"});
        if (!p["column"].is_integer())
          throw Unsupported("Invalid projected column");
        meaning.projection = {field(columns, p["column"].dump())};
      } else {
        fields_only(p, {"fields"});
        meaning.projection = field_list(columns, required_text(p, "fields"));
      }
      relation = Relation::strings;
    } else
      throw Unsupported("Effect outside representative-row contract at step " +
                        std::to_string(i) + ": " + effect);
  }
  if (relation != Relation::strings)
    throw Unsupported("Incomplete representative-row plan");
  return meaning;
}

Json names(const ColumnNames &values) {
  auto result = Json::array();
  for (const auto &v : values)
    result.push(Json::string(v));
  return result;
}
Json node(const std::string &kind, const Json &input) {
  auto obj = Json::object();
  obj.set("kind", Json::string(kind));
  obj.set("input", input);
  return obj;
}
Json tests(Json tree, const std::vector<RowCondition> &conditions) {
  for (const auto &c : conditions) {
    tree = node("filter", tree);
    tree.set("field", Json::string(c.field));
    tree.set("comparison", Json::string(c.comparison));
    tree.set("domain", Json::string(c.domain));
    tree.set("literal", Json::string(c.literal));
  }
  return tree;
}
Json expression(const RepresentativeRows &s, const ColumnNames &columns) {
  auto source = Json::object();
  source.set("kind", Json::string("input_rows"));
  source.set("fields", names(columns));
  auto tree = node("representative", tests(source, s.members));
  tree.set("keys", names(s.keys));
  tree.set("which", Json::string(s.winner.which));
  if (!s.winner.by.empty()) {
    tree.set("by", Json::string(s.winner.by));
    tree.set("ties",
             Json::string(s.winner.last_on_tie ? "latest" : "earliest"));
  }
  tree = tests(tree, s.winners);
  if (!s.order.empty()) {
    auto order = Json::array();
    for (const auto &t : s.order) {
      auto key = Json::object();
      key.set("field", Json::string(t.field));
      key.set("domain", Json::string(t.domain));
      key.set("direction", Json::string(t.direction));
      order.push(key);
    }
    tree = node("order", tree);
    tree.set("keys", order);
  }
  tree = node("project", tree);
  tree.set("fields", names(s.projection));
  return tree;
}
} // namespace

Json verify_representative_rows(const RepresentativeRows &goal,
                                const Json &layout, const Json &operations,
                                std::size_t begin) {
  ColumnNames columns;
  for (const auto &col : layout.items())
    columns.push_back(col.text());
  auto actual = interpret(columns, operations, begin);
  if (actual.members != goal.members || actual.winners != goal.winners)
    throw Unsupported("Row predicate scope, field, comparison or literal "
                      "differs from the goal");
  if (actual.keys != goal.keys || actual.winner != goal.winner)
    throw Unsupported("Grouping, winner or tie policy differs from the goal");
  // The ranking provider parses every eligible value as a signed integer.
  // A text equality can prove that every nonempty group would throw.
  for (const auto &c : actual.members) {
    if (actual.winner.by.empty() || c.field != actual.winner.by ||
        c.comparison != "eq" || c.domain != "text")
      continue;
    if (!ranking_integer(c.literal))
      throw Unsupported("Numeric ranking of " + c.field +
                        " conflicts with its required text value " + c.literal);
  }
  if (actual.projection != goal.projection)
    throw Unsupported("Projected fields differ from the goal");
  if (goal.order.size() > actual.order.size() ||
      !std::equal(goal.order.begin(), goal.order.end(), actual.order.begin()))
    throw Unsupported("Result ordering differs from the goal");
  return expression(goal, columns);
}
} // namespace unllm::native

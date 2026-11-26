#include "report_goal.h"
#include "group_report.h"
#include "predicate_scope.h"
#include "row_choice.h"
#include "rank_reference.h"
#include <algorithm>
#include <map>
#include <set>
#include <unicode/ubrk.h>
#include <unicode/utext.h>

namespace unllm::native {
namespace {
Json operation(const std::string &name, const Json &parameters) {
  auto op = Json::object();
  op.set("outcome", Json::string(name));
  op.set("parameters", parameters);
  return op;
}
Json param(const std::string &name, const std::string &value) {
  auto args = Json::object();
  args.set(name, Json::string(value));
  return args;
}
Json expression(Json value) {
  if (value.is_object() && value.size() == 1 && value.contains("field"))
    return Json::string(required_text(value, "field"));
  return value;
}

// Resolve a repeated quote only if exactly one match shares a sentence with
// a uniquely quoted sibling (e.g. the other field in the same projection).
size_t contextual_occurrence(const Json &evidence, const std::string &request,
                             const std::string &path, const std::string &quote,
                             const std::set<std::string> &winner_uses) {
  UErrorCode status = U_ZERO_ERROR;
  icu::LocalUTextPointer text(
      utext_openUTF8(nullptr, request.data(), request.size(), &status));
  icu::LocalUBreakIteratorPointer sentences(
      ubrk_open(UBRK_SENTENCE, "en", nullptr, 0, &status));
  if (U_SUCCESS(status))
    ubrk_setUText(sentences.getAlias(), text.getAlias(), &status);
  if (U_FAILURE(status))
    throw std::runtime_error(
        "Cannot locate sentence boundaries for goal evidence");
  const auto parent = path.substr(0, path.rfind('/') + 1);
  std::set<int32_t> ends;
  for (auto sibling : evidence.items()) {
    const auto sibling_path = sibling["path"].text(),
               anchor = sibling["quote"].text();
    // A winner can be referenced in separate result clauses. Only evidence
    // for a value read from that winner can locate its repeated wording.
    const bool linked = path == "/winner" ? winner_uses.contains(sibling_path)
                                          : sibling_path.starts_with(parent);
    if (anchor.empty() || sibling_path == path || !linked)
      continue;
    auto pos = request.find(anchor);
    if (pos == std::string::npos ||
        request.find(anchor, pos + 1) != std::string::npos)
      continue;
    const auto end =
        ubrk_following(sentences.getAlias(), static_cast<int32_t>(pos));
    if (end >= 0 && pos + anchor.size() <= static_cast<size_t>(end))
      ends.insert(end);
  }
  size_t match = std::string::npos;
  for (size_t pos = request.find(quote); pos != std::string::npos;
       pos = request.find(quote, pos + 1)) {
    auto end = ubrk_following(sentences.getAlias(), static_cast<int32_t>(pos));
    if (!ends.contains(end) || pos + quote.size() > static_cast<size_t>(end))
      continue;
    if (match != std::string::npos)
      return std::string::npos;
    match = pos;
  }
  return match;
}

// Offsets are UTF-8 bytes into the original request, never model-generated
// offsets.
Json check_evidence(const Json &goal, const std::string &request,
                    const SourceWords &words) {
  std::set<std::string> needed, allowed;
  // A projected value may be repeated verbatim inside a longer, unambiguous
  // quote for a predicate/order on that exact expression.
  std::map<std::string, std::string> expressions;
  std::set<std::string> winner_uses;
  for (const auto key : {"group_by", "select", "order_by", "conditions",
                         "having", "where", "predicates"}) {
    if (goal.contains(key) && !goal[key].is_array())
      throw Unsupported(std::string("Expected goal array: ") + key);
    for (size_t i = 0; i < goal[key].size(); ++i) {
      const auto path = "/" + std::string(key) + "/" + std::to_string(i);
      needed.insert(path);
      const auto term = goal[key].at(i);
      if (std::string_view(key) == "predicates" && term.contains("population"))
        allowed.insert(path + "/literal");
      if (std::string_view(key) == "predicates")
        winner_uses.insert(path); // Both the restricted selection and a
                                  // reference to it can anchor its wording.
      auto value = std::string_view(key) == "select" ? term : term["value"];
      if (value.is_object() && value.size() == 1) {
        expressions.emplace(path, value.dump());
        if (value.contains("chosen"))
          winner_uses.insert(path);
      }
    }
  }
  for (size_t i = 0; i < goal["fields"].size(); ++i) {
    const auto path = "/fields/" + std::to_string(i);
    allowed.insert(path);
    allowed.insert(path + "/name");
    if (goal["fields"].at(i).contains("case"))
      needed.insert(path + "/case");
  }
  if (goal.contains("header"))
    needed.insert("/header");
  if (goal.contains("winner"))
    needed.insert("/winner");
  if (goal.contains("tie_breaker")) {
    if (!goal.contains("winner"))
      throw Unsupported("A tie-breaker requires a primary ranking");
    needed.insert("/tie_breaker");
  }
  allowed.insert(needed.begin(), needed.end());
  auto trace = Json::array();
  if (!goal["evidence"].is_array())
    throw Unsupported("Expected goal evidence array");
  auto evidence = goal["evidence"].items();
  if (goal.contains("winner")) {
    const auto winner = goal["winner"];
    if (!winner.is_object() || winner.size() != 1)
      throw Unsupported("Expected exactly one winner criterion");
    const auto quote = required_text(winner, winner.members().front().first);
    const auto leaf = "/winner/" + winner.members().front().first;
    bool have_span = false;
    for (auto &record : evidence) {
      if (record["path"].text() != "/winner" && record["path"].text() != leaf)
        continue;
      auto context = record["quote"].is_array()
                         ? words.text(words.resolve(record["quote"]))
                         : required_text(record, "quote");
      auto offset = context.find(quote);
      if (have_span || offset == std::string::npos ||
          context.find(quote, offset + 1) != std::string::npos)
        throw Unsupported("Conflicting winner evidence");
      record = record.clone();
      record.set("path", Json::string("/winner"));
      have_span = true;
    }
    if (!have_span) {
      auto span = param("path", "/winner");
      span.set("quote", Json::string(quote));
      evidence.push_back(span);
    }
  }
  for (auto record : evidence) {
    fields_only(record, {"path", "quote", "occurrence"});
    const auto path = required_text(record, "path");
    const auto ref = record["quote"];
    std::optional<SourceSpan> span;
    if (ref.is_array())
      span = words.resolve(ref);
    const auto quote =
        span ? words.text(*span) : required_text(record, "quote");
    if (!allowed.contains(path))
      throw Unsupported("Evidence points outside a goal clause: " + path);
    auto occurrence = record["occurrence"];
    if (record.contains("occurrence") &&
        (!occurrence.is_integer() || occurrence.integer() < 1))
      throw Unsupported("Evidence occurrence must be positive");
    if (span && record.contains("occurrence"))
      throw Unsupported(
          "An indexed reference already identifies its occurrence");
    auto pos = span ? span->begin : request.find(quote);
    for (int64_t n = 1; pos != std::string::npos && n < occurrence.integer(1);
         ++n)
      pos = request.find(quote, pos + 1);
    if (pos == std::string::npos)
      throw Unsupported("Missing source quote at " + path);
    auto resolved = record.clone();
    if (span) {
      resolved.set("quote", Json::string(quote));
      resolved.set("word_range", ref);
      resolved.set("located_by", Json::string("word_range"));
    }
    if (!span && occurrence.null() &&
        request.find(quote, pos + 1) != std::string::npos) {
      pos = contextual_occurrence(goal["evidence"], request, path, quote,
                                  winner_uses);
      if (pos != std::string::npos) {
        resolved.set("located_by",
                     Json::string(path == "/winner" ? "chosen_value_sentence"
                                                    : "sibling_sentence"));
      } else if (auto primary = path == "/winner"
                                    ? repeated_rank(goal, request, words, quote, resolved)
                                    : std::nullopt) {
        pos = primary->begin;
      } else {
        std::set<size_t> spans;
        for (const auto &other : goal["evidence"].items()) {
          const auto other_path = other["path"].text();
          if (!path.starts_with("/select/") || other_path == path ||
              !expressions.contains(path) ||
              !expressions.contains(other_path) ||
              expressions.at(path) != expressions.at(other_path))
            continue;
          const auto anchor = other["quote"].text();
          const auto start = request.find(anchor), offset = anchor.find(quote);
          if (start != std::string::npos && offset != std::string::npos &&
              request.find(anchor, start + 1) == std::string::npos &&
              anchor.find(quote, offset + 1) == std::string::npos)
            spans.insert(start + offset);
        }
        if (spans.size() != 1)
          throw Unsupported("Repeated evidence quote needs an occurrence at " +
                            path);
        pos = *spans.begin();
        resolved.set("located_by", Json::string("same_expression_span"));
      }
    }
    resolved.set("byte_start", Json::number(pos));
    resolved.set("byte_end", Json::number(pos + quote.size()));
    trace.push(resolved);
    needed.erase(path);
  }
  if (!needed.empty())
    throw Unsupported("No source evidence for " + *needed.begin());
  return trace;
}
} // namespace

bool reader_accepts_fields(const Json &source, const std::string &selectors) {
  size_t start = 0;
  while (start <= selectors.size()) {
    const auto end = selectors.find(',', start);
    const auto name = selectors.substr(start, end - start);
    const auto prefixes = source["parameter_prefixes"].items();
    if (name.empty() ||
        (!source["fields"].contains(name) &&
         std::none_of(prefixes.begin(), prefixes.end(), [&](const Json &p) {
           return !p.text().empty() && name.starts_with(p.text());
         })))
      return false;
    if (end == std::string::npos)
      break;
    start = end + 1;
  }
  return true;
}

static BoundReport bind_at_evidence(const Json &goal, const std::string &input,
                                    const std::string &output, const std::string &request,
                                    const Json &catalog, const std::set<std::string> &available,
                                    const SourceWords &words, const Json &evidence) {
  BoundReport result{Json::array(),Json::object(),{}};
  result.trace.set("version",goal["version"]);
  result.trace.set("evidence",evidence);
  auto member_conditions =
      goal.contains("where") ? goal["where"].clone() : Json::array();
  auto group_conditions =
      goal.contains("having") ? goal["having"].clone() : Json::array();
  if (goal.contains("conditions") &&
      (member_conditions.size() || group_conditions.size()))
    throw Unsupported("Use one predicate representation per goal");
  if (goal.contains("predicates")) {
    if (member_conditions.size() || group_conditions.size() ||
        goal["conditions"].size())
      throw Unsupported("Use one predicate representation per goal");
    result.trace.set(
        "predicate_scopes",
        bind_predicate_scopes(goal, request, words, result.trace["evidence"],
                              member_conditions, group_conditions));
  }
  for (const auto &clause : goal["conditions"].items()) {
    fields_only(clause, {"value", "comparison", "literal"});
    const auto value = clause["value"];
    if (!value.is_object() || value.size() != 1)
      throw Unsupported("A condition must name the value being tested");
    auto condition = clause.clone();
    if (value.contains("field")) {
      condition.erase("value");
      condition.set("field", Json::string(required_text(value, "field")));
      member_conditions.push(condition);
    } else {
      if (value.contains("key"))
        condition.set("value", Json::string(required_text(value, "key")));
      group_conditions.push(condition);
    }
  }
  auto ids = Json::array(), names = Json::array(), layout = Json::array();
  std::map<std::string, size_t> positions;
  std::set<std::string> unique_names;
  for (const auto &f : goal["fields"].items()) {
    fields_only(f, {"id", "name", "case"});
    auto id = required_text(f, "id"), name = required_text(f, "name");
    if (f.contains("case") && f["case"].text() != "lowercase")
      throw Unsupported("Unknown case requirement");
    if (!positions.emplace(id, ids.size()).second ||
        !unique_names.insert(name).second)
      throw Unsupported("Duplicate field ID or name");
    auto bound = f.clone();
    bound.set("column", Json::number(ids.size()));
    layout.push(bound);
    names.push(Json::string(name));
    ids.push(Json::string(id));
  }

  auto report = Json::object();
  report.set("columns", ids);
  report.set("group_by", goal["group_by"]);
  auto select = Json::array();
  for (auto e : goal["select"].items())
    select.push(expression(e));
  report.set("select", select);
  auto defaults = Json::array();
  for (const auto key : {"order_by", "having"}) {
    auto terms = Json::array();
    const auto source =
        std::string_view(key) == "having" ? group_conditions : goal[key];
    for (const auto &t : source.items()) {
      if (!t.is_object())
        throw Unsupported(std::string("Invalid term in ") + key);
      auto term = t.clone();
      if (std::string_view(key) == "order_by" && !t.contains("value")) {
        auto value = t.clone();
        value.erase("direction");
        value.erase("type");
        if (value.size() != 1)
          throw Unsupported("Expected one ordering expression");
        term.erase(value.members().front().first);
        term.set("value", expression(value));
      } else {
        term.set("value", expression(t["value"]));
      }
      if (std::string_view(key) == "order_by" && !term.contains("direction")) {
        term.set("direction", Json::string("asc"));
        auto applied = param(
            "path", "/order_by/" + std::to_string(terms.size()) + "/direction");
        applied.set("value", Json::string("asc"));
        defaults.push(applied);
      }
      terms.push(term);
    }
    if (goal.contains(key) || terms.size())
      report.set(key, terms);
  }
  result.trace.set("defaults", defaults);
  Json source_fields;
  const bool direct = input == "text/csv" ||
                      input == "text/tab-separated-values" ||
                      input == "application/json";
  if (goal.contains("header") && input != "text/csv")
    throw Unsupported("Only CSV accepts a header setting");
  if (direct) {
    for (const auto &field : goal["fields"].items())
      if (field.contains("case"))
        throw GoalGap("No source guarantee for requested normalization of " +
                      field["name"].text());
    if (input == "application/json")
      result.operations.push(
          operation("read_json_records", param("fields", names.dump())));
    if (input == "text/csv") {
      const auto header = required_text(goal, "header");
      if (header != "present" && header != "absent")
        throw Unsupported("Invalid CSV header mode");
      result.operations.push(
          operation("read_csv_records", param("header", header)));
    }
    result.trace.set("source", Json::string(input));
  } else {
    Json reader;
    auto rejected = Json::array();
    for (const auto &p : catalog["providers"].items()) {
      const auto source = p["row_source"];
      if (!source.is_object() || p["from"].text() != "in:" + input ||
          p["to"].text() != "rows" || !available.contains(p["brick"].text()))
        continue;
      auto missing = Json::array();
      for (const auto &field : goal["fields"].items()) {
        auto desc = source["fields"][field["name"].text()];
        if (!desc.is_object() || (field.contains("case") &&
                                  field["case"].text() != desc["case"].text()))
          missing.push(field);
      }
      if (missing.size()) {
        auto reason = param("reader", required_text(p, "id"));
        reason.set("unsupported_fields", missing);
        rejected.push(reason);
        continue;
      }
      if (!reader.null()) {
        auto other = reader["row_source"];
        for (const auto &field : names.items()) {
          const auto name = field.text();
          if (canonical(other["fields"][name]) !=
              canonical(source["fields"][name]))
            throw Ambiguous("For " + name + ", do you mean " +
                            other["fields"][name]["meaning"].text(name) +
                            " or " +
                            source["fields"][name]["meaning"].text(name) + "?");
        }
        if (other["description"].text() != source["description"].text())
          throw Ambiguous("Which records should the report use? " +
                          other["description"].text() + " / " +
                          source["description"].text());
      }
      if (reader.null() || p["id"].text() < reader["id"].text())
        reader = p;
    }
    if (reader.null())
      throw GoalGap("No declared reader produces " + goal["fields"].dump() +
                    " from " + input);
    std::string selectors;
    for (const auto &n : names.items()) {
      if (n.text().find(',') != std::string::npos)
        throw Unsupported("Invalid reader field name");
      if (!selectors.empty())
        selectors += ",";
      selectors += n.text();
    }
    result.reader_id = required_text(reader, "id");
    result.operations.push(
        operation(required_text(reader, "effect"), param("fields", selectors)));
    result.trace.set("source", Json::string(result.reader_id));
    result.trace.set("source_guarantees", reader["row_source"]["description"]);
    source_fields = reader["row_source"]["fields"];
    result.trace.set("rejected_readers", rejected);
  }
  result.trace.set("layout", layout);
  if (goal.contains("winner"))
    result.trace.set("winner",
                     bind_row_choice(report, goal, request, source_fields,
                                     result.trace["evidence"],
                                     input == "text/tab-separated-values" ||
                                         (input == "text/csv" &&
                                          goal["header"].text() == "absent")));
  std::optional<RepresentativeRows> intent;
  auto lowered = plan_report_rows(report, output, &intent);
  const auto begin_rows = result.operations.size();
  for (const auto &condition : member_conditions.items()) {
    fields_only(condition, {"field", "comparison", "literal"});
    const auto id = required_text(condition, "field"),
               cmp = required_text(condition, "comparison");
    static const std::set<std::string> comparisons{"eq", "ne", "lt",
                                                   "le", "gt", "ge"};
    auto lit = condition["literal"];
    if (!positions.contains(id) || !comparisons.contains(cmp) ||
        !(lit.is_string() ||
          (lit.is_integer() && std::to_string(lit.integer()) == lit.dump())))
      throw Unsupported("Invalid input-row predicate");
    if (intent)
      intent->members.push_back({id, cmp, lit.is_integer() ? "int" : "text",
                                 lit.is_integer() ? lit.dump() : lit.text()});
    auto args = param("comparison", cmp);
    args.set("column", Json::number(positions.at(id)));
    args.set("type", Json::string(lit.is_integer() ? "int" : "text"));
    args.set("value", lit.is_string() ? lit : Json::string(lit.dump()));
    result.operations.push(operation("filter_records", args));
  }
  for (auto op : lowered.items())
    result.operations.push(op);
  if (intent) {
    try {
      result.trace.set("verified_row_expression",
                       verify_representative_rows(
                           *intent, ids, result.operations, begin_rows));
    } catch (const Unsupported &error) {
      throw GoalGap(std::string("Rejected generated row plan: ") +
                    error.what());
    }
  }
  return result;
}

BoundReport bind_report_goal(const Json &original, const std::string &input,
                             const std::string &output,
                             const std::string &request, const Json &catalog,
                             const std::set<std::string> &available) {
  const SourceWords words(request);
  Json goal = original;
  std::optional<SourceSpan> ranked_span;
  if (auto winner = goal["winner"]; winner.is_object() && winner.size() == 1) {
    const auto [criterion, ref] = winner.members().front();
    if (ref.is_array()) {
      ranked_span = words.resolve(ref);
      goal = original.clone();
      goal["winner"].set(criterion, Json::string(words.text(*ranked_span)));
      bool explicit_winner = false;
      for (const auto &e : goal["evidence"].items())
        if (e["path"].text() == "/winner" ||
            e["path"].text() == "/winner/" + criterion)
          explicit_winner = true;
      if (!explicit_winner && goal["evidence"].is_array()) {
        auto e = param("path", "/winner");
        e.set("quote", ref);
        goal["evidence"].push(e);
      }
    }
  }
  fields_only(goal,
              {"version", "kind", "fields", "header", "group_by", "select",
               "order_by", "where", "having", "conditions", "evidence",
               "winner", "ranking_field", "tie_breaker", "predicates"});
  if (!goal["version"].is_integer() || goal["version"].integer() != 1 ||
      goal["kind"].text() != "grouped_report")
    throw Unsupported("Unsupported goal version or kind");
  if (!goal["fields"].is_array() || !goal["fields"].size())
    throw Unsupported("Expected named source fields");
  if (goal.contains("ranking_field") &&
      !goal["winner"].contains("lowest_integer") &&
      !goal["winner"].contains("highest_integer"))
    throw Unsupported("A ranking field requires a numeric winner");
  auto evidence = check_evidence(goal, request, words);
  if (ranked_span) {
    for (const auto &e : evidence.items()) {
      if (e["path"].text() != "/winner")
        continue;
      const auto offset = e["quote"].text().find(words.text(*ranked_span));
      if (offset == std::string::npos ||
          e["byte_start"].integer() + offset != ranked_span->begin)
        throw Unsupported("Winner evidence refers to a different occurrence");
    }
  }
  auto bind = [&](Json evidence) {
    return bind_at_evidence(goal, input, output, request, catalog, available, words, evidence);
  };
  for (size_t i=0; i<evidence.size(); ++i) {
    auto witness=evidence.at(i);
    if (witness["located_by"].text()!="compare_rank_occurrences") continue;
    auto other=evidence.clone();
    other.at(i).set("byte_start",witness["tie_reference_start"]);
    other.at(i).set("byte_end",witness["tie_reference_end"]);
    auto compare=[&]() {
      auto primary=bind(evidence), alternate=bind(other);
      // Evidence shared by construction may still bind to different predicate
      // scopes. Compare the complete receipts, excluding just the two offsets
      // deliberately varied in this experiment.
      auto meaning=[&](const BoundReport &plan) {
        auto facts=plan.trace.clone();
        for (auto span : {facts["evidence"].at(i), facts["winner"]}) {
          span.erase("byte_start");
          span.erase("byte_end");
        }
        return canonical(facts);
      };
      if (!primary.trace.contains("verified_row_expression") ||
          primary.reader_id!=alternate.reader_id ||
          canonical(primary.operations)!=canonical(alternate.operations) ||
          meaning(primary)!=meaning(alternate))
        throw Ambiguous("Which occurrence states the ranking rule, and which rows should compete?");
      for(const auto &[path,target]:witness["required_predicate_scopes"].members()) {
        const auto scopes=primary.trace["predicate_scopes"].items();
        if (std::none_of(scopes.begin(),scopes.end(),[&](const Json &scope){
          return scope["path"].text()==path && scope["target"].text()==target.text();
        })) throw Ambiguous("Does the condition restrict the rows that compete, or the winner?");
      }
      auto spans=Json::array();
      for (const auto &reading : {primary.trace["winner"], alternate.trace["winner"]}) {
        auto offsets=Json::array();
        offsets.push(reading["byte_start"]);
        offsets.push(reading["byte_end"]);
        spans.push(offsets);
      }
      primary.trace["winner"].set("compared_occurrences",spans);
      return primary;
    };
    try { return compare(); }
    catch (const Unsupported &e) { throw Ambiguous(std::string("Which ranking occurrence should apply? ")+e.what()); }
    catch (const GoalGap &e) { throw Ambiguous(std::string("Which ranking occurrence should apply? ")+e.what()); }
  }
  return bind(evidence);
}
} // namespace unllm::native

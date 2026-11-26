#include "row_choice.h"
#include <algorithm>
#include <map>
#include <set>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

namespace unllm::native {
namespace {
// Match the whole normalized field name, including compound identifiers.
// ICU boundaries keep a column such as "rate" distinct from "bitrate".
bool mentions(const std::string &text, const std::string &phrase) {
  const auto s = icu::UnicodeString::fromUTF8(text);
  const auto term = icu::UnicodeString::fromUTF8(phrase);
  if (term.isEmpty())
    return false;
  for (auto p = s.indexOf(term); p >= 0; p = s.indexOf(term, p + 1)) {
    auto end = p + term.length();
    if ((p == 0 || !u_isIDPart(s.char32At(s.moveIndex32(p, -1)))) &&
        (end == s.length() || !u_isIDPart(s.char32At(end))))
      return true;
  }
  return false;
}

// Mask longer declared names before looking for a type attached to this one.
// "service fee (integer)" alone cannot authorize sorting the "fee" column.
std::string declaration_context(std::string text, const std::string &name,
                                const Json &fields,
                                const std::string &declared) {
  for (const auto &f : fields.items()) {
    const auto other = key(f["name"].text());
    if (other == declared || !mentions(other, name))
      continue;
    for (auto pos = text.find(other); pos != std::string::npos;
         pos = text.find(other, pos + other.size()))
      text.replace(pos, other.size(), other.size(), ',');
  }
  return text;
}

// Direct table layouts may attach a type to a column. Use adjacent declarations
// only. A type on the next column cannot cross a comma or another identifier.
struct FieldDomain {
  std::string name, evidence;
};
const std::map<std::string, std::string> types{
    {"integer", "integer"}, {"int", "integer"},   {"int64", "integer"},
    {"text", "text"},       {"string", "text"},   {"decimal", "decimal"},
    {"float", "decimal"},   {"double", "decimal"}};
FieldDomain declared_domain(const std::string &name, const std::string &request,
                            const Json &capability) {
  const auto field = key(name);
  std::set<std::string> domains;
  std::string evidence;
  for (const auto &[label, domain] : types) {
    for (const auto &form :
         {label + " " + field, field + " (" + label + ")", field + ": " + label,
          field + ":" + label, field + " is an " + label,
          field + " is a " + label}) {
      if (mentions(request, form)) {
        evidence = form;
        domains.insert(domain);
      }
    }
  }
  if (capability.contains("domain")) {
    domains.insert(required_text(capability, "domain"));
    evidence = "reader contract";
  }
  if (domains.size() > 1)
    throw Unsupported("Conflicting type declarations for field " + name);
  return {domains.empty() ? "" : *domains.begin(), evidence};
}
} // namespace

Json bind_row_choice(Json &report, const Json &goal, const std::string &request,
                     const Json &source_fields, const Json &evidence,
                     bool positional_columns) {
  auto winner = goal["winner"];
  if (!winner.is_object() || winner.size() != 1)
    throw Unsupported("Expected one winner criterion");
  auto mode = winner.members().front().first;
  // During a population comparison, a model can name the ranking rule
  // without isolating its field. Try the typed hypotheses. Keep a binding
  // only when exactly one field satisfies the same checks as an explicit ID.
  const auto predicates = goal["predicates"].items();
  if (!goal.contains("ranking_field") &&
      (mode == "lowest_integer" || mode == "highest_integer") &&
      std::any_of(predicates.begin(), predicates.end(),
                  [](const Json &p) { return p.contains("population"); })) {
    std::vector<std::pair<Json, Json>> choices;
    for (const auto &f : goal["fields"].items()) {
      auto explicit_goal = goal.clone();
      explicit_goal.set("ranking_field", f["id"]);
      auto candidate = report.clone();
      try {
        auto binding =
            bind_row_choice(candidate, explicit_goal, request, source_fields,
                            evidence, positional_columns);
        choices.emplace_back(candidate, binding);
      } catch (const Ambiguous &) {
        continue;
      } catch (const Unsupported &) {
        continue;
      }
    }
    if (choices.size() == 1) {
      report = choices.front().first;
      auto binding = choices.front().second;
      binding.set("field_resolution", Json::string("unique_valid_reference"));
      return binding;
    }
  }
  const auto quote = required_text(winner, mode);
  Json trace;
  for (const auto &span : evidence.items()) {
    if (span["path"].text() == "/winner") {
      if (!trace.null())
        throw Unsupported("Duplicate winner evidence");
      trace = span.clone();
    }
  }
  if (trace.null())
    throw Unsupported("Missing winner evidence");
  const auto start =
      trace["byte_start"].integer() + trace["quote"].text().find(quote);
  trace.set("quote", Json::string(quote));
  trace.set("byte_start", Json::number(start));
  trace.set("byte_end", Json::number(start + quote.size()));
  trace.set("criterion", Json::string(mode));
  std::string operation, rank;
  if (mode == "first_in_file" || mode == "last_in_file") {
    operation = mode == "first_in_file" ? "first" : "last";
  } else if (mode == "lowest_integer" || mode == "highest_integer") {
    const auto criterion = key(quote);
    const auto fields = goal["fields"];
    const auto normalized = key(request);
    std::vector<std::string> unknown;
    FieldDomain domain;
    const bool explicit_rank = goal.contains("ranking_field");
    const auto reference =
        explicit_rank ? required_text(goal, "ranking_field") : "";
    unsigned integer_fields = 0;
    bool another_field_cited = false, explicit_field_cited = false;
    unsigned mentioned = 0;
    for (const auto &f : fields.items()) {
      const auto name = f["name"].text();
      const auto declared = key(name);
      auto field = declared;
      // A positional column may be transcribed with its type, e.g. "int
      // price". Only use that spelling when the source actually declares it.
      // Named readers (including JSON) require the original property name.
      auto context =
          declaration_context(normalized, declared, fields, declared);
      const auto space = declared.find(' ');
      if (positional_columns && space != std::string::npos &&
          types.contains(declared.substr(0, space)) &&
          mentions(context, declared)) {
        field = declared.substr(space + 1);
        context = declaration_context(normalized, field, fields, declared);
      }
      const bool cited = mentions(criterion, field);
      if (!explicit_rank && !cited)
        continue;
      auto candidate = declared_domain(field, context, source_fields[name]);
      if (explicit_rank) {
        integer_fields += candidate.name == "integer";
        if (f["id"].text() != reference) {
          another_field_cited |= cited;
          if (cited && candidate.name == "integer")
            throw Ambiguous(
                "The ranking quote names a different integer field");
          continue;
        }
        explicit_field_cited = cited;
      }
      ++mentioned;
      if (candidate.name.empty()) {
        unknown.push_back(name);
      } else if (candidate.name == "integer") {
        if (!rank.empty())
          throw Ambiguous(
              "Which of the named integer fields determines the winning row?");
        rank = f["id"].text();
        if (field != declared)
          trace.set("rank_name", Json::string(field));
        domain = std::move(candidate);
      }
    }
    if (mentioned == 0)
      throw Ambiguous(
          "Which declared integer field determines the winning row?");
    if (!unknown.empty()) {
      if (unknown.size() == 1 && rank.empty())
        throw Ambiguous("Is the ranking field " + unknown.front() +
                        " a signed integer?");
      throw Ambiguous("Which named field supplies the integer ranking value?");
    }
    if (rank.empty())
      throw Unsupported("Numeric row selection requires an integer field in "
                        "the quoted criterion");
    if (explicit_rank && !explicit_field_cited &&
        (integer_fields != 1 || another_field_cited))
      throw Ambiguous("Which integer field does the ranking phrase refer to?");
    const bool compared = trace["located_by"].text()=="compare_rank_occurrences";
    if (compared || trace["located_by"].text() == "rank_and_tie_sentences") {
      std::string name = trace["rank_name"].text();
      if (name.empty())
        for (const auto &f : fields.items())
          if (f["id"].text() == rank) name = key(f["name"].text());
      const std::vector<std::string> modifiers = mode == "lowest_integer"
          ? std::vector<std::string>{"lowest", "minimum", "smallest", "least"}
          : std::vector<std::string>{"highest", "maximum", "largest", "greatest"};
      // A duration phrase can name a numeric column followed by "time".
      // Keep the original field and require the explicit duration extremum.
      const auto duration=(mode=="lowest_integer"?"shortest ":"longest ")+name;
      bool duration_rank=compared && (criterion==duration || criterion=="the "+duration ||
                          criterion==duration+" time" || criterion=="the "+duration+" time");
      if (!duration_rank && std::none_of(modifiers.begin(), modifiers.end(), [&](const auto &m) {
            return criterion == m + " " + name || criterion == "the " + m + " " + name;
          }))
        throw Unsupported("Repeated ranking evidence must name the same field and extremum");
    }
    if (explicit_rank)
      trace.set("binding",
                Json::string(explicit_field_cited ? "cited_field"
                                                  : "unique_declared_integer"));
    trace.set("domain_evidence", Json::string(domain.evidence));
    trace.set("rank_field", Json::string(rank));
    operation = mode == "lowest_integer" ? "at_min" : "at_max";
  } else {
    throw Unsupported("Unknown winner criterion: " + mode);
  }
  const bool explicit_tie = goal.contains("tie_breaker");
  std::string tie_rule;
  if (explicit_tie) {
    if (rank.empty())
      throw Unsupported("File position already identifies a unique row; a "
                        "tie-breaker requires a ranked field");
    tie_rule = required_text(goal, "tie_breaker");
    if (tie_rule != "first_in_file" && tie_rule != "last_in_file")
      throw Unsupported("Unsupported tie-breaker: " + tie_rule);
    Json tie;
    for (const auto &span : evidence.items()) {
      if (span["path"].text() != "/tie_breaker")
        continue;
      if (!tie.null())
        throw Unsupported("Duplicate tie-breaker evidence");
      tie = span.clone();
    }
    if (tie.null() ||
        (tie["byte_start"].integer() == trace["byte_start"].integer() &&
         tie["byte_end"].integer() == trace["byte_end"].integer()))
      throw Unsupported(
          "Identify the primary ranking and tie-breaker separately");
    tie.set("criterion", Json::string(tie_rule));
    trace.set("tie_breaker", tie);
  }
  unsigned uses = 0;
  auto expand = [&](const Json &value) {
    if (!value.contains("chosen")) {
      if (value.contains("first") || value.contains("last") ||
          value.contains("at_min") || value.contains("at_max"))
        throw Unsupported("Conflicting row selection forms in one report");
      return value;
    }
    fields_only(value, {"chosen"});
    const auto field = Json::string(required_text(value, "chosen"));
    Json argument = field;
    if (!rank.empty()) {
      argument = Json::object();
      argument.set("field", field);
      argument.set("by", Json::string(rank));
      if (explicit_tie)
        argument.set("ties", Json::string(tie_rule));
    }
    Json result = Json::object();
    result.set(operation, argument);
    ++uses;
    return result;
  };
  auto select = Json::array();
  for (const auto &v : report["select"].items())
    select.push(expand(v));
  report.set("select", select);
  for (const auto section : {"order_by", "having"})
    for (auto term : report[section].items())
      term.set("value", expand(term["value"]));
  if (!uses)
    throw Unsupported("The winner must be used by the report");
  return trace;
}
} // namespace unllm::native

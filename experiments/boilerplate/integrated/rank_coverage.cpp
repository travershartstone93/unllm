#include "rank_coverage.h"
#include <algorithm>
#include <optional>
#include <sstream>

namespace unllm::native {
namespace {
using Names = std::set<std::string>;
struct Token {
  SourceSpan span;
  std::string name;
};
Names names(const std::string &text) {
  std::istringstream stream(key(text));
  Names result;
  for (std::string word; stream >> word;)
    result.insert(word);
  return result;
}
bool includes(const std::vector<std::string> &tokens, const std::string &name) {
  return std::find(tokens.begin(), tokens.end(), name) != tokens.end();
}

// Outside the two candidate readings, require a source account for filters.
// Uncited text is admitted only in the pilot's simple layout, projection and
// CLI vocabulary. Unrecognized clauses leave the request open.
const Names io = names(
    "this input output outputs read write build make create a an the as is "
    "with and by in to for taking accepting using "
    "headerless header no without column columns integer int text file "
    "files paths path arguments reusable c++ c + cli "
    "tsv csv tab separated alphabetical ascending order empty gives "
    "produces separated tabular results result show list "
    "print display sort sorted separated - of at");
const Names predicate = names(
    "if only when keep include omit skip exclude ignore leave discard drop the "
    "a an not out whole entire "
    "everything except with without has have is lacks show list print its that "
    "this chosen selected winning winner "
    "entries entry records rows row result results of"); // Field names and the
                                                         // actual literal are
                                                         // added separately.
const Names tie_words =
    names("if when among two multiple several the a that one ones in for of "
          "file input order "
          "use take taking select selected pick keep go with wins win comes "
          "appears appear should be by break tie ties tied "
          "first earlier earliest last later latest");
bool output_order(const std::vector<std::string> &t, const Json &goal) {
  const auto order = goal["order_by"];
  const bool sorted =
      includes(t, "sort") || includes(t, "sorted") || includes(t, "order");
  if (!sorted)
    return true;
  if (order.size() != 1 || order.at(0)["direction"].text("asc") != "asc")
    return false;
  auto value = order.at(0)["value"];
  auto id = value.is_string() ? value.text() : value["field"].text();
  if (id.empty())
    id = order.at(0)["field"].text();
  for (auto f : goal["fields"].items())
    if (f["id"].text() == id) {
      auto name = key(f["name"].text());
      for (size_t i = 1; i < t.size(); ++i) {
        if (t[i] == "order" && t[i - 1] != name)
          return false;
        if ((t[i - 1] == "sort" || t[i - 1] == "sorted") &&
            (t[i] != "by" || i + 1 == t.size() || t[i + 1] != name))
          return false;
      }
      return includes(t, name);
    }
  return false;
}
bool declaration(const std::vector<std::string> &t, const Names &fields) {
  // A source may enumerate the two TSV label values. Do not let an arbitrary
  // sentence mentioning a label serve as a declaration of allowed values.
  if (t.size() != 7 || t[0] != "the" || (t[5] != "and" && t[5] != "or"))
    return false;
  return (fields.contains(t[1]) && t[2] == "values" && t[3] == "are") ||
         (t[1] == "last" && t[2] == "column" && t[3] == "contains");
}
} // namespace

bool population_noun(const std::set<std::string> &population,
                     const std::string &word) {
  if (population.contains(word))
    return true;
  return std::any_of(population.begin(), population.end(), [&](const auto &n) {
    if (n.ends_with("y") && n.size() > 1 &&
        std::string("aeiou").find(n[n.size() - 2]) == std::string::npos)
      return word == n.substr(0, n.size() - 1) + "ies";
    if (n.ends_with("s") || n.ends_with("x") || n.ends_with("ch") ||
        n.ends_with("sh"))
      return word == n + "es";
    return word == n + "s";
  });
}
bool covered_rank_context(const Json &goal, const std::string &request,
                          const SourceWords &words,
                          const std::vector<SourceSpan> &outside,
                          SourceSpan primary, SourceSpan tie, SourceSpan echo,
                          const Names &population, bool previous_pool,
                          Json &required_scopes) {
  if (goal["where"].size() || goal["having"].size() ||
      goal["conditions"].size())
    return false;
  Names fields, items;
  for (auto f : goal["fields"].items()) {
    auto n = names(f["name"].text());
    fields.insert(n.begin(), n.end());
    for (auto term : goal["select"].items())
      if (term["chosen"].text() == f["id"].text() ||
          term["field"].text() == f["id"].text())
        items.insert(n.begin(), n.end());
  }
  std::vector<Token> tokens;
  for (auto t : words.table().items())
    tokens.push_back({{static_cast<size_t>(t["byte_start"].integer()),
                       static_cast<size_t>(t["byte_end"].integer())},
                      key(t["text"].text())});
  auto clause = [&](SourceSpan span) {
    std::vector<std::string> result;
    for (const auto &t : tokens)
      if (span.contains(t.span) && t.name != "." && t.name != ",")
        result.push_back(t.name);
    return result;
  };
  bool file_order = false;
  for (const auto &t : tokens) {
    if (!tie.contains(t.span) || echo.contains(t.span) || t.name == "." ||
        t.name == ",")
      continue;
    file_order |= t.name == "file" || t.name == "input";
    if (tie_words.contains(t.name) || population.contains(t.name))
      continue;
    if (!population_noun(population, t.name))
      return false;
  }
  if (!file_order)
    return false;
  std::vector<SourceSpan> citations;
  const auto preds = goal["predicates"].items();
  for (size_t i = 0; i < preds.size(); ++i) {
    auto p = preds[i];
    std::string field;
    for (auto f : goal["fields"].items())
      if (f["id"].text() == p["field"].text())
        field = key(f["name"].text());
    const auto literal = p["literal"].is_string() ? key(p["literal"].text())
                                                  : p["literal"].dump();
    std::optional<SourceSpan> span;
    for (auto e : goal["evidence"].items()) {
      if (e["path"].text() != "/predicates/" + std::to_string(i))
        continue;
      if (span)
        return false;
      if (e["quote"].is_array())
        span = words.resolve(e["quote"]);
      else {
        const auto quote = e["quote"].text();
        auto pos = request.find(quote);
        if (quote.empty() || pos == std::string::npos ||
            request.find(quote, pos + 1) != std::string::npos)
          return false;
        span = SourceSpan{pos, pos + quote.size()};
      }
    }
    if (!span || !includes(clause(*span), literal) ||
        !includes(clause(*span), field))
      return false;
    citations.push_back(*span);
  }
  // "Among those rows" requires a separately grounded antecedent.
  if (previous_pool &&
      (citations.size() != 1 || citations.front().end > primary.begin))
    return false;
  std::optional<size_t> preceding;
  for (auto s : outside) {
    const auto t = clause(s);
    if (t.empty() || declaration(t, fields)) {
      preceding.reset();
      continue;
    }
    auto cited = std::find_if(citations.begin(), citations.end(),
                              [&](auto x) { return x.overlaps(s); });
    if (cited == citations.end() && preceding && t.size() >= 4 &&
        t[0] == "if" && t[1] == "not")
      cited = citations.begin() + *preceding;
    if (cited == citations.end()) {
      preceding.reset();
      if (!output_order(t, goal))
        return false;
      if (!std::all_of(t.begin(), t.end(), [&](const auto &word) {
            return io.contains(word) || fields.contains(word);
          }))
        return false;
      continue;
    }
    if (std::count_if(citations.begin(), citations.end(),
                      [&](auto x) { return x.overlaps(s); }) > 1)
      return false;
    preceding = cited - citations.begin();
    auto p = preds[cited - citations.begin()];
    // Resolve a negative anaphor only against the immediately preceding
    // condition. It must carry the stated consequence for this same group.
    if (t.size() >= 2 && t[0] == "if" && t[1] == "not") {
      auto group = goal["group_by"].at(0).text();
      std::string name;
      for (auto f : goal["fields"].items())
        if (f["id"].text() == group)
          name = key(f["name"].text());
      if (p["if_best_fails"].text() != "omit_group" || t.back() != name ||
          !(includes(t, "skip") || includes(t, "omit") ||
            includes(t, "exclude")))
        return false;
      preceding.reset();
    } else {
      const bool removes = includes(t, "omit") || includes(t, "skip") ||
                           includes(t, "discard") || includes(t, "exclude") ||
                           includes(t, "drop") ||
                           (includes(t, "leave") && includes(t, "out"));
      const bool negative =
          includes(t, "not") || includes(t, "lacks") || includes(t, "without");
      // Only a closed equality/inequality assertion is comparable here.
      if (p["comparison"].text() != ((removes != negative) ? "ne" : "eq"))
        return false;
      bool chosen = includes(t, "chosen") || includes(t, "selected") ||
                    includes(t, "winning") || includes(t, "winner");
      for (size_t j = 1; j < t.size(); ++j)
        if (t[j - 1] == "that" && items.contains(t[j]))
          chosen = true;
      const bool restricts =
          !includes(t, "if") && !includes(t, "when") &&
          (includes(t, "except") || includes(t, "only") || removes);
      if (chosen == restricts)
        return false;
      const auto path =
          "/predicates/" + std::to_string(cited - citations.begin());
      const std::string target = chosen ? "chosen_row" : "input_row";
      if (required_scopes.contains(path) &&
          required_scopes[path].text() != target)
        return false;
      required_scopes.set(path, Json::string(target));
      if (previous_pool &&
          !(includes(t, "except") || includes(t, "only") || removes))
        return false;
    }
    Names allowed = items;
    for (auto f : goal["fields"].items())
      if (f["id"].text() == p["field"].text())
        allowed.insert(key(f["name"].text()));
    const auto literal = p["literal"].is_string() ? key(p["literal"].text())
                                                  : p["literal"].dump();
    allowed.insert(literal);
    if (std::count(t.begin(), t.end(), "if") > 1 ||
        std::count(t.begin(), t.end(), literal) > 1)
      return false;
    for (size_t i = 0; i < t.size(); ++i) {
      if (t[i] == "and") {
        if (i == 0 || i + 1 >= t.size() || !items.contains(t[i - 1]) ||
            !items.contains(t[i + 1]))
          return false;
      } else if (!predicate.contains(t[i]) && !allowed.contains(t[i]))
        return false;
    }
  }
  return required_scopes.size() == preds.size() &&
         (!previous_pool ||
          required_scopes["/predicates/0"].text() == "input_row");
}
} // namespace unllm::native

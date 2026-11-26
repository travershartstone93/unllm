#include "rank_reference.h"
#include "rank_coverage.h"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <set>

#include <unicode/ubrk.h>
#include <unicode/utext.h>

#ifdef UNLLM_RANK_UDPIPE
#include <udpipe.h>
#endif

namespace unllm::native {
#ifdef UNLLM_RANK_UDPIPE
namespace {
std::optional<SourceSpan> anchor(const Json &record, const std::string &request,
                                 const SourceWords &words) {
  const auto ref = record["quote"];
  if (ref.is_array())
    return words.resolve(ref);
  auto text = ref.text();
  if (text.empty())
    return {};
  auto i = request.find(text);
  if (record.contains("occurrence")) {
    auto n = record["occurrence"].integer();
    if (n < 1)
      return {};
    while (--n && i != std::string::npos)
      i = request.find(text, i + 1);
  } else if (i != std::string::npos &&
             request.find(text, i + 1) != std::string::npos)
    return {};
  if (i == std::string::npos)
    return {};
  return SourceSpan{i, i + text.size()};
}

using namespace ufal::udpipe;
struct Clause {
  sentence parsed;
  std::vector<SourceSpan> spans{
      {0, 0}}; // UDPipe ID zero is the artificial root.
};

std::optional<Clause>
parse_clause(const model &parser, const std::string &request, SourceSpan span) {
  const auto source = request.substr(span.begin, span.end - span.begin);
  std::unique_ptr<input_format> tokenizer(parser.new_tokenizer(model::DEFAULT));
  if (!tokenizer)
    return {};
  tokenizer->set_text(source);
  Clause c;
  std::string error;
  sentence extra;
  if (!tokenizer->next_sentence(c.parsed, error) ||
      tokenizer->next_sentence(extra, error) || !error.empty() ||
      !parser.tag(c.parsed, model::DEFAULT, error) ||
      !parser.parse(c.parsed, model::DEFAULT, error))
    return {};
  size_t cursor = 0;
  for (size_t i = 1; i < c.parsed.words.size(); ++i) {
    const auto &w = c.parsed.words[i];
    const auto pos = source.find(w.form, cursor);
    if (pos == std::string::npos ||
        !key(source.substr(cursor, pos - cursor)).empty())
      return {};
    cursor = pos + w.form.size();
    c.spans.push_back({span.begin + pos, span.begin + cursor});
  }
  if (!key(source.substr(cursor)).empty())
    return {};
  return c;
}

// A cited phrase must cover whole tokens and have one head attached outside
// the phrase. This also prevents a partial identifier from serving as a rank.
int phrase_head(const Clause &c, SourceSpan phrase) {
  int head = 0;
  bool start = false, end = false;
  for (size_t i = 1; i < c.spans.size(); ++i) {
    if (!phrase.overlaps(c.spans[i]))
      continue;
    if (!phrase.contains(c.spans[i]))
      return 0;
    start |= c.spans[i].begin == phrase.begin;
    end |= c.spans[i].end == phrase.end;
    const int parent = c.parsed.words[i].head;
    if (parent == 0 || !phrase.contains(c.spans[parent])) {
      if (head)
        return 0;
      head = static_cast<int>(i);
    }
  }
  return start && end ? head : 0;
}

bool unsupported_context(const word &w) {
  static const std::set<std::string> exclusions{"not",    "never",    "except",
                                                "unless", "without",  "instead",
                                                "only",   "otherwise"};
  return exclusions.contains(w.lemma) ||
         w.feats.find("Polarity=Neg") != std::string::npos ||
         w.deprel == "conj" || w.deprel == "parataxis" || w.deprel == "ccomp";
}

bool primary_rank(const Clause &c, SourceSpan rank, SourceSpan group,
                  const Json &goal, std::set<std::string> &population,
                  bool compare = false, bool *previous_pool = nullptr) {
  const auto head = phrase_head(c, rank);
  if (!head)
    return false;
  const auto &ws = c.parsed.words;
  const auto &field = ws[head];
  if (field.deprel != "obl" && field.deprel != "nmod" && field.deprel != "obj")
    return false;
  std::set<std::string> items;
  for (auto s : goal["select"].items())
    for (auto f : goal["fields"].items())
      if (s.contains("chosen") && s["chosen"].text() == f["id"].text())
        items.insert(key(f["name"].text()));
  static const std::set<std::string> selection{"choose", "select", "identify",
                                               "return", "pick",   "find",
                                               "take",   "keep",   "report"};
  std::string group_name;
  for (auto f : goal["fields"].items())
    if (f["id"].text() == goal["group_by"].at(0).text())
      group_name = key(f["name"].text());
  bool selected = false;
  for (size_t i = 1; i < ws.size(); ++i) {
    const auto &w = ws[i];
    if (unsupported_context(w))
      return false;
    if (w.head == 0) {
      if (w.upostag != "VERB" || !selection.contains(w.lemma))
        return false;
      continue;
    }
    if (rank.contains(c.spans[i]) || group.contains(c.spans[i]) ||
        w.deprel == "case" || w.deprel == "det" || w.deprel == "punct")
      continue;
    if (w.deprel == "obj" && ws[w.head].head == 0 &&
        items.contains(key(w.form))) {
      population.insert(key(w.form));
      population.insert(key(w.lemma));
      selected = true;
      continue;
    }
    // An explicit reference back to the group is another spelling for
    // the same key only when it modifies the population noun.
    auto child = [&](const word &node, const std::string &rel,
                     const std::string &lemma) {
      return std::any_of(
          node.children.begin(), node.children.end(),
          [&](int j) { return ws[j].deprel == rel && ws[j].lemma == lemma; });
    };
    if (compare && w.deprel == "nmod" && key(w.form) == group_name &&
        child(w, "case", "in") && child(w, "det", "that") &&
        child(ws[w.head], "det", "all"))
      continue;
    if (compare && (w.deprel == "obl" || w.deprel == "nmod") &&
        (child(w, "det", "that") || child(w, "det", "those")) &&
        population_noun(population, key(w.lemma)) &&
        (child(w, "case", "among") || child(w, "case", "from"))) {
      *previous_pool = true;
      continue;
    }
    // An unrestricted population (all rows) can modify the rank or the verb.
    if ((w.deprel == "obl" || w.deprel == "nmod") &&
        std::any_of(w.children.begin(), w.children.end(), [&](int j) {
          return ws[j].deprel == "det" && ws[j].lemma == "all";
        })) {
      if (compare && !population_noun(population, key(w.form)) &&
          !population.contains(key(w.lemma)))
        return false;
      population.insert(key(w.form));
      population.insert(key(w.lemma));
      continue;
    }
    return false;
  }
  return selected;
}

bool tie_rank(const Clause &c, SourceSpan rank, SourceSpan citation,
              const std::string &criterion,
              const std::set<std::string> &population, bool compare = false) {
  int head = phrase_head(c, rank);
  if (!head)
    return false;
  const auto &ws = c.parsed.words;
  const auto &field = ws[head];
  if ((field.deprel != "nmod" && field.deprel != "obl") ||
      ws[field.head].lemma != "tie")
    return false;
  for (int j : field.children)
    if (!rank.contains(c.spans[j]) && ws[j].deprel != "case" &&
        ws[j].deprel != "det")
      return false;
  // "Rejected entries tied for X" describes a narrower population. Require
  // a bare row/item subject or one qualified only by a quantity.
  const auto &tie = ws[field.head];
  std::vector<int> subjects;
  if (tie.deprel == "acl")
    subjects.push_back(tie.head);
  for (int j : tie.children)
    if (ws[j].deprel == "nsubj" ||
        (compare && tie.upostag == "NOUN" && ws[j].deprel == "compound" &&
         ws[j].feats.find("Number=Plur") != std::string::npos))
      subjects.push_back(j);
  if (subjects.empty() && (tie.upostag != "NOUN" || tie.head != 0))
    return false;
  for (int id : subjects) {
    const auto subject = key(ws[id].form);
    // Some UDPipe plural nouns retain the inflected form as their lemma.
    if (!population.contains(subject) &&
        !population.contains(key(ws[id].lemma)) &&
        !(compare && ws[id].feats.find("Number=Plur") != std::string::npos &&
          population_noun(population, subject)))
      return false;
    for (int j : ws[id].children) {
      const auto &w = ws[j];
      if (j == tie.id || w.deprel == "case" || w.deprel == "det" ||
          w.deprel == "nummod" || w.lemma == "among" || w.lemma == "multiple" ||
          w.lemma == "several")
        continue;
      return false;
    }
  }
  bool endpoint = false;
  for (size_t i = 1; i < ws.size(); ++i) {
    const auto &w = ws[i];
    if (unsupported_context(w) || (w.deprel == "advcl" && w.id != field.head))
      return false;
    const auto form = key(w.form);
    const bool first =
        form == "first" || form == "earlier" || form == "earliest";
    const bool last = form == "last" || form == "later" || form == "latest";
    if (!first && !last)
      continue;
    if (criterion != (first ? "first_in_file" : "last_in_file"))
      return false;
    endpoint |= citation.contains(c.spans[i]);
  }
  return endpoint;
}
} // namespace

std::optional<SourceSpan> repeated_rank(const Json &goal,
                                        const std::string &request,
                                        const SourceWords &words,
                                        const std::string &quote, Json &trace) {
  if (!goal.contains("tie_breaker") || goal["group_by"].size() != 1)
    return {};
  auto first = request.find(quote), second = request.find(quote, first + 1);
  if (second == std::string::npos ||
      request.find(quote, second + 1) != std::string::npos)
    return {};
  UErrorCode status = U_ZERO_ERROR;
  icu::LocalUTextPointer text(
      utext_openUTF8(nullptr, request.data(), request.size(), &status));
  icu::LocalUBreakIteratorPointer it(
      ubrk_open(UBRK_SENTENCE, "en", nullptr, 0, &status));
  if (U_SUCCESS(status))
    ubrk_setUText(it.getAlias(), text.getAlias(), &status);
  if (U_FAILURE(status))
    throw std::runtime_error("Cannot locate ranking sentences");

  std::optional<SourceSpan> group, tie;
  std::vector<SourceSpan> conditions;
  for (auto r : goal["evidence"].items()) {
    const auto p = r["path"].text();
    const bool predicate =
        p.starts_with("/predicates/") || p.starts_with("/having/") ||
        p.starts_with("/where/") || p.starts_with("/conditions/");
    if (!predicate && p != "/tie_breaker" && p != "/group_by/0")
      continue;
    auto span = anchor(r, request, words);
    if (!span)
      return {};
    if (predicate)
      conditions.push_back(*span);
    else {
      auto &slot = p == "/tie_breaker" ? tie : group;
      if (slot)
        return {};
      slot = span;
    }
  }
  if (!group || !tie)
    return {};
  auto sentence = [&](SourceSpan span) -> SourceSpan {
    auto end = ubrk_following(it.getAlias(), static_cast<int32_t>(span.begin));
    if (end == UBRK_DONE)
      return {0, 0};
    auto start = ubrk_previous(it.getAlias());
    return {static_cast<size_t>(start), static_cast<size_t>(end)};
  };
  const auto primary = sentence(*group), secondary = sentence(*tie);
  if (primary.begin == secondary.begin || !primary.contains(*group) ||
      !secondary.contains(*tie))
    return {};
  for (auto s : conditions)
    if (primary.overlaps(s) || secondary.overlaps(s))
      return {};
  SourceSpan main{first, first + quote.size()},
      echo{second, second + quote.size()};
  if (primary.contains(echo))
    std::swap(main, echo);
  if (!primary.contains(main) || !secondary.contains(echo) ||
      group->end > main.begin)
    return {};
  const char *model_path = std::getenv("UDPIPE_MODEL");
  if (!model_path || !*model_path)
    return {};
  // A planner invocation handles one request and may try several field
  // hypotheses.
  static const std::unique_ptr<model> parser(model::load(model_path));
  if (!parser)
    return {};
  auto rule = parse_clause(*parser, request, primary),
       tie_clause = parse_clause(*parser, request, secondary);
  std::set<std::string> population{"row", "record", "entry", "item"};
  if (!rule || !tie_clause)
    return {};
  if (primary_rank(*rule, main, *group, goal, population) &&
      tie_rank(*tie_clause, echo, *tie, goal["tie_breaker"].text(),
               population)) {
    trace.set("located_by", Json::string("rank_and_tie_sentences"));
  } else {
    const char *experiment = std::getenv("UNLLM_COMPARE_RANK_READINGS");
    if (!experiment || std::string_view(experiment) != "1")
      return {};
    // Parse the clause around a typed operand. Unknown column names and
    // compound measures can otherwise be tagged as a separate verb. Keep
    // offsets stable and validate the ORIGINAL operand in the field binder.
    if (quote.size() < 5 ||
        key(goal["winner"].members().front().second.text()) != key(quote))
      return {};
    auto source = request;
    for (auto span : {main, echo}) {
      source.replace(span.begin, quote.size(), quote.size(), ' ');
      source.replace(span.begin, 5, "score");
    }
    auto plain = parse_clause(*parser, source, primary),
         tied = parse_clause(*parser, source, secondary);
    population = {"row", "record", "entry", "item"};
    bool previous_pool = false;
    if (!plain || !tied ||
        !primary_rank(*plain, {main.begin, main.begin + 5}, *group, goal,
                      population, true, &previous_pool) ||
        !tie_rank(*tied, {echo.begin, echo.begin + 5}, *tie,
                  goal["tie_breaker"].text(), population, true))
      throw Ambiguous("Which rows compete for the ranked value, and how should "
                      "ties between them be decided?");
    // Enumerate the other source clauses. A bare operation plan can agree
    // under both offsets even when the interpreter omitted a filter.
    std::vector<SourceSpan> outside;
    for (int start = ubrk_first(it.getAlias()), end = ubrk_next(it.getAlias());
         end != UBRK_DONE; start = end, end = ubrk_next(it.getAlias())) {
      if (size_t(start) != primary.begin && size_t(start) != secondary.begin)
        outside.push_back({size_t(start), size_t(end)});
    }
    auto required_scopes = Json::object();
    if (!covered_rank_context(goal, request, words, outside, primary, secondary,
                              echo, population, previous_pool, required_scopes))
      throw Ambiguous("Which source conditions apply to the competing rows and "
                      "to the winner?");
    trace.set("required_predicate_scopes", required_scopes);
    trace.set("located_by", Json::string("compare_rank_occurrences"));
  }
  trace.set("tie_reference_start", Json::number(echo.begin));
  trace.set("tie_reference_end", Json::number(echo.end));
  return main;
}
#else
std::optional<SourceSpan> repeated_rank(const Json &, const std::string &,
                                        const SourceWords &,
                                        const std::string &, Json &) {
  return {};
}
#endif
} // namespace unllm::native

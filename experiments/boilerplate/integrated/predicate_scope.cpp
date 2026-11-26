#include "predicate_scope.h"
#include <map>
#include <optional>
#include <unicode/rbnf.h>
#include <unicode/ubrk.h>
#include <unicode/utext.h>

namespace unllm::native {
namespace {
// The evidence resolver already anchored the outer quote in the request.
// Match the two inner quotes as whole words ("it" does not match "its").
std::optional<SourceSpan> unique_words(const std::string &source,
                                       SourceSpan context,
                                       const std::string &term,
                                       UBreakIterator *words) {
  std::optional<SourceSpan> found;
  for (auto pos = source.find(term, context.begin);
       pos != std::string::npos && pos + term.size() <= context.end;
       pos = source.find(term, pos + 1)) {
    if (!ubrk_isBoundary(words, pos) ||
        !ubrk_isBoundary(words, pos + term.size()))
      continue;
    if (found)
      throw Ambiguous("Which occurrence describes the row being tested?");
    found = SourceSpan{pos, pos + term.size()};
  }
  return found;
}

SourceSpan locate(const std::string &source, SourceSpan context,
                  const std::string &term, UBreakIterator *words) {
  auto found = unique_words(source, context, term, words);
  if (!found)
    throw Unsupported("Predicate subject or test is absent as whole words in "
                      "the source quote");
  return *found;
}

bool chosen_reference(const std::string &subject, const Json &goal) {
  const auto name = key(subject);
  if (name == "it" || name == "its" || name == "itself")
    return true;
  // A demonstrative qualifies a field or the quoted description of the winner.
  // An arbitrary same-type noun elsewhere in the request is insufficient.
  for (const std::string prefix :
       {"that ", "this ", "its ", "the selected ", "the chosen "}) {
    if (!name.starts_with(prefix))
      continue;
    const auto referent = name.substr(prefix.size());
    for (const auto &field : goal["fields"].items()) {
      if (referent != key(field["name"].text()))
        continue;
      if (prefix == "its ")
        return true;
      for (const auto &value : goal["select"].items())
        if (value["chosen"].text() == field["id"].text())
          return true;
    }
    const auto winner = goal["winner"].members().front().second.text();
    if (referent == key(winner))
      return true;
  }
  return false;
}

void check_literal(const std::string &request, SourceSpan test,
                   const Json &literal, UBreakIterator *words) {
  if (!(literal.is_integer() || literal.is_string()))
    throw Unsupported("Expected a text or integer predicate literal");
  const auto spelling = literal.is_string() ? literal.text() : literal.dump();
  if (spelling.empty())
    throw Unsupported("The indexed test needs a cited literal");
  auto found = unique_words(request, test, spelling, words);
  if (!found && literal.is_integer()) {
    UErrorCode status = U_ZERO_ERROR;
    icu::RuleBasedNumberFormat numbers(icu::URBNF_SPELLOUT,
                                       icu::Locale::getEnglish(), status);
    if (U_FAILURE(status))
      throw std::runtime_error("Cannot format the cited integer");
    icu::UnicodeString phrase;
    numbers.format(literal.integer(), phrase);
    std::string spelled;
    phrase.toUTF8String(spelled);
    found = unique_words(request, test, spelled, words);
  }
  if (!found || (literal.is_integer() && literal.integer() >= 0 &&
                 found->begin > 0 && request[found->begin - 1] == '-'))
    throw Unsupported("The selected test does not cite the predicate literal");
}

Json offsets(SourceSpan span) {
  auto range = Json::array();
  range.push(Json::number(span.begin));
  range.push(Json::number(span.end));
  return range;
}
} // namespace

Json bind_predicate_scopes(const Json &goal, const std::string &request,
                           const SourceWords &index, const Json &evidence,
                           Json &members, Json &groups) {
  auto trace = Json::array();
  if (!goal["predicates"].size())
    return trace;
  if (!goal.contains("winner") || members.size() || groups.size() ||
      goal["conditions"].size())
    throw Unsupported(
        "Scoped predicates require one winner and a single predicate form");
  std::map<std::string, SourceSpan> spans;
  for (const auto &record : evidence.items()) {
    const auto path = record["path"].text();
    if (path != "/winner" && !path.starts_with("/predicates/"))
      continue;
    if (!spans
             .emplace(
                 path,
                 SourceSpan{static_cast<size_t>(record["byte_start"].integer()),
                            static_cast<size_t>(record["byte_end"].integer())})
             .second)
      throw Unsupported("Conflicting evidence at " + path);
  }
  UErrorCode status = U_ZERO_ERROR;
  icu::LocalUTextPointer source(
      utext_openUTF8(nullptr, request.data(), request.size(), &status));
  icu::LocalUBreakIteratorPointer words(
      ubrk_open(UBRK_WORD, "en", nullptr, 0, &status));
  icu::LocalUBreakIteratorPointer sentences(
      ubrk_open(UBRK_SENTENCE, "en", nullptr, 0, &status));
  if (U_SUCCESS(status)) {
    ubrk_setUText(words.getAlias(), source.getAlias(), &status);
    ubrk_setUText(sentences.getAlias(), source.getAlias(), &status);
  }
  if (U_FAILURE(status))
    throw std::runtime_error("Cannot check predicate source boundaries");
  const auto winner =
      locate(request, spans.at("/winner"),
             goal["winner"].members().front().second.text(), words.getAlias());
  for (size_t i = 0; i < goal["predicates"].size(); ++i) {
    const auto p = goal["predicates"].at(i);
    if (!p.contains("population"))
      fields_only(p, {"field", "comparison", "literal", "subject", "test",
                      "if_best_fails"});
    const auto path = "/predicates/" + std::to_string(i);
    const auto context = spans.at(path);
    // A separately described candidate pool need not be nested in the winner
    // phrase. The runner verifies this interpretation against its opposite.
    if (p.contains("population")) {
      fields_only(
          p, {"field", "comparison", "literal", "population", "if_best_fails"});
      const auto population = required_text(p, "population");
      const auto behavior = required_text(p, "if_best_fails");
      const bool candidates = population == "candidates";
      if ((!candidates && population != "winner") ||
          behavior != (candidates ? "use_alternative" : "omit_group"))
        throw Ambiguous(
            "Does the condition restrict the candidates or the winner?");
      const auto literal = spans.find(path + "/literal");
      check_literal(request, literal == spans.end() ? context : literal->second,
                    p["literal"], words.getAlias());
      auto rule = Json::object();
      const auto field = required_text(p, "field");
      if (candidates)
        rule.set("field", Json::string(field));
      else {
        auto value = Json::object();
        value.set("chosen", Json::string(field));
        rule.set("value", value);
      }
      rule.set("comparison", Json::string(required_text(p, "comparison")));
      rule.set("literal", p["literal"]);
      (candidates ? members : groups).push(rule);
      auto entry = p.clone();
      entry.set("path", Json::string(path));
      entry.set("target",
                Json::string(candidates ? "input_row" : "chosen_row"));
      entry.set("scope_bytes", offsets(context));
      entry.set("requires_contrast", Json::boolean(true));
      trace.push(entry);
      continue;
    }
    const auto end = ubrk_following(sentences.getAlias(), context.begin);
    if (end < 0 || context.end > static_cast<size_t>(end))
      throw Ambiguous("Which clause states what happens when the chosen row "
                      "fails the condition?");
    const auto test_ref = p["test"], subject_ref = p["subject"];
    const auto test = test_ref.is_array()
                          ? index.resolve(test_ref)
                          : locate(request, context, required_text(p, "test"),
                                   words.getAlias());
    if (!context.contains(test))
      throw Unsupported("The selected test is outside its predicate evidence");
    if (test_ref.is_array()) {
      // Copying a valid but unrelated range is a different error from a typo.
      // The selected range must actually name the value being tested.
      check_literal(request, test, p["literal"], words.getAlias());
    }
    std::optional<SourceSpan> pointed;
    if (subject_ref.is_array())
      pointed = index.resolve(subject_ref);
    const auto subject_text =
        pointed ? index.text(*pointed) : required_text(p, "subject");
    auto subject_match = pointed ? pointed
                                 : unique_words(request, context, subject_text,
                                                words.getAlias());
    if (subject_match && !context.contains(*subject_match))
      subject_match.reset();
    // Outside a short guard, accept only a chosen value anchored by a
    // projection in this sentence. Preserve the exact occurrence specified by
    // an index.
    if (!subject_match) {
      const auto start = ubrk_preceding(sentences.getAlias(), end);
      const SourceSpan sentence{static_cast<size_t>(start),
                                static_cast<size_t>(end)};
      const auto candidate =
          pointed ? *pointed
                  : locate(request, sentence, subject_text, words.getAlias());
      if (!sentence.contains(candidate))
        throw Unsupported(
            "The selected subject is outside its predicate sentence");
      // An indexed comparison can also anchor an eligible noun phrase that
      // extends beyond a short outer quote. Check the actual occurrences of
      // both the winner and the test before accepting the larger subject.
      if (test_ref.is_array() &&
          p["if_best_fails"].text() == "use_alternative" &&
          candidate.contains(test) && candidate.contains(winner))
        subject_match = candidate;
      for (size_t j = 0; j < goal["select"].size(); ++j) {
        if (!goal["select"].at(j).contains("chosen"))
          continue;
        for (const auto &e : evidence.items()) {
          if (e["path"].text() != "/select/" + std::to_string(j))
            continue;
          const SourceSpan selection{
              static_cast<size_t>(e["byte_start"].integer()),
              static_cast<size_t>(e["byte_end"].integer())};
          if (selection.contains(candidate))
            subject_match = candidate;
        }
      }
    }
    if (!subject_match)
      throw Unsupported("No linked source phrase identifies the "
                        "subject of the predicate");
    const SourceSpan subject = *subject_match;
    const auto behavior = required_text(p, "if_best_fails");
    const auto field = required_text(p, "field");
    auto lowered = Json::object();
    lowered.set("comparison", Json::string(required_text(p, "comparison")));
    lowered.set("literal", p["literal"]);
    std::string target;
    // A partitive also names the eligible set separately from the ranking
    // expression, as in "highest score among certified entries". Require the
    // entire intervening text to be an explicit set relation.
    std::string set_relation;
    if (winner.end <= subject.begin) {
      auto between =
          key(request.substr(winner.end, subject.begin - winner.end));
      if (between == "among" || between == "amongst" || between == "from among")
        set_relation = between;
    }
    // "its last reading below 3" and "last reading below 3" name the
    // same restricted choice. Never strip ordering words, negation or a guard.
    bool same_selection = subject.contains(winner);
    if (!same_selection && subject.end == winner.end &&
        winner.contains(subject)) {
      const auto determiner =
          key(request.substr(winner.begin, subject.begin - winner.begin));
      same_selection =
          determiner == "its" || determiner == "their" || determiner == "the";
    }
    if (subject.contains(test) && (same_selection || !set_relation.empty()) &&
        behavior == "use_alternative") {
      target = "input_row";
      lowered.set("field", Json::string(field));
      members.push(lowered);
    } else if (!subject.overlaps(test) &&
               chosen_reference(subject_text, goal) &&
               behavior == "omit_group") {
      target = "chosen_row";
      auto value = Json::object();
      value.set("chosen", Json::string(field));
      lowered.set("value", value);
      groups.push(lowered);
    } else {
      throw Ambiguous(
          "If the chosen row fails the condition on " + field +
          ", should the program use another matching row or omit the group?");
    }
    auto entry = Json::object();
    entry.set("path", Json::string(path));
    entry.set("field", Json::string(field));
    entry.set("target", Json::string(target));
    if (target == "input_row" && !set_relation.empty())
      entry.set("set_relation", Json::string(set_relation));
    entry.set("if_best_fails", Json::string(behavior));
    if (subject_ref.is_array())
      entry.set("subject_words", subject_ref);
    if (test_ref.is_array())
      entry.set("test_words", test_ref);
    entry.set("subject_bytes", offsets(subject));
    entry.set("test_bytes", offsets(test));
    trace.push(entry);
  }
  return trace;
}
} // namespace unllm::native

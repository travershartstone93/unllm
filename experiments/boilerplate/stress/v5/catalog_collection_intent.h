#pragma once

#include "catalog_predicate_intent.h"

namespace v5::catalog_collection {
struct Span { std::size_t begin{}, end{}; };
struct Intent {
  bool applies{}, count{}, first{}, ordered{}, preserve{}, conflict{};
  std::string relation;
  std::string element;
  Span clause, result_span, predicate_span, ordinal_span, duplicate_span;
};

inline Intent read(std::string_view query) {
  using catalog_output::Token;
  const auto words=catalog_output::tokens(query);
  const auto has=[&](std::string_view word) {
    return std::ranges::find(words,word,&Token::word)!=words.end();
  };
  const auto phrase=[&](std::initializer_list<std::string_view> tokens) {
    return std::search(words.begin(),words.end(),tokens.begin(),tokens.end(),
                       [](const auto &word, auto token){ return word.word==token; })!=words.end();
  };
  const auto cite=[&](std::initializer_list<std::string_view> tokens) -> Span {
    const auto it=std::search(words.begin(),words.end(),tokens.begin(),tokens.end(),
                             [](const auto &word, auto token){ return word.word==token; });
    return it==words.end() ? Span{} : Span{it->begin,(it+tokens.size()-1)->end};
  };
  const auto parsed=catalog_predicate::read(query);
  Intent result;
  result.count=phrase({"how","many"}) || has("count");
  const bool list=std::ranges::any_of(words,[](const auto &word) {
    return catalog_predicate::collection_word(word.word);
  });
  const bool values=has("return") || has("retain") || has("keep") || has("output") || has("emit");
  const bool text_filter=list && values && (has("strings") || has("text")) &&
                         (has("whose") || has("that") || has("which"));
  if (!list || (parsed.relation!=catalog_predicate::Relation::common_values &&
                !result.count && !text_filter &&
                !(values && (has("whose") || has("occur") || has("occurs"))))) return result;

  result.applies=true;
  result.clause={words.front().begin,words.back().end};
  const auto span_for=[&](std::initializer_list<std::initializer_list<std::string_view>> phrases) {
    for (const auto &phrase : phrases)
      if (const auto span=cite(phrase); span.end) return span;
    return result.clause;
  };
  result.result_span=span_for({{"return","how","many"},{"return","every","item"},{"return","the","matching","items"},
                               {"return","the","strings"},{"return","the","values"}});
  result.predicate_span=span_for({{"occurs","in","the","second","list"},{"occur","in","the","second"},
      {"occur","in","both","inputs"},{"matching","items","from","both","integer","lists"},
      {"end","with","that","suffix"},{"start","with","that","prefix"}});
  result.ordinal_span=span_for({{"order","of","the","first","list"},{"original","order"},{"input","order"}});
  result.duplicate_span=span_for({{"counting","repeats"},{"repeated","items"},{"preserve","duplicates"},{"keep","duplicates"}});
  result.element=parsed.element;
  const bool first_source=phrase({"from","the","first","list"}) || phrase({"from","first","list"}) ||
                          phrase({"in","the","first","list"});
  const bool second_source=phrase({"from","the","second","list"}) || phrase({"from","second","list"});
  const bool shared=(has("occur") || has("occurs") || has("appears") || has("appear") ||
                     has("matching") || has("common") || has("shared")) &&
                    (has("second") || has("both"));
  const bool first_order=phrase({"order","of","the","first","list"}) ||
                         phrase({"first","list","order"});
  result.first=first_source;
  result.ordered=first_order || (first_source && phrase({"original","order"}));
  result.preserve=phrase({"repeated","items"}) || phrase({"counting","repeats"}) ||
                  phrase({"keep","duplicates"}) || phrase({"preserve","duplicates"}) ||
                  phrase({"keep","repeats"}) || phrase({"preserve","repeats"});
  result.conflict=second_source || has("distinct") || has("unique") || has("deduplicate") ||
                  has("sort") || has("sorted") || has("reverse") || has("descending") ||
                  has("ascending") || has("without") || has("ignore") || has("ignoring") || has("except") ||
                  has("not") || has("unless") || phrase({"case","insensitive"}) ||
                  phrase({"at","least"}) || phrase({"at","most"}) || has("exactly") ||
                  (has("count") && (phrase({"and","return"}) || phrase({"and","count"})));
  if (result.element=="integer" && shared) {
    result.relation="any_common";
  } else if (text_filter && (phrase({"given","suffix"}) || phrase({"given","prefix"})) &&
             ((phrase({"ends","with"}) || phrase({"end","with"})) || (phrase({"starts","with"}) || phrase({"start","with"})))) {
    result.element="string";
    result.first=phrase({"return","the","strings"}) || phrase({"return","each","string"}) ||
                 phrase({"keep","the","strings"});
    result.ordered=phrase({"original","order"}) || phrase({"input","order"});
    if (has("suffix") && (has("ends") || has("end")) && !has("prefix") && !has("starts") && !has("start")) result.relation="suffix";
    if (has("prefix") && (has("starts") || has("start")) && !has("suffix") && !has("ends") && !has("end")) result.relation="prefix";
  }
  return result;
}
} // namespace v5::catalog_collection

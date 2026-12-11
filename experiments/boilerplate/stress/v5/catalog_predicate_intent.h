#pragma once

#include "catalog_output_obligations.h"

namespace v5::catalog_predicate {
enum class Relation { none, any_common, all_included, member, common_values, prefix, suffix, substring, ambiguous };

inline std::string_view name(Relation relation) {
  switch (relation) {
    case Relation::any_common: return "any_common";
    case Relation::all_included: return "all_included";
    case Relation::member: return "scalar_membership";
    case Relation::common_values: return "common_values";
    case Relation::prefix: return "prefix";
    case Relation::suffix: return "suffix";
    case Relation::substring: return "substring";
    case Relation::ambiguous: return "ambiguous";
    case Relation::none: return "";
  }
  return "";
}

inline bool collection_word(std::string_view word) {
  return word=="list" || word=="lists" || word=="array" || word=="arrays" ||
         word=="sequence" || word=="sequences" || word=="list1" || word=="list2";
}

struct Intent {
  Relation relation{};
  std::string element, scalar;
  std::size_t begin{}, end{};
  bool ordered{};
};

inline Intent read(std::string_view request, bool signed_claim = false) {
  const auto pieces=catalog_output::tokens(request);
  Intent result;
  const auto word=[&](std::size_t index)->std::string_view {
    return index<pieces.size() ? pieces[index].word : std::string_view{};
  };
  const auto has=[&](std::string_view term) {
    return std::ranges::any_of(pieces,[&](const auto &piece){return piece.word==term;});
  };
  const auto span=[&](std::initializer_list<std::string_view> wanted) {
    return std::search(pieces.begin(),pieces.end(),wanted.begin(),wanted.end(),
                       [](const auto &piece, auto term){return piece.word==term;})!=pieces.end();
  };
  const auto is_result=[&](std::string_view key) {
    return key=="return" || key=="returns" || key=="output" || key=="give" || key=="show" ||
           key=="emit" || key=="produce" || key=="write" || key=="report" ||
           key=="provide" || key=="list" || key=="enumerate";
  };
  const bool predicate=has("whether") || (has("true") && has("if")) ||
      (!pieces.empty() && (word(0)=="does" || word(0)=="do" || word(0)=="is" || word(0)=="are"));
  const bool collects=std::ranges::any_of(pieces,[&](const auto &piece) {
    return collection_word(piece.word);
  });
  auto fill=[&](Relation kind, std::size_t first,std::size_t last) {
    result.relation=kind;
    result.begin=pieces[first].begin;
    result.end=pieces[last].end;
  };

  if (collects) {
    bool shared=false, subset=false, existential=false;
    std::size_t relation_start=pieces.size()-1;
    std::optional<std::size_t> result_verb, predicate_word;
    for (std::size_t i=0;i<pieces.size();++i) {
      const auto current=word(i);
      const auto kind=[](std::string_view type)->std::string {
        return type=="floating" || type=="numeric" || type=="decimal" ? "number" : catalog_output::value_kind(type);
      };
      if (collection_word(current)) {
        const auto element=word(i+1)=="of" ? kind(word(i+2)) : kind(word(i-1));
        if (!element.empty()) {
          if (!result.element.empty() && result.element!=element) {
            fill(Relation::ambiguous,0,pieces.size()-1);
            return result;
          }
          result.element=element;
          if (word(i+1)=="of") ++i;
        }
      } else if (const auto type=kind(current); !type.empty() && !collection_word(word(i+1)) &&
                 !(word(i-1)=="of" && collection_word(word(i-2))) &&
                 (current=="number" || current=="value" || current=="integer" || current=="string" ||
                  current=="text" || current=="numeric" || current=="decimal")) {
        result.scalar=type;
      }
      if (current=="share" || current=="shares" || current=="shared" || current=="overlap" ||
          current=="overlaps" || current=="overlapping" || current=="intersect" || current=="intersection" ||
          current=="common" || current=="matching" || current=="matches") {
        shared=true;
        relation_start=std::min(relation_start,i);
      }
      if (current=="contains" || current=="contain" || current=="in" || current=="present") {
        if (!predicate_word) predicate_word=i;
      }
      if (current=="all" || current=="every" || current=="each") {
        // A leading "for each pair" quantifies reports, rather than values.
        if (word(i+1)=="element" || word(i+1)=="elements" || word(i+1)=="values" ||
            word(i+1)=="item" || word(i+1)=="items" || word(i+1)=="value" ||
            (word(i+1)=="the" && (word(i+2)=="elements" || word(i+2)=="values")) ||
            word(i+1)=="of") {
          subset=true;
          relation_start=std::min(relation_start,i);
        }
      }
      if (current=="any" || (current=="least" && word(i+1)=="one")) {
        existential=true;
        relation_start=std::min(relation_start,i);
      }
      if (is_result(current) && (current!="list" || i==0 || word(i-1)=="please"))
        result_verb=i;
    }
    shared |= span({"in","both"}) || span({"from","both"}) || span({"occur","in","both"});
    const bool explicit_collection=result_verb && !predicate && shared;
    const bool ordered_subset=span({"first","list"}) && span({"second","list"});
    if (explicit_collection) {
      fill(Relation::common_values,*result_verb,pieces.size()-1);
    } else if (predicate && shared && subset && existential) {
      fill(Relation::ambiguous,relation_start,pieces.size()-1);
    } else if (predicate && shared && (existential || !subset)) {
      fill(Relation::any_common,relation_start,pieces.size()-1);
    } else if (predicate && subset && predicate_word) {
      fill(Relation::all_included,relation_start,pieces.size()-1);
      if (signed_claim) {
        result.ordered=has("list1") && has("list2") && span({"list2","are","in","list1"});
      } else if (ordered_subset) {
        const auto first=std::ranges::find(pieces,"first",&catalog_output::Token::word);
        const auto second=std::ranges::find(pieces,"second",&catalog_output::Token::word);
        const auto contains=std::ranges::find_if(pieces,[](const auto &p){return p.word=="contains" || p.word=="contain";});
        result.ordered=first<contains && contains<second;
      }
    } else if (predicate && predicate_word &&
               (has("contains") || has("contain") || has("element") || has("value") || has("member"))) {
      fill(Relation::member,*predicate_word,pieces.size()-1);
      result.ordered=true; // The wire names its list operand before the tested element.
    }
  } else if ((has("string") || has("strings") || has("text")) && predicate) {
    const bool prefix=span({"starts","with"}) || span({"start","with"}) || span({"begins","with"});
    const bool suffix=span({"ends","with"}) || span({"end","with"});
    if (prefix || suffix || has("contains") || has("substring")) {
      fill(prefix && suffix ? Relation::ambiguous : prefix ? Relation::prefix :
           suffix ? Relation::suffix : Relation::substring,0,pieces.size()-1);
      result.scalar="string";
      result.ordered=signed_claim;
      if (!signed_claim) {
        const auto first=std::ranges::find(pieces,"first",&catalog_output::Token::word);
        const auto second=std::ranges::find(pieces,"second",&catalog_output::Token::word);
        const auto relation_word=std::ranges::find_if(pieces,[](const auto &piece) {
          return piece.word=="starts" || piece.word=="start" || piece.word=="begins" ||
                 piece.word=="ends" || piece.word=="end" || piece.word=="contains";
        });
        result.ordered=first<relation_word && relation_word<second;
      }
    }
  }
  return result;
}
} // namespace v5::catalog_predicate

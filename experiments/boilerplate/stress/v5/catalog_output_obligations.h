#pragma once

#include "transfer_support.h"
#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <string_view>

namespace v5::catalog_output {
struct Token {
  std::string word;
  std::size_t begin, end;
};

inline std::vector<Token> tokens(std::string_view request) {
  std::vector<Token> result;
  for (std::size_t i=0; i<request.size();) {
    const auto start=i;
    std::string word;
    while (i<request.size() && std::isalnum(static_cast<unsigned char>(request[i])))
      word.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(request[i++]))));
    if (!word.empty()) result.push_back({std::move(word),start,i});
    else ++i;
  }
  return result;
}

enum class Kind { result_type, collection, predicate, outputs, ordering, multiplicity, encoding,
                  transform, completeness, boundary_side, variant, condition };
struct Requirement {
  Kind kind;
  std::string detail;
  std::size_t begin, end;
};

inline const char *name(Kind kind) {
  switch (kind) {
    case Kind::result_type: return "result_type";
    case Kind::collection: return "collection";
    case Kind::predicate: return "predicate";
    case Kind::outputs: return "separate_outputs";
    case Kind::ordering: return "ordering";
    case Kind::multiplicity: return "multiplicity";
    case Kind::encoding: return "encoding";
    case Kind::transform: return "additional_transformation";
    case Kind::completeness: return "complete_enumeration";
    case Kind::boundary_side: return "boundary_side";
    case Kind::variant: return "operation_variant";
    case Kind::condition: return "explicit_condition";
  }
  return "unknown";
}

inline std::string value_kind(std::string_view word) {
  if (word=="string" || word=="strings" || word=="text") return "string";
  if (word=="integer" || word=="integers") return "integer";
  if (word=="number" || word=="numbers" || word=="numeric") return "number";
  if (word=="date" || word=="dates") return "date";
  if (word=="boolean" || word=="booleans" || word=="truth") return "boolean";
  return {};
}

inline std::set<std::string_view> boundary_sides(const std::vector<Token> &pieces) {
  std::set<std::string_view> sides;
  for (std::size_t i=0;i<pieces.size();++i) {
    const auto &word=pieces[i].word;
    const std::string_view next=i+1<pieces.size() ? pieces[i+1].word : std::string_view{};
    // A side word can refer to an operand. Require an explicit spatial
    // boundary rather than inferring an output condition from that word.
    if (word=="leading" || ((word=="left" || word=="start") && (next=="side" || next=="end" || next=="of")))
      sides.insert("leading");
    if (word=="trailing" || (word=="right" && (next=="side" || next=="end")))
      sides.insert("trailing");
    if ((word=="either" || word=="both") && (next=="side" || next=="sides" || next=="ends")) {
      sides.insert("leading");
      sides.insert("trailing");
    }
  }
  return sides;
}

inline std::vector<Requirement> read(std::string_view request, bool understood_predicate = false) {
  const auto pieces=tokens(request);
  static const std::set<std::string> output_verbs{
      "calculate","compute","determine","emit","enumerate","find","generate","give","list","output","produce",
      "report","return","show","write","yield"};
  static const std::set<std::string> modifiers{
      "a","an","all","both","common","complete","distinct","each","every","matching","one","ordered",
      "separate","shared","sorted","the","unique"};
  static const std::set<std::string> collections{"array","collection","list","sequence","vector"};
  static const std::set<std::string> plural_results{
      "dates","elements","entries","integers","items","matches","numbers","records","strings","values"};
  static const std::set<std::string> input_boundaries{
      "between","for","from","in","of","on","per","using","with"};
  static const std::set<std::string> order{"ascending","descending","lexicographic","order","ordered","reorder","sort","sorted"};
  static const std::set<std::string> duplicates{"deduplicate","distinct","duplicate","duplicates","multiplicities","multiplicity","unique"};
  static const std::set<std::string> encodings{"encode","encoded","format","formatted","render","rendered","serialize","serialized"};
  static const std::set<std::string> format_names{"base64","binary","csv","decimal","hex","hexadecimal","json","roman","tsv","xml"};
  std::vector<Requirement> result;
  const auto add=[&](Kind kind, std::string detail, std::size_t first, std::size_t last) {
    if (first>=pieces.size() || last>=pieces.size()) return;
    const bool exists=std::ranges::any_of(result,[&](const Requirement &r){return r.kind==kind && r.detail==detail;});
    if (!exists) result.push_back({kind,std::move(detail),pieces[first].begin,pieces[last].end});
  };
  const auto add_completeness=[&](std::size_t first, std::size_t last) {
    for (auto i=first;i<last;++i)
      if (pieces[i].word=="all" || pieces[i].word=="every" || pieces[i].word=="complete")
        add(Kind::completeness,"complete output collection",i,std::min(i+1,pieces.size()-1));
  };
  const auto word=[&](std::size_t i)->std::string_view {
    return i<pieces.size() ? std::string_view(pieces[i].word) : std::string_view{};
  };
  bool output_stated=false;
  bool predicate_body=false;
  for (std::size_t i=0;i<pieces.size();++i) {
    const auto &current=pieces[i].word;
    const bool truth_if=understood_predicate && current=="if" && word(i-1)=="true";
    if (truth_if) add(Kind::result_type,"boolean",i-1,i);
    if (understood_predicate && (truth_if || current=="whether")) predicate_body=true;
    if ((current=="check" || current=="determine" || current=="test") && word(i+1)=="whether")
      add(Kind::result_type,"boolean",i,i+1);
    const bool starts_clause=i==0 || request.substr(pieces[i-1].end,pieces[i].begin-pieces[i-1].end)
                                                 .find_first_of(",.;:!?")!=std::string_view::npos;
    const bool requested_verb=output_verbs.contains(current) &&
        (starts_clause || word(i-1)=="and" || word(i-1)=="then" || word(i-1)=="should" || word(i-1)=="please");
    const bool first_person_request=(current=="need" || current=="want") && i>0 && word(i-1)=="i" && word(i+1)!="to";
    if (requested_verb || first_person_request) {
      auto head=i+1;
      if (output_stated && head<pieces.size())
        add(Kind::outputs,"independently requested results",i,head);
      output_stated=true;
      while (head<pieces.size() && modifiers.contains(pieces[head].word)) ++head;
      if (head<pieces.size() && collections.contains(pieces[head].word)) {
        auto member=head+1;
        if (word(member)=="of") ++member;
        while (member<pieces.size() && modifiers.contains(pieces[member].word)) ++member;
        const auto type=value_kind(word(member));
        add(Kind::collection,type.empty() ? "collection" : type,head,type.empty()?head:member);
        add_completeness(i+1,member);
      } else if (head<pieces.size() && (current=="list" || current=="enumerate" ||
                                      plural_results.contains(pieces[head].word))) {
        const auto type=value_kind(word(head));
        add(Kind::collection,type.empty() ? "collection" : type,i,head);
        add_completeness(i+1,head);
      } else {
        const auto type=value_kind(word(head));
        if (!type.empty()) {
          // A type word is an output constraint only as the head of the
          // output noun phrase, not as a qualifier of a different noun.
          if (head+1==pieces.size() || input_boundaries.contains(pieces[head+1].word) ||
              pieces[head+1].word=="and" || pieces[head+1].word=="then")
            add(Kind::result_type,type,head,head);
        }
      }
      for (auto j=head+1;j<pieces.size() && !input_boundaries.contains(pieces[j].word);++j) {
        if ((word(j)=="and" || word(j)=="plus" || (word(j)=="along" && word(j+1)=="with") ||
             (word(j)=="as" && word(j+1)=="well" && word(j+2)=="as")) && j+1<pieces.size())
          if (!(understood_predicate && word(j+1)=="false" && word(j+2)=="otherwise"))
            add(Kind::outputs,"independently requested results",head,j+1);
      }
    }
    if ((current=="two" || current=="three" || current=="multiple" || current=="separate" || current=="2" || current=="3") &&
        (word(i+1)=="outputs" || word(i+1)=="results" || word(i+1)=="fields" ||
         (word(i+1)=="separate" && (word(i+2)=="outputs" || word(i+2)=="results"))))
      add(Kind::outputs,"independently requested results",i,word(i+1)=="separate"?i+2:i+1);
    if (order.contains(current))
      add(Kind::ordering,current,i,i);
    if (duplicates.contains(current))
      add(Kind::multiplicity,current,i,i);
    if (current=="leading" || current=="trailing")
      add(Kind::boundary_side,current,i,std::min(i+1,pieces.size()-1));
    if ((current=="left" || current=="right") && (word(i+1)=="side" || word(i+1)=="end") &&
        (word(i-1)=="from" || word(i-1)=="at" ||
         (word(i-1)=="the" && (word(i-2)=="from" || word(i-2)=="at"))))
      add(Kind::boundary_side,current=="left" ? "leading" : "trailing",i,i+1);
    if (encodings.contains(current)) {
      auto last=i;
      while (last+1<pieces.size() && last-i<4 && word(last+1)!="and" && word(last+1)!="then") ++last;
      add(Kind::encoding,std::string(request.substr(pieces[i].begin,pieces[last].end-pieces[i].begin)),i,last);
    }
    if (output_stated && current=="in" && i+1<pieces.size() && format_names.contains(pieces[i+1].word))
      add(Kind::encoding,"explicit output representation",i,i+1);
    if (current=="as" && i+1<pieces.size() && word(i+1)!="well") {
      auto head=i+1;
      while (head<pieces.size() && modifiers.contains(pieces[head].word)) ++head;
      if (head<pieces.size() && collections.contains(pieces[head].word))
        add(Kind::collection,"collection",i,head);
      else if (const auto type=value_kind(word(head)); !type.empty())
        add(Kind::result_type,type,i,head);
      else if (word(head)!="two" && word(head)!="three" && word(head)!="multiple" &&
               word(head)!="2" && word(head)!="3")
        add(Kind::encoding,"explicit output representation",i,std::min(head,pieces.size()-1));
    }
    if (current=="then" || current=="round" || current=="rounded" || current=="uppercase" ||
        current=="lowercase" || current=="transformed")
      add(Kind::transform,"requested transformation",i,std::min(i+1,pieces.size()-1));
    if (current=="population" || current=="sample")
      add(Kind::variant,current,i,i);
    if ((current=="if" && !truth_if) || current=="unless" || current=="except" || current=="whenever" || current=="where" ||
        (current=="case" && (word(i+1)=="insensitive" || word(i+1)=="sensitive")) ||
        (current=="only" && (word(i+1)=="when" || word(i+1)=="if")) ||
        (current=="without" && word(i+1)!="time"))
      add(Kind::condition,"explicit restriction",i,std::min(i+1,pieces.size()-1));
    if (predicate_body && ((current=="and" || current=="or") &&
        !(word(i+1)=="false" && word(i+2)=="otherwise")))
      add(Kind::condition,"additional predicate clause",i,std::min(i+1,pieces.size()-1));
    if (predicate_body && (current=="no" || current=="not" || current=="never" ||
        current=="neither" || current=="none" || current=="disjoint"))
      add(Kind::condition,"negated or inverse predicate",i,std::min(i+1,pieces.size()-1));
    if (predicate_body && (current=="exactly" ||
        (current=="least" && word(i-1)=="at" && word(i+1)!="one" && word(i+1)!="1") ||
        (current=="most" && word(i-1)=="at")))
      add(Kind::condition,"explicit match count",i,std::min(i+1,pieces.size()-1));
  }
  return result;
}

inline Json to_json(const Requirement &requirement, std::string_view request) {
  auto row=Json::object();
  row.set("kind",Json::string(name(requirement.kind)));
  row.set("detail",Json::string(requirement.detail));
  row.set("text",Json::string(std::string(request.substr(requirement.begin,requirement.end-requirement.begin))));
  row.set("begin",Json::number(requirement.begin));
  row.set("end",Json::number(requirement.end));
  return row;
}
} // namespace v5::catalog_output

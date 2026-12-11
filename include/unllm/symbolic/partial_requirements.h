#pragma once
// Development projection into partial computational requirements from the
// existing MRS representation. Not a parser, goal admission or build route.
// The initial frames accept only fully accounted-for imperative fragments.
#include "unllm/symbolic/common.h"
#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <string_view>
#include <vector>

namespace unllm::native::partial_requirements {
inline Json obj(std::initializer_list<std::pair<std::string,Json>> fields) {
  auto out=Json::object();for(const auto &[key,value]:fields) out.set(key,value);return out;
}
inline Json str(const std::string &s) {return Json::string(s);}
inline void need(bool ok,const char *message) {if(!ok) throw Unsupported(message);}
inline bool one_of(const std::string &value,std::initializer_list<const char *> choices) {
  return std::any_of(choices.begin(),choices.end(),[&](const char *x){return value==x;});
}
inline bool overlap(const Json &a,const Json &b) {
  return a.is_array() && a.size()==2 && b.is_array() && b.size()==2 &&
    a.at(0).integer()<b.at(1).integer() && b.at(0).integer()<a.at(1).integer();
}
inline bool protected_literal(const Json &ep,const Json &links) {
  for(const auto &link:links.items())
    if(overlap(ep["span"],link["source_span"])) return true;
  return false;
}
class Fragment {
  const Json &graph;
  const std::string &source;
  const Json &links;
  const std::vector<Json> eps,hcons;
  std::set<std::size_t> consumed,scopes;
  bool calendar_recovery=false;
  using Id=std::size_t;
  std::string arg(Id i,const char *name) const {return eps.at(i)["args"][name].text();}
  std::string pred(Id i) const {return eps.at(i)["predicate"].text();}
  std::string label(Id i) const {return eps.at(i)["label"].text();}
  std::string quote(Id i) const {
    const auto span=eps.at(i)["span"];
    return source.substr(span.at(0).integer(),span.at(1).integer()-span.at(0).integer());
  }
  template<class Match> std::vector<Id> find(Match match) const {
    std::vector<Id> out;for(Id i=0;i<eps.size();++i) if(match(i)) out.push_back(i);return out;
  }
  template<class Match> Id exact(Match match,const char *reason) {
    const auto rows=find(match);need(rows.size()==1,reason);
    consumed.insert(rows.front());return rows.front();
  }
  void qeq(const std::string &hi,const std::string &lo) {
    need(!hi.empty()&&!lo.empty(),"unbound scope handle");
    std::vector<Id> rows;
    for(Id i=0;i<hcons.size();++i)
      if(hcons[i]["hi"].text()==hi && hcons[i]["lo"].text()==lo &&
         hcons[i]["relation"].text()=="qeq") rows.push_back(i);
    need(rows.size()==1,"scope constraint not uniquely linked");scopes.insert(rows.front());
  }
  void quantify(const std::string &variable,Id restriction,
                std::initializer_list<const char *> allowed) {
    const auto q=exact([&](Id i){return arg(i,"ARG0")==variable&&!arg(i,"RSTR").empty();},
                       "missing or multiple quantifiers");
    need(one_of(pred(q),allowed)&&!arg(q,"BODY").empty(),"unsupported quantifier");
    qeq(arg(q,"RSTR"),label(restriction));
  }
  static const std::map<std::string,std::string> &entity_kinds() {
    static const std::map<std::string,std::string> values{
      {"_entry_n_1","entry"},{"_record_n_of","record"},{"_row_n_1","row"},
      {"_row_n_of","row"},{"_file_n_of","file"},{"_directory_n_1","directory"},
      {"_line_n_of","line"},{"_item_n_1","item"},{"_element_n_1","element"},
      {"_value_n_of","value"},{"_string_n_of","string"},{"_name_n_of","name"},
      {"_number_n_of","number"}};
    return values;
  }
  static const std::map<std::string,std::string> &units() {
    static const std::map<std::string,std::string> values{
      {"_byte_n_1","byte"},{"_bit_n_1","bit"},{"_character_n_1","character"},
      {"_second_n_1","second"},{"_millisecond_n_1","millisecond"}};
    return values;
  }
  Id noun(const std::string &variable,const std::map<std::string,std::string> &kinds) {
    need(!variable.empty()&&variable.starts_with('x'),"unbound entity");
    return exact([&](Id i){return arg(i,"ARG0")==variable&&kinds.contains(pred(i));},
                 "entity kind not uniquely bound");
  }
  Json target(const std::string &variable,bool each) {
    const auto head=noun(variable,entity_kinds());
    if(each) quantify(variable,head,{"_each_q","_every_q"});
    else {
      quantify(variable,head,{"udef_q","_each_q","_every_q","_all_q"});
      need(graph["variables"][variable]["NUM"].text()=="pl" ||
        !find([&](Id i){return arg(i,"ARG0")==variable&&one_of(pred(i),{"_each_q","_every_q","_all_q"});}).empty(),
        "exclusion needs plural class or universal quantifier");
    }
    std::set<std::string> modifiers;
    for(const auto edge:find([&](Id i){return pred(i)=="compound"&&arg(i,"ARG1")==variable;})) {
      need(label(edge)==label(head),"compound outside entity restriction");
      const auto modifier=arg(edge,"ARG2");need(modifier!=variable,"cyclic compound");
      const auto type=noun(modifier,entity_kinds());
      quantify(modifier,type,{"udef_q"});
      consumed.insert(edge);
      need(modifiers.insert(entity_kinds().at(pred(type))).second,"repeated entity modifier");
    }
    auto types=Json::array();for(const auto &modifier:modifiers) types.push(str(modifier));
    return obj({{"kind",str(entity_kinds().at(pred(head)))},{"modifiers",types}});
  }
  Json measure(const std::string &variable) {
    const auto unit=noun(variable,units());
    quantify(variable,unit,{"udef_q"});
    const auto direct=find([&](Id i){return pred(i)=="card"&&arg(i,"ARG1")==variable&&label(i)==label(unit);});
    Id number=0;
    if(direct.size()==1) {number=direct.front();consumed.insert(number);}
    else {
      need(direct.empty(),"multiple literal measurements");
      const auto edge=exact([&](Id i){return pred(i)=="compound"&&arg(i,"ARG1")==variable&&label(i)==label(unit);},
                            "missing unique numeric unit compound");
      const auto value=arg(edge,"ARG2");
      number=exact([&](Id i){return one_of(pred(i),{"card","yofc"})&&arg(i,"ARG0")==value;},
                   "missing unique attached numeral");
      if(pred(number)=="yofc") {
        // Only the explicitly unit-attached, exact numeric source token can
        // recover a spurious year reading. Dates elsewhere remain unresolved.
        quantify(value,number,{"proper_q"});calendar_recovery=true;
      } else quantify(value,number,{"number_q"});
    }
    const auto literal=arg(number,"CARG");
    const auto span=eps[number]["span"],unit_span=eps[unit]["span"];
    need(!protected_literal(eps[number],links),"numeral belongs to technical identifier");
    need(!literal.empty()&&literal.size()<=9&&literal==quote(number)&&
         literal.find_first_not_of("0123456789")==literal.npos,"non-exact numeric source token");
    const auto start=span.at(0).integer();
    // The grammar may omit a leading sign or punctuation. Do not turn a
    // signed or compound token into an unsigned size bound.
    auto before=start;
    while(before>0&&(source[before-1]==' '||source[before-1]=='\t')) --before;
    need(before==0 || (source[before-1]!='-'&&source[before-1]!='+'),"unsupported signed measurement");
    need(start==0 || !(source[start-1]>='0'&&source[start-1]<='9'),"partial numeric token");
    const auto end=span.at(1).integer(),begin=unit_span.at(0).integer();
    need(begin>end&&source.substr(end,begin-end).find_first_not_of(" \t")==std::string::npos,
         "numeral is not adjacent to its linked measurement unit");
    std::int64_t value=0;
    const auto [ptr,error]=std::from_chars(literal.data(),literal.data()+literal.size(),value);
    need(error==std::errc{}&&ptr==literal.data()+literal.size()&&value>=0,"invalid measurement");
    return obj({{"unit",str(units().at(pred(unit)))},{"maximum",Json::number(value)},
                {"inclusive",Json::boolean(true)}});
  }
public:
  Fragment(const Json &g,const std::string &s,const Json &protected_links):
    graph(g),source(s),links(protected_links),eps(g["rels"].items()),hcons(g["hcons"].items()) {
    need(source.size()<=8192&&std::all_of(source.begin(),source.end(),[](unsigned char c){return c<128;}),
         "prototype requires bounded ASCII source spans");
    need(g["rels"].is_array()&&!eps.empty()&&eps.size()<=256&&g["hcons"].is_array()&&
      hcons.size()<=256&&g["variables"].is_object()&&g["icons"].is_array()&&g["icons"].size()==0,
      "unsupported graph envelope");
    for(const auto &ep:eps) {
      const auto span=ep["span"];
      need(ep["predicate"].is_string()&&ep["label"].is_string()&&ep["args"].is_object()&&
        span.is_array()&&span.size()==2&&span.at(0).is_integer()&&span.at(1).is_integer()&&
        span.at(0).integer()>=0&&span.at(1).integer()>=span.at(0).integer()&&
        span.at(1).integer()<=static_cast<std::int64_t>(source.size()),"unbound predicate source span");
    }
  }
  Json project() {
    const auto index=graph["index"].text();
    need(!index.empty()&&graph["variables"][index]["SF"].text()=="comm","not a direct imperative");
    const auto root=exact([&](Id i){return arg(i,"ARG0")==index;},
                          "root event not uniquely bound");
    const auto p=pred(root),actor=arg(root,"ARG1"),entity=arg(root,"ARG2");
    const bool exclusion=one_of(p,{"_ignore_v_1","_exclude_v_1","_skip_v_1"});
    const bool bound=one_of(p,{"_limit_v_1","_limit_v_to"});
    need(exclusion||bound,"no reviewed partial requirement frame for root sense");
    for(const auto &[key,value]:eps[root]["args"].members())
      need(one_of(key,{"ARG0","ARG1","ARG2","ARG3"}),"unsupported root argument");
    qeq(graph["top"].text(),label(root));
    need(graph["variables"][actor]["PERS"].text()=="2"&&graph["variables"][actor]["PT"].text()=="zero",
         "imperative actor not bound");
    const auto pron=exact([&](Id i){return pred(i)=="pron"&&arg(i,"ARG0")==actor;},
                          "missing imperative actor predicate");
    quantify(actor,pron,{"pronoun_q"});
    const auto selected=target(entity,bound);
    Json fact;
    if(exclusion) {
      need(arg(root,"ARG3").empty(),"extra exclusion argument");
      fact=obj({{"kind",str("exclude_selection")},{"target",selected},{"quantifier",str("all_matching")}});
    } else {
      auto quantity=arg(root,"ARG3");
      if(p=="_limit_v_1") {
        need(quantity.empty(),"unexpected direct limit argument");
        const auto edge=exact([&](Id i){return one_of(pred(i),{"_to_p","_to_p_state"})&&
            one_of(arg(i,"ARG1"),{index.c_str(),entity.c_str()});},
            "missing unique linked upper-limit complement");
        quantity=arg(edge,"ARG2");
      } else need(!quantity.empty(),"missing upper-limit argument");
      fact=obj({{"kind",str("maximum_measure")},{"target",selected},{"quantifier",str("each")},
                {"measure",measure(quantity)}});
    }
    // No arbitrary lexical whitelist: negation, conditionals, disjunction,
    // additional actions, unresolved modifiers and unlinked scope are held.
    need(consumed.size()==eps.size()&&scopes.size()==hcons.size(),"unaccounted predicate or scope constraint");
    auto evidence=Json::array(),scope_evidence=Json::array();
    for(const auto i:consumed) evidence.push(Json::number(i));
    for(const auto i:scopes) scope_evidence.push(Json::number(i));
    return obj({{"status",str("candidate_partial_requirement")},{"fact",fact},
      {"predicate_indices",evidence},{"scope_indices",scope_evidence},
      {"calendar_literal_recovered",Json::boolean(calendar_recovery)}});
  }
};
inline Json project(const Json &graph,const std::string &source,const Json &protected_links) {
  try {return Fragment(graph,source,protected_links).project();}
  catch(const Unsupported &e) {return obj({{"status",str("held")},{"diagnostic",str(e.what())}});}
}
} // namespace unllm::native::partial_requirements

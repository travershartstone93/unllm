#pragma once

#include <json/json.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace terminal_ecl {
using J = Json::Value;

enum class Kind { projection, bitwise, integer_predicate };
struct Law {
  Kind kind;
  std::string path;
  unsigned table{};
  int magnitude{};
};

inline void check(bool ok, const char *message) {
  if (!ok) throw std::runtime_error(message);
}

inline J array(std::initializer_list<J> values) {
  J result(Json::arrayValue);
  for (const auto &value : values) result.append(value);
  return result;
}

inline std::optional<Law> select(const J &policy, const J &candidate, const J &descriptor) {
  const auto &ecl=policy["ecl"];
  if (ecl.isNull() || candidate["family"]!="ecl") return {};
  check(ecl["schema"]=="unllm.terminal-ecl-expectations/1","Unexpected ECL expectation policy");
  const auto &signature=descriptor["signature"];
  const auto &claim=candidate["source_claim"];
  const auto &limits=signature["input_limits"];
  const auto magnitude=limits["numeric_magnitude"].asInt();
  check(limits["numeric_magnitude"].isInt() && magnitude==4096 && limits["depth"]==14 &&
        limits["tree_nodes"]==512 && limits["tagged_integers"]==false &&
        signature["nonzero_arguments"].isArray() && signature["nonzero_arguments"].empty(),
        "ECL carrier crossed the frozen bounded wire");
  const auto &name=descriptor["operation"];
  if (name=="COMMON-LISP:INTEGERP" && !ecl["integerp"].isNull()) {
    const auto &ref=ecl["integerp"];
    check(descriptor["standard_anchor"]==ref["anchor"] && descriptor["standard_sha256"]==ref["sha256"] &&
          signature["values"]==array({array({"nil","truth"})}) && signature["required"]==1 &&
          signature["arguments"].size()==1 && signature["arguments"][0u].isArray(),
          "ECL integer predicate crosses its signed contract");
    return Law{Kind::integer_predicate,{},0,magnitude};
  }
  check(candidate["source"]["archive"]["sha256"]==ecl["source_archive_sha256"],"ECL source archive is outside the frozen policy");
  if (claim["profile"]=="cons_projection") {
    auto path=claim["operations"].asString();
    const std::string raw_symbol="cl_c"+std::string(path.rbegin(),path.rend())+"r";
    auto operation="COMMON-LISP:"+raw_symbol.substr(3);
    for (auto &ch : operation) if (ch>='a' && ch<='z') ch-='a'-'A';
    check(!path.empty() && path.size()<=4 && path.find_first_not_of("ad")==path.npos &&
              name==operation && claim["canonical_symbol"]==raw_symbol && candidate["declaration"]["symbol"]==raw_symbol &&
              claim["guard"]=="unllm_ecl_pair_depth_"+std::to_string(path.size()) &&
              descriptor["standard_anchor"]==ecl["cons"]["anchor"] && descriptor["standard_sha256"]==ecl["cons"]["sha256"] &&
              claim["arity"]==1 && signature["required"]==1 &&
              signature["arguments"]==array({array({"nil","pair"})}) &&
              signature["values"]==array({array({"nil","pair","integer"})}),
          "Cons path crosses its signed operation, direction or carrier");
    return Law{Kind::projection,std::move(path),0,magnitude};
  }
  if (claim["profile"]=="fixed_integer_boolean") {
    // Bit rows are indexed by 2*left+right, including the sign bit.
    const std::array<std::pair<const char *,unsigned>,6> laws{{
      {"LOGANDC1",2},{"LOGANDC2",4},{"LOGNAND",7},{"LOGNOR",1},{"LOGORC1",11},{"LOGORC2",13}}};
    for (const auto &[symbol, table] : laws) {
      const auto operation="COMMON-LISP:"+std::string(symbol);
      if (name!=operation) continue;
      auto declared="cl_"+std::string(symbol);
      for (auto &ch : declared) if (ch>='A' && ch<='Z') ch+='a'-'A';
      const auto &ref=ecl["bitwise"][operation];
      check(claim["truth_table"].isUInt() && claim["truth_table"].asUInt()==table && claim["canonical_symbol"]==declared &&
                candidate["declaration"]["symbol"]==declared && claim["guard"]=="unllm_ecl_fixnum_pair" &&
                descriptor["standard_anchor"]==ref["anchor"] && descriptor["standard_sha256"]==ref["sha256"] &&
                claim["arity"]==2 && signature["required"]==2 &&
                signature["arguments"]==array({array({"integer"}),array({"integer"})}) &&
                signature["values"]==array({array({"integer"})}),
            "Integer truth table crosses its signed operation or ordered carrier");
      return Law{Kind::bitwise,{},table,magnitude};
    }
  }
  return {};
}

inline J cons(J head,J tail) {
  J value;
  value["pair"]=array({head,tail});
  return value;
}

inline J pair_tree(unsigned depth,int first,int stride) {
  if (!depth) return first;
  return cons(pair_tree(depth-1,first,stride),pair_tree(depth-1,first+stride*(1 << (depth-1)),stride));
}

inline J projection(const J &input,const std::string &path) {
  auto value=input;
  for (const char side : path) {
    if (value.isNull()) break;
    check(value.isObject() && value.size()==1 && value["pair"].isArray() && value["pair"].size()==2,
          "An intermediate value in the cons path is neither NIL nor a pair");
    const J next=value["pair"][side=='a' ? 0u : 1u];
    value=next;
  }
  return value;
}

inline int fixed_bits(unsigned table,int x,int y) {
  std::uint32_t bits=0;
  const auto left=static_cast<std::uint32_t>(x), right=static_cast<std::uint32_t>(y);
  for (unsigned bit=0;bit<16;++bit) {
    const auto index=2*((left>>bit)&1)+((right>>bit)&1);
    bits|=((table>>index)&1)<<bit;
  }
  return bits<32768 ? static_cast<int>(bits) : static_cast<int>(bits)-65536;
}

inline J evaluate(const Law &law,const J &arguments) {
  check(arguments.isArray() && arguments.size()==(law.kind==Kind::bitwise ? 2u : 1u),"ECL reference arity crossed");
  if (law.kind==Kind::projection) return projection(arguments[0u],law.path);
  if (law.kind==Kind::integer_predicate)
    return arguments[0u].isIntegral() ? J(true) : J();
  const auto exact=[](const J &value) {
    return (value.type()==Json::intValue || value.type()==Json::uintValue) && value.isInt();
  };
  check(exact(arguments[0u]) && exact(arguments[1u]),"Expected two exact signed integers");
  const auto x=arguments[0u].asInt(),y=arguments[1u].asInt();
  check(x>=-law.magnitude && x<=law.magnitude && y>=-law.magnitude && y<=law.magnitude,"Signed integer exceeds its bounded law");
  return fixed_bits(law.table,x,y);
}

struct Documents {
  J input, expected, invalid;
};

inline Documents probes(const Law &law) {
  Documents docs;
  docs.input["schema"]="unllm.standard-arguments/1";
  docs.expected["schema"]="unllm.standard-results/1";
  const auto add=[&](const std::string &id,const J &args) {
    J in, out;
    in["id"]=id;
    in["arguments"]=args;
    out["id"]=id;
    out["values"]=array({evaluate(law,args)});
    docs.input["rows"].append(in);
    docs.expected["rows"].append(out);
  };
  J bad;
  if (law.kind==Kind::projection) {
    add("nil",array({J()}));
    add("indexed-asymmetric-tree",array({pair_tree(4,37,29)}));
    add("signed-reverse-labels",array({pair_tree(4,-239,-23)}));
    add("left-nil",array({cons(J(),pair_tree(3,4096,-11))}));
    add("right-nil",array({cons(pair_tree(3,-4096,13),J())}));
    add("unbalanced-dotted-pairs",array({cons(cons(pair_tree(2,90,5),J()),pair_tree(3,125,17))}));
    bad=law.path.size()>1 ? cons(27,31) : J(27);
  } else if (law.kind==Kind::bitwise) {
    const auto limit=law.magnitude;
    const std::array<std::pair<int,int>,16> values{{{0,0},{0,-1},{-1,0},{-1,-1},{21,42},{42,21},
      {-37,22},{22,-37},{-9,-13},{-13,-9},{limit,-limit},{-limit,limit},{limit,limit},{-limit,-limit},
      {-1,limit-1},{limit-1,-1}}};
    unsigned i=0;
    for (const auto &[left,right] : values) add("signed-"+std::to_string(i++),array({left,right}));
    bad=limit+1;
  } else {
    add("nil",array({J()}));
    add("integer",array({-4096}));
    add("ratio",array({[] {J v; v["ratio"]=array({-3,7}); return v;}()}));
    add("fraction",array({1.25}));
    add("dotted-pair",array({cons(-77,103)}));
    add("truth",array({true}));
    add("text",array({"17"}));
    bad=law.magnitude+1;
  }
  docs.invalid=docs.input;
  J invalid;
  invalid["id"]="invalid-trailing";
  invalid["arguments"]=law.kind==Kind::bitwise ? array({0,bad}) : array({bad});
  docs.invalid["rows"].append(invalid);
  return docs;
}
} // namespace terminal_ecl

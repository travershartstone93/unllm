// Translate signed reference trees into logical comparison goals.
#include <json/json.h>
#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

namespace {
using Json::Value;
using Powers = std::array<unsigned,4>;
using Polynomial = std::map<Powers,std::int64_t>;

Value parse(const char *path) {
  std::ifstream input(path);
  Json::CharReaderBuilder builder;
  Json::CharReaderBuilder::strictMode(&builder.settings_);
  Value result;
  std::string diagnostic;
  if (!Json::parseFromStream(builder,input,&result,&diagnostic) || !result.isObject())
    throw std::runtime_error(std::string("Invalid source JSON: ")+path);
  return result;
}

void add(Polynomial &result, const Powers &power, std::int64_t coefficient) {
  if (std::accumulate(power.begin(),power.end(),0u)>6)
    throw std::domain_error("polynomial_degree_outside_consumer");
  const auto sum = result[power] += coefficient;
  if (sum>4096 || sum< -4096 || result.size()>12)
    throw std::domain_error("polynomial_size_outside_consumer");
  if (!sum) result.erase(power);
}

Polynomial multiply(const Polynomial &a, const Polynomial &b) {
  Polynomial result;
  for (const auto &[p,x] : a)
    for (const auto &[q,y] : b) {
      auto power = p;
      for (unsigned i=0;i<power.size();++i) power[i]+=q[i];
      add(result,power,x*y);
    }
  return result;
}

Polynomial normalize(const Value &ast,unsigned arity,unsigned depth=0) {
  if (!ast.isObject() || depth>16) throw std::domain_error("reference_tree_outside_consumer");
  if (ast.size()==1 && ast["argument"].isUInt() && ast["argument"].asUInt()<arity) {
    Powers power{};
    power[ast["argument"].asUInt()]=1;
    return {{power,1}};
  }
  const auto &constant=ast["constant"];
  if (ast.size()==1 && constant.isArray() && constant.size()==2 && constant[0].isInt() && constant[1]==1) {
    Polynomial result;
    add(result,{},constant[0].asInt());
    return result;
  }
  const auto operation=ast["op"].asString();
  const auto &arguments=ast["args"];
  if (!arguments.isArray() || arguments.empty() || arguments.size()>2)
    throw std::domain_error("source_tree_has_no_integral_polynomial_form");
  if (operation=="trunc") throw std::domain_error("requires_ordered_truncating_quotient");
  if (operation=="/") throw std::domain_error("exact_rational_division_outside_polynomial_wire");
  auto left=normalize(arguments[0],arity,depth+1);
  if (operation=="neg" && arguments.size()==1) {
    for (auto &[power,value] : left) value=-value;
    return left;
  }
  if (arguments.size()!=2) throw std::domain_error("unsupported_formula_arity");
  if (operation=="^") {
    const auto &power=arguments[1]["constant"];
    if (!power.isArray() || power.size()!=2 || !power[0].isUInt() || power[0].asUInt()>6 || power[1]!=1)
      throw std::domain_error("variable_or_nonintegral_exponent");
    Polynomial result{{{},1}};
    for (unsigned i=0;i<power[0].asUInt();++i) result=multiply(result,left);
    return result;
  }
  const auto right=normalize(arguments[1],arity,depth+1);
  if (operation=="*") return multiply(left,right);
  if (operation!="+" && operation!="-") throw std::domain_error("unknown_arithmetic_law");
  for (const auto &[power,coefficient] : right) add(left,power,operation=="+"?coefficient:-coefficient);
  return left;
}

Value goal(const Value &member) {
  const auto &model=member["model"];
  const auto arity=model["arity"].asUInt();
  if (arity<1 || arity>4 || model["argument_wire"]!="ordered finite positive dimensionless integers" ||
      model["expected_wire"]!="reduced signed rational pair")
    throw std::domain_error("incompatible_scalar_transport");
  const auto polynomial=normalize(model["reference"],arity);
  if (polynomial.empty()) throw std::domain_error("constant_only_no_catalog_call");
  Value operands(Json::arrayValue), terms(Json::arrayValue);
  const auto &documented=member["documented_roles"];
  for (unsigned i=0;i<arity;++i) {
    if (i>=documented.size() || documented[i]["index"].asString()!=std::to_string(i+1))
      throw std::domain_error("incomplete_ordered_role_evidence");
    Value range;
    range["role"]="argument_"+std::to_string(i+1);
    range["minimum"]=1;
    range["maximum"]=12;
    operands.append(range);
  }
  for (const auto &[power,coefficient] : polynomial) {
    Value term;
    term["coefficient"]=Json::Int64(coefficient);
    term["powers"]=Value(Json::arrayValue);
    for (unsigned i=0;i<arity;++i) term["powers"].append(power[i]);
    terms.append(term);
  }
  Value result;
  result["version"]="unllm.standard-integer-polynomial-goal/1";
  result["operands"]=operands;
  result["terms"]=terms;
  result["result"]="signed_integer";
  result["publication"]="atomic_ordered_rows";
  return result;
}
} // namespace

int main(int argc,char **argv) try {
  if (argc!=4) throw std::runtime_error("Usage: calculator-parent-goals COMPARISON SOURCE_MANIFEST PREFLIGHT");
  const auto comparison=parse(argv[1]), manifest=parse(argv[2]), preflight=parse(argv[3]);
  std::map<std::string,Value> members;
  for (const auto &row : manifest["rows"])
    if (row.isMember("candidate_id") && !members.emplace(row["candidate_id"].asString(),row).second)
      throw std::runtime_error("Duplicate signed member");
  std::set<std::string> jobs;
  Value results(Json::arrayValue);
  for (const auto &row : comparison["rows"]) {
    const auto id=row["job"].asString(), source=row["source_id"].asString();
    const auto member=members.at(source), job=preflight["jobs"][id];
    if (!jobs.insert(id).second || id!="family-bulk-"+source.substr(0,24) || job.isNull() ||
        job["operation"]!=row["operation"] || member["name"]!=row["name"] ||
        member["kind"]!=row["classification"] || job["standard_program"]["standard_anchor"]!=row["source_id"] ||
        job["profile"]["wire"]!="calculator-exact-json/1" ||
        member["model"]["cases"].size()!=row["case_count"].asUInt())
      throw std::runtime_error("Crossed or incomplete calculator source evidence: "+id);
    Value result=row;
    result["descriptor"]=member["descriptor"];
    result["documented_roles"]=member["documented_roles"];
    result["model"]=member["model"];
    result["source_case_group_sha256"]=member["case_group_sha256"];
    if (member["kind"]=="formula") {
      try {
        result["parent_logical_goal"]=goal(member);
        result["transport"]="integral_polynomial";
      } catch (const std::domain_error &error) {
        result["transport"]=error.what();
      }
    } else {
      const auto primitive=member["model"]["primitive"].asString();
      result["transport"]=(primitive=="rows" || primitive=="columns") ? "rectangular_extent" :
                          "requires_native_domain_comparison";
    }
    results.append(result);
  }
  if (jobs.size()!=members.size() || jobs.size()!=preflight["jobs"].size())
    throw std::runtime_error("Calculator source membership is incomplete");
  std::cout << results << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

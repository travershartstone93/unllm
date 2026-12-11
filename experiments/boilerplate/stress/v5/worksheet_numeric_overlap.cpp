// Independent worksheet/native comparison. No prospective opcode is executed.
#include <json/json.h>
#include <mpfr.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using J = Json::Value;
namespace fs = std::filesystem;

void require(bool condition,const std::string &message) {
  if (!condition) throw std::runtime_error(message);
}
J parse(std::string_view text) {
  Json::CharReaderBuilder builder;
  Json::CharReaderBuilder::strictMode(&builder.settings_);
  builder["rejectDupKeys"]=true;
  auto reader=std::unique_ptr<Json::CharReader>(builder.newCharReader());
  J result;
  std::string why;
  require(reader->parse(text.data(),text.data()+text.size(),&result,&why),"Invalid JSON: "+why);
  return result;
}
J load(const fs::path &path) {
  require(fs::is_regular_file(path) && fs::file_size(path) <= 32*1024*1024, "Missing or oversized comparison file");
  std::ifstream stream(path,std::ios::binary);
  require(bool(stream),"Cannot read "+path.string());
  const std::string text{std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
  return parse(text);
}
void save(const fs::path &path,const J &value) {
  Json::StreamWriterBuilder writer;
  writer["indentation"]="";
  std::ofstream file(path,std::ios::binary);
  file << Json::writeString(writer,value) << '\n';
  require(bool(file),"Cannot write "+path.string());
}
J array(std::initializer_list<J> values) {
  J out(Json::arrayValue);
  for (const auto &value : values) out.append(value);
  return out;
}
std::string bits(double value) {
  const auto raw=std::bit_cast<std::uint64_t>(value);
  char text[16];
  const auto end=std::to_chars(text,text+16,raw,16).ptr;
  return std::string(16-(end-text),'0')+std::string(text,end);
}
double unbits(const J &value) {
  require(value.isString(),"Native result did not use a binary64 string");
  const auto text=value.asString();
  require(text.size()==16 && text.find_first_not_of("0123456789abcdef")==text.npos,"Invalid binary64 result");
  std::uint64_t raw{};
  const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),raw,16);
  require(error==std::errc{} && end==text.data()+text.size(),"Invalid binary64 result");
  const auto result=std::bit_cast<double>(raw);
  require(result==0. || std::isnormal(result),"Native result escaped the finite wire");
  return result;
}
bool close(double value,double expected,double tolerance) {
  return value==expected || std::abs(value-expected)<=tolerance*std::max(std::abs(value),std::abs(expected));
}
struct Number {
  mpfr_t data;
  Number() { mpfr_init2(data,192); }
  ~Number() { mpfr_clear(data); }
  Number(const Number &)=delete;
  Number &operator=(const Number &)=delete;
};

double model(const std::string &operation,const J &args) {
  using Unary=int (*)(mpfr_ptr,mpfr_srcptr,mpfr_rnd_t);
  static const std::map<std::string,Unary> unary{
    {"acos",mpfr_acos},{"acosh",mpfr_acosh},{"asin",mpfr_asin},{"asinh",mpfr_asinh},
    {"atan",mpfr_atan},{"atanh",mpfr_atanh},{"cos",mpfr_cos},{"cosh",mpfr_cosh},
    {"erf",mpfr_erf},{"erfc",mpfr_erfc},{"exp",mpfr_exp},{"tgamma",mpfr_gamma}
  };
  Number out,left,right;
  require(args.isArray() && args.size()>=1 && args.size()<=2, "Unknown modeled argument count");
  for (const auto &value : args)
    require(value.isNumeric() && (value.asDouble()==0. || std::isnormal(value.asDouble())), "Operand outside finite binary64");
  mpfr_set_d(left.data,args[0u].asDouble(),MPFR_RNDN);
  if (args.size()==2) mpfr_set_d(right.data,args[1u].asDouble(),MPFR_RNDN);
  if (const auto found=unary.find(operation); found!=unary.end() && args.size()==1) {
    found->second(out.data,left.data,MPFR_RNDN);
  } else if (operation=="atan2" && args.size()==2) {
    mpfr_atan2(out.data,left.data,right.data,MPFR_RNDN);
  } else if (operation=="pow" && args.size()==2) {
    mpfr_pow(out.data,left.data,right.data,MPFR_RNDN);
  } else if (operation=="floor" && args.size()==1) {
    mpfr_floor(out.data,left.data);
  } else if (operation=="floor_multiple" && args.size()==2 && !mpfr_zero_p(right.data)) {
    mpfr_abs(right.data,right.data,MPFR_RNDN);
    mpfr_div(out.data,left.data,right.data,MPFR_RNDN);
    mpfr_floor(out.data,out.data);
    mpfr_mul(out.data,out.data,right.data,MPFR_RNDN);
  } else throw std::runtime_error("Unknown independent math law or arity");
  const auto result=mpfr_get_d(out.data,MPFR_RNDN);
  require(result==0. || std::isnormal(result),"Reference result outside finite binary64");
  return result;
}

J plan_member(const J &candidate,const J &parent,const J &rule,double tolerance,const fs::path &directory) {
  const auto &boxed=candidate["boxed"], &reference=candidate["declaration"]["independent_reference"];
  const auto &standard=reference["standard"], &native=parent["scope"]["declaration"], &qualified=parent["binding"];
  const auto symbol=native["symbol"].asString();
  const auto arity=native["args"].size();
  require(boxed["signature"]["result"]=="number" &&
              std::all_of(boxed["signature"]["parameters"].begin(),boxed["signature"]["parameters"].end(),
                          [](const auto &type){return type=="number";}) &&
              native["result"]=="double" &&
              std::all_of(native["args"].begin(),native["args"].end(),[](const auto &type){return type=="double";}),
          "Typed number projection differs from the signatures");
  require(rule["standard_anchor"]==standard["section"] && standard["section"]==boxed["standard_anchor"] &&
              standard["sha256"]==boxed["standard_sha256"] && standard["operation"]==boxed["operation"] &&
              native["selected_manual"]==parent["scope"]["manual"] &&
              rule["native_symbol"]==native["symbol"] &&
              candidate["parent_sighting"]["contract_sha256"]==qualified["contract_sha256"] &&
              candidate["parent_sighting"]["native_symbol"]==native["symbol"] &&
              candidate["parent_sighting"]["matching_required_numeric_arity"].asUInt()==arity &&
              rule["native_roles"].size()==arity && rule["role_projection"].size()==arity,
          "Signed domain, argument order or qualified counterpart crosses the frozen role rule");
  require(reference["callback"]==candidate["declaration"]["symbol"] &&
          reference["argument_abi"]==boxed["argument_abi"] &&
          reference["registered_name"]==boxed["registered_name"],
          "Prospective worksheet source declarations disagree");

  J goal,plan,inputs(Json::arrayValue),rows(Json::arrayValue);
  goal["version"]="unllm.native-math-file/1";
  goal["operation"]=native["symbol"];
  goal["manual_sha256"]=native["selected_manual"]["block_sha256"];
  goal["arguments"]=native["args"];
  goal["result"]=native["result"];
  goal["wire"]="binary64-hex-tuples/1";
  const auto &order=rule["role_projection"];
  auto add=[&](const J &args,const J &reference_case,const std::string &kind) {
    J projected(Json::arrayValue), wire(Json::arrayValue), row;
    for (const auto &slot : order) {
      const auto index=slot.asUInt();
      require(index<args.size(),"Missing ordered operand in the native projection");
      const auto &value=args[index];
      require(value.isNumeric(),"A nonnumeric value cannot enter the shared math domain");
      projected.append(value);
      wire.append(bits(value.asDouble()));
    }
    const auto expected=model(symbol,projected);
    row["kind"]=kind;
    row["common_worksheet_arguments"]=args;
    row["ordered_native_arguments"]=projected;
    row["native_wire"]=wire;
    row["native_reference"]=expected;
    row["native_reference_bits"]=bits(expected);
    if (!reference_case.isNull()) {
      row["source_case_id"]=reference_case["id"];
      row["prospective_reference"]=reference_case["expected"];
      const auto computed=kind=="nonunit_significance_control" ? model("floor_multiple",args) : expected;
      row["independent_worksheet_model"]=computed;
      row["prospective_agrees_with_independent_model"]=close(reference_case["expected"].asDouble(),computed,tolerance);
    }
    inputs.append(wire);
    rows.append(row);
  };
  for (const auto &witness : reference["cases"]) {
    require(witness["expected"].isNumeric(),"Prospective math results must be finite numeric values");
    const auto &args=witness["arguments"];
    if (args.size()==arity) {
      add(args,witness,"witnessed_common");
    } else if (rule["optional_relation"]=="floor_significance" && args.size()==2 && arity==1) {
      add(args,witness,std::abs(args[1u].asDouble())==1.0 ? "witnessed_common" : "nonunit_significance_control");
    } else {
      plan["unprojected_witnesses"].append(witness["id"]);
    }
  }
  for (const auto &args : rule["fresh_parent_only"]) add(args,J{},"fresh_parent_only");
  if (rule["negative_control"]=="swap_order") {
    require(!rows.empty() && rows[0u]["ordered_native_arguments"].size()==2,"Missing asymmetric control");
    const auto &first=rows[0u]["ordered_native_arguments"];
    const auto reversed=array({first[1u],first[0u]});
    const auto reverse=bits(model(symbol,reversed));
    plan["crossed_expected_bits"]=reverse;
    require(reverse!=rows[0u]["native_reference_bits"].asString(),"Swapped operand control is symmetric");
  }
  require(!inputs.empty(),"No projected numeric observations");
  save(directory/"goal.json",goal);
  save(directory/"input.json",inputs);
  auto malformed=inputs;
  auto invalid=inputs[0u];
  invalid[0u]="7ff0000000000000";
  malformed.append(invalid);
  save(directory/"invalid.json",malformed);
  plan["id"]=candidate["id"];
  plan["source_identity"]=boxed;
  plan["signed_declaration"]=candidate["declaration"];
  plan["scope"]=candidate["scope"];
  plan["native_goal"]=goal;
  plan["binding"]=qualified;
  plan["runtime_witness"]=parent["runtime"]["libm.so.6"];
  plan["sightings"]=candidate["sightings"];
  plan["role_rule"]=rule;
  plan["tolerance"]=tolerance;
  plan["observations"]=rows;
  return plan;
}

int prepare(const J &cohort,const J &evidence,const J &policy,const fs::path &output) {
  require(cohort.isArray() && cohort.size()<=256 && fs::create_directory(output),"Expected bounded cohort and fresh output");
  require(policy["schema"]=="unllm.worksheet-numeric-parent-policy/1" && policy["precision_bits"]==192,
          "Unsupported numeric comparison policy");
  const auto tolerance=policy["relative_tolerance"].asDouble();
  require(tolerance>0 && tolerance<=1e-12,"Invalid independent numerical comparison tolerance");
  J ledger(Json::arrayValue);
  for (const auto &candidate : cohort) {
    const auto id=candidate["id"].asString(), operation=candidate["boxed"]["operation"].asString();
    require(id.starts_with("family-bulk-") && id.size()==36 && id.find_first_not_of("abcdef0123456789",12)==id.npos,
            "Invalid sealed member identity");
    const auto directory=output/id;
    require(fs::create_directory(directory),"Repeated frozen member");
    J plan;
    try {
      require(candidate["boxed"]["standard_sha256"]==policy["openformula_sha256"],"Crossed OpenFormula definition");
      require(evidence[id].isObject() && policy["operations"][operation].isObject(),"No qualified native route or role rule");
      plan=plan_member(candidate,evidence[id],policy["operations"][operation],tolerance,directory);
      plan["state"]="ready";
    } catch (const std::exception &error) {
      plan["id"]=id;
      plan["source_identity"]=candidate["boxed"];
      plan["sightings"]=candidate["sightings"];
      plan["state"]="held";
      plan["reason"]=error.what();
    }
    save(directory/"plan.json",plan);
    ledger.append(plan);
  }
  save(output/"plan.json",ledger);
  return 0;
}

int score(J plan,const J &actual,const fs::path &output) {
  auto &rows=plan["observations"];
  require(actual.isArray() && actual.size()==rows.size(),"Actual result count differs from ordered native batch");
  unsigned common=0, agreeing=0, distinctions=0, native_ok=0, bit_equal=0;
  const auto tolerance=plan["tolerance"].asDouble();
  for (Json::ArrayIndex i=0;i<actual.size();++i) {
    auto &row=rows[i];
    const auto value=unbits(actual[i]);
    row["actual"]=value;
    row["actual_bits"]=actual[i];
    row["native_model_agrees"]=close(value,row["native_reference"].asDouble(),tolerance);
    native_ok+=row["native_model_agrees"].asBool();
    bit_equal+=actual[i]==row["native_reference_bits"];
    if (!row.isMember("prospective_reference")) continue;
    row["prospective_agrees"]=close(value,row["prospective_reference"].asDouble(),tolerance);
    row["prospective_bits_equal"]=actual[i].asString()==bits(row["prospective_reference"].asDouble());
    if (row["kind"]=="witnessed_common") {
      ++common;
      agreeing+=row["prospective_agrees"].asBool() && row["prospective_agrees_with_independent_model"].asBool();
    } else if (!row["prospective_agrees"].asBool() && row["prospective_agrees_with_independent_model"].asBool()) {
      ++distinctions;
    }
  }
  plan["native_model_matching_rows"]=native_ok;
  plan["native_model_bit_exact_rows"]=bit_equal;
  plan["common_witness_rows"]=common;
  plan["agreeing_common_rows"]=agreeing;
  plan["counterpart_specific_distinctions"]=distinctions;
  if (plan.isMember("crossed_expected_bits"))
    plan["crossed_order_rejected"]=actual[0u]!=plan["crossed_expected_bits"];
  plan["state"]=native_ok!=rows.size() ? "native_reference_disagreement" :
      agreeing>0 && agreeing==common ? "finite_overlap" :
      common>0 ? "common_domain_disagreement" : distinctions>0 ? "different_optional_behavior" : "no_common_witness";
  save(output,plan);
  return native_ok==rows.size() ? 0 : 1;
}
} // namespace

int main(int argc,char **argv) try {
  if (argc==6 && std::string_view(argv[1])=="prepare")
    return prepare(load(argv[2]),load(argv[3]),load(argv[4]),argv[5]);
  if (argc==5 && std::string_view(argv[1])=="score")
    return score(load(argv[2]),load(argv[3]),argv[4]);
  throw std::runtime_error("Usage: worksheet-numeric-overlap prepare COHORT EVIDENCE POLICY NEW_PLAN | score PLAN ACTUAL REPORT");
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}

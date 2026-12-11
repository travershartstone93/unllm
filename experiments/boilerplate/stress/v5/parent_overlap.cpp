// Frozen neutral inputs for cross-catalog file-program comparisons.
// The producer's candidate runtime is never loaded by this tool.
#include <QCryptographicHash>
#include <json/json.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
namespace fs = std::filesystem;
using J = Json::Value;
using namespace std::chrono;

void require(bool ok,const std::string &reason) {
  if (!ok) throw std::runtime_error(reason);
}

J array(std::initializer_list<J> values) {
  J result(Json::arrayValue);
  for (const auto &value : values) result.append(value);
  return result;
}

J tag(const std::string &name,const J &value) {
  J result(Json::objectValue);
  result[name] = value;
  return result;
}

std::string bytes(const fs::path &path,std::uintmax_t limit = 64 * 1024 * 1024) {
  require(fs::is_regular_file(path) && fs::file_size(path) <= limit, "Unavailable file " + path.string());
  std::ifstream input(path,std::ios::binary);
  require(bool(input),"Unable to read " + path.string());
  return {std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
}

std::string hash(std::string_view data) {
  return QCryptographicHash::hash(QByteArrayView(data.data(),data.size()),QCryptographicHash::Sha256)
      .toHex().toStdString();
}

bool digest(std::string_view value) {
  return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos;
}

J parse(std::string_view contents) {
  Json::CharReaderBuilder configuration;
  Json::CharReaderBuilder::strictMode(&configuration.settings_);
  configuration["rejectDupKeys"] = true;
  configuration["failIfExtra"] = true;
  std::unique_ptr<Json::CharReader> reader(configuration.newCharReader());
  J value;
  std::string diagnostic;
  require(reader->parse(contents.data(),contents.data()+contents.size(),&value,&diagnostic),"Invalid JSON " + diagnostic);
  return value;
}

J read(const fs::path &path) { return parse(bytes(path)); }

J pinned(const J &ref,bool catalog = false) {
  const fs::path root = ref["path"].asString();
  const auto path = catalog ? root / "manifest.json" : root;
  const auto expected = ref["sha256"].asString();
  require(root.is_absolute() && digest(expected),"Expected an absolute pinned reference");
  const auto contents = bytes(path);
  require(hash(contents) == expected,"Reference pin differs for " + path.string());
  return parse(contents);
}

void write(const fs::path &path,const J &value) {
  Json::StreamWriterBuilder configuration;
  configuration["indentation"] = "";
  std::ofstream output(path,std::ios::binary);
  output << Json::writeString(configuration,value) << '\n';
  require(bool(output),"Unable to write " + path.string());
}

void component(const fs::path &relative) {
  require(!relative.empty() && relative.is_relative() && relative.lexically_normal() == relative &&
            *relative.begin() != "..","Invalid retained member path");
}

struct Catalog {
  J reference;
  J manifest;
  std::map<std::string,J> exact;
  J boxed;
  J standard;
  explicit Catalog(const J &ref) : reference(ref),manifest(pinned(ref,true)) {
    const auto inventory = file("qualified-bindings.json");
    for (const auto &row : inventory["records"]) {
      const auto logical = row["binding"]["logical_id"].asString();
      require(digest(logical) && exact.emplace(logical,row).second,"Repeated qualified identity");
    }
    boxed = file("boxed-formulas.json")["bindings"];
    standard = file("standard-programs.json")["bindings"];
  }
  J file(const fs::path &relative) const {
    component(relative);
    J ref;
    ref["path"] = (fs::path(reference["path"].asString())/relative).string();
    ref["sha256"] = manifest["files"][relative.generic_string()];
    return pinned(ref);
  }
  J descriptor(const std::string &wire,const std::string &operation) const {
    J found;
    for (const auto &descriptor : wire == "boxed" ? boxed : standard) {
      if (descriptor["operation"] != operation) continue;
      require(found.isNull(),"Ambiguous parent projected signature for " + operation);
      found = descriptor;
    }
    require(!found.isNull(),"No parent projection for " + operation);
    return found;
  }
  J proof(const J &entry,const std::string &name) const {
    const fs::path path = entry["manifest"].asString();
    const auto detached = file(path);
    require(manifest["files"][path.generic_string()] == entry["manifest_sha256"],"Crossed detached parent manifest");
    const auto file_path = path.parent_path()/name;
    require(manifest["files"][file_path.generic_string()] == detached["files"][name],"Crossed parent proof member");
    return file(file_path);
  }
};

J goal(const J &descriptor,const std::string &wire) {
  J result;
  result["version"] = wire == "boxed" ? "unllm.boxed-formula-goal/1" : "unllm.standard-program-goal/1";
  for (const auto *name : {"operation","signature","standard_sha256"}) result[name] = descriptor[name];
  return result;
}

J envelope(const std::string &schema) {
  J file;
  file["schema"] = schema;
  file["rows"] = J(Json::arrayValue);
  return file;
}

J row(const std::string &id,const char *key,const J &value) {
  J result;
  result["id"] = id;
  result[key] = value;
  return result;
}

bool eq(const J &a,const J &b) {
  if (a.isNumeric() && b.isNumeric()) return a.asDouble() == b.asDouble();
  if (a.type()!=b.type() || a.size()!=b.size()) return false;
  if (a.isArray()) {
    for (Json::ArrayIndex i=0;i<a.size();++i) if (!eq(a[i],b[i])) return false;
    return true;
  }
  if (a.isObject()) {
    for (const auto &key:a.getMemberNames()) if (!b.isMember(key) || !eq(a[key],b[key])) return false;
    return true;
  }
  return a==b;
}

bool prior_arguments(const J &cases,const J &arguments) {
  for (const auto &test:cases) {
    if (!test["bytes"].isString() || test["refuse"].asBool()) continue;
    const auto doc=parse(test["bytes"].asString());
    for (const auto &row:doc["rows"])
      if (eq(row["arguments"],arguments)) return true;
  }
  return false;
}

std::string date_text(sys_days date) {
  const year_month_day civil(date);
  std::ostringstream text;
  text << std::setfill('0') << std::setw(4) << int(civil.year()) << '-' << std::setw(2) << unsigned(civil.month())
       << '-' << std::setw(2) << unsigned(civil.day());
  return text.str();
}

int iso_week(sys_days date) {
  const auto thursday = date + days(4 - int(weekday(date).iso_encoding()));
  const auto jan4 = sys_days(year_month_day(thursday).year()/January/4);
  const auto first_monday = jan4 - days(weekday(jan4).iso_encoding() - 1);
  return int((date-first_monday).count()/7) + 1;
}

int coordinate(const std::string &law,sys_days date) {
  const year_month_day civil(date);
  if (law=="year") return int(civil.year());
  if (law=="month") return unsigned(civil.month());
  if (law=="month_day") return unsigned(civil.day());
  if (law=="iso_week") return iso_week(date);
  if (law=="sunday_week") {
    const auto jan1 = sys_days(civil.year()/January/1);
    return 1 + int(((date-jan1).count()+weekday(jan1).c_encoding())/7);
  }
  throw std::runtime_error("Unsupported reviewed civil coordinate " + law);
}

double moment(const std::string &law,const std::vector<double> &x,const std::vector<double> &y) {
  // Pairwise differences compute centered products without using a provider
  // mean, and retain exact cancellation for these bounded binary64 inputs.
  require(x.size()>=2 && y.size()==x.size(),"Unaligned moment inputs");
  long double sx=0,sy=0,sxy=0;
  for (size_t i=0;i<x.size();++i)
    for (size_t j=i+1;j<x.size();++j) {
      const long double dx=x[i]-x[j], dy=y[i]-y[j];
      sx+=dx*dx; sy+=dy*dy; sxy+=dx*dy;
    }
  const auto n=static_cast<long double>(x.size());
  if (law=="pearson") {
    require(sx>0 && sy>0,"Degenerate correlation is outside the common domain");
    return static_cast<double>(sxy/std::sqrt(sx*sy));
  }
  if (law=="sample_covariance") return static_cast<double>(sxy/(n*(n-1)));
  if (law=="population_covariance") return static_cast<double>(sxy/(n*n));
  if (law=="sample_variance") return static_cast<double>(sx/(n*(n-1)));
  if (law=="population_variance") return static_cast<double>(sx/(n*n));
  if (law=="sample_sd") return static_cast<double>(std::sqrt(sx/(n*(n-1))));
  if (law=="population_sd") return static_cast<double>(std::sqrt(sx/(n*n)));
  throw std::runtime_error("Unsupported reviewed moment " + law);
}

struct Vector {
  J candidate_args;
  J parent_args;
  J candidate_value;
  J parent_value;
};

std::vector<Vector> dates(const J &rule) {
  const auto base=sys_days(year(1899)/December/30);
  std::vector<Vector> result;
  for (const auto day : {year(2000)/January/1, year(2004)/February/29,year(2006)/January/1,
                         year(2016)/January/3,year(2019)/December/30,year(2020)/January/5,
                         year(2020)/January/6,year(2020)/July/5,year(2021)/January/1,
                         year(2021)/January/4,year(2024)/February/29,year(2027)/December/31,
                         year(2032)/February/29,year(2088)/October/30,year(2099)/December/31}) {
    const auto date=sys_days(day);
    const auto serial=(date-base).count();
    require(day.ok() && serial>=36526 && serial<=73050,"Serial outside reviewed modern dates");
    result.push_back({array({tag("date",date_text(date))}),array({static_cast<int>(serial)}),
      coordinate(rule["candidate_law"].asString(),date),coordinate(rule["parent_law"].asString(),date)});
  }
  return result;
}

std::vector<Vector> moments(const J &rule) {
  const bool binary=rule["columns"].asUInt()==2, boxed=rule["wire"]=="boxed";
  const std::vector<std::vector<double>> xs{{-40,13},{-11,19,43},{8,-27,16,23},{22,-31,9,17},
    {-128,128,11,15},{-23,-11,7,-11,35},{-15,2,19,36,53,70,87,104,121,52,35,18,1,-16,-33,-50}};
  const std::vector<std::vector<double>> ys{{7,11},{30,-17,19},{40,5,7,31},{-12,29,-3,2},
    {44,-13,2,45},{3,7,12,15,-23},{17,-1,18,33,39,4,-7,3,112,73,14,56,62,15,98,45}};
  std::vector<Vector> result;
  for (size_t i=0;i<xs.size();++i) {
    const auto &x=xs[i],&y=binary ? ys[i] : x;
    const auto column=[](const auto &columns) {
      J result(Json::arrayValue);
      for (double n:columns) {
        require(std::isfinite(n) && std::abs(n)<=128,"Moment input outside signed magnitude");
        result.append(n);
      }
      return result;
    };
    require(x.size()==y.size() && x.size()<=16,"Moment input outside signed series bound");
    const auto X=column(x),Y=column(y);
    const auto standard_args=binary ? array({tag("series",X),tag("series",Y)}) : array({tag("series",X)});
    const auto ordinary_args=boxed ? array({array({X}),array({Y})}) : standard_args;
    result.push_back({standard_args,ordinary_args,moment(rule["candidate_law"].asString(),x,y),
       moment(rule["parent_law"].asString(),x,y)});
  }
  return result;
}

void check_profile(const J &rule,const J &candidate,const J &parent) {
  const auto &signature=candidate["standard_program"]["signature"];
  const bool date=rule["shape"]=="civil";
  const unsigned count=date ? 1 : rule["columns"].asUInt();
  const auto kind=date ? "scalar" : "aggregate";
  require(signature["kind"]==kind && signature["arguments"].size()==count &&
          signature["result"]["type"]==(date ? "BIGINT" : "DOUBLE") &&
          signature["result"]["role"]=="result","Ordered candidate signature outside comparison scope");
  std::set<std::string> roles;
  for (const auto &slot:signature["arguments"]) {
    require(slot["type"]==(date ? "DATE" : "DOUBLE") && !slot["role"].asString().empty() &&
        roles.insert(slot["role"].asString()).second,"Unsupported exact operand role or type");
  }
  if (!date) {
    const auto &domain=signature["domain"];
    require(domain["maximum_scalar_absolute_numeric"].asInt()>=128 && domain["maximum_series_length"].asInt()>=16 &&
            domain["row_alignment"].asString().find("equal-length")!=std::string::npos,"Unsupported signed series domain");
  }
  const auto &prior=parent["signature"];
  if (rule["wire"]=="boxed") {
    const auto params=date && rule["parent_law"]=="sunday_week" ? array({"number","number"})
                : date ? array({"number"}) : array({"scalar_range","scalar_range"});
    require(prior["parameters"]==params && prior["required"].isUInt() && prior["required"].asUInt()==count && prior["result"]=="number",
            "Parent boxed projection has crossed its ordered signature");
  } else {
    require(!date && prior["kind"]=="aggregate" && prior["arguments"].size()==1 &&
        prior["arguments"][0]["type"]=="DOUBLE" && prior["result"]["type"]=="DOUBLE",
        "Parent series signature differs");
  }
}

J pair_plan(const Catalog &catalog,const J &candidate,const J &rule,const fs::path &output) {
  const auto wire=rule["wire"].asString(), operation=rule["operation"].asString();
  const auto descriptor=catalog.descriptor(wire,operation);
  check_profile(rule,candidate,descriptor);
  const auto entry=catalog.exact.at(descriptor["logical_id"].asString());
  for (const auto *field:{"logical_id","binding_sha256","contract_sha256"})
    require(descriptor[field]==entry["binding"][field],"Crossed qualified descriptor/contract");
  const auto retained=catalog.proof(entry,"standalone.json");
  const auto scope=catalog.proof(entry,"scope.json");
  const auto &selected=scope["candidate"][wire=="boxed" ? "boxed" : "standard_program"];
  for (const auto *field:{"operation","signature","standard_sha256","standard_anchor"})
    require(descriptor[field]==selected[field],"Crossed typed parent scope");
  const auto vectors=rule["shape"]=="civil" ? dates(rule) : moments(rule);
  auto input=envelope(wire=="boxed" ? "unllm.boxed-formula-input/1" : "unllm.standard-arguments/1");
  auto common=envelope("unllm.standard-arguments/1");
  auto expected=envelope(wire=="boxed" ? "unllm.boxed-formula-output/1" : "unllm.standard-results/1");
  auto candidate_output=envelope("unllm.standard-results/1");
  unsigned old_candidate=0,old_parent=0;
  for (const auto &vector:vectors) {
    const bool seen_candidate=prior_arguments(candidate["cases"],vector.candidate_args);
    const bool seen_parent=prior_arguments(retained["cases"],vector.parent_args);
    old_candidate+=seen_candidate; old_parent+=seen_parent;
    if (seen_candidate || seen_parent) continue;
    const auto id="row-" + std::to_string(97-3*input["rows"].size());
    input["rows"].append(row(id,"arguments",vector.parent_args));
    common["rows"].append(row(id,"arguments",vector.candidate_args));
    if (wire=="boxed") expected["rows"].append(row(id,"value",vector.parent_value));
    else expected["rows"].append(row(id,"values",array({vector.parent_value})));
    candidate_output["rows"].append(row(id,"values",array({vector.candidate_value})));
  }
  require(input["rows"].size()>=3,"Insufficient fresh common arguments after both overlap exclusions");
  fs::create_directory(output);
  write(output/"goal.json",goal(descriptor,wire));
  write(output/"input.json",input);
  write(output/"common-sql-input.json",common);
  write(output/"expected-parent.json",expected);
  write(output/"expected-sql-law.json",candidate_output);
  // Keep an otherwise good batch, with a malformed final row. The ordinary
  // provider must leave the old destination in place.
  input["rows"].append(row("invalid-tail","arguments",J()));
  write(output/"invalid.json",input);
  J plan;
  plan["binding"]=entry["binding"];
  plan["descriptor"]=descriptor;
  plan["proof"]=entry["manifest_sha256"];
  plan["rule"]=rule;
  plan["source_declaration"]=candidate["declaration"];
  plan["comparison_catalog"]=catalog.reference;
  plan["fresh_common_rows"]=common["rows"].size();
  plan["previous_sql_vectors_excluded"]=old_candidate;
  plan["previous_parent_vectors_excluded"]=old_parent;
  plan["state"]="ready";
  return plan;
}

int prepare(const J &policy,const fs::path &out) {
  require(policy["schema"]=="unllm.ordinary-parent-comparison-policy/1","Unsupported comparison policy");
  const auto producer=pinned(policy["producer"]);
  const auto input=pinned(producer["artifacts"]["cold_receipt"]);
  const auto audit=pinned(producer["artifacts"]["overlap_audit"]);
  const auto lineage=pinned(producer["artifacts"]["compared_typed_lineage"]);
  (void)pinned(policy["prior_novelty"]);
  const auto spreadsheet=pinned(policy["spreadsheet_reference"])["specification"];
  require(hash(bytes(spreadsheet["path"].asString()))==spreadsheet["sha256"].asString(),
          "Crossed spreadsheet standard document");
  require(producer["candidate_attempts"]==0 && input["candidate_attempts"]==0 &&
            input["production_activation"]==false && input["parent"]==policy["parent"],
          "Expected only the authenticated enrollment comparison");
  require(input["jobs"].size()==producer["eligible"].asUInt() &&
          input["jobs"].size()==lineage["ordinary_eligible"].asUInt(),"Crossed roster and lineage counts");
  const Catalog catalog(policy["parent"]);
  require(fs::create_directory(out),"Use a new comparison plan directory");
  J plan;
  plan["parent"]=catalog.reference;
  plan["audit"]=producer["artifacts"]["overlap_audit"];
  plan["lineage"]=producer["artifacts"]["compared_typed_lineage"];
  plan["cohort"]=producer["artifacts"]["cold_receipt"];
  plan["jobs"]=J(Json::arrayValue);
  fs::create_directory(out/"exact");
  fs::create_directory(out/"pairs");
  std::set<std::string> before,controls,possible;
  for (const auto &id:producer["observed_id_sets"]["before"]) before.insert(id.asString());
  for (const auto &id:producer["observed_id_sets"]["controls"]) controls.insert(id.asString());
  for (const auto &id:audit["unproven_alias_jobs"]) possible.insert(id.asString());
  for (const auto &id:input["jobs"].getMemberNames()) {
    require(id.starts_with("family-bulk-") && id.size()==36 &&
            id.substr(12).find_first_not_of("0123456789abcdef")==std::string::npos,"Invalid roster key");
    const auto &candidate=input["jobs"][id];
    const auto view=candidate["standard_program"];
    write(out/"exact"/(id+".json"),goal(view,"standard"));
    J item;
    item["id"]=id;
    item["family"]=candidate["family"];
    item["operation"]=view["operation"];
    item["signature"]=view["signature"];
    item["stage_status"]="preflight_only";
    item["comparison_partition"]=before.contains(id) ? "earlier_68" : controls.contains(id) ? "format_control" :
        possible.contains(id) ? "possible_alias" : "other_marginal";
    item["comparisons"]=J(Json::arrayValue);
    const auto &review=candidate["source_claim"]["origin"]["independent_rule_review"];
    if (!before.contains(id) && !controls.contains(id)) {
      for (const auto &rule:policy["relations"]) {
        if (review["semantic_group"]!=rule["source_group"] || review["policy"]!=rule["source_policy"]) continue;
        const auto name=rule["operation"].asString();
        require(!name.empty() && name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")==name.npos,
            "Invalid parent operation name");
        const auto dir=out/"pairs"/(id+"-"+name);
        auto comparison=pair_plan(catalog,candidate,rule,dir);
        require(rule["wire"]!="boxed" || comparison["descriptor"]["standard_sha256"]==spreadsheet["sha256"],
                "Parent formula uses a different standard");
        comparison["directory"]=(fs::path("pairs")/(id+"-"+name)).generic_string();
        comparison["candidate_id"]=id;
        // Historical arm is independently pinned and can demonstrate retention.
        for (const auto &edge:audit["comparisons"])
          if (edge["sql_job"]==id && edge["binding"]["logical_id"]==comparison["binding"]["logical_id"]) {
            const Catalog previous(edge["catalog"]);
            const auto logical=comparison["binding"]["logical_id"].asString();
            require(previous.exact.at(logical)["binding"]==comparison["binding"],"Crossed historical alternate");
            (void)pinned(edge["standalone"]);
            comparison["historical_alternate"]=edge["catalog"];
            comparison["old_matching_rows"]=edge["matching_rows"];
            comparison["old_contrasting_rows"]=edge["contrasting_rows"];
          }
        write(dir/"plan.json",comparison);
        item["comparisons"].append(comparison["directory"]);
      }
    }
    require(!possible.contains(id) || !item["comparisons"].empty(),"A frozen possible alias was lost");
    plan["jobs"].append(item);
  }
  require(plan["jobs"].size()==input["jobs"].size(),"Incomplete frozen cohort");
  write(out/"plan.json",plan);
  return 0;
}

double value(const J &row,const std::string &wire) {
  const auto &cell=wire=="boxed" ? row["value"] : row["values"][0];
  require(cell.isNumeric() && std::isfinite(cell.asDouble()),"Missing finite numeric output");
  return cell.asDouble();
}

bool near(double a,double b) {
  return std::abs(a-b)<=64*std::numeric_limits<double>::epsilon()*std::max({1.,std::abs(a),std::abs(b)});
}

int score(const fs::path &plan_dir,const fs::path &actual_path,const fs::path &out) {
  const auto plan=read(plan_dir/"plan.json");
  const auto wire=plan["rule"]["wire"].asString();
  const auto expected=read(plan_dir/"expected-parent.json"), sql=read(plan_dir/"expected-sql-law.json"), actual=read(actual_path);
  require(actual["schema"]==expected["schema"] && actual["rows"].size()==expected["rows"].size(),"Output shape differs");
  J report;
  report["rows"]=J(Json::arrayValue);
  unsigned same=0,different=0,mismatch=0;
  for (Json::ArrayIndex i=0;i<expected["rows"].size();++i) {
    const auto &a=actual["rows"][i],&e=expected["rows"][i],&c=sql["rows"][i];
    require(a["id"]==e["id"] && a["id"]==c["id"],"Crossed or reordered output row");
    const double got=value(a,wire), want=value(e,wire), candidate=value(c,"standard");
    const bool checked=near(got,want);
    mismatch+=!checked; same+=checked && near(got,candidate); different+=checked && !near(got,candidate);
    J result;
    result["id"]=a["id"];
    result["parent_observed"]=got;
    result["parent_model"]=want;
    result["candidate_model"]=candidate;
    result["parent_checked"]=checked;
    report["rows"].append(result);
  }
  report["reference_failures"]=mismatch;
  report["observed_overlap_rows"]=same;
  report["counterexample_rows"]=different;
  report["diagnostic"]=mismatch ? "parent_reference_disagreement" : different ? "genuine_counterexample" : "observed_overlap";
  report["program_output_sha256"]=hash(bytes(actual_path));
  write(out,report);
  return mismatch ? 1 : 0;
}

J literal_expected(const J &input) {
  auto output=envelope("unllm.standard-results/1");
  for (const auto &item:input["rows"]) {
    const auto &args=item["arguments"];
    const auto &field=args[0]["vector"];
    require(args.size()==3 && field.size()==2 && field[0]=="miller_field" && field[1].isString() &&
            args[1].isString() && !args[1].asString().empty() && args[2].isString(),"Unsupported literal control input");
    auto text=field[1].asString();
    const auto needle=args[1].asString();
    const auto where=text.find(needle);
    if (where!=text.npos) text.replace(where,needle.size(),args[2].asString());
    output["rows"].append(row(item["id"].asString(),"values",array({text})));
  }
  return output;
}

int literal_control(const J &policy,const fs::path &out) {
  const auto closure=pinned(policy["miller_stage"]);
  const auto archived=pinned(policy["literal_parent"]);
  const auto consumption=pinned(policy["terminal_consumer"]);
  const auto artifacts=pinned(consumption["verified_artifacts"]);
  const Catalog qualified(closure["catalog"]), current(policy["parent"]);
  const auto former=archived["delivery"]["logical_id"].asString();
  const auto standard=qualified.descriptor("standard","ssub");
  const auto selected=qualified.exact.at(standard["logical_id"].asString());
  const auto formula=current.descriptor("boxed","SUBSTITUTE");
  require(formula["logical_id"]==former && consumption["scores"]["miller"]["stage"]==qualified.reference &&
      consumption["scores"]["miller"]["state"]=="checked","Crossed historical literal control");
  const auto &parent=archived["delivery"];
  const auto runtime=pinned(parent["runtime_link"]);
  require(runtime["logical_id"]==former && runtime["program_sha256"]==parent["program"]["sha256"] &&
    parent["catalog_sha256"]==closure["comparison_parent"]["sha256"],"Archived parent executable crosses its binding");
  const auto scope=qualified.proof(selected,"scope.json")["candidate"];
  const auto approved=scope["source_claim"]["allowed_arguments"];
  J canonical_input, historical_expected, m;
  for (const auto &test:scope["cases"]) {
    if (test["refuse"].asBool()) continue;
    require(canonical_input.isNull(),"Expected one frozen positive file for the finite control");
    canonical_input=parse(test["bytes"].asString());
    historical_expected=test["expected"];
  }
  require(approved.size()>0 && approved.size()==canonical_input["rows"].size(),
          "Control does not cover the entire finite admitted side");
  for (const auto &args:approved) {
    unsigned matches=0;
    for (const auto &r:canonical_input["rows"]) matches+=eq(r["arguments"],args);
    require(matches==1,"Missing or repeated finite admitted tuple");
  }
  for (const auto &artifact:artifacts["artifacts"]) {
    if (artifact["catalog_sha256"]!=qualified.reference["sha256"]) continue;
    const auto decision=pinned(artifact["decision"]);
    if (decision["selected"]["qualified"]["logical_id"]!=selected["binding"]["logical_id"]) continue;
    require(m.isNull() && decision["selected"]["qualified"]==selected["binding"] &&
            decision["selected"]["descriptor"]==standard,"Crossed finite control implementation");
    m=artifact;
  }
  require(!m.isNull(),"No verified installed executable for the finite control");
  require(fs::create_directory(out),"Use a fresh literal-control freeze");
  const auto expected=literal_expected(canonical_input);
  require(eq(expected,historical_expected),"Independent literal law disagrees with the retained finite fixture");
  auto extra=envelope("unllm.standard-arguments/1");
  extra["rows"].append(row("outside-finite","arguments",array({tag("vector",array({"miller_field","ax.trace ax.trace"})),".","!"})));
  require(!prior_arguments(scope["cases"],extra["rows"][0]["arguments"]),"Outside-scope input already in finite control");
  write(out/"finite-input.json",canonical_input);
  write(out/"finite-expected.json",expected);
  write(out/"outside-finite.json",extra);
  write(out/"outside-expected.json",literal_expected(extra));
  J plan;
  plan["qualified_stage"]=qualified.reference;
  plan["historical_parent"]=closure["comparison_parent"];
  plan["identical_parent_binding"]=current.exact.at(former)["binding"];
  plan["parent"]=parent;
  plan["finite"]=m;
  plan["finite_tuple_count"]=approved.size();
  write(out/"control.json",plan);
  return 0;
}
} // namespace

int main(int argc,char **argv) {
  try {
    if (argc==5 && std::string_view(argv[1])=="prepare") {
      J ref;
      ref["path"]=argv[2]; ref["sha256"]=argv[3];
      return prepare(pinned(ref),argv[4]);
    }
    if (argc==5 && std::string_view(argv[1])=="literal-control") {
      J ref;
      ref["path"]=argv[2]; ref["sha256"]=argv[3];
      return literal_control(pinned(ref),argv[4]);
    }
    if (argc==5 && std::string_view(argv[1])=="score") return score(argv[2],argv[3],argv[4]);
    throw std::runtime_error("Usage: parent-overlap prepare POLICY PIN NEW_PLAN | score CASE_DIRECTORY ACTUAL RECEIPT");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
}

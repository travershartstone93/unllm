#pragma once

#include <json/json.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace terminal_boxed {
using Json::Value;
using Json::ArrayIndex;

inline void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

inline std::string model(const Value &evidence, const Value &policy) {
  if (policy.isNull()) return {};
  require(policy["schema"] == "unllm.terminal-boxed-expectations/1", "Unsupported boxed reference policy");
  const auto &standard = evidence["standard"];
  if (standard["sha256"] != policy["openformula_sha256"]) return {};
  const auto operation = standard["operation"].asString();
  const auto &rule = policy["laws"][operation];
  if (!rule.isObject() || rule["standard_anchor"] != standard["section"]) return {};
  return rule["model"].asString();
}

inline std::vector<std::vector<Value>> rectangle(const Value &value, bool worksheet) {
  require(value.isArray() && !value.empty(), "Expected a nonempty range");
  if (!value[0u].isArray()) {
    require(!worksheet && std::none_of(value.begin(),value.end(),[](const auto &cell) {return cell.isArray() || cell.isObject();}),
            "The signed worksheet mode requires an absolute rectangle");
    return {std::vector<Value>(value.begin(),value.end())};
  }
  const auto columns = value[0u].size();
  const auto bound = worksheet ? 16 : 128;
  require(columns && columns <= bound && value.size() <= bound, "Range extent exceeds the modeled domain");
  std::vector<std::vector<Value>> result;
  for (const auto &row : value) {
    require(row.isArray() && row.size() == columns &&
                std::none_of(row.begin(),row.end(),[](const auto &cell) {return cell.isArray() || cell.isObject();}),
            "Ragged or nested rectangle");
    result.emplace_back(row.begin(),row.end());
  }
  return result;
}

inline unsigned column(const std::vector<Value> &headers, const Value &label) {
  if (label.isInt() && label.asInt() >= 1 && label.asUInt() <= headers.size()) return label.asUInt() - 1;
  require(label.isString(), "Unsupported field selector");
  const auto found = std::find(headers.begin(),headers.end(),label);
  require(found != headers.end() && std::count(headers.begin(),headers.end(),label) == 1,
          "Missing or ambiguous exact field label");
  return static_cast<unsigned>(found-headers.begin());
}

inline bool criterion(const Value &cell, const Value &condition) {
  if (condition.isNumeric()) return cell.isNumeric() && cell.asDouble() == condition.asDouble();
  require(condition.isString(), "Unsupported worksheet criterion type");
  const auto text = condition.asString();
  require(!text.empty() && text.find_first_of("*?~") == text.npos, "Empty or wildcard criteria are outside the model");
  if (text.find_first_of("<>=") != 0) {
    require(text.find_first_not_of("0123456789.+-") != text.npos, "Numeric text coercion is outside the model");
    return cell.isString() && cell.asString() == text;
  }
  const auto split = text.find_first_not_of("<>=");
  require(split != text.npos, "Missing worksheet comparison value");
  double number{};
  const auto parsed = std::from_chars(text.data()+split,text.data()+text.size(),number);
  require(parsed.ec == std::errc{} && parsed.ptr == text.data()+text.size() && std::isfinite(number),
          "Only numeric comparison criteria are modeled");
  if (!cell.isNumeric()) return false;
  const auto relation = text.substr(0,split);
  const auto x = cell.asDouble();
  if (relation == "<") return x < number;
  if (relation == "<=") return x <= number;
  if (relation == ">") return x > number;
  if (relation == ">=") return x >= number;
  if (relation == "=") return x == number;
  if (relation == "<>") return x != number;
  throw std::runtime_error("Unsupported worksheet comparison");
}

inline Value reduce(const std::string &law, const std::vector<Value> &observed, unsigned minimum) {
  if (law=="database_get") {
    require(observed.size()==1 && observed.front().isNumeric(), "DGET is modeled only for one numeric match");
    return observed.front();
  }
  if (law=="count_nonempty")
    return Value(static_cast<unsigned>(std::count_if(observed.begin(),observed.end(),[](const auto &value) {
      return !value.isNull() && (!value.isString() || !value.asString().empty());
    })));
  std::vector<double> numbers;
  for (const auto &value : observed)
    if (value.isNumeric()) numbers.push_back(value.asDouble());
  if (law=="count_numeric") return Value(static_cast<unsigned>(numbers.size()));
  require(numbers.size()>=minimum, "The numeric selection is smaller than the signed reference domain");
  const auto sum=std::accumulate(numbers.begin(),numbers.end(),0.);
  if (law=="sum") return sum;
  if (law=="product") return std::accumulate(numbers.begin(),numbers.end(),1.,std::multiplies<>());
  if (law=="maximum") return *std::max_element(numbers.begin(),numbers.end());
  if (law=="minimum") return *std::min_element(numbers.begin(),numbers.end());
  const auto mean=sum/numbers.size();
  if (law=="mean") return mean;
  require(law=="var_pop" || law=="var_sample" || law=="stdev_pop" || law=="stdev_sample",
          "Unknown worksheet reduction");
  double squared = 0;
  for (const auto value : numbers) squared += (value-mean)*(value-mean);
  const auto variance = squared/(numbers.size()-(law.ends_with("sample") ? 1 : 0));
  return law.starts_with("stdev") ? std::sqrt(variance) : variance;
}

inline Value evaluate(const std::string &law, const Value &arguments, const Value &evidence) {
  const auto &modes = evidence["operand_modes"], &roles = evidence["parameter_roles"];
  if (law=="rows" || law=="columns") {
    require(modes.isNull() && arguments.size()==1,"Literal dimension check needs one range");
    const auto a=rectangle(arguments[0u],false);
    return Value(static_cast<unsigned>(law=="rows" ? a.size() : a.front().size()));
  }
  if (law=="squares_difference" || law=="squares_sum" || law=="squared_difference") {
    require(modes.isNull() && arguments.size()==2,"Paired arithmetic needs two literal ranges");
    const auto a=rectangle(arguments[0u],false), b=rectangle(arguments[1u],false);
    require(a.size()==b.size() && a.front().size()==b.front().size(),"Paired ranges have different dimensions");
    double result = 0;
    for (std::size_t i=0;i<a.size();++i)
      for (std::size_t j=0;j<a[i].size();++j) {
        require(a[i][j].isNumeric() && b[i][j].isNumeric(),"Fresh paired cases are numeric");
        const auto x=a[i][j].asDouble(), y=b[i][j].asDouble();
        result += law=="squares_difference" ? x*x-y*y : law=="squares_sum" ? x*x+y*y : (x-y)*(x-y);
      }
    return result;
  }
  require(modes[0u]=="absolute_worksheet_rectangle" && modes[1u]=="scalar",
          "Worksheet law does not match the ordered native operand modes");
  const auto data=rectangle(arguments[0u],true);
  std::vector<Value> matched;
  if (law.starts_with("database:")) {
    require(arguments.size()==3 && modes[2u]=="absolute_worksheet_rectangle" &&
              roles[0u]["kind"]=="database" && roles[1u]["kind"]=="field" && roles[2u]["kind"]=="criteria_table",
            "Database law does not match signed database, field and criteria roles");
    const auto conditions=rectangle(arguments[2u],true);
    require(data.size()>=2 && conditions.size()>=2,"Database and criteria need headers and records");
    const auto field=column(data.front(),arguments[1u]);
    std::vector<unsigned> columns;
    for (const auto &name : conditions.front()) columns.push_back(column(data.front(),name));
    for (std::size_t row=1;row<data.size();++row) {
      bool accepted=false;
      for (std::size_t option=1;option<conditions.size();++option) {
        bool matches=true;
        for (std::size_t col=0;col<columns.size();++col)
          matches &= criterion(data[row][columns[col]],conditions[option][col]);
        accepted |= matches;
      }
      if (accepted) matched.push_back(data[row][field]);
    }
    return reduce(law.substr(9),matched,2);
  }
  require(law.starts_with("criteria:") && roles[0u]["kind"]=="range" && roles[1u]["kind"]=="criterion" &&
              (arguments.size()==2 || (arguments.size()==3 && modes[2u]=="absolute_worksheet_rectangle" &&
                                       roles[2u]["kind"]=="range" && roles[2u]["optional"].asBool())),
          "Criteria law does not match the signed range and criterion roles");
  const auto values = arguments.size()==3 ? rectangle(arguments[2u],true) : data;
  require(data.size()==values.size() && data.front().size()==values.front().size(),
          "Criteria and value ranges must share shape");
  for (std::size_t i=0;i<data.size();++i)
    for (std::size_t j=0;j<data[i].size();++j)
      if (criterion(data[i][j],arguments[1u])) matched.push_back(values[i][j]);
  return reduce(law.substr(9),matched,1);
}

} // namespace terminal_boxed

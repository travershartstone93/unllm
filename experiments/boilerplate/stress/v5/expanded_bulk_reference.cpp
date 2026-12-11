// Independent small-domain models for ordinary standard-program file replays.
// These models never load a candidate runtime or read its expected outputs.
#include <json/json.h>
#include "standard_program_sql.h"
#include "standard_program_transport.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <map>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
using J = Json::Value;
using Rows = std::vector<J>;
namespace fs = std::filesystem;

J array(std::initializer_list<J> values) {
  J result(Json::arrayValue);
  for (const auto &value : values) result.append(value);
  return result;
}

J tag(const std::string &key, const J &value) {
  J result(Json::objectValue);
  result[key] = value;
  return result;
}

std::string encode(const J &value) {
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "";
  return Json::writeString(builder, value);
}

J read(std::istream &input) {
  Json::CharReaderBuilder builder;
  builder["rejectDupKeys"] = true;
  builder["failIfExtra"] = true;
  J value;
  std::string error;
  if (!input || !Json::parseFromStream(builder, input, &value, &error))
    throw std::runtime_error("Invalid reference JSON: " + error);
  return value;
}

J read(const fs::path &path) {
  std::ifstream input(path);
  if (!input) throw std::runtime_error("Unable to read " + path.string());
  return read(input);
}

void write(const fs::path &path, const J &value) {
  std::ofstream output(path, std::ios::binary);
  output << encode(value) << '\n';
  if (!output) throw std::runtime_error("Unable to write " + path.string());
}

Rows single(std::initializer_list<J> values) {
  Rows result;
  for (const auto &value : values) result.push_back(array({value}));
  return result;
}

Rows pairs(const J &a, const J &b, const J &c) {
  return {array({a,b}), array({b,a}), array({b,b}), array({a,c}), array({c,a}), array({c,b})};
}

J i64(long long value) { return J(static_cast<Json::Int64>(value)); }

std::optional<J> compare(const std::string &law, int order, const J &a, const J &b) {
  if (law == "eq") return J(order == 0);
  if (law == "ne") return J(order != 0);
  if (law == "gt") return J(order > 0);
  if (law == "lt") return J(order < 0);
  if (law == "ge") return J(order >= 0);
  if (law == "le") return J(order <= 0);
  if (law == "cmp") return J((order > 0) - (order < 0));
  if (law == "larger") return order >= 0 ? a : b;
  if (law == "smaller") return order <= 0 ? a : b;
  return std::nullopt;
}

struct Model {
  std::string group;
  std::string rule;
  Rows arguments;
  Rows expected;
  template <class Eval> void set(std::string id, Rows inputs, Eval eval) {
    rule = std::move(id);
    arguments = std::move(inputs);
    for (const auto &input : arguments) expected.push_back(eval(input));
  }
};

std::string blob(const J &value) {
  const std::string hex = value["blob"].asString();
  std::string result;
  for (size_t i = 0; i < hex.size(); i += 2)
    result.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
  return result;
}

J blob_tag(const std::string &bytes) {
  const char *alphabet = "0123456789abcdef";
  std::string hex;
  for (unsigned char byte : bytes) {
    hex += alphabet[byte >> 4];
    hex += alphabet[byte & 15];
  }
  return tag("blob", hex);
}

std::string trim(const std::string &s, const std::string &characters, bool left, bool right) {
  const auto start = left ? s.find_first_not_of(characters) : 0;
  if (start == std::string::npos) return {};
  const auto stop = right ? s.find_last_not_of(characters) + 1 : s.size();
  return s.substr(start, stop > start ? stop - start : 0);
}

Model postgres(const std::string &name, const std::vector<std::string> &types,
               const std::string &type) {
  Model m{"postgresql_scalar", {}, {}, {}};
  std::smatch match;
  static const std::regex numeric(
      "^(bool|int[248][248]?|float[48])(eq|ne|gt|lt|ge|le|larger|smaller|pl|mi|mul|div|mod|and|or|um|up|abs|inc|dec)$");
  if (std::regex_match(name, match, numeric) && (types.size() == 1 || types.size() == 2)) {
    const auto law = match[2].str();
    const bool real = types[0].starts_with("float");
    const bool boolean = types[0] == "bool";
    const bool comparison = compare(law, 0, J(0), J(1)).has_value();
    const bool unary = law == "um" || law == "up" || law == "abs" || law == "inc" || law == "dec";
    const auto prefix = match[1].str();
    const bool arguments_match = prefix == "bool" || prefix.starts_with("float")
        ? types[0] == prefix && (unary || (types.size() == 2 && types[1] == prefix))
        : types[0] == prefix.substr(0, 4) &&
          (unary || (types.size() == 2 && types[1] == std::string("int") + prefix.back()));
    if (!arguments_match || types.size() != (unary ? 1u : 2u) ||
        (comparison && (law == "larger" || law == "smaller" ? type != types[0] : type != "bool")) ||
        (!comparison && type != types[0]) || (boolean && !comparison)) return m;
    Rows args;
    if (unary) {
      args = real ? single({-19.25, 0.03125, 13.75, -2.1875, 112.625})
                  : single({-173, 263, -311, 1097, -2913});
    } else if (boolean) {
      args = {array({false,false}),array({false,true}),array({true,false}),array({true,true})};
    } else if (real) {
      args = pairs(-19.25, 0.03125, 13.75);
      if (law == "div") args = {array({-19.25,4.0}),array({3.5,-8.0}),
                                array({29.25,2.0}),array({0.03125,0.125}),array({1.75,1.75})};
    } else {
      args = pairs(-173, 263, -311);
      args.push_back(array({-3101, 17}));
    }
    m.set("signed_numeric_" + law, args, [&](const J &row) -> J {
      const auto number = [&](unsigned i) { return boolean ? double(row[i].asBool()) : row[i].asDouble(); };
      const double a = number(0), b = unary ? 0.0 : number(1);
      if (comparison) return *compare(law, (a > b) - (a < b), row[0], row[1]);
      if (real) {
        const float x = static_cast<float>(a), y = static_cast<float>(b);
        if (law == "pl") return J(double(x + y));
        if (law == "mi") return J(double(x - y));
        if (law == "mul") return J(double(x * y));
        if (law == "div") return J(double(x / y));
        if (law == "um") return J(double(-x));
      } else {
        const auto x = static_cast<long long>(a), y = static_cast<long long>(b);
        if (law == "pl") return i64(x + y);
        if (law == "mi") return i64(x - y);
        if (law == "mul") return i64(x * y);
        if (law == "div") return i64(x / y);
        if (law == "mod") return i64(x % y);
        if (law == "and") return i64(x & y);
        if (law == "or") return i64(x | y);
        if (law == "um") return i64(-x);
        if (law == "up") return i64(x);
        if (law == "abs") return i64(std::abs(x));
        if (law == "inc") return i64(x + 1);
        if (law == "dec") return i64(x - 1);
      }
      throw std::runtime_error("No numeric model for this signature");
    });
  } else if ((name == "ceil" || name == "floor" || name == "sign") &&
             types == std::vector<std::string>{"float8"} && type == "float8") {
    m.set("signed_rounding_" + name, single({-7.875, -19.03125, 11.03125, 23.125, -3.0}), [&](const J &row) {
      const double x = row[0].asDouble();
      return J(name == "ceil" ? std::ceil(x) : name == "floor" ? std::floor(x) : double((x > 0) - (x < 0)));
    });
  } else if (types == std::vector<std::string>{"bytea","bytea"} ||
             types == std::vector<std::string>{"text","text"}) {
    const bool binary = types[0] == "bytea";
    const std::string prefix = binary ? "bytea" : "text_pattern";
    std::string law;
    if (name.starts_with(prefix)) {
      law = name.substr(prefix.size());
      if (law.starts_with('_')) law.erase(0, 1);
    }
    if (name == "textcat") law = "cat";
    if (binary && (name == "btrim" || name == "rtrim")) law = name;
    if (law != "cat" && law != "btrim" && law != "rtrim" && !compare(law, 0, J(), J())) return m;
    const auto args = binary ? pairs(tag("blob","ee6162ee717aee"),tag("blob","ee6162"),tag("blob","ee7a"))
                             : pairs("Az.mirror-17","Az.mirror","az.mirror-17");
    m.set("unsigned_byte_sequence_" + law, args, [&](const J &row) -> J {
      auto a = binary ? blob(row[0]) : row[0].asString();
      auto b = binary ? blob(row[1]) : row[1].asString();
      if (law == "cat") return binary ? blob_tag(a + b) : J(a + b);
      if (law == "btrim" || law == "rtrim") return blob_tag(trim(a,b,law == "btrim",true));
      return *compare(law, a.compare(b), row[0], row[1]);
    });
  } else if (name == "reverse" && types == std::vector<std::string>{"bytea"} && type == "bytea") {
    m.set("byte_sequence_reverse", single({tag("blob","ad00ff"),tag("blob","ffc32c"),tag("blob","dedede21")}),
          [&](const J &row) { auto bytes = blob(row[0]); std::reverse(bytes.begin(),bytes.end()); return blob_tag(bytes); });
  } else if ((name == "get_bit" && types == std::vector<std::string>{"bytea","int8"} && type == "int4") ||
             (name == "set_bit" && types == std::vector<std::string>{"bytea","int8","int4"} && type == "bytea") ||
             (name == "set_byte" && types == std::vector<std::string>{"bytea","int4","int4"} && type == "bytea")) {
    const J first = tag("blob","ad00f2"), second = tag("blob","008051"), third = tag("blob","71eee3");
    Rows args;
    if (name == "get_bit") args = {array({first,0}),array({first,1}),array({second,15}),array({third,21})};
    if (name == "set_bit") args = {array({first,0,0}),array({first,1,1}),array({second,15,0}),array({third,21,1})};
    if (name == "set_byte") args = {array({first,0,0}),array({first,1,172}),array({second,2,255}),array({third,0,11})};
    m.set("byte_sequence_" + name, args, [&](const J &row) -> J {
      auto data = blob(row[0]);
      const unsigned index = row[1].asUInt();
      if (name == "set_byte") data[index] = static_cast<char>(row[2].asInt());
      else {
        const unsigned mask = 1u << (index % 8);
        const unsigned value = static_cast<unsigned char>(data[index / 8]);
        if (name == "get_bit") return J((value & mask) != 0 ? 1 : 0);
        data[index / 8] = static_cast<char>(row[2].asInt() ? value | mask : value & ~mask);
      }
      return blob_tag(data);
    });
  } else if (name == "quote_literal" && types == std::vector<std::string>{"text"} && type == "text") {
    m.set("sql_literal_escaping",single({"Q''z","Q\\Z","two quote's","multi\\'17"}),[](const J &row) {
      const auto value = row[0].asString();
      std::string result = value.find('\\') == value.npos ? "'" : "E'";
      for (char c : value) { if (c == '\\' || c == '\'') result += c; result += c; }
      return J(result + "'");
    });
  } else if (types.size() == 2 && types[0] == types[1] &&
             (types[0] == "time" || types[0] == "timestamp" || types[0] == "timestamptz" || types[0] == "interval")) {
    if (!name.starts_with(types[0] + "_")) return m;
    const auto law = name.substr(types[0].size() + 1);
    if (!compare(law, 0, J(), J()) && !(types[0] == "interval" && (law == "pl" || law == "mi"))) return m;
    const auto &key = types[0];
    if (key == "interval") {
      const auto interval = [](int months, int days, int microseconds) {
        J v; v["months"] = months; v["days"] = days; v["microseconds"] = microseconds; return tag("interval",v);
      };
      const auto duration = [](const J &v) {
        return (v["months"].asInt64() * 30 + v["days"].asInt64()) * 86400000000LL + v["microseconds"].asInt64();
      };
      // Vary months and days without creating ties between different structures.
      m.set("interval_components_" + law, pairs(interval(2,-1,137),interval(0,16,-977),interval(-1,30,31)),
            [&](const J &row) -> J {
        const auto &a = row[0]["interval"], &b = row[1]["interval"];
        if (law == "pl" || law == "mi") {
          const int k = law == "pl" ? 1 : -1;
          return interval(a["months"].asInt()+k*b["months"].asInt(),a["days"].asInt()+k*b["days"].asInt(),
                          a["microseconds"].asInt()+k*b["microseconds"].asInt());
        }
        return *compare(law, (duration(a) > duration(b)) - (duration(a) < duration(b)), row[0], row[1]);
      });
    } else {
      // Fixed-width, whole-second timestamps in a common timezone.
      Rows rows = key == "time" ? pairs(tag(key,"07:15:37"),tag(key,"07:15:41"),tag(key,"01:07:33")) :
          key == "timestamp" ? pairs(tag(key,"2012-02-29 09:15:58"),tag(key,"2011-12-07 09:15:58"),
                                     tag(key,"2012-02-29 09:15:59")) :
          pairs(tag(key,"2012-02-29 09:15:58+00"),tag(key,"2011-12-07 09:15:58+00"),
                tag(key,"2012-02-29 09:15:59+00"));
      m.set("canonical_datetime_order_" + law, rows, [&](const J &row) {
        return *compare(law, row[0][key].asString().compare(row[1][key].asString()), row[0], row[1]);
      });
    }
  } else if (name == "timestamp" && types == std::vector<std::string>{"date"} && type == "timestamp") {
    m.set("date_at_midnight",single({tag("date","2012-02-29"),tag("date","2011-12-07"),tag("date","2032-04-23")}),
          [](const J &row) { return tag("timestamp",row[0]["date"].asString() + " 00:00:00"); });
  }
  return m;
}

int edit_distance(const std::string &a, const std::string &b) {
  std::vector<int> costs(b.size() + 1);
  std::iota(costs.begin(), costs.end(), 0);
  for (size_t x = 0; x < a.size(); ++x) {
    int diagonal = costs[0]++;
    for (size_t y = 0; y < b.size(); ++y) {
      const int next_diagonal = costs[y + 1];
      costs[y + 1] = std::min({diagonal + (a[x] != b[y]), costs[y] + 1, costs[y + 1] + 1});
      diagonal = next_diagonal;
    }
  }
  return costs.back();
}

using namespace std::chrono;

year_month_day calendar(std::string_view value) {
  const auto field = [&](size_t at, size_t length) { return std::stoi(std::string(value.substr(at,length))); };
  return year(field(0,4)) / month(field(5,2)) / day(field(8,2));
}

int time_seconds(std::string_view value) {
  const auto field = [&](size_t at) { return std::stoi(std::string(value.substr(at,2))); };
  return 3600 * field(0) + 60 * field(3) + field(6);
}

J last_day(const std::string &value) {
  const auto d = calendar(value);
  const auto end = d.year() / d.month() / std::chrono::last;
  std::ostringstream s;
  s << std::setfill('0') << std::setw(4) << int(end.year()) << '-' << std::setw(2) << unsigned(end.month())
    << '-' << std::setw(2) << unsigned(end.day());
  return tag("date",s.str());
}

Model duckdb(const std::string &name, const std::vector<std::string> &types, const std::string &kind) {
  Model m{"duckdb_sequence", {}, {}, {}};
  if (kind == "aggregate" && types.size() == 1) {
    if ((name == "bit_and" || name == "bit_or" || name == "bit_xor") && types[0] == "integer") {
      m.set("bitwise_series_" + name,single({tag("series",array({53,27,105,53})),
            tag("series",array({-67,119,7})),tag("series",array({0,113,125})),tag("series",array({117}))}),
            [&](const J &row) {
        const auto &series = row[0]["series"];
        int result = series[0].asInt();
        for (Json::ArrayIndex i = 1; i < series.size(); ++i) {
          const int x = series[i].asInt();
          result = name == "bit_and" ? result & x : name == "bit_or" ? result | x : result ^ x;
        }
        return J(result);
      });
    } else if ((name == "bool_and" || name == "bool_or") && types[0] == "boolean") {
      m.set("boolean_series_" + name,single({tag("series",array({true,false,true,false,false,true,true})),
            tag("series",array({true,true,true,true,true,true,true})),tag("series",array({false,false,false,false,false,false,false})),
            tag("series",array({false,true,false,true,true,false,true}))}), [&](const J &row) {
        const auto &values = row[0]["series"];
        const auto truth = [](const J &x) { return x.asBool(); };
        return J(name == "bool_and" ? std::all_of(values.begin(),values.end(),truth)
                                    : std::any_of(values.begin(),values.end(),truth));
      });
    } else if ((name == "stddev_pop" || name == "var_pop") && types[0] == "double") {
      m.set("population_dispersion_" + name,single({tag("series",array({3.25,3.25,3.25})),
            tag("series",array({-7.5,16.5})),tag("series",array({-1.25,2.75,-1.25,2.75})),
            tag("series",array({4.5,9.5,4.5,9.5}))}), [&](const J &row) {
        const auto &values = row[0]["series"];
        const double sum = std::accumulate(values.begin(),values.end(),0.0,
                                          [](double s,const J &v){return s+v.asDouble();});
        const double mean = sum / values.size();
        double variance = 0;
        for (const auto &v : values) { const auto d = v.asDouble() - mean; variance += d*d; }
        variance /= values.size();
        return J(name == "var_pop" ? variance : std::sqrt(variance));
      });
    }
    return m;
  }
  if (kind != "scalar") return m;

  const auto varchar = std::string("varchar");
  if (types == std::vector<std::string>{varchar,varchar} &&
      (name == "^@" || name == "suffix" || name == "hamming" || name == "levenshtein" ||
       name == "ltrim" || name == "rtrim" || name == "trim")) {
    Rows args;
    if (name == "^@" || name == "suffix")
      args = {array({"orbit-27","orbit-"}),array({"orbit-27","-27"}),array({"ORBIT-27","orbit-"}),
              array({"orbit-28","bit-"}),array({"orbit-27","orbit-27"})};
    else if (name == "hamming" || name == "levenshtein")
      args = {array({"p4q6ctr","p4z6car"}),array({"p4q6ctr","p4q6ctr"}),
              array({"p4q6ctr","4q6ctrp"}),array({"p4q6ctr","7p4txcx"})};
    else args = {array({"*.+moon+**","*+."}),array({"+.stow","+"}),array({"stow*.","*."}),
                 array({"stow",".+"}),array({"**+","*+"})};
    m.set("ascii_" + name,args,[&](const J &row) -> J {
      const auto a = row[0].asString(), b = row[1].asString();
      if (name == "^@") return J(a.starts_with(b));
      if (name == "suffix") return J(a.ends_with(b));
      if (name == "levenshtein") return J(edit_distance(a,b));
      if (name == "hamming") return J(std::inner_product(a.begin(),a.end(),b.begin(),0,std::plus<>(),std::not_equal_to<>()));
      return J(trim(a,b,name != "rtrim",name != "ltrim"));
    });
  } else if (types == std::vector<std::string>{varchar} &&
             (name == "ascii" || name == "strlen" || name == "length_grapheme" ||
              name == "reverse" || name == "strip_accents" || name == "ltrim" ||
              name == "rtrim" || name == "trim" || name == "url_decode")) {
    Rows args = single({"  +moon 9 ","coast_17  ","  gate-31","Vista 42"," *  "});
    if (name == "url_decode") args = single({"a%2Fb%20c","p+q%2br","p%2520q","ridge%5Cgate","p%2E%2e17"});
    if (name == "strlen" || name == "length_grapheme") args = single({"ridge-17","éx","e\u0301x","α47","re\u0301-27"});
    if (name == "strip_accents") args = single({"réservé-17","nächte","e\u0301tude","piste-27"});
    m.set("bounded_text_" + name,args,[&](const J &row) -> J {
      auto s = row[0].asString();
      if (name == "ascii") return J(static_cast<unsigned char>(s.front()));
      if (name == "strlen") return i64(s.size());
      if (name == "length_grapheme") {
        // Domain here is ASCII, a precomposed letter, or a single combining
        // acute following a letter. Count scalar starts except that mark.
        int count = 0;
        for (size_t i = 0; i < s.size(); ++i) {
          const auto c = static_cast<unsigned char>(s[i]);
          if ((c & 0xc0) != 0x80 && s.substr(i,2) != "\xcc\x81") ++count;
        }
        return J(count);
      }
      if (name == "strip_accents") {
        for (const auto &[accent,plain] : std::array<std::pair<std::string,std::string>,3>{
               {{"é","e"},{"ä","a"},{"\xcc\x81",""}}}) {
          for (size_t i = 0; (i = s.find(accent,i)) != s.npos; i += plain.size()) s.replace(i,accent.size(),plain);
        }
        return J(s);
      }
      if (name == "reverse") { std::reverse(s.begin(),s.end()); return J(s); }
      if (name == "url_decode") {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
          if (s[i] != '%') { out += s[i]; continue; }
          out += static_cast<char>(std::stoi(s.substr(i + 1,2),nullptr,16));
          i += 2;
        }
        return J(out);
      }
      return J(trim(s," ",name != "rtrim",name != "ltrim"));
    });
  } else if (name == "regexp_escape" && types == std::vector<std::string>{varchar}) {
    m.set("ordinary_regexp_metacharacters",single({"row.(17)","^yard$","ab[a-z]?","B+{4}|X","k17"}),[](const J &row){
      std::string result;
      const auto input = row[0].asString();
      for (char c : input) { if (std::string_view(R"(\.^$|()[]{}*+?-)" ).find(c) != std::string_view::npos) result += '\\'; result += c; }
      return J(result);
    });
  } else if (name == "last_day" && types == std::vector<std::string>{"date"}) {
    m.set("civil_calendar_month_end",single({tag("date","2100-02-11"),tag("date","2040-02-12"),
          tag("date","2041-04-19"),tag("date","2034-01-06")}),[](const J &row){return last_day(row[0]["date"].asString());});
  } else if (types.size() == 3 && types[0] == varchar && types[1] == types[2] &&
             (types[1] == "date" || types[1] == "time" || types[1] == "timestamp") &&
             (name == "date_sub" || (name == "date_diff" && types[1] == "date"))) {
    const auto &key = types[1];
    Rows args;
    const auto pair = [&](const char *unit,const char *a,const char *b) {
      args.push_back(array({unit,tag(key,a),tag(key,b)})); args.push_back(array({unit,tag(key,b),tag(key,a)}));
    };
    if (key == "date") {
      pair("month","2041-02-27","2041-03-01");
      pair("day","2040-02-27","2040-03-02");
      pair("month","2041-02-13","2041-07-21");
    } else if (key == "time") {
      pair("hour","12:52:59","14:01:00");
      pair("minute","10:57:15","10:58:03");
      pair("second","15:45:21","15:46:11");
    } else {
      pair("hour","2040-02-29 23:58:09","2040-03-01 01:00:51");
      pair("minute","2041-01-17 14:13:26","2041-01-17 14:14:14");
      pair("second","2041-01-17 14:13:26","2041-01-17 14:17:01");
    }
    m.set("partition_boundaries_or_complete_units_" + name,args,[&](const J &row) {
      const auto unit = row[0].asString();
      const auto a = row[1][key].asString(), b = row[2][key].asString();
      if (unit == "month") {
        const auto start = calendar(a), stop = calendar(b);
        auto diff = 12 * (int(stop.year()) - int(start.year())) + int(unsigned(stop.month())) - int(unsigned(start.month()));
        if (name == "date_sub" && diff > 0 && stop.day() < start.day()) --diff;
        if (name == "date_sub" && diff < 0 && stop.day() > start.day()) ++diff;
        return i64(diff);
      }
      const auto days_delta = key == "time" ? 0 : (sys_days(calendar(b)) - sys_days(calendar(a))).count();
      if (unit == "day") return i64(days_delta);
      const unsigned time_start = key == "time" ? 0 : 11;
      const auto difference = days_delta * 86400 + time_seconds(b.substr(time_start)) - time_seconds(a.substr(time_start));
      return i64(difference / (unit == "hour" ? 3600 : unit == "minute" ? 60 : 1));
    });
  } else if (name == "chr" && types == std::vector<std::string>{"integer"}) {
    m.set("ascii_scalar_encoding",single({35,47,92,109,121}),[](const J &row){return J(std::string(1,static_cast<char>(row[0].asInt())));});
  } else if ((name == "lpad" || name == "rpad") && types == std::vector<std::string>{varchar,"integer",varchar}) {
    m.set("ascii_padding_" + name,{array({"kit",8,"-_"}),array({"ridge",3,"xy"}),array({"--",7,"stu"}),
          array({"short",5,"-"}),array({"",3,"7q"})},[&](const J &row) {
      auto s = row[0].asString();
      const auto target = row[1].asUInt();
      const auto pad = row[2].asString();
      if (s.size() >= target) return J(s.substr(0,target));
      std::string fill;
      for (size_t i = 0; i < target - s.size(); ++i) fill += pad[i % pad.size()];
      return J(name == "lpad" ? fill + s : s + fill);
    });
  } else if ((name == "replace" || name == "translate") &&
             types == std::vector<std::string>{varchar,varchar,varchar}) {
    m.set("ascii_" + name,{array({"xp_17xp","xp","M-"}),array({"abbaccbd","abd","Z1"}),array({"BR-29","R","rr"}),
          array({"pacific-41","z","k"}),array({"kit-kite","t",""})},[&](const J &row) {
      auto s = row[0].asString();
      const auto a = row[1].asString(), b = row[2].asString();
      if (name == "replace") {
        for (size_t i = 0; (i = s.find(a,i)) != s.npos; i += b.size()) s.replace(i,a.size(),b);
        return J(s);
      }
      std::string out;
      for (char c : s) {
        const auto position = a.find(c);
        if (position == a.npos) out += c;
        else if (position < b.size()) out += b[position];
      }
      return J(out);
    });
  } else if ((name == "list_contains" && types == std::vector<std::string>{"double[]","double"}) ||
             ((name == "list_has_all" || name == "list_has_any") &&
              types == std::vector<std::string>{"integer[]","integer[]"})) {
    const auto list = [](std::initializer_list<J> values){return tag("list",array(values));};
    Rows args = name == "list_contains" ? Rows{array({list({-13.75,7.125,7.125}),7.125}),
          array({list({-13.75,7.125,7.125}),-13.5}),array({list({-31.25}),-31.25}),
          array({list({-13.75,7.125}),17.125})} :
          Rows{array({list({-37,23,3,23}),list({23,-37})}),array({list({23,-37}),list({-37,91})}),
               array({list({23,-37}),list({23,23})}),array({list({23,-37}),list({-91,37})})};
    m.set("list_membership_" + name,args,[&](const J &row) {
      const auto &list_values = row[0]["list"];
      const auto contains = [&](const J &entry) {return std::find(list_values.begin(),list_values.end(),entry) != list_values.end();};
      if (name == "list_contains") return J(contains(row[1]));
      const auto &other = row[1]["list"];
      return J(name == "list_has_all" ? std::all_of(other.begin(),other.end(),contains)
                                      : std::any_of(other.begin(),other.end(),contains));
    });
  }
  return m;
}

Model common_lisp(const std::string &name) {
  Model m{"common_lisp_boxed", {}, {}, {}};
  const J ratio = tag("ratio",array({-11,13}));
  const J vector = tag("vector",array({27,8,14,-7}));
  const J bits = tag("bits","10010011");
  const auto law = name.substr(std::string("COMMON-LISP:").size());
  if (law == "NUMERATOR" || law == "DENOMINATOR") {
    m.set("reduced_rational_" + law,single({ratio,tag("ratio",array({17,19})),tag("ratio",array({3,11})),
          tag("ratio",array({-27,41}))}),[&](const J &row){return row[0]["ratio"][law == "NUMERATOR" ? 0 : 1];});
    return m;
  }
  if (law == "ARRAY-TOTAL-SIZE") {
    m.set("rank_one_array_size",single({vector,bits,"violet moons",tag("vector",array({-7,19}))}),[](const J &row){
      const auto &x = row[0];
      if (x.isObject() && x.isMember("vector")) return J(x["vector"].size());
      return i64((x.isString() ? x.asString() : x["bits"].asString()).size());
    });
    return m;
  }
  static const std::set<std::string> predicates = {"ARRAYP","BIT-VECTOR-P","COMPLEXP","CONSP","INTEGERP",
                                                   "LISTP","NUMBERP","RATIONALP"};
  if (!predicates.contains(law)) return m;
  m.set("disjoint_type_tags_" + law,
        single({J(),true,73,-29,1.625,"violet moons",tag("char",90),tag("symbol","MOON"),
                tag("list",array({17,-5,42})),tag("pair",array({14,3})),vector,bits,ratio,
                tag("complex",array({2,13}))}),[&](const J &row) {
    const auto &x = row[0];
    const bool integer = x.isIntegral(), object = x.isObject();
    const bool array_value = x.isString() || (object && (x.isMember("vector") || x.isMember("bits")));
    const bool cons = object && (x.isMember("pair") || x.isMember("list"));
    const bool complex = object && x.isMember("complex");
    const bool rational = integer || (object && x.isMember("ratio"));
    const std::map<std::string,bool> truth = {{"ARRAYP",array_value},{"BIT-VECTOR-P",object && x.isMember("bits")},
      {"COMPLEXP",complex},{"CONSP",cons},{"INTEGERP",integer},{"LISTP",cons || x.isNull()},
      {"NUMBERP",rational || complex || x.isNumeric()},{"RATIONALP",rational}};
    return truth.at(law) ? J(true) : J();
  });
  return m;
}

bool same(const J &a, const J &b) {
  if (a.isNumeric() && b.isNumeric()) {
    if (a.isIntegral() && b.isIntegral()) return a.asInt64() == b.asInt64();
    return a.asDouble() == b.asDouble();
  }
  if (a.type() != b.type() || a.size() != b.size()) return false;
  if (a.isArray()) {
    for (Json::ArrayIndex i = 0; i < a.size(); ++i) if (!same(a[i],b[i])) return false;
    return true;
  }
  if (a.isObject()) {
    for (const auto &key : a.getMemberNames()) if (!b.isMember(key) || !same(a[key],b[key])) return false;
    return true;
  }
  return a == b;
}

std::string lowercase(std::string value) {
  std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return std::tolower(c);});
  return value;
}

J document(const char *schema) {
  J value;
  value["schema"] = schema;
  value["rows"] = J(Json::arrayValue);
  return value;
}

void validate(const J &signature, const J &input, const J &expected) {
  const auto profile = QJsonDocument::fromJson(QByteArray::fromStdString(encode(signature))).object();
  const auto in = QByteArray::fromStdString(encode(input)), out = QByteArray::fromStdString(encode(expected));
  if (signature["schema"] == unllm::standard_program::sql::schema) {
    namespace sql = unllm::standard_program::sql;
    const auto contract = sql::signature_from(profile);
    const auto parsed = sql::validate_file(in,contract);
    sql::validate_file(out,contract,&parsed);
  } else {
    namespace wire = unllm::standard_program;
    const auto contract = wire::signature_from(profile);
    const auto ids = wire::validate_file(in,contract);
    wire::validate_file(out,contract,&ids);
  }
}

J row(const std::string &id, const char *key, const J &value) {
  J result;
  result["id"] = id;
  result[key] = value;
  return result;
}

const J &find_pg(const J &pg, const J &candidate, const std::vector<std::string> &types,
                 const std::string &output, const std::string &name) {
  const auto &declaration = candidate["declaration"];
  const auto &catalog = declaration["catalog"];
  if (!catalog["oid"].isString() || declaration["symbol"] != catalog["native_symbol"])
    throw std::runtime_error("Missing signed overload and native symbol");
  const auto &original = pg[catalog["oid"].asString()];
  J arguments(Json::arrayValue);
  for (const auto &type : types) arguments.append(type);
  if (original.empty() || original["function"] != name || original["native_symbol"] != declaration["symbol"] ||
      original["argument_types"] != arguments || original["result"] != output ||
      original["closure"]["source_sha256"] != declaration["member_sha256"])
    throw std::runtime_error("Signed PostgreSQL overload, profile or source digest crossed");
  return original;
}

bool observed(const Rows &old, const J &args) {
  return std::any_of(old.begin(),old.end(),[&](const J &value){return same(value,args);});
}

std::string partition(const std::string &family) {
  if (family == "postgresql") return "postgresql_scalar";
  if (family == "duckdb") return "duckdb_sequence";
  if (family == "ecl") return "common_lisp_boxed";
  return "unmodeled";
}

J prepare(const J &member, const fs::path &stage, const fs::path &directory, const J &pg,
          const J &pg_engine, const J &duck_source, const J &lisp, const J &novelty) {
  const std::string job = member["job"].asString(), logical = member["logical_id"].asString();
  static const std::regex token("^[A-Za-z0-9_-]{1,128}$");
  if (!std::regex_match(job,token) || !std::regex_match(logical,token))
    throw std::runtime_error("Unsafe member path");
  const auto data = stage / "evidence" / "retained-bindings" / logical;
  const auto scope = read(data / "scope.json")["candidate"];
  const auto standalone = read(data / "standalone.json");
  const auto &descriptor = member["descriptor"];
  const auto &signature = descriptor["signature"];
  const std::string name = descriptor["operation"].asString(), family = member["family"].asString();
  J plan;
  plan["member"] = member;
  plan["group"] = partition(family);
  plan["operation"] = name;
  plan["input_profile"] = signature;
  plan["source_declaration"] = scope["declaration"];
  plan["source"] = scope["source"];
  plan["signed_description"] = scope["description"];
  plan["prior_novelty_review"]["inheritance"] = novelty[job]["inheritance"];
  plan["prior_novelty_review"]["held_peers"] = novelty[job]["held_peers"];
  plan["prior_novelty_review"]["reference_only_same_standard"] = novelty[job]["reference_only_same_standard"];
  plan["first_freeze_status"] = "held";
  plan["frozen_rows"] = 0;
  if (scope["family"] != family || scope["standard_program"]["signature"] != signature ||
      scope["standard_program"]["operation"] != name || scope["standard_program"]["standard_sha256"] != descriptor["standard_sha256"])
    throw std::runtime_error("Crossed contract metadata at " + job);

  Rows old;
  for (const auto &test : standalone["cases"]) {
    std::istringstream stream(test["bytes"].asString());
    const auto envelope = read(stream);
    for (const auto &candidate : envelope["rows"]) {
      if (candidate["arguments"].isArray() && !observed(old,candidate["arguments"])) old.push_back(candidate["arguments"]);
    }
  }
  plan["old_distinct_argument_vectors"] = static_cast<unsigned>(old.size());
  std::vector<std::string> types;
  if (family != "ecl") {
    for (const auto &argument : signature["arguments"]) types.push_back(lowercase(argument["type"].asString()));
  }
  Model model;
  std::string reference_class = "independent_model";
  if (family == "postgresql") {
    const std::string output = signature["result"]["type"].asString();
    const auto oid = scope["declaration"]["catalog"]["oid"].asString();
    if (oid.empty() || !pg.isMember(oid)) {
      plan["reason"] = "signed_postgresql_overload_not_in_pinned_reference_inventory";
      return plan;
    }
    const auto &original = find_pg(pg,scope,types,output,name);
    plan["signed_meaning"] = original["operators"];
    plan["reference_anchor"] = original["oid"];
    model = postgres(name,types,output);
    if (model.rule.empty()) {
      model.group = partition(family);
      model.rule = "signed_original_postgresql_exact_overload";
      reference_class = "original_engine_differential";
      for (const auto &item : pg_engine[original["oid"].asString()]) {
        if (item["outcome"]["status"] == "value") {
          model.arguments.push_back(item["arguments"]);
          model.expected.push_back(item["outcome"]["value"]);
        }
      }
    }
  } else if (family == "duckdb" && !scope["description"].asString().empty() &&
             duck_source["source"]["archive"]["sha256"] == scope["source"]["archive"]["sha256"]) {
    model = duckdb(name,types,signature["kind"].asString());
    plan["reference_anchor"] = scope["declaration"]["member_sha256"];
  } else if (family == "ecl" && name.starts_with("COMMON-LISP:") && signature["arguments"].size() == 1 &&
             signature["values"].size() == 1) {
    const auto &claim = scope["source_claim"]["standard"];
    const auto spelling = lowercase(name.substr(12));
    if (claim["standard_spelling"] != spelling || claim["entry"]["sha256"].asString().empty())
      throw std::runtime_error("Crossed signed Common Lisp standard declaration at " + job);
    plan["reference_anchor"] = claim;
    plan["separate_reference_engine"] = lisp["oracle"]["implementation"];
    model = common_lisp(name);
  }
  if (model.rule.empty()) {
    plan["reason"] = "no_grounded_bounded_reference_model_for_signed_profile";
    return plan;
  }

  plan["reference_class"] = reference_class;
  plan["rule"] = model.rule;
  plan["proposed_vectors"] = static_cast<unsigned>(model.arguments.size());
  unsigned seen = 0, outside = 0;
  auto input = document("unllm.standard-arguments/1");
  auto expected = document("unllm.standard-results/1");
  Rows accepted;
  J outside_examples(Json::arrayValue);
  for (size_t i = 0; i < model.arguments.size() && accepted.size() < 12; ++i) {
    const auto &arguments = model.arguments[i];
    if (observed(old,arguments) || observed(accepted,arguments)) { ++seen; continue; }
    const auto id = "fresh-" + std::to_string(999 - 11 * accepted.size());
    auto one_input = document("unllm.standard-arguments/1");
    auto one_expected = document("unllm.standard-results/1");
    one_input["rows"].append(row(id,"arguments",arguments));
    one_expected["rows"].append(row(id,"values",array({model.expected[i]})));
    try {
      validate(signature,one_input,one_expected);
    } catch (const std::exception &error) {
      ++outside;
      J rejection = row(id,"arguments",arguments);
      rejection["validator"] = error.what();
      outside_examples.append(rejection);
      continue;
    }
    accepted.push_back(arguments);
    input["rows"].append(one_input["rows"][0]);
    expected["rows"].append(one_expected["rows"][0]);
  }
  plan["excluded_duplicate_vectors"] = seen;
  plan["excluded_wire_vectors"] = outside;
  plan["excluded_wire_examples"] = outside_examples;
  plan["frozen_rows"] = static_cast<unsigned>(accepted.size());
  if (accepted.empty()) {
    plan["reason"] = model.arguments.empty() ? "no_observations_for_exact_original_overload" :
                     seen == model.arguments.size() ? "all_modeled_or_original_reference_vectors_already_covered" :
                     "all_remaining_vectors_outside_pinned_wire";
    return plan;
  }

  validate(signature,input,expected);
  const auto output = directory / "cases" / job;
  fs::create_directories(output);
  write(output / "input.json",input);
  write(output / "expected.json",expected);
  auto invalid = input;
  invalid["rows"].append(row("invalid-last","arguments",J()));
  write(output / "invalid.json",invalid);
  // Same ordered IDs, but attach a result from a different input if one exists.
  auto wrong = expected;
  for (Json::ArrayIndex i = 1; i < wrong["rows"].size(); ++i) {
    auto &a = wrong["rows"][0]["values"], &b = wrong["rows"][i]["values"];
    if (same(a,b)) continue;
    std::swap(a,b);
    write(output / "swapped.json",wrong);
    plan["value_swap_control"] = true;
    break;
  }
  plan["first_freeze_status"] = "ready";
  return plan;
}

int score(const fs::path &input, const fs::path &goal, const fs::path &expected, const fs::path &actual) {
  const auto reference = read(expected), observed = read(actual);
  const auto arguments = read(input), signature = read(goal);
  J scorecard;
  scorecard["passed_rows"] = 0;
  scorecard["expected_rows"] = reference["rows"].size();
  scorecard["differences"] = J(Json::arrayValue);
  try {
    validate(signature,arguments,observed);
    for (Json::ArrayIndex i = 0; i < reference["rows"].size(); ++i) {
      if (same(reference["rows"][i],observed["rows"][i])) {
        scorecard["passed_rows"] = scorecard["passed_rows"].asUInt() + 1;
      } else {
        J difference;
        difference["arguments"] = arguments["rows"][i]["arguments"];
        difference["expected"] = reference["rows"][i];
        difference["observed"] = observed["rows"][i];
        scorecard["differences"].append(difference);
      }
    }
  } catch (const std::exception &error) {
    scorecard["wire_error"] = error.what();
  }
  std::cout << encode(scorecard) << '\n';
  return scorecard["passed_rows"] == scorecard["expected_rows"] && !scorecard.isMember("wire_error") ? 0 : 1;
}
}  // namespace

int main(int argc, char **argv) {
  try {
    if (argc == 6 && std::string(argv[1]) == "score") return score(argv[2],argv[3],argv[4],argv[5]);
    if ((argc != 9 && argc != 10) || std::string(argv[1]) != "freeze") {
      std::cerr << "Usage: expanded-bulk-reference freeze BASELINE PG_LEDGER PG_REFERENCE DUCK_SOURCE LISP_REFERENCE NOVELTY OUTPUT [EARLIER_PLAN]\n"
                   "       expanded-bulk-reference score INPUT SIGNATURE EXPECTED ACTUAL\n";
      return 2;
    }
    const auto baseline = read(argv[2]);
    J pg, pg_engine, novelty;
    for (const auto &operation : read(argv[3])["rows"]) pg[operation["oid"].asString()] = operation;
    for (const auto &observation : read(argv[4])["rows"])
      pg_engine[observation["operation"].asString()].append(observation);
    const auto duck_source = read(argv[5]), lisp = read(argv[6]);
    for (const auto &entry : read(argv[7])["rows"]) novelty[entry["id"].asString()] = entry;
    const auto stage = fs::path(baseline["stage"]["path"].asString()), output = fs::path(argv[8]);
    if (!fs::create_directory(output)) throw std::runtime_error("Freeze destination must be new");
    J plan;
    plan["schema"] = "unllm.expanded-bulk-reference-freeze/1";
    plan["stage"] = baseline["stage"];
    plan["parent"] = baseline["parent"];
    plan["retained_program_root"] = baseline["retained_program_root"];
    plan["jobs"] = J(Json::arrayValue);
    J previous;
    if (argc == 10) {
      const auto prior = read(argv[9]);
      if (prior["stage"] != baseline["stage"] || prior["parent"] != baseline["parent"])
        throw std::runtime_error("Refinement must use the same authenticated comparison");
      for (const auto &entry : prior["jobs"])
        previous[entry["member"]["job"].asString()] = entry;
    }
    for (const auto &member : baseline["jobs"]) {
      if (member["baseline_category"] != "eligible_expansion") continue;
      if (argc == 10) {
        const auto &old = previous[member["job"].asString()];
        if (old["member"]["program_sha256"] != member["program_sha256"] || old["member"]["logical_id"] != member["logical_id"])
          throw std::runtime_error("Crossed executable in refinement input");
        if (old["reason"] != "no_grounded_bounded_reference_model_for_signed_profile") continue;
      }
      plan["jobs"].append(prepare(member,stage,output,pg,pg_engine,duck_source,lisp,novelty));
    }
    write(output / "plan.json",plan);
    for (const auto &item : plan["jobs"]) {
      if (item["first_freeze_status"] == "ready") {
        const auto dir = output / "cases" / item["member"]["job"].asString();
        write(dir / "signature.json",item["input_profile"]);
      }
    }
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
}

#include "original_pg_cohort.h"
#include <QDate>
#include <QTime>
#include <bit>
#include <limits>
#include <regex>

namespace v5::relational_reference::pg_cohort {
const std::map<std::string, Oid> &types() {
  static const std::map<std::string, Oid> all{
    {"bool",16},{"bytea",17},{"int8",20},{"int2",21},{"int4",23},{"text",25},{"point",600},{"lseg",601},
    {"box",603},{"line",628},{"float4",700},{"float8",701},{"circle",718},{"date",1082},{"time",1083},
    {"timestamp",1114},{"timestamptz",1184},{"interval",1186},{"uuid",2950}};
  return all;
}
namespace {
const QDate epoch(2000, 1, 1);
constexpr std::int64_t day_us = 86400000000LL;

template<class T> void add(std::string &out, T value) {
  using U = std::make_unsigned_t<T>;
  const auto data = std::bit_cast<U>(value);
  for (auto i = sizeof(T); i > 0; --i) out.push_back(static_cast<char>(data >> ((i - 1) * 8)));
}

void add_double(std::string &out, double d) { add(out, std::bit_cast<std::uint64_t>(d)); }

struct Cursor {
  std::string_view bytes;
  template<class T> T read() {
    check(bytes.size() >= sizeof(T), "Truncated original PostgreSQL binary result");
    using U = std::make_unsigned_t<T>;
    U u = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) u = (u << 8) | static_cast<unsigned char>(bytes.at(i));
    bytes.remove_prefix(sizeof(T));
    return std::bit_cast<T>(u);
  }
  double get_double() { return std::bit_cast<double>(read<std::uint64_t>()); }
};

std::int64_t bounded_int(const Json &v, std::int64_t lo, std::int64_t hi) {
  check(v.is_integer() && v.integer() >= lo && v.integer() <= hi, "Original PostgreSQL datum exceeds its integer domain");
  return v.integer();
}

double coordinate(const Json &v) {
  check(v.is_number() && std::isfinite(v.real()) && std::abs(v.real()) <= 1000000, "Original PostgreSQL datum exceeds its finite-number bound");
  return v.real();
}

Json at_point(Cursor &in) {
  auto p = Json::array();
  p.push(Json::real(in.get_double()));
  p.push(Json::real(in.get_double()));
  return p;
}

void put_point(std::string &out, const Json &point) {
  check(point.is_array() && point.size() == 2, "Expected two bounded coordinates");
  add_double(out, coordinate(point.at(0)));
  add_double(out, coordinate(point.at(1)));
}

std::string ascii(const Json &value, std::size_t max) {
  check(value.is_string(), "Expected ASCII text");
  auto bytes = value.text();
  check(bytes.size() <= max && std::ranges::all_of(bytes, [](unsigned char ch) {return ch > 0 && ch < 128;}),
        "Text is outside the original PostgreSQL ASCII datum profile");
  return bytes;
}

std::int64_t day(const std::string &text) {
  const auto time = QDate::fromString(QString::fromStdString(text), Qt::ISODate);
  check(text.size() == 10 && time.isValid() && time.year() > 0 && time.year() < 10000 &&
            time.toString(Qt::ISODate).toStdString() == text, "Expected an exact Gregorian date");
  return epoch.daysTo(time);
}

std::string date_text(std::int64_t days) {
  const auto date = epoch.addDays(days);
  check(date.isValid() && date.year() > 0 && date.year() < 10000, "Date result exceeds the original transport domain");
  return date.toString(Qt::ISODate).toStdString();
}

std::int64_t micros(const std::string &text) {
  static const std::regex syntax("([0-9]{2}):([0-9]{2}):([0-9]{2})(?:\\.([0-9]{1,6}))?");
  std::smatch match;
  check(std::regex_match(text, match, syntax), "Expected a bounded time datum");
  const auto h = std::stoi(match[1]), m = std::stoi(match[2]), s = std::stoi(match[3]);
  check(h < 24 && m < 60 && s < 60, "Time datum exceeds its day");
  auto part = match[4].str();
  part.resize(6, '0');
  return ((h * 60LL + m) * 60 + s) * 1000000 + std::stoll(part);
}

std::string time_text(std::int64_t n) {
  check(n >= 0 && n < day_us, "Time result exceeds the original transport domain");
  char stamp[24];
  std::snprintf(stamp, sizeof stamp, "%02d:%02d:%02d.%06d", static_cast<int>(n / 3600000000LL),
      static_cast<int>(n / 60000000 % 60), static_cast<int>(n / 1000000 % 60), static_cast<int>(n % 1000000));
  std::string result(stamp);
  while (result.back() == '0') result.pop_back();
  if (result.back() == '.') result.pop_back();
  return result;
}
} // namespace

std::string encode(const std::string &type, const Json &value) {
  check(types().contains(type), "Unknown original PostgreSQL datum codec");
  if (value.null()) return {};
  std::string out;
  if (type == "bool") {
    check(value.is_boolean(), "Expected a Boolean datum");
    out.push_back(value.flag() ? 1 : 0);
  } else if (type == "int2") add(out, static_cast<std::int16_t>(bounded_int(value, INT16_MIN, INT16_MAX)));
  else if (type == "int4") add(out, static_cast<std::int32_t>(bounded_int(value, -1000000, 1000000)));
  else if (type == "int8") add(out, bounded_int(value, -1000000, 1000000));
  else if (type == "float4") add(out, std::bit_cast<std::uint32_t>(static_cast<float>(coordinate(value))));
  else if (type == "float8") add_double(out, coordinate(value));
  else if (type == "text") return ascii(value, 1024);
  else {
    const auto tag = type == "bytea" ? "blob" : type;
    check(value.is_object() && value.size() == 1 && value.contains(tag), "Expected the exact PostgreSQL datum tag");
    const auto field = value[tag];
    if (type == "bytea") {
      const auto hex = ascii(field, 2048);
      check(hex.size() % 2 == 0 && hex.find_first_not_of("0123456789abcdefABCDEF") == hex.npos, "Invalid bytea hex datum");
      return QByteArray::fromHex(QByteArray::fromStdString(hex)).toStdString();
    }
    if (type == "date") add(out, static_cast<std::int32_t>(day(field.text())));
    else if (type == "time") add(out, micros(field.text()));
    else if (type == "timestamp" || type == "timestamptz") {
      auto text = field.text();
      if (type == "timestamptz") {
        check(text.ends_with("Z") || text.ends_with("+00"), "Expected UTC timestamptz");
        text.resize(text.size() - (text.ends_with("Z") ? 1 : 3));
      }
      check(text.size() >= 19 && text.size() <= 26 && (text[10] == ' ' || text[10] == 'T'), "Invalid timestamp datum");
      add(out, day(text.substr(0, 10)) * day_us + micros(text.substr(11)));
    } else if (type == "interval") {
      check(field.is_object() && field.size() == 3, "Expected exact interval fields");
      add(out, bounded_int(field["microseconds"], -day_us * 1000, day_us * 1000));
      add(out, static_cast<std::int32_t>(bounded_int(field["days"], -100000, 100000)));
      add(out, static_cast<std::int32_t>(bounded_int(field["months"], -12000, 12000)));
    } else if (type == "uuid") {
      auto hex = field.text();
      check(std::regex_match(hex, std::regex("[a-fA-F0-9]{8}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{4}-[a-fA-F0-9]{12}")),
            "Expected a hexadecimal UUID");
      std::erase(hex, '-');
      return QByteArray::fromHex(QByteArray::fromStdString(hex)).toStdString();
    } else if (type == "point") put_point(out, field);
    else if (type == "lseg" || type == "box") {
      check(field.is_array() && field.size() == 2, "Expected two points");
      put_point(out, field.at(0));
      put_point(out, field.at(1));
    } else if (type == "circle") {
      check(field.is_array() && field.size() == 2 && coordinate(field.at(1)) >= 0, "Expected a circle with nonnegative radius");
      put_point(out, field.at(0));
      add_double(out, coordinate(field.at(1)));
    } else {
      check(type == "line" && field.is_array() && field.size() == 3 &&
                (coordinate(field.at(0)) != 0 || coordinate(field.at(1)) != 0), "Expected a nondegenerate line");
      for (const auto &coef : field.items()) add_double(out, coordinate(coef));
    }
  }
  return out;
}

Json decode(const std::string &type, std::string_view bytes) {
  if (type == "text") return s(ascii(s(std::string(bytes)), 8192));
  if (type == "bytea") {
    check(bytes.size() <= 8192, "Bytea result exceeds the original transport domain");
    return object({{"blob", s(QByteArrayView(bytes.data(), bytes.size()).toByteArray().toHex().toStdString())}});
  }
  if (type == "uuid") {
    check(bytes.size() == 16, "UUID result is not 128 bits");
    const auto h = QByteArrayView(bytes.data(), bytes.size()).toByteArray().toHex().toStdString();
    return object({{"uuid", s(h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20))}});
  }
  Cursor in{bytes};
  Json value;
  bool wrap = false;
  if (type == "bool") { const auto v = in.read<std::uint8_t>(); check(v <= 1, "Malformed Boolean result"); value = b(v != 0); }
  else if (type == "int2") value = Json::number(in.read<std::int16_t>());
  else if (type == "int4") value = Json::number(in.read<std::int32_t>());
  else if (type == "int8") value = Json::number(in.read<std::int64_t>());
  else if (type == "float4") value = Json::real(std::bit_cast<float>(in.read<std::uint32_t>()));
  else if (type == "float8") value = Json::real(in.get_double());
  else {
    wrap = true;
    if (type == "date") value = s(date_text(in.read<std::int32_t>()));
    else if (type == "time") value = s(time_text(in.read<std::int64_t>()));
    else if (type == "timestamp" || type == "timestamptz") {
      const auto ts = in.read<std::int64_t>();
      const auto days = ts / day_us - (ts % day_us < 0 ? 1 : 0);
      value = s(date_text(days) + " " + time_text(ts - days * day_us) + (type == "timestamptz" ? "+00" : ""));
    } else if (type == "interval") {
      const auto us = in.read<std::int64_t>(); const auto days = in.read<std::int32_t>(); const auto months = in.read<std::int32_t>();
      value = object({{"months", Json::number(months)}, {"days", Json::number(days)}, {"microseconds", Json::number(us)}});
    } else if (type == "point") value = at_point(in);
    else {
      value = Json::array();
      if (type == "line") for (int i = 0; i < 3; ++i) value.push(Json::real(in.get_double()));
      else {
        check(type == "box" || type == "lseg" || type == "circle", "Unknown typed PostgreSQL result");
        value.push(at_point(in));
        value.push(type == "circle" ? Json::real(in.get_double()) : at_point(in));
      }
    }
  }
  check(in.bytes.empty(), "Unconsumed PostgreSQL binary result bytes");
  return wrap ? object({{type, value}}) : value;
}

Json domain_values(const std::string &type) {
  static const std::map<std::string, std::string> values{
    {"bool", R"([false,true])"},
    {"int2", R"([-16,-7,-2,-1,0,1,2,5,10,16,31,127,32767,-32768])"},
    {"int4", R"([-16,-7,-2,-1,0,1,2,5,10,16,31,127,32767,-32768])"},
    {"int8", R"([-16,-7,-2,-1,0,1,2,5,10,16,31,127,32767,-32768])"},
    {"float4", R"([-16.0,-2.5,-1.0,-0.5,0.0,0.125,0.5,1.0,1.5,2.0,8.0,16.0])"},
    {"float8", R"([-16.0,-2.5,-1.0,-0.5,0.0,0.125,0.5,1.0,1.5,2.0,8.0,16.0])"},
    {"text", R"(["","a","abc","aba","A","  a ","-7","001","ab ab","\\x00","<x>",",","ABC","1.25","' SELECT 1 --"])"},
    {"bytea", R"([{"blob":""},{"blob":"00"},{"blob":"61"},{"blob":"6162"},{"blob":"616261"},{"blob":"ff"},{"blob":"808001"},{"blob":"000102ff"}])"},
    {"date", R"([{"date":"1900-01-01"},{"date":"1999-12-31"},{"date":"2000-01-01"},{"date":"2000-02-29"},{"date":"2001-03-15"},{"date":"2024-02-29"},{"date":"2024-03-01"}])"},
    {"time", R"([{"time":"00:00:00"},{"time":"00:00:00.001"},{"time":"12:59:59"},{"time":"13:00:00.5"},{"time":"23:59:59.999999"},{"time":"15:25:10.125"}])"},
    {"timestamp", R"([{"timestamp":"1999-12-31 23:59:59.999999"},{"timestamp":"2000-01-01 00:00:00"},{"timestamp":"2000-02-29 17:11:21"},{"timestamp":"2024-02-29 17:30:59"},{"timestamp":"2025-03-05 01:02:03.125"}])"},
    {"timestamptz", R"([{"timestamptz":"1999-12-31 23:59:59.999999+00"},{"timestamptz":"2000-01-01 00:00:00+00"},{"timestamptz":"2000-02-29 17:11:21+00"},{"timestamptz":"2024-02-29 17:30:59+00"},{"timestamptz":"2025-03-05 01:02:03.125+00"}])"},
    {"interval", R"([{"interval":{"months":0,"days":0,"microseconds":0}},{"interval":{"months":1,"days":0,"microseconds":0}},{"interval":{"months":0,"days":30,"microseconds":0}},{"interval":{"months":0,"days":-1,"microseconds":60000000}},{"interval":{"months":-2,"days":2,"microseconds":-50001}},{"interval":{"months":0,"days":1,"microseconds":3}}])"},
    {"uuid", R"([{"uuid":"00000000-0000-0000-0000-000000000000"},{"uuid":"00000000-0000-0000-0000-000000000001"},{"uuid":"12345678-1234-5678-9abc-123456789abc"},{"uuid":"ffffffff-ffff-ffff-ffff-ffffffffffff"},{"uuid":"12345678-1234-5678-9abc-123456789abd"}])"},
    {"point", R"([{"point":[0,0]},{"point":[1,2]},{"point":[-1,2]},{"point":[2,0]},{"point":[2,2]},{"point":[-3,-1]},{"point":[1.5,2.5]}])"},
    {"lseg", R"([{"lseg":[[0,0],[1,1]]},{"lseg":[[1,1],[0,0]]},{"lseg":[[0,1],[1,0]]},{"lseg":[[0,0],[0,3]]},{"lseg":[[2,3],[-2,3]]},{"lseg":[[0,0],[0,0]]}])"},
    {"box", R"([{"box":[[1,1],[0,0]]},{"box":[[3,3],[0,0]]},{"box":[[1,2],[-1,1]]},{"box":[[1,1],[1,1]]},{"box":[[2,2],[1,1]]},{"box":[[-1,-1],[-3,-2]]}])"},
    {"line", R"([{"line":[1,0,0]},{"line":[0,1,0]},{"line":[1,1,-2]},{"line":[2,2,-4]},{"line":[0,1,2]},{"line":[-1,-2,1]}])"},
    {"circle", R"([{"circle":[[0,0],0]},{"circle":[[0,0],2]},{"circle":[[1,1],2]},{"circle":[[0,0],4]},{"circle":[[2,2],0.5]},{"circle":[[-3,-4],1]}])"}
  };
  return Json::parse(values.at(type));
}
} // namespace v5::relational_reference::pg_cohort

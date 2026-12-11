#pragma once

#include <QDate>
#include <json/json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>

namespace terminal_typed {
using J = Json::Value;
enum class Law { segment_distance, julian_date, euler_totient };

inline std::optional<Law> select(const J &policy, const J &candidate, const J &descriptor) {
  if (policy.isNull()) return std::nullopt;
  if (policy["schema"] != "unllm.terminal-typed-expectations/1")
    throw std::runtime_error("Unsupported typed expectation policy");
  const auto &signature = descriptor["signature"];
  const auto &arguments = signature["arguments"];
  const auto &declared = signature["result"];
  const auto &operation = descriptor["operation"];
  const auto sql = signature["schema"] == "unllm.relational-sql-signature/1" &&
                   signature["kind"] == "scalar" && declared["role"] == "result";
  if (policy["segment_distance"].asBool() && candidate["family"] == "postgresql" &&
      operation == "lseg_distance" && sql && arguments.size() == 2 &&
      arguments[0u]["role"] == "left" && arguments[1u]["role"] == "right" &&
      arguments[0u]["type"] == "lseg" && arguments[1u]["type"] == "lseg" &&
      declared["type"] == "float8")
    return Law::segment_distance;
  if (policy["julian_date"].asBool() && candidate["family"] == "duckdb" &&
      operation == "julian" && sql && arguments.size() == 1 &&
      arguments[0u]["role"] == "ts" && arguments[0u]["type"] == "DATE" &&
      declared["type"] == "DOUBLE")
    return Law::julian_date;
  const auto &pari = policy["euler_totient"];
  const auto &scope = candidate["profile"]["scope"];
  if (candidate["family"] == "pari" && operation == "euler_totient" &&
      descriptor["standard_anchor"] == "pari:euler_totient" &&
      descriptor["standard_sha256"] == pari["standard_sha256"] &&
      arguments.size() == 1 && arguments[0u].isArray() && arguments[0u].size() == 1 &&
      arguments[0u][0u] == "integer" && signature["required"] == 1 &&
      signature["values"].size() == 1 && signature["values"][0u].isArray() &&
      signature["values"][0u].size() == 1 && signature["values"][0u][0u] == "integer" &&
      scope.isObject() && scope["argument_type"] == "PARI GEN t_INT" &&
      scope["result_type"] == "PARI GEN t_INT" && scope["exclude_zero"] == false &&
      scope["minimum"] == pari["minimum"] && scope["maximum"] == pari["maximum"] &&
      pari["minimum"] == -32 && pari["maximum"] == 96 && pari["zero"] == 2)
    return Law::euler_totient;
  return std::nullopt;
}

using Point = std::array<long double, 2>;
using Segment = std::array<Point, 2>;
inline Point delta(Point p, Point q) { return {p[0] - q[0], p[1] - q[1]}; }
inline long double dot(Point p, Point q) { return p[0] * q[0] + p[1] * q[1]; }
inline long double orient(Point a, Point b, Point c) {
  const auto u = delta(b, a), v = delta(c, a);
  return u[0] * v[1] - u[1] * v[0];
}
inline Segment segment(const J &value) {
  const auto &tag = value["lseg"];
  if (!tag.isArray() || tag.size() != 2) throw std::runtime_error("Segment model requires two endpoints");
  Segment out{};
  for (unsigned i = 0; i < 2; ++i) {
    if (!tag[i].isArray() || tag[i].size() != 2) throw std::runtime_error("Segment endpoint arity differs");
    for (unsigned j = 0; j < 2; ++j) {
      if (!tag[i][j].isNumeric() || !std::isfinite(tag[i][j].asDouble()) ||
          std::abs(tag[i][j].asDouble()) > 1000000)
        throw std::runtime_error("Segment coordinate exceeds model domain");
      out[i][j] = tag[i][j].asDouble();
    }
  }
  return out;
}
inline long double point_distance(Point p, const Segment &s) {
  const auto d = delta(s[1], s[0]), off = delta(p, s[0]);
  const auto squared = dot(d, d);
  const auto t = squared == 0 ? 0 : std::clamp(dot(off, d) / squared, 0.L, 1.L);
  return std::hypot(off[0] - t * d[0], off[1] - t * d[1]);
}
inline double distance(const Segment &a, const Segment &b) {
  const auto ab0 = orient(a[0], a[1], b[0]), ab1 = orient(a[0], a[1], b[1]);
  const auto ba0 = orient(b[0], b[1], a[0]), ba1 = orient(b[0], b[1], a[1]);
  const auto opposite = [](long double x, long double y) {
    return (x < 0 && y > 0) || (x > 0 && y < 0);
  };
  if (opposite(ab0, ab1) && opposite(ba0, ba1)) return 0;
  return std::min({point_distance(a[0], b), point_distance(a[1], b),
                   point_distance(b[0], a), point_distance(b[1], a)});
}

inline J evaluate(Law law, const J &arguments, const J &policy) {
  if (law == Law::segment_distance && arguments.size() == 2)
    return distance(segment(arguments[0u]), segment(arguments[1u]));
  if (law == Law::julian_date && arguments.size() == 1 && arguments[0u]["date"].isString()) {
    const auto raw = QString::fromStdString(arguments[0u]["date"].asString());
    const auto date = QDate::fromString(raw, Qt::ISODate);
    if (!date.isValid() || date.year() < 1 || date.year() > 9999 || date.toString(Qt::ISODate) != raw)
      throw std::runtime_error("Julian reference expects a Gregorian DATE");
    return static_cast<double>(date.toJulianDay());
  }
  if (law == Law::euler_totient && arguments.size() == 1 && arguments[0u].type() == Json::intValue) {
    const auto &profile = policy["euler_totient"];
    const auto x = arguments[0u].asInt64();
    if (x < profile["minimum"].asInt() || x > profile["maximum"].asInt())
      throw std::runtime_error("Totient reference exceeds the signed interval");
    if (x == 0) return profile["zero"].asInt();
    const auto n = static_cast<int>(std::abs(x));
    int coprime = 0;
    for (int divisor = 1; divisor <= n; ++divisor) coprime += std::gcd(n, divisor) == 1;
    return coprime;
  }
  throw std::runtime_error("Reference arguments have the wrong ordered types");
}
} // namespace terminal_typed

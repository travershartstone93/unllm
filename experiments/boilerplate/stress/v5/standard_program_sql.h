#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <initializer_list>
#include <stdexcept>

#ifdef UNLLM_SQL_FILE_RUNTIME
#include <QDate>
#include <QFile>
#include <QTemporaryFile>
#include <QStringDecoder>
#include <arpa/inet.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <json/json.h>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#endif

namespace unllm::standard_program::sql {
inline constexpr auto schema = "unllm.relational-sql-signature/1";
inline constexpr int max_file_bytes = 65536, max_rows = 64, max_id_bytes = 96;
inline constexpr int max_text_bytes = 1024, max_result_text_bytes = 8192, max_list_elements = 32;
inline constexpr int postgres_magnitude = 1000000;

enum class Domain { postgres_strict, duckdb_literal, duckdb_grid };
enum class Scalar { boolean, int2, int4, int8, hugeint, float4, float8, floating, text, blob,
                    date, time, timestamp, timestamptz, interval, duck_interval, point, box,
                    circle, lseg, line, inet, cidr, numeric };
struct Type {
  Scalar scalar;
  bool list;
  unsigned fixed_extent = 0;
};
struct Signature {
  QVector<Type> arguments;
  Type result{Scalar::boolean, false};
  Domain domain{};
  int input_text_bytes = max_text_bytes;
  int list_elements = max_list_elements;
  int magnitude = 0;
  int series_length = 0;
};

inline void check(bool ok, const char *message) {
  if (!ok) throw std::runtime_error(message);
}

inline bool fields(const QJsonObject &object, std::initializer_list<const char *> names) {
  if (object.size() != static_cast<qsizetype>(names.size())) return false;
  return std::all_of(names.begin(), names.end(), [&](auto name) { return object.contains(name); });
}

inline int bound(const QJsonObject &object, const char *key, int max) {
  const auto n = object[key].toInt(-1);
  check(n >= 1 && n <= max, "Invalid relational SQL domain limit");
  return n;
}

inline Type type_from(QString name, Domain profile, bool result) {
  name = name.toLower();
  const bool list = name.endsWith("[]");
  if (list) name.chop(2);
  if (profile == Domain::postgres_strict) {
    check(!list, "PostgreSQL SQL lists are outside the reviewed transport");
    if (name == "bool") return {Scalar::boolean, false};
    if (name == "int2") return {Scalar::int2, false};
    if (name == "int4") return {Scalar::int4, false};
    if (name == "int8") return {Scalar::int8, false};
    if (name == "float4") return {Scalar::float4, false};
    if (name == "float8") return {Scalar::float8, false};
    if (name == "text") return {Scalar::text, false};
    if (name == "bytea") return {Scalar::blob, false};
    if (name == "date") return {Scalar::date, false};
    if (name == "time") return {Scalar::time, false};
    if (name == "timestamp") return {Scalar::timestamp, false};
    if (name == "timestamptz") return {Scalar::timestamptz, false};
    if (name == "interval") return {Scalar::interval, false};
    if (name == "point") return {Scalar::point, false};
    if (name == "box") return {Scalar::box, false};
    if (name == "circle") return {Scalar::circle, false};
    if (name == "lseg") return {Scalar::lseg, false};
    if (name == "line") return {Scalar::line, false};
    if (name == "inet") return {Scalar::inet, false};
    if (name == "cidr") return {Scalar::cidr, false};
    if (name == "numeric") return {Scalar::numeric, false};
  } else {
    if (!list && name == "boolean") return {Scalar::boolean, false};
    if (name == "integer") return {Scalar::int4, list};
    if (!list && name == "bigint") return {Scalar::int8, false};
    if (!list && result && name == "hugeint") return {Scalar::hugeint, false};
    if (name == "double") return {Scalar::floating, list};
    if (name == "varchar") return {Scalar::text, list};
    if (!list && name == "date") return {Scalar::date, false};
    if (!list && name == "time") return {Scalar::time, false};
    if (!list && name == "timestamp") return {Scalar::timestamp, false};
    if (profile == Domain::duckdb_grid && !list && name == "interval")
      return {Scalar::duck_interval, false};
    if (profile == Domain::duckdb_grid && !list && name == "double[3]")
      return {Scalar::floating, false, 3};
  }
  throw std::runtime_error("Unsupported type in the reviewed relational SQL transport: " + name.toStdString());
}

inline bool bounded_complete_series_profile(const QJsonObject &domain) {
  // The expanded evidence describes a larger mathematical model. Only its
  // bounded, nonempty, complete-column portion is admitted to the file wire.
  return fields(domain, {"arity", "kind", "maximum_nested_collection_length", "maximum_scalar_absolute_numeric",
                        "maximum_series_length", "maximum_text_bytes", "units", "expanding_domain",
                        "empty_series", "null_policy", "row_alignment", "series_reference", "unspecified"}) &&
      domain["kind"].toString() == "aggregate" &&
      domain["empty_series"].toString() == "Outside native file ABI" &&
      domain["null_policy"].toString() == "Skip incomplete rows within the model; require sampled positives before transport" &&
      domain["row_alignment"].toString() == "Compare equal-length columns by row in declared argument order" &&
      domain["series_reference"].toString() == "Nonempty aligned binary64 series of at most 16 rows, finite magnitudes at most 128. Use only complete pairs; skip nulls. Empty transport, degenerate results and overflow are outside observed positive claims." &&
      domain["unspecified"].toString() == "SQL edge refusals, degeneracy, overflow and range beyond the bounded cases need candidate qualification" &&
      bound(domain, "maximum_series_length", 16) <= 16 &&
      bound(domain, "maximum_scalar_absolute_numeric", 128) <= 128;
}

inline Signature signature_from(const QJsonObject &object) {
  const auto kind = object["kind"].toString();
  check(fields(object, {"schema", "kind", "arguments", "result", "domain"}) &&
            object["schema"].toString() == schema && (kind == "scalar" || kind == "aggregate") &&
            object["arguments"].isArray(), "Invalid relational SQL signature");
  const auto args = object["arguments"].toArray();
  const auto domain = object["domain"].toObject();
  check(!args.isEmpty() && args.size() <= 8 && domain["arity"].toInt(-1) == args.size(),
        "Relational SQL signature arity differs");
  Signature signature;
  if (fields(domain, {"arity", "basis", "strict"})) {
    check(domain["basis"].toString() == "ordered_signed_scalar_signature_and_bounded_reference" &&
              kind == "scalar" && domain["strict"].isBool() && domain["strict"].toBool() && args.size() <= 6,
          "Unsupported PostgreSQL SQL domain");
    signature.domain = Domain::postgres_strict;
    signature.magnitude = postgres_magnitude;
  } else if (fields(domain, {"arity", "profile", "effect_and_domain_scope", "limits"})) {
    check(kind == "scalar" &&
              domain["profile"].toString() == "literal fixed scalar SQL argument types; exact supported value encoding" &&
              !domain["effect_and_domain_scope"].toString().isEmpty(), "Unsupported literal DuckDB SQL domain");
    const auto limits = domain["limits"].toObject();
    check(fields(limits, {"max_collection_depth", "max_list_elements", "max_string_bytes"}),
          "Missing literal DuckDB SQL limits");
    signature.domain = Domain::duckdb_literal;
    (void)bound(limits, "max_collection_depth", 8);
    signature.input_text_bytes = std::min(max_text_bytes, bound(limits, "max_string_bytes", 4096));
    signature.list_elements = std::min(max_list_elements, bound(limits, "max_list_elements", 64));
  } else {
    const bool complete_series = bounded_complete_series_profile(domain);
    check((fields(domain, {"arity", "kind", "maximum_nested_collection_length", "maximum_scalar_absolute_numeric",
                          "maximum_series_length", "maximum_text_bytes", "units", "expanding_domain"}) ||
           complete_series) &&
              domain["kind"].toString() == kind && !domain["units"].toString().isEmpty() &&
              !domain["expanding_domain"].toString().isEmpty(), "Unsupported DuckDB SQL grid domain");
    signature.domain = Domain::duckdb_grid;
    signature.input_text_bytes = bound(domain, "maximum_text_bytes", max_text_bytes);
    signature.list_elements = bound(domain, "maximum_nested_collection_length", max_list_elements);
    signature.magnitude = bound(domain, "maximum_scalar_absolute_numeric", postgres_magnitude);
    const auto series_limit = bound(domain, "maximum_series_length", 64);
    if (kind == "aggregate") signature.series_length = series_limit;
    if (complete_series) {
      check(args.size() <= 2 && object["result"].toObject()["type"].toString() == "DOUBLE",
            "Unexpected result in the complete-column SQL profile");
      for (const auto &part : args)
        check(part.toObject()["type"].toString() == "DOUBLE", "Complete-column SQL profile requires DOUBLE inputs");
    }
  }

  static const QRegularExpression role_syntax(R"([A-Za-z][A-Za-z0-9_]{0,95}\z)");
  QSet<QString> roles;
  for (const auto &part : args) {
    const auto slot = part.toObject();
    const auto role = slot["role"].toString();
    check(fields(slot, {"role", "type"}) && role_syntax.match(role, 0, QRegularExpression::NormalMatch,
              QRegularExpression::AnchorAtOffsetMatchOption).hasMatch() && !roles.contains(role),
          "Invalid or repeated relational SQL input role");
    roles.insert(role);
    signature.arguments.push_back(type_from(slot["type"].toString(), signature.domain, false));
  }
  const auto result = object["result"].toObject();
  check(fields(result, {"role", "type"}) && result["role"].toString() == "result",
        "Invalid relational SQL result role");
  signature.result = type_from(result["type"].toString(), signature.domain, true);
  return signature;
}

inline bool integer_list_overlap_wire(const Signature &signature) {
  const auto integer_list=[](Type type){return type.list && !type.fixed_extent && type.scalar==Scalar::int4;};
  return signature.domain==Domain::duckdb_grid && signature.arguments.size()==2 &&
      std::all_of(signature.arguments.begin(),signature.arguments.end(),integer_list) &&
      !signature.series_length && !signature.result.list && signature.result.scalar==Scalar::boolean &&
      signature.magnitude>=1 && 2*signature.magnitude>signature.list_elements;
}

#ifdef UNLLM_SQL_FILE_RUNTIME
using Wire = ::Json::Value;

inline const Wire &tagged(const Wire &value, const char *tag) {
  check(value.isObject() && value.size() == 1 && value.isMember(tag), "Invalid relational SQL value tag");
  return value[tag];
}

inline void date(const QString &text) {
  const auto parsed = QDate::fromString(text, Qt::ISODate);
  check(text.size() == 10 && parsed.year() >= 1 && parsed.year() <= 9999 &&
            parsed.toString(Qt::ISODate) == text, "Invalid Gregorian date in relational SQL value");
}

inline void time(const QString &text) {
  static const QRegularExpression syntax(R"(^(?:[01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9](?:\.[0-9]{1,6})?\z)");
  check(syntax.match(text).hasMatch(), "Invalid relational SQL time");
}

inline double finite(const Wire &value, int magnitude) {
  check(value.isNumeric() && std::isfinite(value.asDouble()) &&
            (magnitude == 0 || std::abs(value.asDouble()) <= magnitude), "Relational SQL number exceeds its domain");
  return value.asDouble();
}

inline std::int64_t integer(const Wire &value, std::int64_t minimum, std::int64_t maximum) {
  check((value.type() == ::Json::intValue || value.type() == ::Json::uintValue) && value.isInt64(),
        "Expected an exact signed relational SQL integer");
  const auto number = value.asInt64();
  check(number >= minimum && number <= maximum, "Relational SQL integer exceeds its domain");
  return number;
}

inline void point(const Wire &value, int magnitude) {
  check(value.isArray() && value.size() == 2, "Relational SQL point needs two coordinates");
  (void)finite(value[0], magnitude);
  (void)finite(value[1], magnitude);
}

inline void hugeint(const Wire &value) {
  const auto &tag = tagged(value, "integer");
  check(tag.isString(), "Relational SQL HUGEINT requires exact decimal text");
  const auto raw = tag.asString();
  std::string_view digits(raw);
  const bool negative = !digits.empty() && digits.front() == '-';
  if (negative) digits.remove_prefix(1);
  const std::string_view limit = negative ? "170141183460469231731687303715884105728" :
                                             "170141183460469231731687303715884105727";
  check(!digits.empty() && (digits.front() != '0' || (!negative && digits.size() == 1)) &&
            digits.find_first_not_of("0123456789") == digits.npos &&
            (digits.size() < limit.size() || (digits.size() == limit.size() && digits <= limit)),
        "Relational SQL HUGEINT is outside signed 128-bit range");
}

inline QString bounded_text(const Wire &value, const char *tag, std::size_t max) {
  const auto &item = tagged(value, tag);
  check(item.isString(), "Relational SQL tag requires text");
  const auto bytes = item.asString();
  check(bytes.size() <= max && bytes.find('\0') == bytes.npos, "Relational SQL tagged text exceeds its domain");
  return QString::fromStdString(bytes);
}

inline void network(const Wire &value, bool cidr) {
  const auto raw = bounded_text(value, cidr ? "cidr" : "inet", 64);
  const auto address = raw.section('/', 0, 0);
  const bool ipv6 = address.contains(':');
  const int bits = ipv6 ? 128 : 32;
  int prefix = bits;
  if (raw.contains('/')) {
    static const QRegularExpression syntax(R"(^[0-9]{1,3}\z)");
    const auto suffix = raw.section('/', 1);
    check(syntax.match(suffix).hasMatch(), "Invalid relational SQL network prefix");
    prefix = suffix.toInt();
    check(prefix <= bits, "Relational SQL network prefix exceeds address width");
  }
  std::array<unsigned char, 16> packed{};
  check(::inet_pton(ipv6 ? AF_INET6 : AF_INET, address.toLatin1().constData(), packed.data()) == 1,
        "Relational SQL network requires a numeric address");
  if (cidr)
    for (int bit = prefix; bit < bits; ++bit)
      check(!(packed[bit / 8] & (0x80 >> (bit % 8))), "Relational SQL CIDR has nonzero host bits");
}

inline void decimal(const Wire &value, bool output) {
  static const QRegularExpression input(R"(^-?[0-9]{1,12}(?:\.[0-9]{1,10})?\z)");
  static const QRegularExpression result(R"(^-?[0-9]{1,260}(?:\.[0-9]{1,96})?\z)");
  check((output ? result : input).match(bounded_text(value, "decimal", output ? 358 : 24)).hasMatch(),
        "Relational SQL decimal is outside the exact text encoding");
}

inline void duck_interval(const Wire &value, bool output) {
  static const QRegularExpression input(R"(^-?(?:[0-9]|1[0-6]) (?:day|hour|minute|second)s?\z)");
  static const QRegularExpression result(
      R"(^(?:-?[0-9]{1,9} years?(?: |\z))?(?:-?[0-9]{1,2} months?(?: |\z))?(?:-?[0-9]{1,10} days?(?: |\z))?(?:-?[0-9]{2,10}:[0-5][0-9]:[0-5][0-9](?:\.[0-9]{1,6})?)?\z)");
  const auto text = bounded_text(value, "interval", 64);
  check(!text.isEmpty() && !text.endsWith(' ') && (output ? result : input).match(text).hasMatch(),
        "Relational SQL interval is outside the DuckDB text encoding");
}

inline void value_from(const Wire &value, Type type, const Signature &signature, bool output,
                       bool allow_empty_list = false) {
  if (type.list || type.fixed_extent) {
    const auto &items = tagged(value, type.fixed_extent ? "array" : "list");
    check(items.isArray() && (!items.empty() || (allow_empty_list && type.list && !type.fixed_extent)) && (type.fixed_extent ?
              items.size() == type.fixed_extent && (output || type.fixed_extent <= static_cast<unsigned>(signature.list_elements)) :
              items.size() <= static_cast<unsigned>(output ? 512 : signature.list_elements)),
          "Relational SQL list exceeds its admitted extent");
    for (const auto &item : items) {
      if (type.scalar == Scalar::floating)
        check(item.type() == ::Json::realValue, "SQL DOUBLE list requires native floating-point elements");
      value_from(item, {type.scalar, false}, signature, output);
    }
    return;
  }
  const auto magnitude = output ? 0 : signature.magnitude;
  switch (type.scalar) {
  case Scalar::boolean:
    check(value.isBool(), "Expected a relational SQL Boolean");
    return;
  case Scalar::int2:
  case Scalar::int4:
  case Scalar::int8: {
    const auto minimum = type.scalar == Scalar::int2 ? INT16_MIN : type.scalar == Scalar::int4 ? INT32_MIN : INT64_MIN;
    const auto maximum = type.scalar == Scalar::int2 ? INT16_MAX : type.scalar == Scalar::int4 ? INT32_MAX : INT64_MAX;
    const auto x = integer(value, minimum, maximum);
    check(magnitude == 0 || (x >= -magnitude && x <= magnitude),
          "Relational SQL integer exceeds its domain");
    return;
  }
  case Scalar::hugeint:
    // Original SQL references use signed JSON integers for the smaller values.
    if (value.type() == ::Json::intValue || value.type() == ::Json::uintValue)
      check(value.isInt64(), "Relational SQL HUGEINT needs an exact signed integer");
    else hugeint(value);
    return;
  case Scalar::float4:
    check(std::abs(finite(value, magnitude)) <= std::numeric_limits<float>::max(),
          "Relational SQL float4 exceeds binary32 range");
    return;
  case Scalar::float8:
    (void)finite(value, magnitude);
    return;
  case Scalar::floating:
    // The bounded original DuckDB grid observes exact integer scalar operands
    // alongside double operands. Lists still need one native element type.
    check(value.type() == ::Json::realValue ||
              (!output && signature.domain == Domain::duckdb_grid &&
               (value.type() == ::Json::intValue || value.type() == ::Json::uintValue) && value.isInt64()),
          "Expected a relational SQL floating-point value");
    (void)finite(value, magnitude);
    return;
  case Scalar::text: {
    check(value.isString(), "Expected relational SQL text");
    const auto bytes = value.asString();
    check(bytes.size() <= static_cast<unsigned>(output ? max_result_text_bytes : signature.input_text_bytes) &&
              bytes.find('\0') == bytes.npos, "Relational SQL text exceeds its domain");
    if (signature.domain == Domain::postgres_strict)
      check(std::all_of(bytes.begin(), bytes.end(), [](unsigned char c) { return c < 128; }),
            "PostgreSQL SQL text requires ASCII");
    return;
  }
  case Scalar::blob: {
    const auto &hex = tagged(value, "blob");
    check(hex.isString(), "Expected hexadecimal relational SQL bytes");
    const auto text = hex.asString();
    check(text.size() <= static_cast<unsigned>(2 * (output ? max_result_text_bytes : signature.input_text_bytes)) &&
              text.size() % 2 == 0 && text.find_first_not_of("0123456789abcdefABCDEF") == text.npos,
          "Invalid relational SQL byte encoding");
    return;
  }
  case Scalar::interval: {
    const auto &parts = tagged(value, "interval");
    check(parts.isObject() && parts.size() == 3 && parts.isMember("months") &&
              parts.isMember("days") && parts.isMember("microseconds"), "Invalid relational SQL interval");
    (void)integer(parts["months"], output ? INT32_MIN : -12000, output ? INT32_MAX : 12000);
    (void)integer(parts["days"], output ? INT32_MIN : -100000, output ? INT32_MAX : 100000);
    (void)integer(parts["microseconds"], output ? INT64_MIN : -86400000000000LL,
                 output ? INT64_MAX : 86400000000000LL);
    return;
  }
  case Scalar::point:
    point(tagged(value, "point"), magnitude);
    return;
  case Scalar::line: {
    const auto &items = tagged(value, "line");
    check(items.isArray() && items.size() == 3, "Relational SQL line requires three coefficients");
    const auto a = finite(items[0], magnitude), b = finite(items[1], magnitude);
    (void)finite(items[2], magnitude);
    check(a != 0 || b != 0, "Relational SQL line is degenerate");
    return;
  }
  case Scalar::inet:
  case Scalar::cidr:
    network(value, type.scalar == Scalar::cidr);
    return;
  case Scalar::numeric:
    decimal(value, output);
    return;
  case Scalar::duck_interval:
    duck_interval(value, output);
    return;
  case Scalar::box:
  case Scalar::lseg:
  case Scalar::circle: {
    const bool circle = type.scalar == Scalar::circle;
    const auto &items = tagged(value, circle ? "circle" : type.scalar == Scalar::lseg ? "lseg" : "box");
    check(items.isArray() && items.size() == 2, "Malformed relational SQL geometry");
    point(items[0], magnitude);
    if (circle) check(finite(items[1], magnitude) >= 0, "Relational SQL circle radius is negative");
    else point(items[1], magnitude);
    return;
  }
  case Scalar::date:
  case Scalar::time:
  case Scalar::timestamp:
  case Scalar::timestamptz: {
    const auto kind = type.scalar;
    const auto &item = tagged(value, kind == Scalar::date ? "date" : kind == Scalar::time ? "time" :
                                      kind == Scalar::timestamp ? "timestamp" : "timestamptz");
    check(item.isString() && item.asString().size() <= 64, "Malformed relational SQL temporal value");
    auto text = QString::fromStdString(item.asString());
    if (kind == Scalar::date) date(text);
    else if (kind == Scalar::time) time(text);
    else {
      if (kind == Scalar::timestamptz) {
        check(text.endsWith("+00") || text.endsWith('Z'), "Relational SQL timestamp requires UTC");
        text.chop(text.endsWith('Z') ? 1 : 3);
      }
      check(text.size() >= 19 && (text[10] == u' ' || text[10] == u'T'), "Invalid relational SQL timestamp");
      date(text.left(10));
      time(text.mid(11));
    }
    return;
  }
  }
}

inline void validate_series(const Wire &arguments, const Signature &signature) {
  unsigned length = 0;
  for (unsigned i = 0; i < arguments.size(); ++i) {
    const auto &column = tagged(arguments[i], "series");
    check(column.isArray() && !column.empty() && column.size() <= static_cast<unsigned>(signature.series_length) &&
              (length == 0 || column.size() == length), "Invalid or unequal relational SQL series extents");
    length = column.size();
    for (const auto &value : column) value_from(value, signature.arguments[i], signature, false);
  }
}

struct Rows {
  QStringList ids;
  QSet<QString> strict_nulls;
};

inline Rows validate_file(const QByteArray &file, const Signature &signature, const Rows *previous = nullptr,
                          Wire *decoded = nullptr, bool permit_empty_lists = false) {
  const bool output = previous != nullptr;
  const auto max_bytes = output ? 1048576 : max_file_bytes;
  check(file.size() <= max_bytes, "Relational SQL file exceeds the reviewed byte limit");
  QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
  (void)decoder(file);
  check(!decoder.hasError(), "Invalid relational SQL JSON encoding");
  ::Json::CharReaderBuilder options;
  ::Json::CharReaderBuilder::strictMode(&options.settings_);
  options["rejectDupKeys"] = true;
  options["stackLimit"] = 28;
  const std::unique_ptr<::Json::CharReader> parser(options.newCharReader());
  Wire document;
  std::string errors;
  check(parser->parse(file.constData(), file.constData() + file.size(), &document, &errors),
        "Invalid or repeated keys in relational SQL JSON");
  const auto wire_schema = output ? "unllm.standard-results/1" : "unllm.standard-arguments/1";
  check(document.isObject() && document.size() == 2 && document["schema"] == wire_schema &&
            document["rows"].isArray() && document["rows"].size() <= max_rows &&
            (!output || document["rows"].size() == static_cast<unsigned>(previous->ids.size())),
        "Wrong relational SQL file envelope or row count");

  Rows parsed;
  QSet<QString> seen;
  for (const auto &row : document["rows"]) {
    check(row.isObject() && row.size() == 2 && row["id"].isString(), "Invalid relational SQL row");
    const auto raw = row["id"].asString();
    const auto id = QString::fromStdString(raw);
    check(!raw.empty() && raw.size() <= max_id_bytes && raw.find('\0') == raw.npos && !seen.contains(id) &&
              (!output || id == previous->ids.at(parsed.ids.size())), "Invalid or reordered relational SQL row identity");
    seen.insert(id);
    parsed.ids.push_back(id);
    const auto &values = row[output ? "values" : "arguments"];
    check(values.isArray() && values.size() == static_cast<unsigned>(output ? 1 : signature.arguments.size()),
          "Relational SQL row arity differs");
    if (output) {
      if (previous->strict_nulls.contains(id))
        check(values[0].isNull(), "Relational SQL strict result must be NULL");
      else value_from(values[0], signature.result, signature, true, permit_empty_lists);
    } else if (signature.series_length != 0) {
      validate_series(values, signature);
    } else {
      for (unsigned i = 0; i < values.size(); ++i) {
        if (values[i].isNull() && signature.domain == Domain::postgres_strict)
          parsed.strict_nulls.insert(id);
        else value_from(values[i], signature.arguments[i], signature, false, permit_empty_lists);
      }
    }
  }
  if (decoded) *decoded = std::move(document);
  return parsed;
}

struct OverlapInput {
  QByteArray bytes;
  Rows rows;
};

inline OverlapInput lower_empty_integer_overlap(const QByteArray &file, const Signature &signature) {
  check(integer_list_overlap_wire(signature),"Empty-list projection crosses its bounded signature");
  Wire document;
  auto rows=validate_file(file,signature,nullptr,&document,true);
  bool changed=false;
  for (auto &row : document["rows"]) {
    auto &args=row["arguments"];
    for (unsigned side=0;side<2;++side) {
      auto &items=args[side]["list"];
      if (!items.empty()) continue;
      const auto &other=args[1-side]["list"];
      // Existential intersection is unchanged if an empty operand gets
      // one value absent from the other operand. For two empty lists the
      // second fill avoids the first. The reviewed bounds guarantee room.
      int value=-signature.magnitude;
      while (std::any_of(other.begin(),other.end(),[&](const auto &item){return item.asInt64()==value;})) ++value;
      check(value<=signature.magnitude,"No in-domain value for the empty list");
      items.append(value);
      changed=true;
    }
  }
  if (!changed) return {file,std::move(rows)};
  ::Json::StreamWriterBuilder writer;
  writer["indentation"]="";
  const auto bytes=QByteArray::fromStdString(::Json::writeString(writer,document));
  (void)validate_file(bytes,signature);
  return {bytes,std::move(rows)};
}

enum class ElementLift { scalar, singleton };

// The service answers one Boolean per occurrence. The collection stage only
// projects the marked occurrences and keeps their input positions.
template <typename Invoke>
void filter_file(const QByteArray &bytes, const std::string &destination, const Signature &predicate,
                 ElementLift lift, bool count, Invoke invoke) {
  const bool singleton = lift == ElementLift::singleton;
  check(predicate.arguments.size()==2 && predicate.result.scalar==Scalar::boolean && !predicate.result.list &&
            !predicate.series_length &&
            (singleton ? integer_list_overlap_wire(predicate) :
              (predicate.arguments[0].scalar==Scalar::text && predicate.arguments[1].scalar==Scalar::text &&
               !predicate.arguments[0].list && !predicate.arguments[1].list)),
        "Invalid stream predicate signature");
  auto public_shape=predicate;
  public_shape.arguments[0].list=true;
  public_shape.result=count ? Type{Scalar::int4,false} : public_shape.arguments[0];
  Wire source;
  const auto original=validate_file(bytes,public_shape,nullptr,&source,true);
  auto result=Wire(::Json::objectValue);
  result["schema"]="unllm.standard-results/1";
  result["rows"]=Wire(::Json::arrayValue);
  ::Json::StreamWriterBuilder writer;
  writer["indentation"]="";
  const auto encode=[&](const Wire &wire) {
    return QByteArray::fromStdString(::Json::writeString(writer,wire));
  };
  // JSON escaping can use six bytes per input byte. Both VARCHAR operands
  // must fit in one call even after broadcasting the second argument.
  const unsigned limit=singleton ? predicate.list_elements :
      std::min(predicate.list_elements,max_file_bytes/(12*predicate.input_text_bytes+256));
  check(limit>0,"Relational SQL stream has no in-domain batch size");
  for (const auto &row : source["rows"]) {
    const auto &arguments=row["arguments"];
    const auto &elements=arguments[0]["list"];
    auto selected=Wire(::Json::arrayValue);
    for (unsigned offset=0; offset<elements.size(); offset+=limit) {
      auto batch=Wire(::Json::objectValue);
      batch["schema"]="unllm.standard-arguments/1";
      batch["rows"]=Wire(::Json::arrayValue);
      const auto end=std::min(elements.size(),offset+limit);
      for (auto i=offset;i<end;++i) {
        auto call=Wire(::Json::objectValue);
        call["id"]="element-"+std::to_string(i);
        call["arguments"]=Wire(::Json::arrayValue);
        if (singleton) {
          auto item=Wire(::Json::objectValue);
          item["list"]=Wire(::Json::arrayValue);
          item["list"].append(elements[i]);
          call["arguments"].append(item);
        } else {
          call["arguments"].append(elements[i]);
        }
        call["arguments"].append(arguments[1]);
        batch["rows"].append(call);
      }
      const auto encoded=encode(batch);
      const auto prepared=singleton ? lower_empty_integer_overlap(encoded,predicate) :
                                      OverlapInput{encoded,validate_file(encoded,predicate)};
      QTemporaryFile input, output;
      check(input.open() && input.write(prepared.bytes)==prepared.bytes.size() && input.flush() && output.open(),
            "Failed to stage a stream predicate batch");
      const auto input_path=QFile::encodeName(input.fileName());
      const auto output_path=QFile::encodeName(output.fileName());
      input.close();
      output.close();
      invoke(input_path.constData(),output_path.constData());
      check(std::filesystem::is_regular_file(std::filesystem::symlink_status(output_path.constData())),
            "Stream predicate replaced its output file type");
      QFile response(output.fileName());
      check(response.open(QIODevice::ReadOnly) && response.size()<=1048576,
            "Stream predicate output exceeded its file boundary");
      Wire mask;
      (void)validate_file(response.readAll(),predicate,&prepared.rows,&mask);
      for (auto i=offset;i<end;++i)
        if (mask["rows"][i-offset]["values"][0].asBool()) selected.append(elements[i]);
    }
    auto answer=Wire(::Json::objectValue);
    answer["id"]=row["id"];
    answer["values"]=Wire(::Json::arrayValue);
    if (count) {
      answer["values"].append(selected.size());
    } else {
      auto list=Wire(::Json::objectValue);
      list["list"]=std::move(selected);
      answer["values"].append(list);
    }
    result["rows"].append(answer);
  }
  const auto content=encode(result);
  (void)validate_file(content,public_shape,&original,nullptr,true);
  QFile output(QFile::decodeName(destination.c_str()));
  check(output.open(QIODevice::WriteOnly | QIODevice::Truncate) && output.write(content)==content.size() && output.flush(),
        "Could not write the staged collection");
}
#endif
} // namespace unllm::standard_program::sql

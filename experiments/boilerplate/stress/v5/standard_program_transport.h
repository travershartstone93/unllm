#pragma once

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QStringList>
#include <QVector>
#include <cmath>
#include <initializer_list>
#include <numeric>
#include <stdexcept>

namespace unllm::standard_program {
inline constexpr auto input_schema = "unllm.standard-arguments/1";
inline constexpr auto output_schema = "unllm.standard-results/1";
inline constexpr qint64 max_input_bytes = 256 * 1024, max_output_bytes = 1024 * 1024;
inline constexpr qint64 exact_integer = 9007199254740992LL;
inline constexpr qsizetype max_rows = 256, max_nodes = 12000, max_text = 4096, max_slots = 32;

inline void require(bool condition, const char *description) {
  if (!condition) throw std::runtime_error(description);
}

inline bool fields(const QJsonObject &object, std::initializer_list<const char *> names) {
  if (object.size() != static_cast<qsizetype>(names.size())) return false;
  for (const auto *key : names) if (!object.contains(key)) return false;
  return true;
}

inline bool integer_value(const QJsonValue &value) {
  if (!value.isDouble()) return false;
  const auto integer = value.toInteger(exact_integer + 1);
  return integer >= -exact_integer && integer <= exact_integer;
}

inline bool data_text(const QJsonValue &value) {
  return value.isString() && value.toString().size() <= max_text && !value.toString().contains(QChar(0));
}

inline const QSet<QString> kinds{"nil", "truth", "text", "number", "integer", "list", "vector",
                                "bits", "char", "symbol", "keyword", "pair", "ratio", "complex"};

inline QString value_kind(const QJsonValue &value, qsizetype &budget, int depth = 0) {
  require(++budget <= max_nodes && depth <= 24, "Standard value exceeds the structural budget");
  if (value.isNull()) return "nil";
  if (value.isBool() && value.toBool()) return "truth";
  if (data_text(value)) return "text";
  if (value.isDouble()) {
    const auto number = value.toDouble();
    require(std::isfinite(number) && (std::trunc(number) != number || integer_value(value)),
            "Use tagged integers for exact integers outside the binary64 integer range");
    return integer_value(value) ? "integer" : "number";
  }
  const auto object = value.toObject();
  require(value.isObject() && object.size() == 1, "Expected a neutral standard data value");
  const auto it = object.constBegin();
  const auto tag = it.key();
  const auto item = it.value();
  require(kinds.contains(tag), "Unrecognized standard value tag");
  if (tag == "integer") {
    static const QRegularExpression decimal(QStringLiteral(R"(^-?(0|[1-9][0-9]{0,255})\z)"));
    require(data_text(item) && decimal.match(item.toString()).hasMatch() && item.toString() != "-0",
            "Malformed decimal integer tag");
  } else if (tag == "symbol" || tag == "keyword" || tag == "bits") {
    require(data_text(item) && (tag == "bits" || !item.toString().isEmpty()), "Malformed text tag");
    if (tag == "bits")
      for (QChar bit : item.toString()) require(bit == u'0' || bit == u'1', "Malformed bit vector");
  } else if (tag == "char") {
    const auto code = item.toInteger(-1);
    require(integer_value(item) && code >= 0 && code <= 0x10ffff && (code < 0xd800 || code > 0xdfff),
            "Expected a Unicode scalar");
  } else if (tag == "ratio") {
    const auto terms = item.toArray();
    require(item.isArray() && terms.size() == 2 && integer_value(terms[0]) && integer_value(terms[1]),
            "This transport supports reduced ratios of bounded integers");
    const auto numerator = terms[0].toInteger(), denominator = terms[1].toInteger();
    require(denominator > 0 && std::gcd(numerator, denominator) == 1, "Malformed reduced ratio");
  } else {
    const auto values = item.toArray();
    require(item.isArray() &&
                ((tag == "list" && !values.empty()) || tag == "vector" ||
                 ((tag == "pair" || tag == "complex") && values.size() == 2)), "Malformed standard value shape");
    for (const auto &member : values) {
      const auto kind = value_kind(member, budget, depth + 1);
      require(tag != "complex" || kind == "number" || kind == "integer" || kind == "ratio",
              "Expected real complex components");
    }
    if (tag == "pair") {
      const auto cdr = values[1];
      require(!cdr.isNull() && !cdr.toObject().contains("list"), "Use the canonical proper list form");
    }
  }
  return tag;
}

using Slots = QVector<QSet<QString>>;
struct Signature {
  Slots arguments;
  Slots values;
  QSet<qsizetype> nonzero;
  qsizetype required{};
};

inline Slots slots_from(const QJsonValue &value) {
  const auto rows = value.toArray();
  require(value.isArray() && rows.size() <= max_slots, "Invalid standard signature slots");
  Slots result;
  for (const auto &row : rows) {
    require(row.isArray() && !row.toArray().empty(), "Empty standard signature type choice");
    QSet<QString> accepted;
    for (const auto &kind : row.toArray()) {
      const auto name = kind.toString();
      require(kinds.contains(name) && !accepted.contains(name), "Unknown or repeated signature type");
      accepted.insert(name);
    }
    result.push_back(accepted);
  }
  return result;
}

inline Signature signature_from(const QJsonObject &object) {
  require(fields(object, {"arguments", "required", "values", "nonzero_arguments"}), "Invalid standard signature");
  auto arguments = slots_from(object["arguments"]), values = slots_from(object["values"]);
  const auto required = object["required"].toInteger(-1);
  require(required >= 0 && required <= arguments.size(), "Invalid required standard arity");
  require(object["nonzero_arguments"].isArray(), "Expected a nonzero argument list");
  QSet<qsizetype> nonzero;
  for (const auto &value : object["nonzero_arguments"].toArray()) {
    const auto index = value.toInteger(-1);
    require(index >= 0 && index < arguments.size() && !nonzero.contains(index) &&
                (arguments[index] == QSet<QString>{"integer"} || arguments[index] == QSet<QString>{"number"}),
            "Invalid nonzero argument scope");
    nonzero.insert(index);
  }
  return {arguments, values, nonzero, required};
}

inline bool nonzero_value(const QJsonValue &value) {
  return value.isDouble() ? value.toDouble() != 0 : value.toObject().value("integer").toString() != "0";
}

inline QByteArray read_bytes(const char *path, qint64 maximum) {
  QFile file(QFile::decodeName(path));
  require(file.open(QIODevice::ReadOnly), "Cannot read standard file");
  const auto data = file.read(maximum + 1);
  require(data.size() <= maximum && file.atEnd() && file.error() == QFileDevice::NoError,
          "Standard file exceeds its byte bound");
  return data;
}

inline QJsonObject document(const QByteArray &data) {
  QStringDecoder dec(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
  const QString decoded = dec(data);
  require(!dec.hasError() && !decoded.isEmpty(), "Invalid standard JSON encoding");
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(data, &error);
  require(error.error == QJsonParseError::NoError && doc.isObject(), "Expected a standard JSON object");
  return doc.object();
}

inline QStringList validate_file(const QByteArray &bytes, const Signature &signature,
                                 const QStringList *expected_ids = nullptr) {
  const auto object = document(bytes);
  const auto schema = expected_ids ? output_schema : input_schema;
  const auto key = expected_ids ? "values" : "arguments";
  const auto &fields_by_position = expected_ids ? signature.values : signature.arguments;
  const auto minimum = expected_ids ? fields_by_position.size() : signature.required;
  require(fields(object, {"schema", "rows"}) && object.value("schema").toString() == schema &&
              object.value("rows").isArray(), "Wrong standard file envelope");
  const auto rows = object.value("rows").toArray();
  require(rows.size() <= max_rows && (!expected_ids || rows.size() == expected_ids->size()),
          "Standard file row count differs");
  QSet<QString> seen;
  QStringList ids;
  qsizetype budget = 0;
  for (const auto &entry : rows) {
    const auto row = entry.toObject();
    const auto id = row.value("id").toString();
    require(fields(row, {"id", key}) && data_text(row.value("id")) && !id.isEmpty() && !seen.contains(id) &&
                (!expected_ids || id == expected_ids->at(ids.size())), "Invalid or reordered standard row identity");
    seen.insert(id);
    ids.append(id);
    const auto values = row.value(key).toArray();
    require(row.value(key).isArray() && values.size() >= minimum && values.size() <= fields_by_position.size(),
            "Standard row arity differs");
    for (qsizetype index = 0; index < values.size(); ++index) {
      const auto value = values[index];
      const auto kind = value_kind(value, budget);
      const auto &allowed = fields_by_position[index];
      require(allowed.contains(kind) || (kind == "integer" && value.isDouble() && allowed.contains("number")),
              "Standard value is outside the admitted type");
      require(expected_ids || !signature.nonzero.contains(index) || nonzero_value(value),
              "Standard argument violates the nonzero domain");
    }
  }
  return ids;
}
} // namespace unllm::standard_program

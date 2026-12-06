#pragma once

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStringDecoder>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace unllm::boxed_formula {

inline constexpr auto input_schema = "unllm.boxed-formula-input/1";
inline constexpr auto output_schema = "unllm.boxed-formula-output/1";
inline constexpr qsizetype max_file = 1024 * 1024, max_rows = 256, max_string = 4096;
inline constexpr qsizetype max_args = 16, max_dimension = 128, max_cells = 12000;

inline void require(bool condition, const char *reason) {
  if (!condition) throw std::runtime_error(reason);
}

struct Shape {
  enum Kind { number, text, logical, scalar } kind;
  bool range;
};

inline Shape shape(const QString &name, bool allow_range) {
  const bool is_range = name.endsWith("_range");
  require(!is_range || allow_range, "Formula result ranges are outside this ABI");
  const auto kind = is_range ? name.chopped(6) : name;
  if (kind == "number") return {Shape::number, is_range};
  if (kind == "text") return {Shape::text, is_range};
  if (kind == "logical") return {Shape::logical, is_range};
  require(kind == "scalar", "Unknown boxed formula type");
  return {Shape::scalar, is_range};
}

struct Signature {
  QList<Shape> parameters;
  qsizetype required;
  Shape result;
};

inline Signature parse_signature(const QJsonObject &document) {
  const auto params = document.value("parameters");
  const auto minimum = document.value("required");
  const auto result = document.value("result");
  require(document.size() == 3 && params.isArray() && minimum.isDouble() && result.isString(),
          "Invalid boxed formula signature");
  const auto list = params.toArray();
  const auto count = minimum.toDouble();
  require(list.size() <= max_args && count >= 0 && count <= list.size() && count == std::floor(count),
          "Invalid boxed formula argument bounds");
  Signature signature{{}, static_cast<qsizetype>(count), shape(result.toString(), false)};
  for (const auto &kind : list) {
    require(kind.isString(), "A formula parameter requires a typed descriptor");
    signature.parameters.push_back(shape(kind.toString(), true));
  }
  return signature;
}

inline QByteArray file_bytes(const char *path) {
  QFile file(QString::fromLocal8Bit(path));
  require(file.open(QIODevice::ReadOnly), "Cannot read boxed formula file");
  auto bytes = file.read(max_file + 1);
  require(bytes.size() <= max_file && file.atEnd() && file.error() == QFile::NoError,
          "Boxed formula file exceeds its bound or could not be read");
  return bytes;
}

inline QJsonObject parse_document(const QByteArray &data) {
  QStringDecoder utf8(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
  const QString decoded = utf8(data);
  (void)decoded;
  require(!utf8.hasError(), "Boxed formula file contains invalid UTF-8");
  QJsonParseError error;
  const auto parsed = QJsonDocument::fromJson(data, &error);
  require(error.error == QJsonParseError::NoError && parsed.isObject(), "Invalid boxed formula JSON object");
  return parsed.object();
}

inline bool scalar_matches(const QJsonValue &value, Shape::Kind kind) {
  if (value.isDouble()) return std::isfinite(value.toDouble()) && (kind == Shape::number || kind == Shape::scalar);
  if (value.isBool()) return kind == Shape::logical || kind == Shape::scalar;
  if (!value.isString() || (kind != Shape::text && kind != Shape::scalar)) return false;
  const auto text = value.toString();
  return !text.contains(QChar::Null) && text.toUtf8().size() <= max_string;
}

inline void validate_cells(const QJsonValue &value, Shape type, qsizetype &cells) {
  const auto cell = [&](const QJsonValue &item) {
    require(++cells <= max_cells && scalar_matches(item, type.kind), "Formula cell violates its declared scalar type or total budget");
  };
  if (!type.range) {
    cell(value);
    return;
  }
  const auto range = value.toArray();
  require(!range.isEmpty() && range.size() <= max_dimension, "Invalid formula range length");
  if (!range.first().isArray()) {
    for (const auto &column : range) cell(column);
    return;
  }
  const auto width = range.first().toArray().size();
  require(width > 0 && width <= max_dimension, "Invalid formula matrix width");
  for (const auto &row : range) {
    const auto columns = row.toArray();
    require(columns.size() == width, "Formula range must be rectangular");
    for (const auto &column : columns) cell(column);
  }
}

struct Row {
  QString id;
  QJsonArray arguments;
};

inline QList<Row> read_input(const char *path, const Signature &signature) {
  const auto document = parse_document(file_bytes(path));
  require(document.size() == 2 && document.value("schema").toString() == input_schema &&
          document.value("rows").isArray(), "Invalid boxed formula input envelope");
  const auto input = document.value("rows").toArray();
  require(input.size() <= max_rows, "Too many boxed formula rows");
  QSet<QString> seen;
  QList<Row> rows;
  qsizetype cells = 0;
  for (const auto &item : input) {
    const auto record = item.toObject();
    const auto id = record.value("id").toString();
    const auto raw_args = record.value("arguments");
    require(record.size() == 2 && !id.isEmpty() && scalar_matches(record.value("id"), Shape::text) &&
            !seen.contains(id) && raw_args.isArray(), "Missing or repeated formula row identity");
    const auto args = raw_args.toArray();
    require(args.size() >= signature.required && args.size() <= signature.parameters.size(), "Formula argument count differs");
    for (qsizetype i = 0; i < args.size(); ++i) validate_cells(args.at(i), signature.parameters.at(i), cells);
    seen.insert(id);
    rows.push_back({id, args});
  }
  return rows;
}

inline void require_result(const QJsonValue &value, Shape type) {
  if (!value.isObject()) {
    require(scalar_matches(value, type.kind), "Native callback returned the wrong result type");
    return;
  }
  const auto row = value.toObject();
  const auto error = row.value("error").toString();
  static const QSet<QString> errors{"#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A", "#NULL!"};
  require(row.size() == 1 && errors.contains(error), "Invalid spreadsheet error value");
}

inline void validate_output(const char *path, const QList<Row> &input, const Signature &signature) {
  const auto result = parse_document(file_bytes(path));
  const auto rows = result.value("rows").toArray();
  require(result.size() == 2 && result.value("schema").toString() == output_schema &&
          result.value("rows").isArray() && rows.size() == input.size(), "Boxed formula output envelope differs");
  for (qsizetype i = 0; i < input.size(); ++i) {
    const auto row = rows.at(i).toObject();
    require(row.size() == 2 && row.value("id").toString() == input.at(i).id, "Boxed formula row identity differs");
    require_result(row.value("value"), signature.result);
  }
}

using Callback = QJsonValue (*)(const QJsonArray &);

inline void file(const char *input, const char *output, const Signature &signature, Callback callback) {
  namespace fs = std::filesystem;
  const auto state = fs::symlink_status(output);
  require(!fs::exists(state) || (fs::is_regular_file(state) && !fs::equivalent(input, output)),
          "Boxed formula input and output must be distinct regular files");
  const auto rows = read_input(input, signature);
  QJsonArray result;
  for (const auto &row : rows) {
    const auto value = callback(row.arguments);
    require_result(value, signature.result);
    result.push_back(QJsonObject{{"id", row.id}, {"value", value}});
  }
  const auto bytes = QJsonDocument(QJsonObject{{"schema", output_schema}, {"rows", result}}).toJson(QJsonDocument::Compact) + '\n';
  require(bytes.size() <= max_file, "Boxed formula output exceeds its bound");
  QSaveFile out(QString::fromLocal8Bit(output));
  require(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit(),
          "Cannot atomically publish the boxed formula output");
}
} // namespace unllm::boxed_formula

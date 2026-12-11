#pragma once

namespace v5 {
inline constexpr char signed_bitwise_runtime_source[] = R"cpp(#pragma once
#include <array>
#include <utility>

namespace signed_bitwise_runtime {
using namespace unllm::standard_program;

inline std::size_t active_slot = 0;

inline std::int64_t bounded_integer(const sql::Wire &value, const QJsonObject &interval) {
  return sql::integer(value, interval["minimum"].toInteger(), interval["maximum"].toInteger());
}

inline QByteArray encode(const sql::Wire &file, std::int64_t limit) {
  ::Json::StreamWriterBuilder writer;
  writer["indentation"] = "";
  const auto bytes = QByteArray::fromStdString(::Json::writeString(writer, file));
  require(bytes.size() <= limit, "Composed file exceeds the reviewed byte limit");
  return bytes;
}

inline void write_snapshot(QFile &file, const QByteArray &bytes) {
  require(file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
          file.write(bytes) == bytes.size() && file.flush(), "Failed to stage composed data");
  file.close();
}

template <class Invoke>
void evaluate(const QByteArray &input, const std::string &temporary, const QJsonObject &plan,
              Invoke invoke) {
  using Columns = std::vector<std::vector<std::int64_t>>;
  const auto operands = plan["operands"].toArray();
  const auto literals = plan["literals"].toArray();
  sql::Signature public_shape;
  public_shape.arguments = QVector<sql::Type>(operands.size(), {sql::Scalar::int8, false});
  public_shape.result = {sql::Scalar::int8, false};
  public_shape.domain = sql::Domain::postgres_strict;
  sql::Wire decoded;
  const auto ids = sql::validate_file(input, public_shape, nullptr, &decoded);
  Columns columns(operands.size());
  for (const auto &row : decoded["rows"]) {
    for (unsigned i = 0; i < columns.size(); ++i)
      columns[i].push_back(bounded_integer(row["arguments"][i], operands.at(i).toObject()));
  }
  for (const auto value : literals)
    columns.emplace_back(ids.ids.size(), value.toInteger());

  const auto steps = plan["steps"].toArray();
  for (const auto &item : steps) {
    const auto step = item.toObject();
    const auto inputs = step["inputs"].toArray();
    const auto &left = columns.at(inputs.at(0).toInt(-1));
    const auto &right = columns.at(inputs.at(1).toInt(-1));
    sql::Wire part_input, rows(::Json::arrayValue);
    part_input["schema"] = "unllm.standard-arguments/1";
    for (std::size_t i = 0; i < left.size(); ++i) {
      sql::Wire row;
      row["id"] = ids.ids.at(i).toStdString();
      row["arguments"].append(::Json::Int64(left[i]));
      row["arguments"].append(::Json::Int64(right[i]));
      rows.append(std::move(row));
    }
    part_input["rows"] = std::move(rows);
    const auto bytes = encode(part_input, sql::max_file_bytes);
    const auto signature = sql::signature_from(step["signature"].toObject());
    const auto call_ids = sql::validate_file(bytes, signature);
    require(call_ids.strict_nulls.isEmpty(), "Composed calls require signed integers");

    QTemporaryFile snapshot, result;
    write_snapshot(snapshot, bytes);
    require(result.open(), "Failed to stage native intermediate");
    const auto from = QFile::encodeName(snapshot.fileName());
    const auto to = QFile::encodeName(result.fileName());
    result.close();
    active_slot = step["runtime"].toInt(-1);
    invoke(from.constData(), to.constData());
    require(std::filesystem::is_regular_file(std::filesystem::symlink_status(to.constData())),
            "Native component changed the intermediate file type");

    sql::Wire part_output;
    sql::validate_file(read_bytes(to.constData(), max_output_bytes), signature, &call_ids, &part_output);
    const auto interval = step["output_interval"].toObject();
    std::vector<std::int64_t> values;
    for (const auto &row : part_output["rows"])
      values.push_back(bounded_integer(row["values"][0], interval));
    columns.push_back(std::move(values));
  }

  sql::Wire output, rows(::Json::arrayValue);
  output["schema"] = "unllm.standard-results/1";
  const auto &values = columns.at(plan["result"].toInt(-1));
  for (std::size_t i = 0; i < values.size(); ++i) {
    sql::Wire row;
    row["id"] = ids.ids.at(i).toStdString();
    row["values"].append(::Json::Int64(values[i]));
    rows.append(std::move(row));
  }
  output["rows"] = std::move(rows);
  QFile file(QString::fromStdString(temporary));
  write_snapshot(file, encode(output, max_output_bytes));
}
} // namespace signed_bitwise_runtime
)cpp";
} // namespace v5

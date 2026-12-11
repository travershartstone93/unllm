#pragma once

namespace v5 {
inline constexpr auto boxed_file_projection_source = R"unllm_boxed(
#include "standard_program_validation.h"

#include <QCryptographicHash>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <set>
#include <string_view>

namespace boxed_projection {
namespace boxed = unllm::boxed_formula;
namespace wire = unllm::standard_program;
namespace fs = std::filesystem;

QJsonObject parameters(const char *encoded) {
  return wire::document(QByteArray::fromBase64(encoded));
}

void verify_runtime(const fs::path &runtime, const QJsonObject &pins) {
  std::set<std::string> files;
  for (const auto &entry : fs::recursive_directory_iterator(runtime)) {
    const auto status = entry.symlink_status();
    if (fs::is_directory(status)) continue;
    const auto relative = entry.path().lexically_relative(runtime).generic_string();
    wire::require(fs::is_regular_file(status) && files.insert(relative).second,
                  "Unexpected member in the boxed runtime");
    QFile file(QFile::decodeName(entry.path().c_str()));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    wire::require(file.open(QIODevice::ReadOnly) && file.size() <= 8 * 1024 * 1024 &&
                      hash.addData(&file) && pins.value(QString::fromStdString(relative)).toString() ==
                          QString::fromLatin1(hash.result().toHex()),
                  "Boxed runtime member differs from its build pin");
  }
  wire::require(files.size() == static_cast<std::size_t>(pins.size()), "A boxed runtime member is missing");
}

void provider(const QTemporaryDir &scratch, const QJsonObject &pins) {
  const auto executable = fs::canonical("/proc/self/exe");
  const auto runtime = executable.parent_path() / "runtime";
  wire::require(fs::is_directory(fs::symlink_status(runtime)), "Missing boxed runtime beside the program");
  verify_runtime(runtime, pins);

  QProcess process;
  process.setProgram("/usr/bin/bwrap");
  process.setArguments({"--unshare-all", "--clearenv", "--new-session", "--die-with-parent",
      "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
      "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
      "--setenv", "GSETTINGS_BACKEND", "memory",
      "--ro-bind", QFile::decodeName(runtime.c_str()), "/opt/brick-boxed",
      "--ro-bind", QFile::decodeName(executable.c_str()), "/program",
      "--bind", scratch.path(), "/work", "--chdir", "/work", "--",
      "/usr/bin/prlimit", "--core=0", "--cpu=12:12", "--as=1073741824:1073741824",
      "--fsize=1048576:1048576", "--", "/program", "--boxed-provider"});
  process.setStandardOutputFile(QProcess::nullDevice());
  process.setStandardErrorFile(QProcess::nullDevice());
  process.start();
  wire::require(process.waitForStarted(3000), "Could not start the isolated boxed provider");
  if (!process.waitForFinished(24000)) {
    process.kill();
    process.waitForFinished(3000);
    throw std::runtime_error("Boxed provider timed out");
  }
  wire::require(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
                "Boxed provider refused the projected file");
}

void write(const QString &path, const QJsonObject &document, qint64 limit) {
  const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact) + '\n';
  QFile file(path);
  wire::require(bytes.size() <= limit && file.open(QIODevice::WriteOnly) &&
                    file.write(bytes) == bytes.size() && file.flush(),
                "Could not write the bounded projected file");
}

void invoke(const char *input, const char *output, const QJsonObject &contract) {
  const auto bytes = wire::read_bytes(input, wire::max_input_bytes);
  const auto wire_signature = wire::signature_from(contract["wire_signature"].toObject());
  const auto ids = wire::validate_file(bytes, wire_signature);
  const auto boxed_signature = boxed::parse_signature(contract["formula_signature"].toObject());
  const auto projection = contract["projection"].toArray();
  QJsonArray projected;
  QList<boxed::Row> expected_rows;
  for (const auto &value : wire::document(bytes)["rows"].toArray()) {
    const auto row = value.toObject();
    const auto arguments = row["arguments"].toArray();
    QJsonArray arguments_out;
    for (const auto &step : projection) {
      const auto rule = step.toObject();
      if (rule.contains("constant")) {
        arguments_out.append(rule["constant"]);
        continue;
      }
      const auto argument = arguments.at(rule["argument"].toInt());
      if (!rule.contains("vector_field")) {
        arguments_out.append(argument);
        continue;
      }
      const auto vector = argument.toObject()["vector"].toArray();
      wire::require(vector.size() == 2 && vector.at(0) == rule["vector_field"] && vector.at(1).isString(),
                    "Invalid tagged field in the projected input");
      arguments_out.append(vector.at(1));
    }
    const auto id = row["id"].toString();
    expected_rows.append({id, arguments_out});
    projected.append(QJsonObject{{"id", id}, {"arguments", arguments_out}});
  }
  QTemporaryDir scratch;
  wire::require(scratch.isValid(), "Cannot create private boxed inputs");
  const auto boxed_input = scratch.filePath("arguments.json");
  write(boxed_input, {{"schema", boxed::input_schema}, {"rows", projected}}, boxed::max_file);
  provider(scratch, contract["runtime_pins"].toObject());
  const auto result = QFile::encodeName(scratch.filePath("result.json"));
  const auto bytes_out = boxed::file_bytes(result.constData());
  boxed::validate_output(result.constData(), expected_rows, boxed_signature);
  QJsonArray rows;
  for (const auto &value : boxed::parse_document(bytes_out)["rows"].toArray()) {
    const auto row = value.toObject();
    rows.append(QJsonObject{{"id", row["id"]}, {"values", QJsonArray{row["value"]}}});
  }
  write(QFile::decodeName(output), {{"schema", wire::output_schema}, {"rows", rows}}, wire::max_output_bytes);
  (void)wire::validate_file(wire::read_bytes(output, wire::max_output_bytes), wire_signature, &ids);
}
}
)unllm_boxed";
} // namespace v5

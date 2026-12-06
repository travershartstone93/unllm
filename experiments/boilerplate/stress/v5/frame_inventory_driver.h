#pragma once

namespace v5 {
inline constexpr char frame_inventory_driver[] = R"cpp(
#include "component.hpp"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <json-c/json.h>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using Json = std::unique_ptr<json_object, decltype(&json_object_put)>;
void ensure(bool yes) { if (!yes) throw std::runtime_error("Cannot satisfy frame inventory contract"); }

Json checked_result(const QString &path, const FrameField &field, std::uint64_t input_bytes) {
  QFile file(path);
  ensure(file.open(QIODevice::ReadOnly));
  const auto bytes = file.read(1025);
  ensure(file.error() == QFileDevice::NoError && bytes.size() <= 1024 && file.atEnd());
  Json result(json_tokener_parse(bytes.constData()), json_object_put);
  ensure(result && json_object_is_type(result.get(), json_type_object));
  json_object *tag = nullptr, *unit = nullptr, *count = nullptr;
  ensure(json_object_object_get_ex(result.get(), "status", &tag) && json_object_is_type(tag, json_type_string));
  ensure(json_object_object_get_ex(result.get(), "unit", &unit) && json_object_is_type(unit, json_type_string));
  ensure(field.unit == std::string_view(json_object_get_string(unit)));
  const std::string_view state(json_object_get_string(tag));
  ensure(state == "known" || state == "invalid" || (field.unknown_allowed && state == "unknown"));
  const bool has_count = json_object_object_get_ex(result.get(), "bytes", &count);
  ensure((state == "known") == has_count && json_object_object_length(result.get()) == (has_count ? 3 : 2));
  std::uint64_t n = 0;
  if (has_count) {
    ensure(json_object_is_type(count, json_type_int));
    const std::string_view value(json_object_get_string(count));
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), n);
    ensure(error == std::errc{} && end == value.data() + value.size());
  }
  if (field.projection == Projection::tagged) return result;
  if (!has_count) return Json(json_object_new_string(std::string(state).c_str()), json_object_put);
  if (field.projection == Projection::remaining_input_bytes) {
    ensure(n <= input_bytes);
    n = input_bytes - n;
  }
  return Json(json_object_new_uint64(n), json_object_put);
}
}

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  try {
    namespace fs = std::filesystem;
    const auto previous = fs::symlink_status(argv[2]);
    if (fs::exists(previous)) ensure(fs::is_regular_file(previous) && !fs::equivalent(argv[1], argv[2]));
    QFile input(QString::fromUtf8(argv[1]));
    ensure(QFileInfo(input).isFile() && input.open(QIODevice::ReadOnly));
    const auto bytes = input.read(max_input_bytes + 1);
    ensure(input.error() == QFileDevice::NoError && bytes.size() <= max_input_bytes && input.atEnd());
    if (bytes.size() >= 4) {
      const auto *data = reinterpret_cast<const unsigned char *>(bytes.constData());
      ensure((data[0] & 0xf0) != 0x50 || data[1] != 0x2a || data[2] != 0x4d || data[3] != 0x18);
    }
    QTemporaryDir scratch;
    ensure(scratch.isValid());
    const auto immutable_path = scratch.filePath("input.zst");
    QFile snapshot(immutable_path);
    ensure(snapshot.open(QIODevice::WriteOnly) && snapshot.write(bytes) == bytes.size() && snapshot.flush());
    snapshot.close();
    const auto input_path = QFile::encodeName(immutable_path);
    Json report(json_object_new_object(), json_object_put);
    ensure(bool(report));
    for (const auto &field : frame_fields) {
      const auto temporary = scratch.filePath(QString::fromUtf8(field.name));
      const auto output_path = QFile::encodeName(temporary);
      field.read(input_path.constData(), output_path.constData());
      auto item = checked_result(temporary, field, static_cast<std::uint64_t>(bytes.size()));
      ensure(item && json_object_object_add(report.get(), field.output_name, item.release()) == 0);
    }
    const std::string text = std::string(json_object_to_json_string_ext(report.get(), JSON_C_TO_STRING_PLAIN)) + "\n";
    QSaveFile output(QString::fromUtf8(argv[2]));
    output.setDirectWriteFallback(false);
    ensure(output.open(QIODevice::WriteOnly) && output.write(text.data(), text.size()) ==
           static_cast<qint64>(text.size()) && output.commit());
    return 0;
  } catch (...) {
    return 1;
  }
}
)cpp";
} // namespace v5

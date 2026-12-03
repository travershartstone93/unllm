#pragma once

namespace v5 {
inline constexpr char transactional_file_driver[] = R"cpp(// The application owns output publication. The emitted component still writes
// its result with the same approved provider.
#include "component.hpp"

#include <QTemporaryFile>
#ifdef UNLLM_UTF8_ARCHIVE_PATHNAMES
#include <clocale>
#endif
#include <filesystem>
#include <unistd.h>

int main(int count, char **arguments) {
  if (count != 3) return 2;
  try {
#ifdef UNLLM_UTF8_ARCHIVE_PATHNAMES
    // libarchive reports ZIP pathnames in the current locale encoding.
    if (!std::setlocale(LC_CTYPE, "C.UTF-8")) return 1;
#endif
    namespace fs = std::filesystem;
    const fs::path destination(arguments[2]);
    const auto previous = fs::symlink_status(destination);
#ifdef UNLLM_REQUIRE_DISTINCT_IO
    if (fs::exists(previous) && fs::equivalent(arguments[1], destination)) return 1;
#endif
    if (fs::exists(previous) &&
        (!fs::is_regular_file(previous) || ::access(destination.c_str(), W_OK) != 0))
      return 1;
    const auto pattern = destination.parent_path() / ".unllm-XXXXXX";
    QTemporaryFile staged(QString::fromStdString(pattern.string()));
    if (!staged.open()) return 1;
    const auto temporary = staged.fileName().toStdString();
    staged.close();

    component_0(arguments[1], temporary.c_str());
    if (fs::is_regular_file(previous)) fs::permissions(temporary, previous.permissions());
    fs::rename(temporary, destination);
    return 0;
  } catch (...) {
    return 1;
  }
}
)cpp";
} // namespace v5

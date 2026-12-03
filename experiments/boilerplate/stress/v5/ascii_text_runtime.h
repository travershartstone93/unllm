#pragma once

namespace v5 {
inline constexpr char ascii_text_runtime[] = R"cpp(
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace native_ascii_text {
inline void field(std::ostream &sink, std::string_view text) {
  if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c > 126; }))
    throw std::runtime_error("Text cannot be rendered as a printable ASCII field");
  sink.write(text.data(), text.size());
}

template<class Render>
void write_file(const char *path, Render render) {
  std::ofstream sink;
  sink.exceptions(std::ios::badbit | std::ios::failbit);
  sink.open(path, std::ios::binary | std::ios::trunc);
  render(sink);
  sink.close();
}
} // namespace native_ascii_text
)cpp";
} // namespace v5

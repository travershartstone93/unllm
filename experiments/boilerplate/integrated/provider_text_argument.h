#pragma once
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace unllm::native {
// Length and fixed-width octal escapes preserve every byte, including NUL.
inline std::string provider_text_argument(std::string_view value) {
  std::ostringstream out;
  out << "std::string(\"" << std::oct << std::setfill('0');
  for (unsigned char byte : value) {
    if (byte == '"' || byte == '\\')
      out << '\\' << static_cast<char>(byte);
    else if (byte >= 32 && byte < 127)
      out << static_cast<char>(byte);
    else
      out << '\\' << std::setw(3) << static_cast<unsigned>(byte);
  }
  out << "\", " << std::dec << value.size() << ")";
  return out.str();
}
} // namespace unllm::native

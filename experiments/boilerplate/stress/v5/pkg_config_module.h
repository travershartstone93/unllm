#pragma once
#include <string_view>

namespace v5 {
inline bool valid_pkg_config_module(std::string_view name) {
  return !name.empty() && name.front() != '-' &&
         name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+_.-") ==
             std::string_view::npos;
}
} // namespace v5

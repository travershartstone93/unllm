#pragma once
#include "wire.hpp"

namespace structured_state::abi {
template <class T> constexpr bool member_count(std::size_t count) {
  if constexpr (requires { Record<T>::fields; })
    return std::tuple_size_v<decltype(Record<T>::fields)> == count;
  return false;
}

template <class T, class Check>
constexpr bool member(std::string_view name, Check check) {
  if constexpr (requires { Record<T>::fields; })
    return std::apply(
        [&](const auto &...field) {
          return ((field.name == name &&
                   check.template operator()<std::remove_cvref_t<
                       decltype(std::declval<T>().*(field.member))>>()) ||
                  ...);
        },
        Record<T>::fields);
  return false;
}

template <class T, class Check> constexpr bool list(Check check) {
  if constexpr (IsList<T>::value)
    return check.template operator()<typename T::value_type>();
  return false;
}
} // namespace structured_state::abi

#pragma once
#include "state_io.h"
#include <cstdint>
#include <limits>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace structured_state {
using state_io::J;

template <class Owner, class Field> struct FieldBinding {
  const char *name;
  Field Owner::*member;
};

template <class Owner, class Field>
constexpr auto field(const char *name, Field Owner::*member) {
  return FieldBinding<Owner, Field>{name, member};
}

template <class T> struct Record;
struct Failure {
  std::string reason;
};
template <class T> using Result = std::variant<T, Failure>;
struct InvalidRequest {};

template <class T> struct IsList : std::false_type {};
template <class E> struct IsList<std::vector<E>> : std::true_type {};

template <class T> T decode(const J &value) {
  if constexpr (std::is_same_v<T, std::int32_t>) {
    if (!value.is_integer() ||
        value.integer() < std::numeric_limits<T>::min() ||
        value.integer() > std::numeric_limits<T>::max())
      throw InvalidRequest{};
    return static_cast<T>(value.integer());
  } else if constexpr (std::is_same_v<T, std::string>) {
    if (!value.is_string() || value.text().size() > 4096)
      throw InvalidRequest{};
    return value.text();
  } else if constexpr (std::is_same_v<T, bool>) {
    if (!value.is_boolean())
      throw InvalidRequest{};
    return value.flag();
  } else {
    T record{};
    const auto fields = Record<T>::fields;
    if (!value.is_object() ||
        value.size() != std::tuple_size_v<decltype(fields)>)
      throw InvalidRequest{};
    std::apply(
        [&](const auto &...part) {
          if (!(value.contains(part.name) && ...))
            throw InvalidRequest{};
          ((record.*(part.member) = decode<
                std::remove_reference_t<decltype(record.*(part.member))>>(
                value[part.name])),
           ...);
        },
        fields);
    return record;
  }
}

template <class T> J encode(const T &value) {
  if constexpr (std::is_same_v<T, std::int32_t>)
    return J::number(value);
  else if constexpr (std::is_same_v<T, std::string>)
    return J::string(value);
  else if constexpr (std::is_same_v<T, bool>)
    return J::boolean(value);
  else if constexpr (IsList<T>::value) {
    auto array = J::array();
    for (const auto &item : value)
      array.push(encode(item));
    return array;
  } else {
    auto object = J::object();
    std::apply(
        [&](const auto &...part) {
          (object.set(part.name, encode(value.*(part.member))), ...);
        },
        Record<T>::fields);
    return object;
  }
}

inline J reject(const std::string &reason) {
  auto result = J::object();
  result.set("ok", J::boolean(false));
  result.set("error", J::string(reason));
  return result;
}

template <class T> J reply(const Result<T> &value) {
  if (const auto *failure = std::get_if<Failure>(&value))
    return reject(failure->reason);
  auto result = J::object();
  result.set("ok", J::boolean(true));
  result.set("value", encode(std::get<T>(value)));
  return result;
}

template <class Owner> struct Binding {
  std::string_view event;
  J (*run)(Owner &, const J &);
};

template <class Owner, class Request, class Response,
          Result<Response> (Owner::*Method)(const Request &)>
constexpr auto edit(std::string_view event) {
  return Binding<Owner>{event, [](Owner &owner, const J &args) {
                          const auto request = decode<Request>(args);
                          return reply((owner.*Method)(request));
                        }};
}

template <class Owner, class Request, class Response,
          Result<Response> (Owner::*Method)(const Request &) const>
constexpr auto observe(std::string_view event) {
  return Binding<Owner>{event, [](Owner &owner, const J &args) {
                          const auto request = decode<Request>(args);
                          return reply((std::as_const(owner).*Method)(request));
                        }};
}

template <class Owner, std::size_t N>
J dispatch(Owner &owner, const Binding<Owner> (&bindings)[N], const J &item) {
  if (!item.is_object() || item.size() != 2 || !item["event"].is_string() ||
      !item["args"].is_object())
    return reject("invalid_request");
  const auto name = item["event"].text();
  for (const auto &binding : bindings) {
    if (binding.event != name)
      continue;
    try {
      return binding.run(owner, item["args"]);
    } catch (const InvalidRequest &) {
      return reject("invalid_request");
    }
  }
  return reject("unknown_event");
}

template <class Owner, std::size_t N>
int run_file(int argc, char **argv, const Binding<Owner> (&bindings)[N]) {
  if (argc != 3)
    return 2;
  try {
    const auto input = state_io::input_file(argv[1]);
    if (!input.is_array() || input.size() > 65536)
      return 1;
    Owner owner;
    auto output = J::array();
    for (const auto &item : input.items())
      output.push(dispatch(owner, bindings, item));
    state_io::output_file(argv[2], output);
    return 0;
  } catch (const std::exception &) {
    return 1;
  }
}
} // namespace structured_state

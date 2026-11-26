#pragma once
#include "wire.hpp"
#include <charconv>
#include <iostream>
#include <sstream>

namespace structured_state {
inline J command_arg(const std::string &token, const J &field) {
  const auto type = field["type"].text();
  if (type == "text")
    return J::string(token);
  if (type == "bool") {
    if (token == "true" || token == "false")
      return J::boolean(token == "true");
    throw InvalidRequest{};
  }
  if (type != "i32")
    throw InvalidRequest{};
  const auto *begin = token.data(), *end = begin + token.size();
  if (begin < end && *begin == '+' && begin + 1 < end && begin[1] >= '0' &&
      begin[1] <= '9')
    ++begin;
  std::int32_t value = 0;
  const auto decoded = std::from_chars(begin, end, value);
  if (decoded.ptr != end)
    throw InvalidRequest{};
  if (decoded.ec == std::errc::result_out_of_range && field["saturate"].flag())
    value = *begin == '-' ? std::numeric_limits<std::int32_t>::min()
                          : std::numeric_limits<std::int32_t>::max();
  else if (decoded.ec != std::errc{})
    throw InvalidRequest{};
  return J::number(value);
}

inline J request(std::istringstream &line, const std::string &event,
                 const J &syntax) {
  auto args = J::object();
  for (const auto &field : syntax["input"].items()) {
    std::string token;
    if (!(line >> token))
      throw InvalidRequest{};
    args.set(field["name"].text(), command_arg(token, field));
  }
  if (!(line >> std::ws).eof())
    throw InvalidRequest{};
  auto envelope = J::object();
  envelope.set("event", J::string(event));
  envelope.set("args", args);
  return envelope;
}

inline void write_response(const J &reply, const J &rows, std::ostream &out) {
  if (!reply["ok"].flag()) {
    out << "error " << reply["error"].text() << '\n';
    return;
  }
  if (rows.null()) {
    out << "ok\n";
    return;
  }
  const auto entries = reply["value"][rows["source"].text()];
  const auto fields = rows["fields"].items();
  const auto tag = rows["tag"].text();
  out << "ok " << entries.size() << '\n';
  for (const auto &entry : entries.items()) {
    out << tag;
    for (const auto &field : fields)
      out << ' ' << entry[field.text()].dump();
    out << '\n';
  }
}

template <class Owner, std::size_t N>
int run_commands(int argc, const Binding<Owner> (&bindings)[N],
                 const char *protocol) {
  if (argc != 1)
    return 2;
  try {
    const auto commands = J::parse(protocol);
    Owner owner;
    for (std::string text; std::getline(std::cin, text);) {
      std::istringstream line(text);
      std::string event;
      line >> event;
      const auto syntax = commands[event];
      J response;
      if (syntax.null()) {
        response = reject("unknown_event");
      } else {
        try {
          response = dispatch(owner, bindings, request(line, event, syntax));
        } catch (const InvalidRequest &) {
          response = reject("invalid_request");
        }
      }
      write_response(response, syntax["rows"], std::cout);
    }
    return !std::cin.eof() || !std::cout;
  } catch (const std::exception &) {
    return 1;
  }
}
} // namespace structured_state

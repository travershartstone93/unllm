#include "controller.hpp"
#include <array>

namespace {
using namespace portable_controller;
using structured_state::InvalidRequest;
using structured_state::J;

template <std::size_t N> auto integers(const J &json) {
  if (!json.is_array() || json.size() != N)
    throw InvalidRequest{};
  std::array<I, N> result{};
  for (std::size_t i = 0; i < N; ++i)
    result[i] = structured_state::decode<I>(json.at(i));
  return result;
}

Bounds rectangle(const J &json) {
  const auto [x, y, w, h] = integers<4>(json);
  return {x, y, w, h};
}

Scope scope(const J &event) {
  const auto [desktop, display] = integers<2>(event["scope"]);
  return {desktop, display};
}

void fields(const J &event, std::initializer_list<const char *> names) {
  if (event.size() != names.size() + 1)
    throw InvalidRequest{};
  for (auto name : names)
    if (!event.contains(name))
      throw InvalidRequest{};
}

Event decode_event(const J &event) {
  if (!event.is_object() || !event["kind"].is_string())
    throw InvalidRequest{};
  const auto kind = event["kind"].text();
  if (kind == "area") {
    fields(event, {"scope", "frame", "reserve"});
    const auto [left, top, right, bottom] = integers<4>(event["reserve"]);
    return Area{
        scope(event), rectangle(event["frame"]), {left, top, right, bottom}};
  }
  if (kind == "policy") {
    fields(event, {"scope", "tiling", "terminal_only"});
    return Policy{scope(event), structured_state::decode<bool>(event["tiling"]),
                  structured_state::decode<bool>(event["terminal_only"])};
  }
  const auto id = structured_state::decode<I>(event["id"]);
  if (kind == "create") {
    fields(event, {"id", "scope", "terminal"});
    return Create{id, scope(event),
                  structured_state::decode<bool>(event["terminal"])};
  }
  if (kind == "close") {
    fields(event, {"id"});
    return Close{id};
  }
  if (kind == "activate") {
    fields(event, {"id"});
    return Activate{id};
  }
  if (kind == "move") {
    fields(event, {"id", "scope"});
    return Move{id, scope(event)};
  }
  if (kind == "float") {
    fields(event, {"id", "floating"});
    return Float{id, structured_state::decode<bool>(event["floating"])};
  }
  if (kind == "user_geometry") {
    fields(event, {"id", "geometry"});
    return UserGeometry{id, rectangle(event["geometry"])};
  }
  if (kind == "feedback") {
    fields(event, {"id", "token", "geometry"});
    if (!event["token"].is_integer() || event["token"].integer() <= 0)
      throw InvalidRequest{};
    return Feedback{id, event["token"].integer(), rectangle(event["geometry"])};
  }
  throw InvalidRequest{};
}

J row(std::initializer_list<std::int64_t> values) {
  auto result = J::array();
  for (const auto value : values)
    result.push(J::number(value));
  return result;
}

J encode(const Bounds &r) { return row({r.x, r.y, r.w, r.h}); }

class MockPlatform final : public Platform {
public:
  void place(const Placement &request) override {
    const auto &r = request.geometry;
    placements_.push(row({request.id, request.token, r.x, r.y, r.w, r.h}));
  }
  J take() { return std::exchange(placements_, J::array()); }

private:
  J placements_ = J::array();
};

J observe(const Controller &controller, const std::string &status,
          const J &placements) {
  auto result = J::object(), scopes = J::object(), windows = J::object();
  for (const auto &[scope, scene] : controller.scenes()) {
    auto value = J::object(), tiles = J::array();
    value.set("scope", row({scope.desktop, scope.display}));
    value.set("work", encode(scene.work));
    value.set("active", scene.active ? J::number(*scene.active) : J{});
    value.set("tiling", J::boolean(scene.tiling));
    value.set("terminal_only", J::boolean(scene.terminal_only));
    for (const auto &tile : controller.layout(scope).tiles)
      tiles.push(row({tile.window, tile.x, tile.y, tile.w, tile.h}));
    value.set("tiles", tiles);
    scopes.set(std::to_string(scope.desktop) + ":" +
                   std::to_string(scope.display),
               value);
  }
  for (const auto &[id, entry] : controller.windows()) {
    auto value = J::object();
    value.set("scope", row({entry.scope.desktop, entry.scope.display}));
    value.set("terminal", J::boolean(entry.terminal));
    value.set("floating", J::boolean(entry.floating));
    value.set("tiled", J::boolean(entry.tiled));
    value.set("geometry", entry.geometry ? encode(*entry.geometry) : J{});
    value.set("pending", entry.pending ? J::number(*entry.pending) : J{});
    windows.set(std::to_string(id), value);
  }
  result.set("status", J::string(status));
  result.set("placements", placements);
  result.set("last_token", J::number(controller.last_token()));
  result.set("scopes", scopes);
  result.set("windows", windows);
  return result;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 3)
    return 2;
  const auto events = state_io::input_file(argv[1]);
  if (!events.is_array())
    return 2;
  MockPlatform platform;
  Controller controller(platform);
  auto observed = J::array();
  for (const auto &event : events.items()) {
    std::string status;
    try {
      status = controller.apply(decode_event(event));
    } catch (const InvalidRequest &) {
      status = "invalid_request";
    }
    observed.push(observe(controller, status, platform.take()));
  }
  state_io::output_file(argv[2], observed);
  return 0;
} catch (const std::exception &) {
  return 1;
}

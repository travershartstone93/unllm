#pragma once
#include "complete_tree.hpp"
#include <compare>
#include <optional>
#include <set>

namespace portable_controller {
using fixture::Bounds;
using fixture::Failure;
using fixture::I;
using fixture::Layout;
using fixture::Result;

struct Scope {
  I desktop, display;
  friend bool operator==(const Scope &, const Scope &) = default;
  friend auto operator<=>(const Scope &, const Scope &) = default;
};

struct Margins {
  I left, top, right, bottom;
};
struct Area {
  Scope scope;
  Bounds frame;
  Margins reserved;
};
struct Create {
  I id;
  Scope scope;
  bool terminal;
};
struct Close {
  I id;
};
struct Activate {
  I id;
};
struct Move {
  I id;
  Scope to;
};
struct Float {
  I id;
  bool floating;
};
struct Policy {
  Scope scope;
  bool tiling, terminal_only;
};
struct UserGeometry {
  I id;
  Bounds geometry;
};
struct Feedback {
  I id;
  std::int64_t token;
  Bounds geometry;
};
using Event = std::variant<Area, Create, Close, Activate, Move, Float, Policy,
                           UserGeometry, Feedback>;

struct Placement {
  I id;
  std::int64_t token;
  Bounds geometry;
};
struct Platform {
  virtual ~Platform() = default;
  virtual void place(const Placement &) = 0;
};

struct Window {
  Scope scope;
  bool terminal, floating = false, tiled = false;
  std::optional<Bounds> geometry;
  std::optional<std::int64_t> pending;
};

struct Scene {
  Bounds work;
  fixture::CompleteTree tree;
  std::optional<I> active;
  bool tiling = true, terminal_only = false;
};

class Controller {
public:
  explicit Controller(Platform &platform) : platform_(platform) {}

  std::string apply(const Event &event) {
    Draft draft{state_};
    try {
      std::visit([&](const auto &edit) { update(draft, edit); }, event);
      for (const auto &scope : draft.dirty)
        project(draft, scope);
    } catch (const Failure &error) {
      return error.reason;
    }
    state_ = std::move(draft.state);
    for (const auto &placement : draft.placements)
      platform_.place(placement);
    return "ok";
  }

  const auto &scenes() const { return state_.scenes; }
  const auto &windows() const { return state_.windows; }
  std::int64_t last_token() const { return state_.last_token; }
  Layout layout(Scope key) const {
    const auto &scene = state_.scenes.at(key);
    return unwrap(scene.tree.layout(scene.work));
  }

private:
  struct State {
    std::map<Scope, Scene> scenes;
    std::map<I, Window> windows;
    std::int64_t last_token = 0;
  };
  struct Draft {
    State state;
    std::set<Scope> dirty;
    std::vector<Placement> placements;
    explicit Draft(const State &source) : state(source) {}
  };

  template <class T> static T unwrap(Result<T> result) {
    if (const auto *error = std::get_if<Failure>(&result))
      throw *error;
    return std::get<T>(std::move(result));
  }

  static Scene &scene(State &state, Scope key) {
    const auto found = state.scenes.find(key);
    if (found == state.scenes.end())
      throw Failure{"unknown_scope"};
    return found->second;
  }

  static Window &window(State &state, I id) {
    const auto found = state.windows.find(id);
    if (found == state.windows.end())
      throw Failure{"unknown_window"};
    return found->second;
  }

  static bool valid(const Bounds &r) {
    return r.x >= -1000000 && r.x <= 1000000 && r.y >= -1000000 &&
           r.y <= 1000000 && r.w > 0 && r.w <= 1000000 && r.h > 0 &&
           r.h <= 1000000;
  }

  static bool same(const Bounds &a, const Bounds &b) {
    return std::tie(a.x, a.y, a.w, a.h) == std::tie(b.x, b.y, b.w, b.h);
  }

  static bool eligible(const Scene &scene, const Window &window) {
    return scene.tiling && !window.floating &&
           (!scene.terminal_only || window.terminal);
  }

  static void detach(Scene &scene, I id, Window &window) {
    if (!window.tiled)
      return;
    unwrap(scene.tree.remove({id}));
    window.tiled = false;
    window.pending.reset();
  }

  static void attach(Scene &scene, I id, Window &window) {
    if (window.tiled || !eligible(scene, window))
      return;
    const auto current = unwrap(scene.tree.layout(scene.work));
    if (current.tiles.empty()) {
      unwrap(scene.tree.insert({id}));
    } else {
      const auto focused =
          std::ranges::find_if(current.tiles, [&](const auto &tile) {
            return scene.active == tile.window;
          });
      const auto &target =
          focused == current.tiles.end() ? current.tiles.front() : *focused;
      unwrap(scene.tree.split(
          {target.window, id, target.w >= target.h ? "x" : "y", 5000}));
    }
    window.tiled = true;
  }

  static void project(Draft &draft, Scope key) {
    auto &target = scene(draft.state, key);
    for (const auto &tile : unwrap(target.tree.layout(target.work)).tiles) {
      auto &entry = window(draft.state, tile.window);
      const Bounds next{tile.x, tile.y, tile.w, tile.h};
      if (entry.geometry && same(*entry.geometry, next))
        continue;
      if (draft.state.last_token == std::numeric_limits<std::int64_t>::max())
        throw Failure{"token_exhausted"};
      const auto token = ++draft.state.last_token;
      entry.geometry = next;
      entry.pending = token;
      draft.placements.push_back({tile.window, token, next});
    }
  }

  static void update(Draft &draft, const Area &event) {
    const auto &[left, top, right, bottom] = event.reserved;
    if (event.scope.desktop <= 0 || event.scope.display <= 0 ||
        !valid(event.frame) || left < 0 || top < 0 || right < 0 || bottom < 0 ||
        std::int64_t(left) + right >= event.frame.w ||
        std::int64_t(top) + bottom >= event.frame.h)
      throw Failure{"invalid_area"};
    const auto &frame = event.frame;
    const Bounds work{frame.x + left, frame.y + top, frame.w - left - right,
                      frame.h - top - bottom};
    if (!valid(work))
      throw Failure{"invalid_area"};
    draft.state.scenes[event.scope].work = work;
    draft.dirty.insert(event.scope);
  }

  static void update(Draft &draft, const Create &event) {
    auto &target = scene(draft.state, event.scope);
    if (event.id <= 0)
      throw Failure{"invalid_window"};
    auto [entry, fresh] = draft.state.windows.emplace(
        event.id, Window{event.scope, event.terminal, false, false, {}, {}});
    if (!fresh)
      throw Failure{"duplicate_window"};
    attach(target, event.id, entry->second);
    draft.dirty.insert(event.scope);
  }

  static void update(Draft &draft, const Close &event) {
    auto &entry = window(draft.state, event.id);
    auto &target = scene(draft.state, entry.scope);
    detach(target, event.id, entry);
    if (target.active == event.id)
      target.active.reset();
    draft.dirty.insert(entry.scope);
    draft.state.windows.erase(event.id);
  }

  static void update(Draft &draft, const Activate &event) {
    auto &entry = window(draft.state, event.id);
    scene(draft.state, entry.scope).active = event.id;
  }

  static void update(Draft &draft, const Move &event) {
    auto &entry = window(draft.state, event.id);
    auto &destination = scene(draft.state, event.to);
    if (event.to == entry.scope)
      return;
    auto &origin = scene(draft.state, entry.scope);
    detach(origin, event.id, entry);
    if (origin.active == event.id)
      origin.active.reset();
    draft.dirty.insert(entry.scope);
    entry.scope = event.to;
    entry.pending.reset();
    attach(destination, event.id, entry);
    draft.dirty.insert(event.to);
  }

  static void update(Draft &draft, const Float &event) {
    auto &entry = window(draft.state, event.id);
    auto &target = scene(draft.state, entry.scope);
    entry.floating = event.floating;
    if (entry.floating)
      detach(target, event.id, entry);
    else
      attach(target, event.id, entry);
    draft.dirty.insert(entry.scope);
  }

  static void update(Draft &draft, const Policy &event) {
    auto &target = scene(draft.state, event.scope);
    target.tiling = event.tiling;
    target.terminal_only = event.terminal_only;
    for (auto &[id, entry] : draft.state.windows)
      if (entry.scope == event.scope && !eligible(target, entry))
        detach(target, id, entry);
    for (auto &[id, entry] : draft.state.windows)
      if (entry.scope == event.scope)
        attach(target, id, entry);
    draft.dirty.insert(event.scope);
  }

  static void update(Draft &draft, const UserGeometry &event) {
    auto &entry = window(draft.state, event.id);
    if (!valid(event.geometry))
      throw Failure{"invalid_geometry"};
    update(draft, Float{event.id, true});
    entry.geometry = event.geometry;
    entry.pending.reset();
  }

  static void update(Draft &draft, const Feedback &event) {
    auto &entry = window(draft.state, event.id);
    if (entry.pending != event.token || !entry.geometry ||
        !same(*entry.geometry, event.geometry))
      throw Failure{"stale_geometry"};
    entry.pending.reset();
  }

  Platform &platform_;
  State state_;
};
} // namespace portable_controller

#pragma once
#include "wire.hpp"
#include <map>

namespace fixture {
using structured_state::Failure;
using structured_state::Result;
using I = std::int32_t;
struct Ack {};
struct Insert {
  I window;
};
struct Split {
  I target, added;
  std::string axis;
  I ratio;
};
struct Bounds {
  I x, y, w, h;
};
struct Tile {
  I window, x, y, w, h;
};
struct Layout {
  std::vector<Tile> tiles;
};

class Tree {
public:
  Result<Ack> insert(const Insert &request) {
    if (leaves_.contains(request.window))
      return Failure{"duplicate_id"};
    if (!nodes_.empty())
      return Failure{"tree_not_empty"};
    if (request.window <= 0)
      return Failure{"invalid_request"};
    nodes_.emplace_back(request.window);
    leaves_.emplace(request.window, 0);
    return Ack{};
  }

  Result<Ack> split(const Split &request) {
    auto target = leaves_.find(request.target);
    if (target == leaves_.end())
      return Failure{"unknown_id"};
    if (leaves_.contains(request.added))
      return Failure{"duplicate_id"};
    if (request.ratio < 1 || request.ratio >= 10000)
      return Failure{"invalid_ratio"};
    if (request.added <= 0 || (request.axis != "x" && request.axis != "y"))
      return Failure{"invalid_request"};
    const auto first = nodes_.size();
    nodes_.emplace_back(request.target);
    nodes_.emplace_back(request.added);
    nodes_[target->second] =
        Branch{first, first + 1, request.axis == "x", request.ratio};
    target->second = first;
    leaves_.emplace(request.added, first + 1);
    return Ack{};
  }

  Result<Layout> layout(const Bounds &area) const {
    if (area.x < -1000000 || area.x > 1000000 || area.y < -1000000 ||
        area.y > 1000000 || area.w < 1 || area.w > 1000000 || area.h < 1 ||
        area.h > 1000000)
      return Failure{"invalid_bounds"};
    if (nodes_.empty())
      return Layout{};
    std::vector<std::pair<std::size_t, Bounds>> pending{{0, area}};
    std::map<I, Bounds> assigned;
    while (!pending.empty()) {
      const auto [id, box] = pending.back();
      pending.pop_back();
      if (const auto *leaf = std::get_if<I>(&nodes_[id])) {
        assigned.emplace(*leaf, box);
        continue;
      }
      const auto &branch = std::get<Branch>(nodes_[id]);
      const auto extent = branch.horizontal ? box.w : box.h;
      if (extent < 2)
        return Failure{"no_space"};
      const auto width = std::int64_t(extent) * branch.ratio / 10000;
      const auto cut = I(std::clamp<std::int64_t>(width, 1, extent - 1));
      auto first = box, second = box;
      if (branch.horizontal) {
        first.w = cut;
        second.x += cut;
        second.w -= cut;
      } else {
        first.h = cut;
        second.y += cut;
        second.h -= cut;
      }
      pending.emplace_back(branch.second, second);
      pending.emplace_back(branch.first, first);
    }
    Layout result;
    for (const auto &[window, r] : assigned)
      result.tiles.push_back({window, r.x, r.y, r.w, r.h});
    return result;
  }

private:
  struct Branch {
    std::size_t first, second;
    bool horizontal;
    I ratio;
  };
  std::vector<std::variant<I, Branch>> nodes_;
  std::map<I, std::size_t> leaves_;
};
} // namespace fixture

namespace structured_state {
using fixture::Ack;
using fixture::Bounds;
using fixture::Insert;
using fixture::Layout;
using fixture::Split;
using fixture::Tile;
template <> struct Record<Ack> {
  static constexpr auto fields = std::tuple{};
};
template <> struct Record<Insert> {
  static constexpr auto fields = std::tuple{field("window", &Insert::window)};
};
template <> struct Record<Split> {
  static constexpr auto fields =
      std::tuple{field("target", &Split::target), field("added", &Split::added),
                 field("axis", &Split::axis), field("ratio", &Split::ratio)};
};
template <> struct Record<Bounds> {
  static constexpr auto fields =
      std::tuple{field("x", &Bounds::x), field("y", &Bounds::y),
                 field("w", &Bounds::w), field("h", &Bounds::h)};
};
template <> struct Record<Tile> {
  static constexpr auto fields = std::tuple{
      field("window", &Tile::window), field("x", &Tile::x),
      field("y", &Tile::y), field("w", &Tile::w), field("h", &Tile::h)};
};
template <> struct Record<Layout> {
  static constexpr auto fields = std::tuple{field("tiles", &Layout::tiles)};
};
} // namespace structured_state

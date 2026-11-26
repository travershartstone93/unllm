#pragma once
#include "tree.hpp"
#include <algorithm>

namespace fixture {
struct Remove {
  I window;
};
struct SwapLeaves {
  I first, second;
};
struct BranchPath {
  std::string path;
};
struct RatioChange {
  std::string path;
  I ratio;
};

// The complete indexed owner reuses the original typed records. Parent
// links let a removal splice the sibling back in without rebuilding it.
class CompleteTree {
public:
  Result<Ack> insert(const Insert &request) {
    if (leaves_.contains(request.window))
      return Failure{"duplicate_id"};
    if (root_ != absent)
      return Failure{"tree_not_empty"};
    if (request.window <= 0)
      return Failure{"invalid_request"};
    root_ = allocate(request.window, absent);
    leaves_.emplace(request.window, root_);
    return Ack{};
  }

  Result<Ack> split(const Split &request) {
    const auto target = leaves_.find(request.target);
    if (target == leaves_.end())
      return Failure{"unknown_id"};
    if (leaves_.contains(request.added))
      return Failure{"duplicate_id"};
    if (!valid_ratio(request.ratio))
      return Failure{"invalid_ratio"};
    if (request.added <= 0 || (request.axis != "x" && request.axis != "y"))
      return Failure{"invalid_request"};
    const auto node = target->second;
    const auto first = allocate(request.target, node);
    const auto second = allocate(request.added, node);
    nodes_[node].value =
        Branch{first, second, request.axis == "x", request.ratio};
    target->second = first;
    leaves_.emplace(request.added, second);
    return Ack{};
  }

  Result<Ack> remove(const Remove &request) {
    const auto found = leaves_.find(request.window);
    if (found == leaves_.end())
      return Failure{"unknown_id"};
    const auto leaf = found->second;
    const auto parent = nodes_[leaf].parent;
    leaves_.erase(found);
    if (parent == absent) {
      nodes_.clear();
      root_ = free_ = absent;
      return Ack{};
    }
    const auto &branch = std::get<Branch>(nodes_[parent].value);
    const auto sibling = branch.first == leaf ? branch.second : branch.first;
    const auto ancestor = nodes_[parent].parent;
    if (ancestor == absent) {
      root_ = sibling;
    } else {
      auto &link = std::get<Branch>(nodes_[ancestor].value);
      (link.first == parent ? link.first : link.second) = sibling;
    }
    nodes_[sibling].parent = ancestor;
    release(leaf);
    release(parent);
    return Ack{};
  }

  Result<Ack> swap_leaves(const SwapLeaves &request) {
    const auto a = leaves_.find(request.first),
               b = leaves_.find(request.second);
    if (a == leaves_.end() || b == leaves_.end())
      return Failure{"unknown_id"};
    if (a != b) {
      std::swap(nodes_[a->second].value, nodes_[b->second].value);
      std::swap(a->second, b->second);
    }
    return Ack{};
  }

  Result<Ack> set_ratio(const RatioChange &request) {
    return edit_branch(request.path, [&](Branch &branch) -> Result<Ack> {
      if (!valid_ratio(request.ratio))
        return Failure{"invalid_ratio"};
      branch.ratio = request.ratio;
      return Ack{};
    });
  }

  Result<Ack> flip(const BranchPath &request) {
    return edit_branch(request.path, [](Branch &branch) -> Result<Ack> {
      branch.horizontal = !branch.horizontal;
      return Ack{};
    });
  }

  Result<Ack> equalize(const BranchPath &request) {
    return edit_branch(request.path, [&](Branch &branch) -> Result<Ack> {
      branch.ratio = 5000;
      std::vector<Index> pending{branch.first, branch.second};
      while (!pending.empty()) {
        const auto node = pending.back();
        pending.pop_back();
        if (auto *child = std::get_if<Branch>(&nodes_[node].value)) {
          child->ratio = 5000;
          pending.push_back(child->first);
          pending.push_back(child->second);
        }
      }
      return Ack{};
    });
  }

  Result<Layout> layout(const Bounds &area) const {
    if (area.x < -1000000 || area.x > 1000000 || area.y < -1000000 ||
        area.y > 1000000 || area.w < 1 || area.w > 1000000 || area.h < 1 ||
        area.h > 1000000)
      return Failure{"invalid_bounds"};
    if (root_ == absent)
      return Layout{};
    std::vector<std::pair<Index, Bounds>> pending{{root_, area}};
    Layout result;
    result.tiles.reserve(leaves_.size());
    while (!pending.empty()) {
      const auto [index, box] = pending.back();
      pending.pop_back();
      const auto &value = nodes_[index].value;
      if (const auto *window = std::get_if<I>(&value)) {
        result.tiles.push_back({*window, box.x, box.y, box.w, box.h});
        continue;
      }
      const auto &branch = std::get<Branch>(value);
      auto first = box, second = box;
      auto &first_extent = branch.horizontal ? first.w : first.h;
      auto &second_extent = branch.horizontal ? second.w : second.h;
      auto &second_origin = branch.horizontal ? second.x : second.y;
      const auto extent = std::int64_t(first_extent);
      if (extent < 2)
        return Failure{"no_space"};
      const auto cut = I(std::clamp(extent * branch.ratio / 10000,
                                    std::int64_t{1}, extent - 1));
      first_extent = cut;
      second_extent -= cut;
      second_origin += cut;
      pending.emplace_back(branch.second, second);
      pending.emplace_back(branch.first, first);
    }
    std::ranges::sort(result.tiles, {}, &Tile::window);
    return result;
  }

private:
  using Index = std::size_t;
  static constexpr Index absent = std::numeric_limits<Index>::max();
  struct Branch {
    Index first, second;
    bool horizontal;
    I ratio;
  };
  struct Node {
    std::variant<I, Branch> value;
    Index parent;
  };

  static bool valid_ratio(I ratio) { return ratio > 0 && ratio < 10000; }

  Index allocate(I window, Index parent) {
    if (free_ == absent) {
      nodes_.push_back({window, parent});
      return nodes_.size() - 1;
    }
    const auto slot = free_;
    free_ = nodes_[slot].parent;
    nodes_[slot] = {window, parent};
    return slot;
  }
  void release(Index slot) {
    // A free slot's parent field links to the next free slot.
    nodes_[slot].parent = free_;
    free_ = slot;
  }

  template <class Edit>
  Result<Ack> edit_branch(std::string_view path, Edit edit) {
    if (root_ == absent || path.empty())
      return Failure{"unknown_path"};
    auto node = root_;
    if (path != ".") {
      for (const auto leg : path) {
        const auto *branch = std::get_if<Branch>(&nodes_[node].value);
        if (!branch || (leg != 'l' && leg != 'r'))
          return Failure{"unknown_path"};
        node = leg == 'l' ? branch->first : branch->second;
      }
    }
    auto *branch = std::get_if<Branch>(&nodes_[node].value);
    if (!branch)
      return Failure{"not_split"};
    return edit(*branch);
  }

  Index root_ = absent, free_ = absent;
  std::vector<Node> nodes_;
  std::map<I, Index> leaves_;
};
} // namespace fixture

namespace structured_state {
using fixture::BranchPath;
using fixture::RatioChange;
using fixture::Remove;
using fixture::SwapLeaves;
template <> struct Record<Remove> {
  static constexpr auto fields = std::tuple{field("window", &Remove::window)};
};
template <> struct Record<SwapLeaves> {
  static constexpr auto fields = std::tuple{
      field("first", &SwapLeaves::first), field("second", &SwapLeaves::second)};
};
template <> struct Record<BranchPath> {
  static constexpr auto fields = std::tuple{field("path", &BranchPath::path)};
};
template <> struct Record<RatioChange> {
  static constexpr auto fields = std::tuple{
      field("path", &RatioChange::path), field("ratio", &RatioChange::ratio)};
};
} // namespace structured_state

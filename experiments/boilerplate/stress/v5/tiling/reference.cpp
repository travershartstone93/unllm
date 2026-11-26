#include <algorithm>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using Id = std::int64_t;
struct Rect {
  std::int64_t x, y, w, h;
};
struct Tile {
  Id id;
  Rect rectangle;
};

struct Node;
using Tree = std::unique_ptr<Node>;
struct Node {
  explicit Node(Id window) : id(window) {}
  Node(char cut_axis, std::int64_t first_share, Id first, Id second)
      : axis(cut_axis), ratio(first_share), left(std::make_unique<Node>(first)),
        right(std::make_unique<Node>(second)) {}

  bool leaf() const { return !left; }
  Id id = 0;
  char axis = 'x';
  std::int64_t ratio = 5000;
  Tree left, right;
};

bool valid_id(Id id) {
  return id > 0 && id <= std::numeric_limits<std::int32_t>::max();
}

bool valid_ratio(std::int64_t ratio) { return ratio >= 1 && ratio <= 9999; }

Tree *find(Tree &tree, Id id) {
  if (!tree)
    return nullptr;
  if (tree->leaf())
    return tree->id == id ? &tree : nullptr;
  if (auto *left = find(tree->left, id))
    return left;
  return find(tree->right, id);
}

bool erase_leaf(Tree &tree, Id id) {
  if (!tree)
    return false;
  if (tree->leaf()) {
    if (tree->id != id)
      return false;
    tree.reset();
    return true;
  }
  if (!erase_leaf(tree->left, id) && !erase_leaf(tree->right, id))
    return false;
  if (!tree->left || !tree->right) {
    auto sibling = std::move(tree->left ? tree->left : tree->right);
    tree = std::move(sibling);
  }
  return true;
}

Node *lookup(Tree &tree, std::string_view path) {
  auto *node = tree.get();
  if (path == ".")
    return node;
  for (const auto direction : path) {
    if (!node || (direction != 'l' && direction != 'r'))
      return nullptr;
    node = (direction == 'l' ? node->left : node->right).get();
  }
  return node;
}

void equalize(Node &node) {
  if (node.leaf())
    return;
  node.ratio = 5000;
  equalize(*node.left);
  equalize(*node.right);
}

bool valid_bounds(Rect r) {
  constexpr std::int64_t limit = 1000000;
  return r.x >= -limit && r.x <= limit && r.y >= -limit && r.y <= limit &&
         r.w > 0 && r.w <= limit && r.h > 0 && r.h <= limit;
}

bool place(const Node &node, Rect area, std::vector<Tile> &result) {
  if (node.leaf()) {
    result.push_back({node.id, area});
    return true;
  }
  const auto extent = node.axis == 'x' ? area.w : area.h;
  if (extent < 2)
    return false;
  const auto cut =
      std::clamp(extent * node.ratio / 10000, std::int64_t{1}, extent - 1);
  auto first = area, second = area;
  if (node.axis == 'x') {
    first.w = cut;
    second.x += cut;
    second.w -= cut;
  } else {
    first.h = cut;
    second.y += cut;
    second.h -= cut;
  }
  return place(*node.left, first, result) && place(*node.right, second, result);
}

template <class... T> bool read_exact(std::istream &in, T &...items) {
  (in >> ... >> items);
  return bool(in) && (in >> std::ws).eof();
}

class TilingTree {
public:
  void execute(const std::string &line, std::ostream &out) {
    std::istringstream in(line);
    std::string command;
    in >> command;
    if (command == "layout") {
      Rect bounds{};
      if (!read_exact(in, bounds.x, bounds.y, bounds.w, bounds.h))
        out << "error invalid_command\n";
      else
        layout(bounds, out);
      return;
    }
    out << edit(command, in) << '\n';
  }

private:
  static constexpr const char *malformed = "error invalid_command";
  static constexpr const char *missing = "error unknown_id";

  const char *edit(std::string_view command, std::istream &in) {
    if (command == "insert" || command == "remove") {
      Id id = 0;
      if (!read_exact(in, id) || !valid_id(id))
        return malformed;
      if (command == "remove")
        return erase_leaf(root_, id) ? "ok" : missing;
      if (find(root_, id))
        return "error duplicate_id";
      if (root_)
        return "error tree_not_empty";
      root_ = std::make_unique<Node>(id);
      return "ok";
    }
    if (command == "split")
      return split(in);
    if (command == "swap") {
      Id first = 0, second = 0;
      if (!read_exact(in, first, second) || !valid_id(first) ||
          !valid_id(second))
        return malformed;
      auto *left = find(root_, first);
      auto *right = find(root_, second);
      if (!left || !right)
        return missing;
      std::swap((*left)->id, (*right)->id);
      return "ok";
    }
    if (command == "set_ratio" || command == "flip" || command == "equalize")
      return edit_branch(command, in);
    return malformed;
  }

  const char *split(std::istream &in) {
    Id target = 0, added = 0;
    char axis = '\0';
    std::int64_t ratio = 0;
    if (!read_exact(in, target, added, axis, ratio) || !valid_id(target) ||
        !valid_id(added) || (axis != 'x' && axis != 'y'))
      return malformed;
    auto *leaf = find(root_, target);
    if (!leaf)
      return missing;
    if (find(root_, added))
      return "error duplicate_id";
    if (!valid_ratio(ratio))
      return "error invalid_ratio";
    *leaf = std::make_unique<Node>(axis, ratio, target, added);
    return "ok";
  }

  const char *edit_branch(std::string_view command, std::istream &in) {
    std::string path;
    std::int64_t ratio = 0;
    if (!(command == "set_ratio" ? read_exact(in, path, ratio)
                                 : read_exact(in, path)))
      return malformed;
    auto *node = lookup(root_, path);
    if (!node)
      return "error unknown_path";
    if (node->leaf())
      return "error not_split";
    if (command == "set_ratio") {
      if (!valid_ratio(ratio))
        return "error invalid_ratio";
      node->ratio = ratio;
    } else if (command == "flip") {
      node->axis = node->axis == 'x' ? 'y' : 'x';
    } else {
      equalize(*node);
    }
    return "ok";
  }

  void layout(Rect bounds, std::ostream &out) const {
    if (!valid_bounds(bounds)) {
      out << "error invalid_bounds\n";
      return;
    }
    std::vector<Tile> result;
    if (root_ && !place(*root_, bounds, result)) {
      out << "error no_space\n";
      return;
    }
    std::ranges::sort(result, {}, &Tile::id);
    out << "ok " << result.size() << '\n';
    for (const auto &[id, r] : result)
      out << "tile " << id << ' ' << r.x << ' ' << r.y << ' ' << r.w << ' '
          << r.h << '\n';
  }

  Tree root_;
};
} // namespace

int main() {
  TilingTree tree;
  for (std::string line; std::getline(std::cin, line);)
    tree.execute(line, std::cout);
  return !std::cin.eof() || !std::cout;
}

#pragma once
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace v5 {
struct PortEdge {
  std::string id, from, to;
};

inline std::set<std::string> reachable_ports(const std::vector<PortEdge> &edges,
                                             const std::string &seed,
                                             bool backward) {
  std::set<std::string> ports{seed};
  std::size_t before;
  do {
    before = ports.size();
    for (const auto &edge : edges)
      if (ports.contains(backward ? edge.to : edge.from))
        ports.insert(backward ? edge.from : edge.to);
  } while (ports.size() != before);
  return ports;
}
} // namespace v5

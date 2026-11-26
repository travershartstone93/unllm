#pragma once
#include "unllm/symbolic/common.h"
#include <vector>

namespace unllm::native {
struct SourceSpan {
  size_t begin, end;
  bool contains(SourceSpan other) const {
    return begin <= other.begin && other.end <= end;
  }
  bool overlaps(SourceSpan other) const {
    return begin < other.end && other.begin < end;
  }
};

// One-based inclusive IDs outside the planner, half-open UTF-8 bytes inside.
class SourceWords {
public:
  explicit SourceWords(const std::string &source);
  SourceSpan resolve(const Json &ids) const;
  std::string text(SourceSpan span) const;
  Json table() const;
  const std::vector<SourceSpan> &spans() const { return spans_; }

private:
  const std::string &source_;
  std::vector<SourceSpan> spans_;
};
} // namespace unllm::native

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace unllm::native {
// ICU sentence boundaries as byte offsets in the original UTF-8 text.
std::vector<std::size_t> sentence_ends(std::string_view source);
} // namespace unllm::native

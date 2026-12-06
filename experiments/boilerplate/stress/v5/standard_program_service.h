#pragma once

#include <stdexcept>

extern "C" int unllm_standard_file_1(const char *input, const char *output);

namespace unllm::standard_program {
inline void invoke(const char *input, const char *output) {
  if (unllm_standard_file_1(input, output) != 0)
    throw std::runtime_error("Standard service refused the file");
}
} // namespace unllm::standard_program

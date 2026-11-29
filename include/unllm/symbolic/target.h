#pragma once
#include "process.h"
#include <optional>
namespace unllm::native {
inline constexpr char stream_target_file_env[] = "UNLLM_STREAM_TARGET_FILE_BYTES";
std::int64_t stream_target_file_bytes();
// Run a generated stream target with no network, read-only job/tools, bounded
// output and OS resource limits. Python, when requested, is a target
// executable.
ProcessResult run_stream_target(const std::filesystem::path &job,
                                const std::vector<std::string> &command,
                                const std::string &input, Deadline deadline,
                                bool sanitized = false,
                                std::optional<std::int64_t> file_limit = std::nullopt);
bool output_matches(const Json &expected, const std::string &output, char separator = '\t');
} // namespace unllm::native

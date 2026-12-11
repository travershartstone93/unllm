#pragma once

#include <regex>
#include <string>

namespace unllm::file_conversion {
inline constexpr auto version = "unllm.standard-file-conversion/1";

// A wire defines the accepted file domain and meaning of the conversion.
struct Wire {
    const char* id;
    const char* from;
    const char* to;
    const char* scope;
    int input_bytes;
    int output_bytes;
};

inline constexpr Wire single_frame_gif{
    "single-frame-gif-to-png/1", "image/gif", "image/png",
    "Encode one bounded full-canvas GIF frame as a PNG with the same visible RGBA pixels",
    256 * 1024, 4 * 1024 * 1024
};

inline bool review_candidate(const std::string& request) {
    static const std::regex verb(R"(^\s*(?:please\s+)?convert\b)", std::regex::icase);
    static const std::regex format(R"(\b(?:gif|png)\b)", std::regex::icase);
    return std::regex_search(request, verb) && std::regex_search(request, format);
}

inline const Wire* ground(const std::string& request) {
    static const std::regex one_frame(
        R"(^\s*(?:please\s+)?convert\s+(?:(?:a|one|the)\s+)?single[- ]frame\s+gif(?:\s+(?:file|image))?\s+(?:to|into)\s+(?:a\s+)?png(?:\s+(?:file|image))?\s*[.!]?\s*$)",
        std::regex::icase);
    return std::regex_match(request, one_frame) ? &single_frame_gif : nullptr;
}
} // namespace unllm::file_conversion

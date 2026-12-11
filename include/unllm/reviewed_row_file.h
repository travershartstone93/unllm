#pragma once

#include <cctype>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace unllm::row_file {
inline constexpr auto wire = "standard-row-json";
inline constexpr auto request_limit = 8192;

struct Words {
    std::set<std::string, std::less<>> terms;
    std::vector<std::string> order;

    explicit Words(std::string_view text) {
        std::string word;
        const auto flush = [&] {
            if (!word.empty()) {
                terms.insert(word);
                order.push_back(word);
            }
            word.clear();
        };
        for (const unsigned char ch : text) {
            if (std::isalnum(ch)) word.push_back(static_cast<char>(std::tolower(ch)));
            else flush();
        }
        flush();
    }

    bool any(std::initializer_list<std::string_view> choices) const {
        for (const auto choice : choices)
            if (terms.contains(choice)) return true;
        return false;
    }

    std::size_t first(std::initializer_list<std::string_view> choices) const {
        for (std::size_t i = 0; i < order.size(); ++i)
            for (const auto choice : choices)
                if (order[i] == choice) return i;
        return order.size();
    }
};

inline bool review_candidate(const Words& words) {
    return words.any({"json", "file", "files"}) &&
        words.any({"row", "rows", "record", "records", "entry", "entries"}) &&
        words.any({"id", "ids", "identifier", "identifiers", "key", "keys"});
}

inline bool construction_request(const Words& words) {
    const auto verb = words.first({"build", "create", "write", "make", "generate"});
    const auto product = words.first({"tool", "program", "utility", "application"});
    return verb < 3 && verb < product && product < 9 && review_candidate(words);
}

inline bool signed_pair_candidate(const Words& words) {
    return review_candidate(words) && words.any({"mask", "masks", "bitwise"});
}
} // namespace unllm::row_file

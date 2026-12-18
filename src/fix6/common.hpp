#pragma once
// Internal helpers shared by the fix6 translation units (not public API).
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix6::detail {

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
inline std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}
inline bool containsCi(const std::string& haystack, const std::string& needle) {
    return lower(haystack).find(lower(needle)) != std::string::npos;
}
template <typename T>
inline bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}
inline void pushUnique(std::vector<std::string>& v, const std::string& x) {
    if (!contains(v, x)) v.push_back(x);
}
inline int clamp255(int v) { return std::clamp(v, 0, 255); }

// Function active at a value (first match), or nullptr.
inline const fixtures::ChannelFunction* activeFunction(const fixtures::Channel& ch,
                                                       int value) {
    for (const auto& fn : ch.functions)
        if (value >= fn.dmxRange[0] && value <= fn.dmxRange[1]) return &fn;
    return nullptr;
}

} // namespace lumen::fix6::detail

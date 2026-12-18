#pragma once
// Shared helpers for the fix7 layer (internal, not installed).
#include <algorithm>
#include <cctype>
#include <string>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix7::detail {

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
inline bool startsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}
inline bool containsCi(const std::string& haystack, const std::string& needle) {
    return lower(haystack).find(lower(needle)) != std::string::npos;
}

// Channel at a 1-based mode slot, or nullptr for empty/unknown slots.
inline const fixtures::Channel* channelAt(const fixtures::FixtureDefinition& def,
                                          const fixtures::Mode& mode, int slot) {
    if (slot < 1 || slot > mode.footprint()) return nullptr;
    const auto& key = mode.channels[static_cast<std::size_t>(slot - 1)];
    if (!key) return nullptr;
    return def.channel(*key);
}

// The function whose declared range contains `value`, or nullptr.
inline const fixtures::ChannelFunction* functionAt(const fixtures::Channel& ch, int value) {
    for (const auto& fn : ch.functions)
        if (value >= fn.dmxRange[0] && value <= fn.dmxRange[1]) return &fn;
    return nullptr;
}

} // namespace lumen::fix7::detail

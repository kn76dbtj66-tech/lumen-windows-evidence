#pragma once
// Shared helpers for patch3 translation units (not a public header).
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "lumen/patch3/patch3.hpp"

namespace lumen::patch3::detail {

inline Issue makeIssue(Severity sev, std::string code, std::string message,
                       std::vector<int> ids = {}) {
    Issue i;
    i.severity = sev;
    i.code = std::move(code);
    i.message = std::move(message);
    i.fixtureIds = std::move(ids);
    return i;
}

inline int alignUp(int address, int alignment) {
    if (alignment <= 1) return address;
    const int rem = (address - 1) % alignment;
    return rem == 0 ? address : address + (alignment - rem);
}
inline bool isAligned(int address, int alignment) {
    return alignment <= 1 || (address - 1) % alignment == 0;
}

// Does [address, address+footprint) fit in universe vs fixtures+reserved?
inline bool slotFree(const std::vector<PatchedFixture>& fixtures, int universe, int address,
                     int footprint, int capacity,
                     const std::vector<SlotRange>& reserved = {}) {
    if (universe < 1 || footprint < 1 || address < 1 || address + footprint - 1 > capacity) return false;
    const SlotRange want{universe, address, address + footprint - 1};
    for (const auto& f : fixtures)
        if (f.footprint > 0 && f.range().overlaps(want)) return false;
    for (const auto& r : reserved)
        if (r.overlaps(want)) return false;
    return true;
}

// First aligned free address >= fromAddress in one universe, or -1.
inline int firstFreeFrom(const std::vector<PatchedFixture>& fixtures, int universe, int footprint,
                         int alignment, int capacity, int fromAddress = 1,
                         const std::vector<SlotRange>& reserved = {}) {
    for (const auto& block : patch2::freeRanges(fixtures, universe, capacity, reserved)) {
        const int start = alignUp(std::max(block.start, fromAddress), alignment);
        if (start + footprint - 1 <= block.end) return start;
    }
    return -1;
}

inline const PatchedFixture* findFixture(const std::vector<PatchedFixture>& fixtures, int id) {
    for (const auto& f : fixtures)
        if (f.id == id) return &f;
    return nullptr;
}

inline std::string uniquifyName(const std::string& wanted, const std::set<std::string>& taken) {
    if (!taken.count(wanted)) return wanted;
    for (int n = 2;; ++n) {
        std::string candidate = wanted + " (" + std::to_string(n) + ")";
        if (!taken.count(candidate)) return candidate;
    }
}

inline std::string replaceAll(std::string text, const std::string& token,
                              const std::string& value) {
    std::size_t pos = 0;
    while ((pos = text.find(token, pos)) != std::string::npos) {
        text.replace(pos, token.size(), value);
        pos += value.size();
    }
    return text;
}

// Validate placements against a manager before patchBatch: profile/mode
// known, footprint matches, ids free, slots free (also among themselves).
inline std::string validateForManager(core::PatchManager& manager,
                                      const std::vector<PatchedFixture>& toPatch) {
    std::set<int> ids;
    for (const auto& f : toPatch) {
        if (f.id <= 0) return "fixture id must be > 0: " + std::to_string(f.id);
        if (!ids.insert(f.id).second) return "duplicate id in plan: " + std::to_string(f.id);
        if (manager.fixture(f.id)) return "fixture id already patched: " + std::to_string(f.id);
        const auto* profile = manager.profile(f.profileId);
        if (!profile) return "unknown profile '" + f.profileId + "' for " + f.name;
        const auto* mode = profile->findMode(f.modeName);
        if (!mode) return "unknown mode '" + f.modeName + "' for " + f.name;
        if (mode->footprint() != f.footprint)
            return "footprint mismatch for " + f.name + ": plan " +
                   std::to_string(f.footprint) + " vs profile " +
                   std::to_string(mode->footprint());
        if (!manager.isFree(f.universe, f.address, f.footprint))
            return "slots not free for " + f.name + " at U" + std::to_string(f.universe) +
                   "." + std::to_string(f.address);
    }
    for (std::size_t i = 0; i < toPatch.size(); ++i)
        for (std::size_t j = i + 1; j < toPatch.size(); ++j)
            if (toPatch[i].range().overlaps(toPatch[j].range()))
                return "plan placements overlap: " + toPatch[i].name + " / " + toPatch[j].name;
    return {};
}

} // namespace lumen::patch3::detail

// Rig-level DMX address allocation planning (see addressing.hpp).
#include "lumen/fix7/addressing.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace lumen::fix7 {
namespace {

bool overlaps(int aLo, int aHi, int bLo, int bHi) { return aLo <= bHi && bLo <= aHi; }

int alignUp(int start, int alignment) {
    if (alignment <= 1) return start;
    const int rem = (start - 1) % alignment;
    return rem == 0 ? start : start + (alignment - rem);
}

// Occupancy of one universe: slot -> owner label ("" = free).
struct UniverseMap {
    int universe = 0;
    std::array<std::string, kSlotsPerUniverse + 1> owner{}; // 1-based
    bool reserved[kSlotsPerUniverse + 1]{};
    bool gap[kSlotsPerUniverse + 1]{};

    bool rangeFree(int start, int end) const {
        if (start < 1 || end > kSlotsPerUniverse || end < start) return false;
        for (int s = start; s <= end; ++s)
            if (!owner[static_cast<std::size_t>(s)].empty()) return false;
        return true;
    }
    void occupy(int start, int end, const std::string& who, bool isReserved = false,
                bool isGap = false) {
        for (int s = std::max(1, start); s <= std::min(kSlotsPerUniverse, end); ++s) {
            owner[static_cast<std::size_t>(s)] = who;
            if (isReserved) reserved[s] = true;
            if (isGap) gap[s] = true;
        }
    }
    std::string blocker(int start, int end) const {
        for (int s = std::max(1, start); s <= std::min(kSlotsPerUniverse, end); ++s)
            if (!owner[static_cast<std::size_t>(s)].empty())
                return owner[static_cast<std::size_t>(s)];
        return "";
    }
};

struct Unit {
    std::vector<std::size_t> members; // request indices, in order
    int totalFootprint = 0;           // footprints + internal gaps
    int alignment = 1;
    std::optional<int> universe;      // pinned universe, if any member pins
    bool universeConflict = false;    // members pin different universes
};

int gapOf(const PatchRequest& r, const PatchOptions& opt) {
    return r.gapAfter > 0 ? r.gapAfter : opt.defaultGap;
}

} // namespace

const char* toString(AllocStrategy strategy) {
    return strategy == AllocStrategy::BestFit ? "best-fit" : "first-fit";
}

const Placement* PatchPlan::placement(const std::string& id) const {
    for (const auto& p : placements)
        if (p.id == id) return &p;
    return nullptr;
}

std::vector<std::string> validatePatchInputs(const std::vector<PatchRequest>& requests,
                                             const std::vector<ReservedRange>& reserved,
                                             const PatchOptions& options) {
    std::vector<std::string> issues;
    if (options.firstUniverse < 1)
        issues.push_back("invalid-options: firstUniverse must be >= 1");
    if (options.universeCount < 1)
        issues.push_back("invalid-options: universeCount must be >= 1");
    if (options.defaultGap < 0)
        issues.push_back("invalid-options: defaultGap must be >= 0");
    std::set<std::string> seen;
    for (const auto& r : requests) {
        if (r.id.empty()) {
            issues.push_back("invalid-request: request with empty id");
            continue;
        }
        if (!seen.insert(r.id).second)
            issues.push_back("duplicate-id: '" + r.id + "' requested more than once");
        if (r.footprint < 1 || r.footprint > kSlotsPerUniverse)
            issues.push_back("invalid-request: '" + r.id + "' footprint " +
                             std::to_string(r.footprint) + " outside 1..512");
        if (r.alignment < 1 || r.alignment > kSlotsPerUniverse)
            issues.push_back("invalid-request: '" + r.id + "' alignment " +
                             std::to_string(r.alignment) + " outside 1..512");
        if (r.gapAfter < 0)
            issues.push_back("invalid-request: '" + r.id + "' gapAfter is negative");
        if (r.universe && *r.universe < 1)
            issues.push_back("invalid-request: '" + r.id + "' universe must be >= 1");
        if (r.lockedStart) {
            if (!r.universe)
                issues.push_back("invalid-request: '" + r.id +
                                 "' lockedStart without a pinned universe");
            if (*r.lockedStart < 1 || *r.lockedStart > kSlotsPerUniverse)
                issues.push_back("invalid-request: '" + r.id + "' lockedStart " +
                                 std::to_string(*r.lockedStart) + " outside 1..512");
            if (r.alignment > 1 && (*r.lockedStart - 1) % r.alignment != 0)
                issues.push_back("invalid-request: '" + r.id + "' lockedStart " +
                                 std::to_string(*r.lockedStart) +
                                 " violates its alignment " +
                                 std::to_string(r.alignment));
        }
    }
    for (const auto& rr : reserved) {
        if (rr.universe < 1 || rr.start < 1 || rr.end > kSlotsPerUniverse ||
            rr.end < rr.start)
            issues.push_back("invalid-reserved: range U" + std::to_string(rr.universe) +
                             " " + std::to_string(rr.start) + "-" +
                             std::to_string(rr.end) + " is not a valid slot range");
    }
    return issues;
}

PatchPlan planPatch(const std::vector<PatchRequest>& requests,
                    const std::vector<ReservedRange>& reserved,
                    const PatchOptions& options) {
    PatchPlan plan;
    plan.issues = validatePatchInputs(requests, reserved, options);
    const int firstU = std::max(1, options.firstUniverse);
    const int count = std::max(0, options.universeCount);
    const int lastU = firstU + count - 1;
    plan.stats.universeCount = count;

    std::vector<UniverseMap> maps;
    for (int u = firstU; u <= lastU; ++u) {
        UniverseMap m;
        m.universe = u;
        maps.push_back(std::move(m));
    }
    auto mapFor = [&](int universe) -> UniverseMap* {
        if (universe < firstU || universe > lastU) return nullptr;
        return &maps[static_cast<std::size_t>(universe - firstU)];
    };
    for (const auto& rr : reserved) {
        if (UniverseMap* m = mapFor(rr.universe))
            m->occupy(rr.start, rr.end,
                      "reserved" + (rr.label.empty() ? std::string() : " (" + rr.label + ")"),
                      true);
    }

    std::map<std::string, Placement> placed;
    std::map<std::string, Unplaced> unplaced;
    std::set<std::string> invalidIds;
    {
        std::set<std::string> seen;
        for (const auto& r : requests) {
            const bool bad = r.id.empty() || !seen.insert(r.id).second ||
                             r.footprint < 1 || r.footprint > kSlotsPerUniverse ||
                             r.alignment < 1 || r.alignment > kSlotsPerUniverse ||
                             r.gapAfter < 0 || (r.universe && *r.universe < 1) ||
                             (r.lockedStart && (!r.universe || *r.lockedStart < 1 ||
                                                *r.lockedStart > kSlotsPerUniverse ||
                                                (r.alignment > 1 &&
                                                 (*r.lockedStart - 1) % r.alignment != 0)));
            if (bad && !r.id.empty() && !invalidIds.count(r.id)) {
                invalidIds.insert(r.id);
                unplaced[r.id] = {r.id, "invalid-request",
                                  "request failed validation; see issues"};
            }
        }
    }

    auto placeAt = [&](const PatchRequest& r, int universe, int start, bool locked) {
        Placement p;
        p.id = r.id;
        p.universe = universe;
        p.start = start;
        p.end = start + r.footprint - 1;
        p.locked = locked;
        placed[r.id] = p;
        UniverseMap* m = mapFor(universe);
        m->occupy(p.start, p.end, "'" + r.id + "'");
        const int gap = gapOf(r, options);
        if (gap > 0 && p.end < kSlotsPerUniverse)
            m->occupy(p.end + 1, std::min(kSlotsPerUniverse, p.end + gap),
                      "gap after '" + r.id + "'", false, true);
    };

    // 1) Locked placements: honoured exactly or reported, never moved.
    for (const auto& r : requests) {
        if (!r.lockedStart || invalidIds.count(r.id) || placed.count(r.id)) continue;
        if (!r.group.empty()) {
            unplaced[r.id] = {r.id, "group-locked",
                              "locked start inside group '" + r.group +
                                  "' is not supported; lock the whole group by "
                                  "pinning its universe instead"};
            continue;
        }
        UniverseMap* m = mapFor(*r.universe);
        if (!m) {
            unplaced[r.id] = {r.id, "universe-outside-window",
                              "locked to U" + std::to_string(*r.universe) +
                                  " but the window is U" + std::to_string(firstU) +
                                  "..U" + std::to_string(lastU)};
            continue;
        }
        const int end = *r.lockedStart + r.footprint - 1;
        if (end > kSlotsPerUniverse) {
            unplaced[r.id] = {r.id, "locked-overflow",
                              "locked at U" + std::to_string(*r.universe) + " @ " +
                                  std::to_string(*r.lockedStart) + " with footprint " +
                                  std::to_string(r.footprint) + " runs past slot 512"};
            continue;
        }
        if (!m->rangeFree(*r.lockedStart, end)) {
            unplaced[r.id] = {r.id, "locked-conflict",
                              "locked range U" + std::to_string(*r.universe) + " " +
                                  std::to_string(*r.lockedStart) + "-" +
                                  std::to_string(end) + " overlaps " +
                                  m->blocker(*r.lockedStart, end)};
            continue;
        }
        placeAt(r, *r.universe, *r.lockedStart, true);
    }

    // 2) Units: groups (contiguous) and singles, in first-appearance order.
    std::vector<Unit> units;
    std::map<std::string, std::size_t> groupUnit;
    for (std::size_t i = 0; i < requests.size(); ++i) {
        const auto& r = requests[i];
        if (invalidIds.count(r.id) || placed.count(r.id) || unplaced.count(r.id)) continue;
        if (r.group.empty()) {
            Unit u;
            u.members = {i};
            u.totalFootprint = r.footprint;
            u.alignment = r.alignment;
            u.universe = r.universe;
            units.push_back(std::move(u));
        } else {
            auto [it, inserted] = groupUnit.try_emplace(r.group, units.size());
            if (inserted) units.push_back(Unit{});
            Unit& u = units[it->second];
            if (!u.members.empty())
                u.totalFootprint += gapOf(requests[u.members.back()], options);
            u.members.push_back(i);
            u.totalFootprint += r.footprint;
            u.alignment = std::max(u.alignment, r.alignment);
            if (r.universe) {
                if (u.universe && *u.universe != *r.universe) u.universeConflict = true;
                u.universe = r.universe;
            }
        }
    }

    // Candidate start slots in one universe for a unit of `size` slots.
    auto findInUniverse = [&](const UniverseMap& m, const Unit& u,
                              int trailingGap) -> std::optional<int> {
        std::optional<int> best;
        int bestLeftover = kSlotsPerUniverse + 1;
        int s = 1;
        while (s <= kSlotsPerUniverse) {
            if (!m.owner[static_cast<std::size_t>(s)].empty()) { ++s; continue; }
            int blockEnd = s;
            while (blockEnd + 1 <= kSlotsPerUniverse &&
                   m.owner[static_cast<std::size_t>(blockEnd + 1)].empty())
                ++blockEnd;
            const int start = alignUp(s, u.alignment);
            const int end = start + u.totalFootprint - 1;
            // Trailing gap must fit too, unless the unit ends at 512.
            const bool fits = end <= blockEnd &&
                              (end == kSlotsPerUniverse ||
                               end + trailingGap <= blockEnd);
            if (fits && end <= kSlotsPerUniverse) {
                if (options.strategy == AllocStrategy::FirstFit) return start;
                const int leftover = (blockEnd - s + 1) - (end - s + 1);
                if (leftover < bestLeftover) {
                    bestLeftover = leftover;
                    best = start;
                }
            }
            s = blockEnd + 1;
        }
        return best;
    };

    for (const auto& u : units) {
        const PatchRequest& head = requests[u.members.front()];
        const int trailingGap = gapOf(requests[u.members.back()], options);
        auto failAll = [&](const std::string& code, const std::string& detail) {
            for (std::size_t idx : u.members)
                unplaced[requests[idx].id] = {requests[idx].id, code, detail};
        };
        if (u.universeConflict) {
            failAll("invalid-request",
                    "group '" + head.group + "' pins more than one universe");
            continue;
        }
        if (u.totalFootprint > kSlotsPerUniverse) {
            failAll("no-space", "needs " + std::to_string(u.totalFootprint) +
                                    " contiguous slots, more than one universe");
            continue;
        }
        std::optional<std::pair<int, int>> choice; // universe, start
        int bestLeftover = kSlotsPerUniverse + 1;
        for (const auto& m : maps) {
            if (u.universe && m.universe != *u.universe) continue;
            auto start = findInUniverse(m, u, trailingGap);
            if (!start) continue;
            if (options.strategy == AllocStrategy::FirstFit) {
                choice = {{m.universe, *start}};
                break;
            }
            // BestFit across universes: smallest containing free block.
            int blockLo = *start, blockHi = *start;
            while (blockLo > 1 && m.owner[static_cast<std::size_t>(blockLo - 1)].empty())
                --blockLo;
            while (blockHi < kSlotsPerUniverse &&
                   m.owner[static_cast<std::size_t>(blockHi + 1)].empty())
                ++blockHi;
            const int leftover = (blockHi - blockLo + 1) - u.totalFootprint;
            if (leftover < bestLeftover) {
                bestLeftover = leftover;
                choice = {{m.universe, *start}};
            }
        }
        if (!choice) {
            if (u.universe && !mapFor(*u.universe))
                failAll("universe-outside-window",
                        "pinned to U" + std::to_string(*u.universe) +
                            " but the window is U" + std::to_string(firstU) + "..U" +
                            std::to_string(lastU));
            else
                failAll("no-space",
                        "no contiguous " + std::to_string(u.totalFootprint) +
                            "-slot block" +
                            (u.universe ? " in U" + std::to_string(*u.universe)
                                        : " in the universe window") +
                            (u.alignment > 1
                                 ? " at alignment " + std::to_string(u.alignment)
                                 : ""));
            continue;
        }
        int cursor = choice->second;
        for (std::size_t k = 0; k < u.members.size(); ++k) {
            const PatchRequest& r = requests[u.members[k]];
            placeAt(r, choice->first, cursor, false);
            cursor += r.footprint + gapOf(r, options);
        }
    }

    // Assemble in request order (first occurrence of each id).
    std::set<std::string> emitted;
    for (const auto& r : requests) {
        if (r.id.empty() || !emitted.insert(r.id).second) continue;
        if (auto it = placed.find(r.id); it != placed.end())
            plan.placements.push_back(it->second);
        else if (auto it = unplaced.find(r.id); it != unplaced.end())
            plan.unplaced.push_back(it->second);
    }

    for (const auto& m : maps) {
        int s = 1;
        while (s <= kSlotsPerUniverse) {
            const std::string& owner = m.owner[static_cast<std::size_t>(s)];
            if (owner.empty()) {
                int e = s;
                while (e + 1 <= kSlotsPerUniverse &&
                       m.owner[static_cast<std::size_t>(e + 1)].empty())
                    ++e;
                plan.freeBlocks.push_back({m.universe, s, e});
                plan.stats.freeSlots += e - s + 1;
                plan.stats.largestFreeBlock =
                    std::max(plan.stats.largestFreeBlock, e - s + 1);
                s = e + 1;
            } else {
                if (m.reserved[s]) ++plan.stats.reservedSlots;
                else if (!m.gap[s]) ++plan.stats.usedSlots;
                ++s;
            }
        }
    }
    if (plan.stats.freeSlots > 0)
        plan.stats.fragmentationPct =
            100.0 * (1.0 - static_cast<double>(plan.stats.largestFreeBlock) /
                               static_cast<double>(plan.stats.freeSlots));
    return plan;
}

std::vector<std::string> checkPatch(const std::vector<Placement>& placements,
                                    const std::vector<ReservedRange>& reserved) {
    std::vector<std::string> issues;
    std::set<std::string> seen;
    for (const auto& p : placements) {
        if (!seen.insert(p.id).second)
            issues.push_back("duplicate-id: '" + p.id + "' placed more than once");
        if (p.universe < 1 || p.start < 1 || p.end < p.start)
            issues.push_back("invalid-placement: '" + p.id + "' U" +
                             std::to_string(p.universe) + " " + std::to_string(p.start) +
                             "-" + std::to_string(p.end));
        else if (p.end > kSlotsPerUniverse)
            issues.push_back("overflow: '" + p.id + "' ends at slot " +
                             std::to_string(p.end) + " past 512 in U" +
                             std::to_string(p.universe));
        for (const auto& rr : reserved)
            if (rr.universe == p.universe && overlaps(p.start, p.end, rr.start, rr.end))
                issues.push_back("reserved-overlap: '" + p.id + "' overlaps reserved " +
                                 std::to_string(rr.start) + "-" + std::to_string(rr.end) +
                                 (rr.label.empty() ? "" : " (" + rr.label + ")") +
                                 " in U" + std::to_string(p.universe));
    }
    for (std::size_t i = 0; i < placements.size(); ++i)
        for (std::size_t j = i + 1; j < placements.size(); ++j) {
            const auto& a = placements[i];
            const auto& b = placements[j];
            if (a.universe == b.universe && overlaps(a.start, a.end, b.start, b.end))
                issues.push_back("overlap: '" + a.id + "' and '" + b.id + "' share slots in U" +
                                 std::to_string(a.universe));
        }
    return issues;
}

std::optional<int> suggestUniverseCount(const std::vector<PatchRequest>& requests,
                                        const std::vector<ReservedRange>& reserved,
                                        PatchOptions options) {
    if (!validatePatchInputs(requests, reserved, options).empty()) return std::nullopt;
    for (int n = 1; n <= 64; ++n) {
        options.universeCount = n;
        if (planPatch(requests, reserved, options).complete()) return n;
    }
    return std::nullopt;
}

std::optional<std::array<bool, 9>> dipSwitches(int startAddress) {
    if (startAddress < 1 || startAddress > 511) return std::nullopt; // 9 bits
    std::array<bool, 9> sw{};
    for (int i = 0; i < 9; ++i) sw[static_cast<std::size_t>(i)] = (startAddress >> i) & 1;
    return sw;
}

std::optional<std::string> dipSwitchString(int startAddress) {
    auto sw = dipSwitches(startAddress);
    if (!sw) return std::nullopt;
    std::string out;
    for (int i = 0; i < 9; ++i) {
        if (i) out += '-';
        out += (*sw)[static_cast<std::size_t>(i)] ? '1' : '0';
    }
    return out;
}

std::optional<long long> absoluteAddress(int universe, int start) {
    if (universe < 1 || start < 1 || start > kSlotsPerUniverse) return std::nullopt;
    return static_cast<long long>(universe - 1) * kSlotsPerUniverse + start;
}

std::optional<std::pair<int, int>> fromAbsolute(long long absolute) {
    if (absolute < 1) return std::nullopt;
    const long long zero = absolute - 1;
    return {{static_cast<int>(zero / kSlotsPerUniverse) + 1,
             static_cast<int>(zero % kSlotsPerUniverse) + 1}};
}

std::string placementLabel(const Placement& p) {
    return "U" + std::to_string(p.universe) + " @ " + std::to_string(p.start) + "-" +
           std::to_string(p.end);
}

} // namespace lumen::fix7

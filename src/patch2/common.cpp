#include "lumen/patch2/common.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <sstream>

namespace lumen::patch2 {
namespace {

int clampCapacity(int capacity) {
    return std::clamp(capacity, 1, kUniverseCapacity);
}

// Occupancy bitmap for one universe; index 0 = slot 1.
std::array<bool, kUniverseCapacity> occupancyMap(const std::vector<PatchedFixture>& fixtures,
                                                 int universe, int capacity,
                                                 const std::vector<SlotRange>& reserved,
                                                 int ignoreFixtureId = -1) {
    std::array<bool, kUniverseCapacity> occ{};
    occ.fill(false);
    const int cap = clampCapacity(capacity);
    auto mark = [&](int start, int end) {
        for (int slot = std::max(start, 1); slot <= std::min(end, cap); ++slot)
            occ[static_cast<std::size_t>(slot - 1)] = true;
    };
    for (const auto& f : fixtures) {
        if (f.universe != universe || f.footprint <= 0 || f.id == ignoreFixtureId) continue;
        mark(f.address, f.endAddress());
    }
    for (const auto& r : reserved)
        if (r.universe == universe) mark(r.start, r.end);
    return occ;
}

} // namespace

std::string SlotRange::toString() const {
    std::ostringstream out;
    out << 'U' << universe << '.' << start;
    if (end != start) out << '-' << end;
    return out.str();
}

PatchedFixture fromInstance(const core::FixtureInstance& instance, int footprint) {
    return PatchedFixture{instance.id, instance.name, instance.profileId, instance.modeName,
                          instance.universe, instance.address, footprint};
}

std::vector<PatchedFixture> snapshot(const core::PatchManager& manager) {
    std::vector<PatchedFixture> out;
    for (const auto& f : manager.fixtures())
        out.push_back(fromInstance(f, manager.footprintOf(f)));
    return out;
}

std::vector<SlotRange> freeRanges(const std::vector<PatchedFixture>& fixtures, int universe,
                                  int capacity, const std::vector<SlotRange>& reserved) {
    const int cap = clampCapacity(capacity);
    const auto occ = occupancyMap(fixtures, universe, cap, reserved);
    std::vector<SlotRange> out;
    int slot = 1;
    while (slot <= cap) {
        if (occ[static_cast<std::size_t>(slot - 1)]) { ++slot; continue; }
        const int start = slot;
        while (slot <= cap && !occ[static_cast<std::size_t>(slot - 1)]) ++slot;
        out.push_back(SlotRange{universe, start, slot - 1});
    }
    return out;
}

int findFreeAddress(const std::vector<PatchedFixture>& fixtures, int universe, int footprint,
                    int alignment, int capacity, const std::vector<SlotRange>& reserved,
                    int ignoreFixtureId) {
    if (footprint < 1 || footprint > clampCapacity(capacity)) return -1;
    const int align = std::max(alignment, 1);
    const int cap = clampCapacity(capacity);
    const auto occ = occupancyMap(fixtures, universe, cap, reserved, ignoreFixtureId);
    for (int addr = 1; addr + footprint - 1 <= cap; ++addr) {
        if ((addr - 1) % align != 0) continue;
        bool free = true;
        for (int i = 0; i < footprint; ++i)
            if (occ[static_cast<std::size_t>(addr + i - 1)]) { free = false; break; }
        if (free) return addr;
    }
    return -1;
}

bool rangeIsFree(const std::vector<PatchedFixture>& fixtures, const SlotRange& range,
                 int ignoreFixtureId) {
    if (range.empty() || range.start < 1 || range.end > kUniverseCapacity) return false;
    for (const auto& f : fixtures) {
        if (f.id == ignoreFixtureId || f.footprint <= 0) continue;
        if (f.range().overlaps(range)) return false;
    }
    return true;
}

UniverseStats universeStats(const std::vector<PatchedFixture>& fixtures, int universe,
                            int capacity, const std::vector<SlotRange>& reserved,
                            std::string label) {
    UniverseStats stats;
    stats.universe = universe;
    stats.label = std::move(label);
    stats.capacity = clampCapacity(capacity);

    std::array<bool, kUniverseCapacity> usedByFixture{};
    usedByFixture.fill(false);
    for (const auto& f : fixtures) {
        if (f.universe != universe) continue;
        ++stats.fixtureCount;
        if (f.footprint <= 0) continue;
        for (int slot = std::max(f.address, 1);
             slot <= std::min(f.endAddress(), stats.capacity); ++slot)
            usedByFixture[static_cast<std::size_t>(slot - 1)] = true;
    }
    std::array<bool, kUniverseCapacity> reservedMap{};
    reservedMap.fill(false);
    for (const auto& r : reserved) {
        if (r.universe != universe) continue;
        for (int slot = std::max(r.start, 1); slot <= std::min(r.end, stats.capacity); ++slot)
            reservedMap[static_cast<std::size_t>(slot - 1)] = true;
    }
    for (int i = 0; i < stats.capacity; ++i) {
        if (usedByFixture[static_cast<std::size_t>(i)]) ++stats.usedSlots;
        else if (reservedMap[static_cast<std::size_t>(i)]) ++stats.reservedSlots;
    }
    stats.freeSlots = stats.capacity - stats.usedSlots - stats.reservedSlots;
    for (const auto& block : freeRanges(fixtures, universe, stats.capacity, reserved))
        stats.largestFreeBlock = std::max(stats.largestFreeBlock, block.size());
    stats.utilization = stats.capacity > 0
                            ? static_cast<double>(stats.usedSlots) / stats.capacity : 0.0;
    stats.fragmentation = stats.freeSlots > 0
                              ? 1.0 - static_cast<double>(stats.largestFreeBlock) / stats.freeSlots
                              : 0.0;
    return stats;
}

std::vector<UniverseStats> loadReport(const std::vector<PatchedFixture>& fixtures) {
    std::set<int> universes;
    for (const auto& f : fixtures)
        if (f.universe >= 1) universes.insert(f.universe);
    std::vector<UniverseStats> out;
    for (int universe : universes) out.push_back(universeStats(fixtures, universe));
    return out;
}

OpResult applyMoves(core::PatchManager& manager, const std::vector<Move>& moves) {
    // Resolve and validate the final state as a whole before touching anything.
    auto finalState = snapshot(manager);
    std::map<int, std::size_t> indexById;
    for (std::size_t i = 0; i < finalState.size(); ++i) indexById[finalState[i].id] = i;

    std::vector<Move> effective;
    std::set<int> seen;
    for (const auto& move : moves) {
        auto it = indexById.find(move.fixtureId);
        if (it == indexById.end())
            return OpResult::fail("no fixture " + std::to_string(move.fixtureId));
        if (!seen.insert(move.fixtureId).second)
            return OpResult::fail("duplicate move for fixture " + std::to_string(move.fixtureId));
        PatchedFixture& target = finalState[it->second];
        if (target.footprint <= 0)
            return OpResult::fail("fixture " + std::to_string(move.fixtureId) +
                                  " has unknown footprint");
        if (move.toUniverse < 1 || move.toUniverse > kMaxUniverse)
            return OpResult::fail("target universe out of range for fixture " +
                                  std::to_string(move.fixtureId));
        if (move.toAddress < 1 || move.toAddress + target.footprint - 1 > kUniverseCapacity)
            return OpResult::fail("target address out of bounds for fixture " +
                                  std::to_string(move.fixtureId));
        if (target.universe == move.toUniverse && target.address == move.toAddress) continue;
        effective.push_back(Move{move.fixtureId, target.universe, target.address,
                                 move.toUniverse, move.toAddress});
        target.universe = move.toUniverse;
        target.address = move.toAddress;
    }
    if (effective.empty()) return OpResult::success(0);

    // Final-state overlap check (the whole point: intermediate states may
    // collide, the destination must not).
    for (std::size_t i = 0; i < finalState.size(); ++i) {
        if (finalState[i].footprint <= 0) continue;
        for (std::size_t j = i + 1; j < finalState.size(); ++j) {
            if (finalState[j].footprint <= 0) continue;
            if (finalState[i].range().overlaps(finalState[j].range()))
                return OpResult::fail("final state collides: fixtures " +
                                      std::to_string(finalState[i].id) + " and " +
                                      std::to_string(finalState[j].id) + " in universe " +
                                      std::to_string(finalState[i].universe));
        }
    }

    // Park every moving fixture on its own scratch universe, then move home.
    int scratch = 0;
    for (const auto& f : finalState) scratch = std::max(scratch, f.universe);
    for (const auto& move : effective) scratch = std::max(scratch, move.toUniverse);
    scratch += 1000;

    int undoSteps = 0;
    auto rollback = [&]() {
        // Best effort: park again, then restore originals.
        int park = scratch + 1000;
        for (const auto& move : effective) {
            const auto* current = manager.fixture(move.fixtureId);
            if (current && (current->universe != move.fromUniverse ||
                            current->address != move.fromAddress)) {
                manager.move(move.fixtureId, park++, current->address);
                ++undoSteps;
            }
        }
        for (const auto& move : effective) {
            const auto* current = manager.fixture(move.fixtureId);
            if (current && (current->universe != move.fromUniverse ||
                            current->address != move.fromAddress)) {
                manager.move(move.fixtureId, move.fromUniverse, move.fromAddress);
                ++undoSteps;
            }
        }
    };

    for (std::size_t i = 0; i < effective.size(); ++i) {
        const auto& move = effective[i];
        auto parked = manager.move(move.fixtureId, scratch + static_cast<int>(i), move.fromAddress);
        if (!parked.ok) {
            rollback();
            return OpResult::fail("could not park fixture " + std::to_string(move.fixtureId) +
                                  ": " + parked.error + " (rolled back)");
        }
        ++undoSteps;
    }
    for (const auto& move : effective) {
        auto home = manager.move(move.fixtureId, move.toUniverse, move.toAddress);
        if (!home.ok) {
            rollback();
            return OpResult::fail("could not move fixture " + std::to_string(move.fixtureId) +
                                  ": " + home.error + " (rolled back)");
        }
        ++undoSteps;
    }
    return OpResult::success(undoSteps);
}

std::string severityName(Severity severity) {
    switch (severity) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
    }
    return "error";
}

std::string issuesToText(const std::vector<Issue>& issues) {
    std::ostringstream out;
    for (const auto& issue : issues) {
        out << '[' << severityName(issue.severity) << "] " << issue.message;
        if (issue.range) out << " (" << issue.range->toString() << ')';
        out << '\n';
    }
    return out.str();
}

} // namespace lumen::patch2

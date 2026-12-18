#pragma once
// LUMEN patch2 -- depth layer over core::PatchManager.
//
// Scope (foundation checkpoint, demo mode only -- no physical output):
//   * universe planning   (planning.hpp)
//   * address conflicts   (conflicts.hpp)
//   * clone fixtures      (clone.hpp)
//   * fixture swap        (swap.hpp)
//
// Design: every operation is plan/preview first, apply second. Planning and
// conflict analysis work on plain PatchedFixture lists, so imported patch
// lists that PatchManager would refuse (overlaps, duplicates, out of bounds)
// can still be inspected and repaired. Apply helpers go through
// core::PatchManager, which stays the single authority on a live patch.
//
// Undo honesty: PatchManager has no multi-fixture move/replace primitive, so
// apply helpers that need several manager calls report how many undo steps
// they created (OpResult::undoSteps) instead of pretending to be one step.
// Nothing here enables DMX/network output; universes are virtual numbers.
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/fixture.hpp"

namespace lumen::patch2 {

inline constexpr int kUniverseCapacity = 512;
inline constexpr int kMaxUniverse = 65535;

// Inclusive DMX slot range inside one universe, e.g. universe 2, 101..116.
struct SlotRange {
    int universe = 1;
    int start = 1; // 1-based, inclusive
    int end = 0;   // inclusive; end < start means empty
    [[nodiscard]] int size() const { return end >= start ? end - start + 1 : 0; }
    [[nodiscard]] bool empty() const { return size() == 0; }
    [[nodiscard]] bool overlaps(const SlotRange& other) const {
        return universe == other.universe && !empty() && !other.empty() &&
               start <= other.end && other.start <= end;
    }
    [[nodiscard]] std::optional<SlotRange> intersection(const SlotRange& other) const {
        if (!overlaps(other)) return std::nullopt;
        return SlotRange{universe, start > other.start ? start : other.start,
                         end < other.end ? end : other.end};
    }
    [[nodiscard]] std::string toString() const; // "U2.101-116"
};

// One patched fixture with its footprint resolved. footprint <= 0 means the
// profile/mode is unknown; such fixtures are reported, never guessed at.
struct PatchedFixture {
    int id = 0;
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;   // 1-based start slot
    int footprint = 0; // DMX slots; <= 0 = unknown
    [[nodiscard]] int endAddress() const { return footprint > 0 ? address + footprint - 1 : address - 1; }
    [[nodiscard]] SlotRange range() const { return {universe, address, endAddress()}; }
    [[nodiscard]] core::FixtureInstance toInstance() const {
        return core::FixtureInstance{id, name, profileId, modeName, universe, address};
    }
};

PatchedFixture fromInstance(const core::FixtureInstance& instance, int footprint);
// Snapshot of a live patch with footprints resolved through the manager.
std::vector<PatchedFixture> snapshot(const core::PatchManager& manager);

enum class Severity { Info, Warning, Error };

struct Issue {
    Severity severity = Severity::Error;
    std::string code;    // stable machine-readable code, e.g. "overlap"
    std::string message; // human-readable, English (UI localizes by code)
    std::vector<int> fixtureIds;
    std::optional<SlotRange> range;
};

struct OpResult {
    bool ok = false;
    std::string error;   // empty when ok
    int undoSteps = 0;   // PatchManager undo steps the apply created
    static OpResult success(int undoSteps = 0) { return {true, {}, undoSteps}; }
    static OpResult fail(std::string e) { return {false, std::move(e), 0}; }
};

// One fixture relocation. from* is informational; apply uses the manager's
// current position as the rollback target.
struct Move {
    int fixtureId = 0;
    int fromUniverse = 1;
    int fromAddress = 1;
    int toUniverse = 1;
    int toAddress = 1;
};

// Free slot ranges in one universe given occupied fixtures and reserved
// ranges (both clipped to [1, capacity]). Sorted by start, non-adjacent.
std::vector<SlotRange> freeRanges(const std::vector<PatchedFixture>& fixtures, int universe,
                                  int capacity = kUniverseCapacity,
                                  const std::vector<SlotRange>& reserved = {});
// First aligned address with `footprint` free slots, or -1. Alignment means
// (address - 1) % alignment == 0, so alignment 16 gives 1, 17, 33, ...
// ignoreFixtureId -1 ignores nothing (fixture ids are > 0 in a valid patch,
// but imported lists may carry id 0 and must still block their slots).
int findFreeAddress(const std::vector<PatchedFixture>& fixtures, int universe, int footprint,
                    int alignment = 1, int capacity = kUniverseCapacity,
                    const std::vector<SlotRange>& reserved = {},
                    int ignoreFixtureId = -1);
bool rangeIsFree(const std::vector<PatchedFixture>& fixtures, const SlotRange& range,
                 int ignoreFixtureId = -1);

struct UniverseStats {
    int universe = 1;
    std::string label;
    int capacity = kUniverseCapacity;
    int fixtureCount = 0;
    int usedSlots = 0;     // fixture footprints only
    int reservedSlots = 0; // reserved ranges (excluding fixture overlap)
    int freeSlots = 0;
    int largestFreeBlock = 0;
    double utilization = 0.0;   // usedSlots / capacity
    double fragmentation = 0.0; // 0 = one clean free block, ->1 = shattered
};
UniverseStats universeStats(const std::vector<PatchedFixture>& fixtures, int universe,
                            int capacity = kUniverseCapacity,
                            const std::vector<SlotRange>& reserved = {},
                            std::string label = {});
// Stats for every universe present in the list, sorted by universe.
std::vector<UniverseStats> loadReport(const std::vector<PatchedFixture>& fixtures);

// Apply a set of moves to a live patch. The final state is validated as a
// whole first (so swaps and defrag, whose intermediate states would collide,
// are accepted); execution parks each moving fixture on a scratch universe
// and then moves it home, so no intermediate state can collide either.
// On any unexpected manager failure the original positions are restored.
// undoSteps == 2 * (fixtures actually moved).
OpResult applyMoves(core::PatchManager& manager, const std::vector<Move>& moves);

std::string severityName(Severity severity);
std::string issuesToText(const std::vector<Issue>& issues);

} // namespace lumen::patch2

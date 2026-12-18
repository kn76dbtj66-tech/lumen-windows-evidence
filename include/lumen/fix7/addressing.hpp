#pragma once
// LUMEN fixture depth-7: rig-level DMX address allocation planning.
//
// Given fixture requests (footprint, optional pinned universe/address,
// alignment, trailing gap, contiguous groups) and reserved ranges, produce
// a deterministic patch plan across a universe window, or explain exactly
// why a request could not be placed. Locked addresses are never silently
// moved, placements never wrap past slot 512, and an unplaced fixture is
// reported with a stable reason code -- never dropped. Demo mode only:
// a plan is data; nothing here emits DMX or enables physical output.
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix7 {

inline constexpr int kSlotsPerUniverse = 512;

struct ReservedRange {
    int universe = 1;  // absolute universe number (>= 1)
    int start = 1;     // 1-based, inclusive
    int end = 1;       // 1-based, inclusive, >= start
    std::string label; // e.g. "house dimmers", shown in conflict reports
};

struct PatchRequest {
    std::string id;            // unique fixture instance id, e.g. "LX12"
    int footprint = 0;         // slots consumed, 1..512
    std::optional<int> universe;    // pin to this absolute universe
    std::optional<int> lockedStart; // pin start slot (requires universe)
    int alignment = 1;         // start-1 must be a multiple of this (1..512)
    int gapAfter = 0;          // free slots to leave after this fixture
    std::string group;         // non-empty: members placed contiguously,
                               // in request order, in one universe
};

enum class AllocStrategy { FirstFit, BestFit };
[[nodiscard]] const char* toString(AllocStrategy strategy);

struct PatchOptions {
    int firstUniverse = 1;   // absolute number of the first universe
    int universeCount = 4;   // size of the allocation window
    AllocStrategy strategy = AllocStrategy::FirstFit;
    int defaultGap = 0;      // gap applied when a request leaves gapAfter 0
};

struct Placement {
    std::string id;
    int universe = 0;
    int start = 0; // 1-based
    int end = 0;   // inclusive: start + footprint - 1
    bool locked = false;
};

struct Unplaced {
    std::string id;
    std::string code;   // stable: invalid-request, locked-conflict,
                        // locked-overflow, group-locked, no-space,
                        // universe-outside-window
    std::string detail; // human-readable, names the blocker
};

struct FreeBlock {
    int universe = 0;
    int start = 0;
    int end = 0; // inclusive
    [[nodiscard]] int size() const { return end - start + 1; }
};

struct PatchStats {
    int universeCount = 0;
    int usedSlots = 0;     // fixture footprints only (gaps excluded)
    int reservedSlots = 0; // inside the window, overlaps counted once
    int freeSlots = 0;     // neither used, reserved, nor gap
    int largestFreeBlock = 0;
    // 100 * (1 - largestFreeBlock/freeSlots); 0 when nothing is free.
    double fragmentationPct = 0.0;
};

struct PatchPlan {
    std::vector<Placement> placements; // request order
    std::vector<Unplaced> unplaced;    // request order
    std::vector<FreeBlock> freeBlocks; // by universe, then start
    std::vector<std::string> issues;   // "code: detail", deterministic order
    PatchStats stats;
    [[nodiscard]] bool complete() const { return unplaced.empty(); }
    [[nodiscard]] const Placement* placement(const std::string& id) const;
};

// Validate requests/options/reserved ranges without allocating. Returns
// "code: detail" issues; empty means the inputs are well-formed (they may
// still not fit -- that is planPatch's job to report).
[[nodiscard]] std::vector<std::string> validatePatchInputs(
    const std::vector<PatchRequest>& requests,
    const std::vector<ReservedRange>& reserved, const PatchOptions& options);

// Allocate. Order: locked placements first (conflicts reported, never
// moved), then groups as single contiguous units, then singles -- each in
// request order. FirstFit takes the lowest universe/address that fits;
// BestFit takes the free block leaving the smallest leftover (ties break
// to the lowest address), which keeps large blocks intact for big modes.
// A trailing gap must fit inside the universe except when the fixture
// ends exactly at 512, where the gap is moot and waived.
[[nodiscard]] PatchPlan planPatch(const std::vector<PatchRequest>& requests,
                                  const std::vector<ReservedRange>& reserved,
                                  const PatchOptions& options);

// Check an existing (e.g. hand-entered or imported) patch for overlaps
// between placements and against reserved ranges, overflow past 512 and
// duplicate ids. Returns "code: detail" issues; empty means clean.
[[nodiscard]] std::vector<std::string> checkPatch(
    const std::vector<Placement>& placements,
    const std::vector<ReservedRange>& reserved);

// Smallest universe window (from options.firstUniverse, same strategy and
// gaps) in which every request places, searching 1..64 universes.
// nullopt when even 64 do not suffice or the inputs are invalid.
[[nodiscard]] std::optional<int> suggestUniverseCount(
    const std::vector<PatchRequest>& requests,
    const std::vector<ReservedRange>& reserved, PatchOptions options);

// 9-bit DIP-switch encoding of a start address: switch i (0-based) is ON
// when bit i of the address is set -- the common binary convention.
// Nine switches encode 1..511 only, so 512 (and anything outside
// 1..511) returns nullopt rather than a wrong all-off pattern. dipSwitchString renders "ON OFF ..." compactly
// as e.g. "1-0-0-0-0-0-0-0-0" for address 1 (switch 1 first).
[[nodiscard]] std::optional<std::array<bool, 9>> dipSwitches(int startAddress);
[[nodiscard]] std::optional<std::string> dipSwitchString(int startAddress);

// Absolute slot numbering across universes: universe 1 slot 1 == 1.
// fromAbsolute is the inverse; both reject non-positive input.
[[nodiscard]] std::optional<long long> absoluteAddress(int universe, int start);
[[nodiscard]] std::optional<std::pair<int, int>> fromAbsolute(long long absolute);

// "U2 @ 137-152" style label for paperwork and patch sheets.
[[nodiscard]] std::string placementLabel(const Placement& placement);

} // namespace lumen::fix7

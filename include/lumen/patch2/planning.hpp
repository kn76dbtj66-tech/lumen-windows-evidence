#pragma once
// Universe planning: decide where new fixtures go before patching anything.
//
// planUniverses() is pure: it reads the existing patch plus a shopping list
// and returns placements, unplaced items with reasons, and per-universe
// load/fragmentation stats. applyPlan() then patches the placements through
// PatchManager::patchBatch (atomic, one undo step) after re-checking that
// each placement's footprint still matches the named profile/mode.
//
// AI hooks: read = loadReport/stats, suggest = planUniverses,
// preview = PlanResult + explain(), apply = applyPlan (validated, undoable),
// explain = explain(). No direct mutation path bypasses PatchManager.
#include <string>
#include <vector>

#include "lumen/patch2/common.hpp"

namespace lumen::patch2 {

enum class PlanStrategy {
    FirstFit,     // lowest universe, lowest address that fits
    BestFit,      // tightest free block (least leftover), ties -> lowest address
    BalancedLoad, // least-utilized universe that fits (spreads the rig)
};

// A universe the planner may use. Universes not listed can still be opened
// when PlanOptions::allowNewUniverses is set.
struct UniverseSpec {
    int universe = 1;
    std::string label;                 // e.g. "FOH truss", "Stage left"
    int capacity = kUniverseCapacity;  // < 512 models a partial universe
    std::vector<SlotRange> reserved;   // slots kept free (house dimmers, ...)
    bool enabled = true;
};

// One line of the shopping list: `count` copies of a fixture type.
struct PlanItem {
    std::string name;      // base name; copies become "Name 1", "Name 2", ...
    std::string profileId; // may be empty for footprint-only planning
    std::string modeName;
    int footprint = 0;     // DMX slots per fixture; must be >= 1
    int count = 1;
    int preferredUniverse = 0; // 0 = no preference
    int alignment = 1;         // start address alignment (1 = any)
    int gapAfter = 0;          // free slots to leave after each fixture
    std::string group;         // items sharing a group prefer one universe
};

struct PlanOptions {
    PlanStrategy strategy = PlanStrategy::FirstFit;
    int firstUniverse = 1;      // first universe the planner may open
    int maxUniverses = 64;      // hard cap on universes considered
    bool allowNewUniverses = true;
    bool strictPreferred = false; // preferred universe or unplaced
    bool strictGroups = false;    // whole group in one universe or unplaced
};

struct Placement {
    int itemIndex = -1;
    int copyIndex = 0; // 0-based within the item
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    [[nodiscard]] SlotRange range() const { return {universe, address, address + footprint - 1}; }
};

struct UnplacedItem {
    int itemIndex = -1;
    int copyIndex = 0;
    std::string name;
    std::string reason;
};

struct PlanResult {
    bool ok = false; // true when every copy was placed
    std::vector<Placement> placements;
    std::vector<UnplacedItem> unplaced;
    std::vector<UniverseStats> stats; // after planning, per universe used/known
    std::vector<Issue> issues;        // invalid items, group spills, ...
    [[nodiscard]] std::string explain() const;
};

PlanResult planUniverses(const std::vector<PlanItem>& items,
                         const std::vector<PatchedFixture>& existing,
                         const std::vector<UniverseSpec>& universes = {},
                         const PlanOptions& options = {});

// Lower bound (total slots / capacity) and a first-fit-decreasing estimate of
// how many universes the list needs on an empty rig.
struct UniverseEstimate {
    int totalSlots = 0;
    int lowerBound = 0;
    int firstFitDecreasing = 0;
};
UniverseEstimate estimateUniverses(const std::vector<PlanItem>& items,
                                   int capacity = kUniverseCapacity);

// Patch a plan into a live manager. Ids start at firstId (0 = next free id)
// and step by 1, skipping ids already taken. Atomic via patchBatch: either
// every placement lands or none does. Placements whose profile/mode is
// unknown to the manager, or whose footprint no longer matches, fail the
// whole apply before anything is patched.
OpResult applyPlan(core::PatchManager& manager, const PlanResult& plan, int firstId = 0);

// Compact one universe: same fixtures, same order, packed from address 1
// (with optional alignment/gap). Returns only the fixtures that must move,
// plus fragmentation before/after. Apply with applyMoves().
struct DefragPlan {
    bool ok = false;
    std::vector<Move> moves;
    double fragmentationBefore = 0.0;
    double fragmentationAfter = 0.0;
    std::vector<Issue> issues;
    [[nodiscard]] std::string explain() const;
};
DefragPlan defragUniverse(const std::vector<PatchedFixture>& fixtures, int universe,
                          int alignment = 1, int gap = 0,
                          int capacity = kUniverseCapacity);

std::string strategyName(PlanStrategy strategy);

} // namespace lumen::patch2

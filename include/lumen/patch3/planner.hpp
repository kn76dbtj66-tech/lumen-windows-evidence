#pragma once
// LUMEN patch3 -- constrained, multi-objective universe planner.
//
// Depth layer over patch2::planUniverses (single strategy, greedy). Here a
// plan must respect hard constraints patch2 cannot express -- pinned
// placements, allowed/forbidden universes, per-universe fixture-count and
// power (watt) budgets, strict keep-together groups -- and the planner
// searches several strategy x ordering combinations (plus an optional exact
// branch-and-bound pass for small lists), scores every candidate on one
// weighted objective, and returns the best plan together with the Pareto
// alternatives so a programmer (or the AI director) can trade universes used
// against fragmentation, load balance and preference misses explicitly.
//
// Preview first, apply second: applyConstrainedPlan() re-validates against
// the live manager and patches atomically via PatchManager::patchBatch.
// Demo mode only: universes are virtual numbers, nothing outputs DMX.
#include <string>
#include <vector>

#include "lumen/patch2/patch2.hpp"

namespace lumen::patch3 {

using PatchedFixture = patch2::PatchedFixture;
using SlotRange = patch2::SlotRange;
using Issue = patch2::Issue;
using Severity = patch2::Severity;
using OpResult = patch2::OpResult;
using Move = patch2::Move;
using UniverseStats = patch2::UniverseStats;
inline constexpr int kUniverseCapacity = patch2::kUniverseCapacity;

// A universe the planner may use, with hard budgets. maxFixtures/maxWatts
// of 0 mean "no budget". Existing fixtures count toward maxFixtures; their
// wattage is unknown to the patch layer, so maxWatts budgets only the
// fixtures this plan adds (reported as an info issue when it matters).
struct UniverseConstraint {
    int universe = 1;
    std::string label;
    int capacity = kUniverseCapacity; // < 512 models a partial universe
    std::vector<SlotRange> reserved;  // slots kept free
    bool enabled = true;
    int maxFixtures = 0;
    double maxWatts = 0.0;
};

// One shopping-list line. pinnedUniverse/pinnedAddress (both > 0) pin the
// first copy to an exact slot; further copies pack after it. allowedUniverses
// empty means "any"; forbiddenUniverses always wins over allowed/preferred.
// groupTogether makes `group` a hard constraint: every copy of every item in
// the group lands in one universe, or the copy is unplaced with a reason.
struct PlanItem3 {
    std::string name; // copies become "Name 1", "Name 2", ... when count > 1
    std::string profileId;
    std::string modeName;
    int footprint = 0; // DMX slots; must be >= 1
    int count = 1;
    int alignment = 1;
    int gapAfter = 0;
    int preferredUniverse = 0; // soft: scored, not enforced
    std::vector<int> allowedUniverses;
    std::vector<int> forbiddenUniverses;
    std::string group;
    bool groupTogether = false;
    double watts = 0.0; // per fixture, for UniverseConstraint::maxWatts
    int priority = 0;   // higher is placed earlier under PriorityFirst
    int pinnedUniverse = 0;
    int pinnedAddress = 0;
};

enum class Strategy3 { FirstFit, BestFit, WorstFit, BalancedLoad };
enum class Ordering3 { Input, LargestFirst, SmallestFirst, PriorityFirst, GroupedLargest };

struct ScoreWeights {
    double unplaced = 1000.0;      // per unplaced copy (dominates by design)
    double universeUsed = 50.0;    // per universe the plan touches
    double fragmentation = 20.0;   // x mean fragmentation of touched universes
    double loadImbalance = 10.0;   // x (max-min utilization of touched universes)
    double preferredMiss = 5.0;    // per copy outside its preferred universe
    double groupSplit = 25.0;      // per extra universe a soft group spans
};

struct PlannerOptions3 {
    int firstUniverse = 1;
    int maxUniverses = 64; // highest universe the planner may open
    bool allowNewUniverses = true;
    std::vector<Strategy3> strategies; // empty = all four
    std::vector<Ordering3> orderings;  // empty = all five
    ScoreWeights weights;
    // Exact branch-and-bound over copies (candidate addresses are free-block
    // boundaries, which is where an optimal packing can always be shifted
    // to). Skipped with an issue when copies > exactCopyLimit.
    bool exactSearch = false;
    int exactCopyLimit = 24;
    int nodeBudget = 200000;
};

struct Placement3 {
    int itemIndex = -1;
    int copyIndex = 0;
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    double watts = 0.0;
    std::string group;
    bool preferredMiss = false;
    bool pinned = false;
    [[nodiscard]] SlotRange range() const { return {universe, address, address + footprint - 1}; }
    [[nodiscard]] PatchedFixture toPatched(int id) const {
        return PatchedFixture{id, name, profileId, modeName, universe, address, footprint};
    }
};

struct Unplaced3 {
    int itemIndex = -1;
    int copyIndex = 0;
    std::string name;
    std::string reason; // names the binding constraint, never a bare "no room"
};

struct ScoreBreakdown {
    double total = 0.0;
    int unplaced = 0;
    int universesUsed = 0;
    int preferredMisses = 0;
    int groupSplits = 0;
    double fragmentation = 0.0;  // mean over touched universes, 0..1
    double loadImbalance = 0.0;  // max-min utilization over touched, 0..1
    [[nodiscard]] std::string explain() const;
};

struct CandidatePlan {
    std::string label; // e.g. "best-fit/largest-first" or "exact"
    bool exact = false; // produced by branch-and-bound (optimal if not truncated)
    bool truncated = false; // node budget hit: best-so-far, not proven optimal
    std::vector<Placement3> placements;
    std::vector<Unplaced3> unplaced;
    ScoreBreakdown score;
    std::vector<UniverseStats> stats; // after planning, touched/known universes
    [[nodiscard]] bool complete() const { return unplaced.empty(); }
    [[nodiscard]] std::string explain() const;
};

struct PlannerResult3 {
    bool ok = false; // best plan places every copy
    CandidatePlan best;
    // Non-dominated alternatives (distinct placement signatures), best first;
    // includes `best` as element 0 when any candidate exists.
    std::vector<CandidatePlan> alternatives;
    std::vector<Issue> issues; // invalid items/constraints, exact-search notes
    int candidatesTried = 0;
    [[nodiscard]] std::string explain() const;
};

// Pure: reads the existing patch, never mutates it. Deterministic.
PlannerResult3 planConstrained(const std::vector<PlanItem3>& items,
                               const std::vector<PatchedFixture>& existing,
                               const std::vector<UniverseConstraint>& universes = {},
                               const PlannerOptions3& options = {});

// Score an arbitrary placement set on the same objective (for comparing a
// hand-made or AI-proposed plan against the planner's candidates).
ScoreBreakdown scorePlacements(const std::vector<Placement3>& placements, int unplacedCount,
                               const std::vector<PatchedFixture>& existing,
                               const std::vector<UniverseConstraint>& universes,
                               const ScoreWeights& weights = {});

// Non-dominated subset over (unplaced, universesUsed, fragmentation,
// loadImbalance, preferredMisses, groupSplits); duplicates by placement
// signature collapse to the first. Input order preserved.
std::vector<CandidatePlan> paretoFront(const std::vector<CandidatePlan>& candidates);

// Patch a candidate into a live manager. Ids start at firstId (0 = next
// free) stepping by 1 over taken ids. Re-validates profile/mode footprints
// and slot freedom first; atomic via patchBatch (one undo step). Refuses a
// candidate with unplaced copies unless allowPartial is set.
OpResult applyConstrainedPlan(core::PatchManager& manager, const CandidatePlan& plan,
                              int firstId = 0, bool allowPartial = false);

std::string strategy3Name(Strategy3 strategy);
std::string ordering3Name(Ordering3 ordering);

} // namespace lumen::patch3

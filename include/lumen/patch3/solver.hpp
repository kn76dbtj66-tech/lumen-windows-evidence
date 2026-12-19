#pragma once
// LUMEN patch3 -- optimal conflict solver.
//
// patch2::suggestResolutions repairs greedily (keep lower id, move the
// other to the nearest free slot). This solver instead searches globally:
// which fixtures move, and to where, minimizing a weighted cost (per-move,
// per-slot displacement, universe change, id renumbering) subject to locked
// fixtures that must not move. It also repairs what greedy cannot:
// duplicate fixture ids are renumbered to free ids. Unknown footprints are
// reported, never guessed at, and stay in `remaining`.
//
// The search is branch-and-bound over the conflict-involved fixtures with
// boundary candidate addresses (free-block edges and obstacle-adjacent
// slots -- an optimal displacement solution can always be shifted onto
// such a boundary, cheapest 24 per fixture). `optimal` is true only when the search completed
// inside the node budget; otherwise the best solution found is returned
// with optimal=false, never dressed up as proven. Up to
// SolverOptions::maxAlternatives distinct next-best solutions are returned
// for preview/AI comparison. Demo mode only: no physical output.
#include <string>
#include <vector>

#include "lumen/patch3/planner.hpp"

namespace lumen::patch3 {

struct SolverWeights {
    double perMove = 10.0;          // any relocation at all
    double perSlotDisplaced = 1.0;  // |new - old| within one universe
    double universeChange = 25.0;   // flat, instead of slot displacement
    double perRenumber = 5.0;       // duplicate-id renumbering
};

struct SolverOptions {
    SolverWeights weights;
    std::vector<int> lockedIds; // fixtures that must keep their address
    bool allowUniverseChange = true;
    int maxUniverse = 64; // highest universe a repair may open
    int alignment = 1;    // alignment for relocated fixtures
    int capacity = kUniverseCapacity;
    bool renumberDuplicates = true;
    int nodeBudget = 200000;
    int maxAlternatives = 3; // distinct solutions kept, best first (incl. best)
};

struct SolverMove {
    int fixtureId = 0;  // id after any renumbering
    int occurrence = 0; // 0-based occurrence of the original id in the input
    int fromUniverse = 1;
    int fromAddress = 1;
    int toUniverse = 1;
    int toAddress = 1;
    double cost = 0.0;
    std::string reason;
    [[nodiscard]] Move toMove() const {
        return Move{fixtureId, fromUniverse, fromAddress, toUniverse, toAddress};
    }
};

struct Renumbering {
    int oldId = 0;
    int newId = 0;
    int occurrence = 0; // which copy of oldId (0-based, input order)
};

struct SolverAlternative {
    double totalCost = 0.0;
    std::vector<SolverMove> moves;
    std::vector<Renumbering> renumberings;
    [[nodiscard]] std::string explain() const;
};

struct SolverPlan {
    bool ok = false;      // repaired list has no error conflicts
    bool optimal = false; // search exhausted within budget (proven minimum)
    bool truncated = false;
    int nodesExplored = 0;
    double totalCost = 0.0;
    std::vector<SolverMove> moves; // best solution
    std::vector<Renumbering> renumberings;
    std::vector<PatchedFixture> repaired; // full list after the best solution
    patch2::ConflictReport remaining;     // conflicts left in `repaired`
    std::vector<SolverAlternative> alternatives; // best first, distinct
    std::vector<Issue> issues; // locked conflicts, unknown footprints, ...
    [[nodiscard]] std::string explain() const;
};

// Pure: input list is never mutated. Deterministic for identical input.
SolverPlan solveConflicts(const std::vector<PatchedFixture>& fixtures,
                          const SolverOptions& options = {});

// Cost of one relocation under the weights (0 when address is unchanged).
double relocationCost(int fromUniverse, int fromAddress, int toUniverse, int toAddress,
                      const SolverWeights& weights = {});

// Apply the best solution to a live manager. Renumbering cannot be done by
// PatchManager in place, so renumbered fixtures are unpatched/re-patched
// (groups follow the new id); moves go through patch2::applyMoves.
// undoSteps counts every manager call. Refuses when the plan is not ok
// unless allowPartial is set (remaining conflicts then stay, by request).
OpResult applySolverPlan(core::PatchManager& manager, const SolverPlan& plan,
                         bool allowPartial = false);

} // namespace lumen::patch3

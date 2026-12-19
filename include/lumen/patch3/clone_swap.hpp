#pragma once
// LUMEN patch3 -- array clone, address permutations, group swap.
//
// Depth over patch2 clone/swap (single-source copies, pairwise swap):
//   * array clone   -- clone one fixture into a rows x cols matrix (LED
//                      wall, pixel grid, truss of identical units) with
//                      row/column-major fill, per-row/per-column universes,
//                      {r}/{c}/{n} naming and an optional source cell.
//   * permutation   -- rotate or arbitrarily permute the addresses of N
//                      fixtures as one validated final state (the rig was
//                      cabled in a rotated order), applied scratch-parked
//                      through patch2::applyMoves.
//   * group swap    -- exchange the addresses of two fixture groups
//                      pairwise (by order, address or name).
// Every operation previews first; applies re-validate and report the true
// undo-step count. Demo mode only: no physical output.
#include <string>
#include <utility>
#include <vector>

#include "lumen/patch3/planner.hpp" // shared patch2 type aliases

namespace lumen::patch3 {

// ---------------------------------------------------------------- array clone
enum class ArrayFill { RowMajor, ColumnMajor };
enum class ArrayAddressing {
    Sequential,       // pack clones in fill order, first-fit from startUniverse
    UniversePerRow,   // row r -> universe startUniverse + r, pack from startAddress
    UniversePerColumn // column c -> universe startUniverse + c
};

struct ArrayCloneOptions {
    int rows = 1;
    int cols = 1;
    // Tokens: {name} source name, {r}/{c} 1-based row/column, {n} fill-order
    // sequence starting at 1, {id} new fixture id.
    std::string namePattern = "{name} R{r}C{c}";
    int firstNewId = 0; // 0 = next free id; taken ids skipped by idStep
    int idStep = 1;
    ArrayFill fill = ArrayFill::RowMajor;
    ArrayAddressing addressing = ArrayAddressing::Sequential;
    int startUniverse = 1;
    int startAddress = 1; // UniversePerRow/Column packing start
    int alignment = 1;
    int gap = 0; // free slots between consecutive clones in a packing run
    int maxUniverse = 64;
    // When true, cell (1,1) is the source fixture itself and is not cloned
    // (the source must already sit where the array starts for naming/ids to
    // read naturally; its address is not moved).
    bool sourceIsFirstCell = false;
    bool failOnNameCollision = false; // else uniquify with " (2)", ...
};

struct ArrayCloneEntry {
    int row = 1; // 1-based
    int col = 1;
    int newId = 0;
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    [[nodiscard]] SlotRange range() const { return {universe, address, address + footprint - 1}; }
    [[nodiscard]] PatchedFixture toPatched() const {
        return PatchedFixture{newId, name, profileId, modeName, universe, address, footprint};
    }
};

struct ArrayClonePlan {
    bool ok = false; // every cell planned
    int sourceId = 0;
    std::vector<ArrayCloneEntry> entries; // fill order
    std::vector<Issue> issues;
    [[nodiscard]] std::string explain() const;
};

ArrayClonePlan planArrayClone(const std::vector<PatchedFixture>& fixtures, int sourceId,
                              const ArrayCloneOptions& options = {});
// Atomic patchBatch after stale-plan re-validation (ids, slots, footprint).
OpResult applyArrayClone(core::PatchManager& manager, const ArrayClonePlan& plan);

// ------------------------------------------------------------- permutations
// A validated set of address moves forming a permutation of existing slots.
struct PermutationPlan {
    bool ok = false;
    std::vector<Move> moves; // only fixtures that actually change address
    // (fixtureId, fixtureIdWhoseAddressItTakes) for every participant.
    std::vector<std::pair<int, int>> assignments;
    std::vector<Issue> issues;
    int preExistingErrors = 0; // unrelated conflicts already in the list
    [[nodiscard]] std::string explain() const;
};

// Each fixture takes the address of the next in `ids` (last takes first's);
// reverse=true takes the previous fixture's address instead.
PermutationPlan planRotateAddresses(const std::vector<PatchedFixture>& fixtures,
                                    const std::vector<int>& ids, bool reverse = false,
                                    int capacity = kUniverseCapacity);
// Arbitrary permutation: assignments are (fixtureId, takesAddressOfId) and
// must be a bijection over their participant set. Footprints may differ;
// the final state is validated against every non-participant.
PermutationPlan planPermuteAddresses(
    const std::vector<PatchedFixture>& fixtures,
    const std::vector<std::pair<int, int>>& assignments,
    int capacity = kUniverseCapacity);

// Apply to a plain list (untouched on failure) or a live manager
// (scratch-parked via patch2::applyMoves; undoSteps reported honestly).
OpResult applyPermutation(std::vector<PatchedFixture>& fixtures, const PermutationPlan& plan);
OpResult applyPermutation(core::PatchManager& manager, const PermutationPlan& plan);

// --------------------------------------------------------------- group swap
enum class GroupPairing { ByOrder, ByAddress, ByName };

struct GroupSwapOptions {
    GroupPairing pairing = GroupPairing::ByOrder;
    bool allowPartial = false; // pair only min(|A|,|B|) instead of failing
    int capacity = kUniverseCapacity;
};

struct GroupSwapPlan {
    bool ok = false;
    std::vector<std::pair<int, int>> pairs; // (id from A, id from B)
    PermutationPlan permutation;            // the combined address exchange
    std::vector<Issue> issues;
    [[nodiscard]] std::string explain() const;
};

GroupSwapPlan planGroupSwap(const std::vector<PatchedFixture>& fixtures,
                            const std::vector<int>& groupA, const std::vector<int>& groupB,
                            const GroupSwapOptions& options = {});
OpResult applyGroupSwap(core::PatchManager& manager, const GroupSwapPlan& plan);
OpResult applyGroupSwap(std::vector<PatchedFixture>& fixtures, const GroupSwapPlan& plan);

std::string arrayFillName(ArrayFill fill);
std::string arrayAddressingName(ArrayAddressing addressing);
std::string groupPairingName(GroupPairing pairing);

} // namespace lumen::patch3

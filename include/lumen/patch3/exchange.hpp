#pragma once
// LUMEN patch3 -- fixture exchange.
//
// Two senses beyond patch2's address swap / type replacement:
//   1. Full exchange of two fixtures: id + name + profile + mode trade
//      places while addresses stay (the physical units were swapped on the
//      truss, programming follows the unit). Group membership follows the
//      fixture id, which is stated in the preview, never assumed silently.
//   2. Rig exchange: map an incoming rig (touring package, house rig,
//      imported patch list) onto the current patch's slots by matching
//      fixtures (id / name / order / type-then-order), keeping current
//      addresses where the incoming footprint fits, relocating where it
//      does not, and reporting removed/added/unmatched fixtures before
//      anything is applied. This is the "same show, different rig" move.
//
// Preview first; manager applies re-validate, preserve groups for surviving
// ids, restore the original patch on unexpected failure, and report the
// true undo-step count. Demo mode only: no physical output.
#include <string>
#include <vector>

#include "lumen/patch3/planner.hpp"

namespace lumen::patch3 {

// ------------------------------------------------------------ full exchange
struct ExchangePreview {
    bool ok = false;
    PatchedFixture beforeA, beforeB;
    PatchedFixture afterA, afterB; // A/B addresses kept, identities traded
    bool footprintChanged = false;
    std::vector<Issue> issues;
    int preExistingErrors = 0;
    [[nodiscard]] std::string explain() const;
};

ExchangePreview previewExchangeFixtures(const std::vector<PatchedFixture>& fixtures,
                                        int fixtureA, int fixtureB,
                                        int capacity = kUniverseCapacity);
// List form: input untouched on failure.
OpResult applyExchangeFixtures(std::vector<PatchedFixture>& fixtures, int fixtureA, int fixtureB,
                               int capacity = kUniverseCapacity);
// Manager form: unpatch both, patchBatch the exchanged pair, restore group
// membership by fixture id. Restores the original pair on failure.
OpResult applyExchangeFixtures(core::PatchManager& manager, int fixtureA, int fixtureB);

// ------------------------------------------------------------- rig exchange
enum class ExchangeMatch { ById, ByName, ByOrder, ByTypeThenOrder };

struct RigExchangeOptions {
    ExchangeMatch match = ExchangeMatch::ById;
    bool allowRelocate = true; // incoming fixture that does not fit its slot
                               // is first-fit elsewhere instead of unplaced
    bool allowAdd = true;      // unmatched incoming fixtures are placed too
    bool keepCurrentNames = false; // matched slot keeps the current name
    int maxUniverse = 64;
    int alignment = 1;
    int capacity = kUniverseCapacity;
};

struct RigExchangeEntry {
    int incomingId = 0;
    int matchedCurrentId = 0; // 0 = added fixture, no current slot matched
    std::string name;         // final name (see keepCurrentNames)
    std::string profileId;
    std::string modeName;
    int footprint = 0;
    int fromUniverse = 0; // incoming fixture's own address (informational)
    int fromAddress = 0;
    int toUniverse = 0; // 0 = unplaced
    int toAddress = 0;
    int footprintDelta = 0; // incoming - matched current (0 when added)
    bool relocated = false; // placed, but not at the matched slot
    [[nodiscard]] bool placed() const { return toUniverse > 0; }
    [[nodiscard]] PatchedFixture toPatched() const {
        return PatchedFixture{incomingId, name, profileId, modeName, toUniverse, toAddress,
                              footprint};
    }
};

struct RigExchangePlan {
    bool ok = false; // every incoming fixture placed, no error issues
    std::vector<RigExchangeEntry> entries; // incoming order
    std::vector<int> removedIds;           // current fixtures with no match
    std::vector<PatchedFixture> resulting; // full patch after the exchange
    patch2::ConflictReport remaining;      // conflicts in `resulting`, truthful
    std::vector<Issue> issues;
    [[nodiscard]] std::string explain() const;
};

// Pure planning over two lists. Matching is one-to-one and deterministic;
// duplicate ids/names in either list are reported, first occurrence wins.
RigExchangePlan planRigExchange(const std::vector<PatchedFixture>& current,
                                const std::vector<PatchedFixture>& incoming,
                                const RigExchangeOptions& options = {});

// Apply to a live manager: every current fixture is unpatched, the
// resulting patch lands as one atomic patchBatch, group membership is
// restored for ids that survive. Profiles/footprints are re-validated
// first; on unexpected failure the original patch and groups are restored.
// undoSteps counts every manager call honestly.
OpResult applyRigExchange(core::PatchManager& manager, const RigExchangePlan& plan);

std::string exchangeMatchName(ExchangeMatch match);

} // namespace lumen::patch3

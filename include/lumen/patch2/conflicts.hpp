#pragma once
// Address conflict detection and repair for arbitrary patch lists.
//
// PatchManager refuses to create conflicts, but imported patch lists
// (spreadsheets, other show files, hand-edited JSON) arrive with them.
// detectConflicts() reports every problem deterministically;
// suggestResolutions() proposes a minimal, validated repair (keep the lower
// fixture id, move the other to the nearest free address) that can be
// previewed, explained, and then applied to a list or a live manager.
#include <string>
#include <vector>

#include "lumen/patch2/common.hpp"

namespace lumen::patch2 {

enum class ConflictKind {
    Overlap,          // two fixtures share DMX slots in one universe
    DuplicateId,      // same fixture id used more than once
    DuplicateName,    // same non-empty name (warning, not an error)
    InvalidUniverse,  // universe < 1 or > kMaxUniverse
    OutOfBounds,      // address < 1 or footprint runs past the universe end
    UnknownFootprint, // footprint <= 0: profile/mode unresolved
};

struct Conflict {
    ConflictKind kind = ConflictKind::Overlap;
    Severity severity = Severity::Error;
    std::vector<int> fixtureIds;
    std::optional<SlotRange> range; // overlap / offending range when meaningful
    std::string message;
    [[nodiscard]] Issue toIssue() const;
};

struct ConflictReport {
    std::vector<Conflict> conflicts; // errors first, then warnings, stable order
    int errorCount = 0;
    int warningCount = 0;
    [[nodiscard]] bool clean() const { return errorCount == 0; }
    [[nodiscard]] std::vector<Conflict> ofKind(ConflictKind kind) const;
    [[nodiscard]] std::string explain() const;
};

// capacity applies to every universe (512 for real DMX universes).
ConflictReport detectConflicts(const std::vector<PatchedFixture>& fixtures,
                               int capacity = kUniverseCapacity);

struct ResolutionOptions {
    bool allowUniverseChange = true; // spill to another universe if needed
    int maxUniverse = 64;            // highest universe a repair may open
    int alignment = 1;               // alignment for relocated fixtures
    int capacity = kUniverseCapacity;
};

struct Resolution {
    int fixtureId = 0;
    int fromUniverse = 1;
    int fromAddress = 1;
    int toUniverse = 1;
    int toAddress = 1;
    int distance = 0; // slots moved within a universe; -1 when universe changed
    std::string reason;
    [[nodiscard]] Move toMove() const {
        return Move{fixtureId, fromUniverse, fromAddress, toUniverse, toAddress};
    }
};

struct ResolutionPlan {
    bool ok = false; // every error conflict resolved
    std::vector<Resolution> resolutions;
    std::vector<PatchedFixture> repaired; // full list after resolutions
    ConflictReport remaining;             // conflicts left in `repaired`
    [[nodiscard]] std::string explain() const;
};

// Greedy nearest-free repair. Overlaps and out-of-bounds fixtures are moved;
// duplicate ids and unknown footprints cannot be repaired automatically and
// stay in `remaining` (ok == false). The repaired list is re-checked with
// detectConflicts before returning, so `remaining` is always truthful.
ResolutionPlan suggestResolutions(const std::vector<PatchedFixture>& fixtures,
                                  const ResolutionOptions& options = {});

// Apply resolutions to a live manager (final state validated as a whole).
OpResult applyResolutions(core::PatchManager& manager,
                          const std::vector<Resolution>& resolutions);

std::string conflictKindName(ConflictKind kind);

} // namespace lumen::patch2

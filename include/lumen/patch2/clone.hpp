#pragma once
// Clone fixtures: duplicate patched fixtures with fresh ids, names and
// addresses, planned and validated as one batch before anything is patched.
//
// planClone() works on a live manager (so group membership can be copied)
// or on a plain list. applyClone() patches atomically via patchBatch and
// then restores group membership; undoSteps reports the true count.
#include <string>
#include <vector>

#include "lumen/patch2/common.hpp"

namespace lumen::patch2 {

enum class CloneAddressing {
    SequentialAfterSource, // pack after each source, spilling to next universes
    FirstFree,             // first-fit across known universes, then new ones
    SameUniverseFirstFree, // first-fit inside the source universe only
    ExplicitStart,         // pack sequentially from startUniverse/startAddress
};

struct CloneOptions {
    int copiesPerSource = 1;
    // Tokens: {name} source name, {n} clone sequence starting at 1,
    // {id} new fixture id, {source} source fixture id.
    std::string namePattern = "{name} copy {n}";
    int firstNewId = 0; // 0 = next free id; taken ids are skipped by idStep
    int idStep = 1;
    CloneAddressing addressing = CloneAddressing::SequentialAfterSource;
    int startUniverse = 1;  // ExplicitStart only
    int startAddress = 1;   // ExplicitStart only
    int alignment = 1;
    int gap = 0;            // free slots between consecutive clones
    int maxUniverse = 64;   // highest universe a clone may spill into
    bool copyGroups = true; // manager planning only
    bool failOnNameCollision = false; // else names are uniquified " (2)", ...
};

struct CloneEntry {
    int sourceId = 0;
    int newId = 0;
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    std::vector<int> groupIds; // groups the clone joins (copyGroups)
    [[nodiscard]] SlotRange range() const { return {universe, address, address + footprint - 1}; }
    [[nodiscard]] PatchedFixture toPatched() const {
        return PatchedFixture{newId, name, profileId, modeName, universe, address, footprint};
    }
};

struct ClonePlan {
    bool ok = false; // every requested copy planned
    std::vector<CloneEntry> entries;
    std::vector<Issue> issues; // missing sources, no room, name collisions...
    [[nodiscard]] std::string explain() const;
};

ClonePlan planClone(const core::PatchManager& manager, const std::vector<int>& sourceIds,
                    const CloneOptions& options = {});
ClonePlan planClone(const std::vector<PatchedFixture>& fixtures,
                    const std::vector<int>& sourceIds, const CloneOptions& options = {});

// Patch a clone plan. Re-validates against the manager's current state
// (ids free, slots free, groups still exist) before patching anything;
// the patch itself is one atomic patchBatch.
OpResult applyClone(core::PatchManager& manager, const ClonePlan& plan);

std::string cloneAddressingName(CloneAddressing addressing);

} // namespace lumen::patch2

#pragma once
// Fixture swap, in the three senses a programmer actually means:
//   1. swap addresses  -- two fixtures exchange universe/address (the rig
//      was cabled the other way round). Footprints may differ; the result
//      is validated against every other fixture before applying.
//   2. swap identities -- two patch entries exchange id+name, keeping
//      address and type (list-level; PatchManager cannot renumber ids).
//   3. replace type    -- one fixture keeps id/name/address but changes
//      profile/mode (a dead unit replaced by a different model), with an
//      attribute kept/lost/gained report and optional auto-relocation
//      when the new footprint no longer fits at the old address.
//
// All three preview first; applies re-validate and report undo steps.
#include <string>
#include <vector>

#include "lumen/patch2/common.hpp"
#include "lumen/patch2/conflicts.hpp"

namespace lumen::patch2 {

struct SwapPreview {
    bool ok = false;
    PatchedFixture beforeA, beforeB;
    PatchedFixture afterA, afterB;
    std::vector<Issue> issues;   // why the swap cannot happen
    int preExistingErrors = 0;   // unrelated conflicts already in the list
    [[nodiscard]] std::string explain() const;
};

SwapPreview previewSwapAddresses(const std::vector<PatchedFixture>& fixtures,
                                 int fixtureA, int fixtureB,
                                 int capacity = kUniverseCapacity);
// Exchange addresses in a plain list. On failure `fixtures` is untouched.
OpResult applySwapAddresses(std::vector<PatchedFixture>& fixtures, int fixtureA, int fixtureB,
                            int capacity = kUniverseCapacity);
// Exchange addresses in a live patch (validated as a whole, scratch-parked).
OpResult applySwapAddresses(core::PatchManager& manager, int fixtureA, int fixtureB);

struct IdentitySwapResult {
    bool ok = false;
    std::string error;
    std::vector<PatchedFixture> fixtures; // list after the swap (input untouched)
    [[nodiscard]] std::string explain() const;
};
IdentitySwapResult swapIdentities(const std::vector<PatchedFixture>& fixtures,
                                  int fixtureA, int fixtureB);

struct ReplaceTypeOptions {
    bool allowRelocate = true; // find a new address when the footprint grows
    int maxUniverse = 64;
    int alignment = 1;
};

struct ReplaceTypePreview {
    bool ok = false;
    PatchedFixture before;
    PatchedFixture after; // proposed id/name/address with the new type
    bool fitsAtCurrentAddress = false;
    bool relocated = false;
    std::vector<std::string> keptAttributes;
    std::vector<std::string> lostAttributes;   // programmed data would be dropped
    std::vector<std::string> gainedAttributes;
    std::vector<Issue> issues;
    [[nodiscard]] std::string explain() const;
};

ReplaceTypePreview previewReplaceType(const core::PatchManager& manager, int fixtureId,
                                      const std::string& newProfileId,
                                      const std::string& newModeName,
                                      const ReplaceTypeOptions& options = {});
// Replace the type in a live patch, preserving group membership. If the
// re-patch unexpectedly fails, the original fixture and groups are restored.
OpResult applyReplaceType(core::PatchManager& manager, int fixtureId,
                          const std::string& newProfileId, const std::string& newModeName,
                          const ReplaceTypeOptions& options = {});

} // namespace lumen::patch2

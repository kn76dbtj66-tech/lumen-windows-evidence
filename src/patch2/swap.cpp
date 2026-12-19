#include "lumen/patch2/swap.hpp"

#include <algorithm>
#include <set>
#include <sstream>

namespace lumen::patch2 {
namespace {

const PatchedFixture* findFixture(const std::vector<PatchedFixture>& fixtures, int id) {
    for (const auto& f : fixtures)
        if (f.id == id) return &f;
    return nullptr;
}

} // namespace

SwapPreview previewSwapAddresses(const std::vector<PatchedFixture>& fixtures, int fixtureA,
                                 int fixtureB, int capacity) {
    SwapPreview preview;
    const PatchedFixture* a = findFixture(fixtures, fixtureA);
    const PatchedFixture* b = findFixture(fixtures, fixtureB);
    if (!a || !b) {
        preview.issues.push_back(Issue{Severity::Error, "missing-fixture",
                                       "cannot swap: fixture " +
                                           std::to_string(!a ? fixtureA : fixtureB) + " not found",
                                       {fixtureA, fixtureB}, std::nullopt});
        return preview;
    }
    preview.beforeA = *a;
    preview.beforeB = *b;
    preview.afterA = *a;
    preview.afterB = *b;
    if (fixtureA == fixtureB) {
        preview.issues.push_back(Issue{Severity::Error, "same-fixture",
                                       "cannot swap fixture " + std::to_string(fixtureA) +
                                           " with itself",
                                       {fixtureA}, std::nullopt});
        return preview;
    }
    if (a->footprint <= 0 || b->footprint <= 0) {
        preview.issues.push_back(Issue{Severity::Error, "unknown-footprint",
                                       "cannot swap: unknown footprint for fixture " +
                                           std::to_string(a->footprint <= 0 ? fixtureA : fixtureB),
                                       {fixtureA, fixtureB}, std::nullopt});
        return preview;
    }

    preview.afterA.universe = b->universe;
    preview.afterA.address = b->address;
    preview.afterB.universe = a->universe;
    preview.afterB.address = a->address;

    // Validate the swapped list; only conflicts involving A or B block the
    // swap, pre-existing unrelated conflicts are reported, not blamed.
    std::vector<PatchedFixture> after = fixtures;
    for (auto& f : after) {
        if (f.id == fixtureA) f = preview.afterA;
        else if (f.id == fixtureB) f = preview.afterB;
    }
    const ConflictReport before = detectConflicts(fixtures, capacity);
    const ConflictReport afterReport = detectConflicts(after, capacity);
    preview.preExistingErrors = before.errorCount;
    for (const auto& conflict : afterReport.conflicts) {
        if (conflict.severity != Severity::Error) continue;
        const bool involves = std::find(conflict.fixtureIds.begin(), conflict.fixtureIds.end(),
                                        fixtureA) != conflict.fixtureIds.end() ||
                              std::find(conflict.fixtureIds.begin(), conflict.fixtureIds.end(),
                                        fixtureB) != conflict.fixtureIds.end();
        if (involves) preview.issues.push_back(conflict.toIssue());
    }
    preview.ok = preview.issues.empty();
    return preview;
}

OpResult applySwapAddresses(std::vector<PatchedFixture>& fixtures, int fixtureA, int fixtureB,
                            int capacity) {
    SwapPreview preview = previewSwapAddresses(fixtures, fixtureA, fixtureB, capacity);
    if (!preview.ok)
        return OpResult::fail(preview.issues.empty() ? "swap not possible"
                                                     : preview.issues.front().message);
    for (auto& f : fixtures) {
        if (f.id == fixtureA) f = preview.afterA;
        else if (f.id == fixtureB) f = preview.afterB;
    }
    return OpResult::success(0);
}

OpResult applySwapAddresses(core::PatchManager& manager, int fixtureA, int fixtureB) {
    SwapPreview preview = previewSwapAddresses(snapshot(manager), fixtureA, fixtureB);
    if (!preview.ok)
        return OpResult::fail(preview.issues.empty() ? "swap not possible"
                                                     : preview.issues.front().message);
    return applyMoves(manager,
                      {Move{fixtureA, preview.beforeA.universe, preview.beforeA.address,
                            preview.afterA.universe, preview.afterA.address},
                       Move{fixtureB, preview.beforeB.universe, preview.beforeB.address,
                            preview.afterB.universe, preview.afterB.address}});
}

IdentitySwapResult swapIdentities(const std::vector<PatchedFixture>& fixtures, int fixtureA,
                                  int fixtureB) {
    IdentitySwapResult result;
    result.fixtures = fixtures;
    const PatchedFixture* a = findFixture(fixtures, fixtureA);
    const PatchedFixture* b = findFixture(fixtures, fixtureB);
    if (!a || !b) {
        result.error = "cannot swap identities: fixture " +
                       std::to_string(!a ? fixtureA : fixtureB) + " not found";
        return result;
    }
    if (fixtureA == fixtureB) {
        result.error = "cannot swap fixture " + std::to_string(fixtureA) + " with itself";
        return result;
    }
    for (auto& f : result.fixtures) {
        if (f.id == fixtureA) { f.id = fixtureB; f.name = b->name; }
        else if (f.id == fixtureB) { f.id = fixtureA; f.name = a->name; }
    }
    result.ok = true;
    return result;
}

std::string IdentitySwapResult::explain() const {
    if (!ok) return "Identity swap failed: " + error + "\n";
    return "Identities swapped; addresses and types unchanged.\n";
}

ReplaceTypePreview previewReplaceType(const core::PatchManager& manager, int fixtureId,
                                      const std::string& newProfileId,
                                      const std::string& newModeName,
                                      const ReplaceTypeOptions& options) {
    ReplaceTypePreview preview;
    const core::FixtureInstance* current = manager.fixture(fixtureId);
    if (!current) {
        preview.issues.push_back(Issue{Severity::Error, "missing-fixture",
                                       "no fixture " + std::to_string(fixtureId), {fixtureId},
                                       std::nullopt});
        return preview;
    }
    preview.before = fromInstance(*current, manager.footprintOf(*current));
    preview.after = preview.before;
    preview.after.profileId = newProfileId;
    preview.after.modeName = newModeName;

    const core::FixtureProfile* newProfile = manager.profile(newProfileId);
    const core::FixtureMode* newMode = newProfile ? newProfile->findMode(newModeName) : nullptr;
    if (!newMode) {
        preview.issues.push_back(Issue{Severity::Error, "unknown-profile-mode",
                                       "unknown profile/mode: " + newProfileId + "/" + newModeName,
                                       {fixtureId}, std::nullopt});
        return preview;
    }
    preview.after.footprint = newMode->footprint();

    // Attribute diff: what programmed data survives the type change.
    std::set<std::string> oldAttrs, newAttrs;
    if (const core::FixtureProfile* oldProfile = manager.profile(current->profileId)) {
        if (const core::FixtureMode* oldMode = oldProfile->findMode(current->modeName))
            for (const auto& channel : oldMode->channels) oldAttrs.insert(channel.attribute);
    }
    for (const auto& channel : newMode->channels) newAttrs.insert(channel.attribute);
    for (const auto& attr : oldAttrs)
        (newAttrs.count(attr) ? preview.keptAttributes : preview.lostAttributes).push_back(attr);
    for (const auto& attr : newAttrs)
        if (!oldAttrs.count(attr)) preview.gainedAttributes.push_back(attr);

    preview.fitsAtCurrentAddress =
        manager.isFree(preview.before.universe, preview.before.address, preview.after.footprint,
                       fixtureId);
    if (preview.fitsAtCurrentAddress) {
        preview.ok = true;
        return preview;
    }
    if (!options.allowRelocate) {
        preview.issues.push_back(Issue{Severity::Error, "does-not-fit",
                                       "new footprint " + std::to_string(preview.after.footprint) +
                                           " does not fit at " + preview.before.range().toString() +
                                           " and relocation is disabled",
                                       {fixtureId}, preview.before.range()});
        return preview;
    }
    const auto fixtures = snapshot(manager);
    const int maxUniverse = std::clamp(options.maxUniverse, 1, kMaxUniverse);
    for (int universe = preview.before.universe; universe <= maxUniverse; ++universe) {
        const int address = findFreeAddress(fixtures, universe, preview.after.footprint,
                                            options.alignment, kUniverseCapacity, {}, fixtureId);
        if (address > 0) {
            preview.after.universe = universe;
            preview.after.address = address;
            preview.relocated = true;
            preview.ok = true;
            preview.issues.push_back(Issue{Severity::Warning, "relocated",
                                           "new footprint does not fit at " +
                                               preview.before.range().toString() +
                                               "; relocating to " + preview.after.range().toString(),
                                           {fixtureId}, preview.after.range()});
            return preview;
        }
    }
    preview.issues.push_back(Issue{Severity::Error, "no-room",
                                   "no room for footprint " +
                                       std::to_string(preview.after.footprint) +
                                       " in universes " + std::to_string(preview.before.universe) +
                                       ".." + std::to_string(maxUniverse),
                                   {fixtureId}, std::nullopt});
    return preview;
}

OpResult applyReplaceType(core::PatchManager& manager, int fixtureId,
                          const std::string& newProfileId, const std::string& newModeName,
                          const ReplaceTypeOptions& options) {
    ReplaceTypePreview preview =
        previewReplaceType(manager, fixtureId, newProfileId, newModeName, options);
    if (!preview.ok)
        return OpResult::fail(preview.issues.empty() ? "replace not possible"
                                                     : preview.issues.back().message);

    // PatchManager cannot change a fixture's type in place, and unpatch()
    // drops group membership, so snapshot groups and restore them.
    std::vector<int> groupIds;
    for (const auto& group : manager.groups())
        if (std::find(group.fixtureIds.begin(), group.fixtureIds.end(), fixtureId) !=
            group.fixtureIds.end())
            groupIds.push_back(group.id);
    const core::FixtureInstance original = *manager.fixture(fixtureId);

    int undoSteps = 0;
    auto unpatched = manager.unpatch(fixtureId);
    if (!unpatched.ok) return OpResult::fail(unpatched.error);
    ++undoSteps;
    auto patched = manager.patch(preview.after.toInstance());
    if (!patched.ok) {
        // Restore the original fixture and its groups before reporting.
        manager.patch(original);
        for (int groupId : groupIds) manager.addToGroup(groupId, fixtureId);
        return OpResult::fail("re-patch failed (" + patched.error + "); original restored");
    }
    ++undoSteps;
    for (int groupId : groupIds) {
        if (manager.addToGroup(groupId, fixtureId).ok) ++undoSteps;
    }
    return OpResult::success(undoSteps);
}

std::string SwapPreview::explain() const {
    std::ostringstream out;
    if (beforeA.id == 0 && beforeB.id == 0 && !issues.empty()) {
        out << issuesToText(issues);
        return out.str();
    }
    out << "Swap fixture " << beforeA.id << " (" << beforeA.range().toString() << ") <-> fixture "
        << beforeB.id << " (" << beforeB.range().toString() << "): "
        << (ok ? "possible" : "NOT possible") << ".\n";
    if (ok)
        out << "  fixture " << afterA.id << " -> " << afterA.range().toString() << ", fixture "
            << afterB.id << " -> " << afterB.range().toString() << '\n';
    if (preExistingErrors > 0)
        out << "  note: " << preExistingErrors << " pre-existing conflict error(s) in the patch\n";
    out << issuesToText(issues);
    return out.str();
}

std::string ReplaceTypePreview::explain() const {
    std::ostringstream out;
    out << "Replace fixture " << before.id << " type " << before.profileId << '/' << before.modeName
        << " (" << before.footprint << " slots) -> " << after.profileId << '/' << after.modeName
        << " (" << after.footprint << " slots): " << (ok ? "possible" : "NOT possible") << ".\n";
    auto list = [&](const char* label, const std::vector<std::string>& attrs) {
        if (attrs.empty()) return;
        out << "  " << label << ':';
        for (const auto& attr : attrs) out << ' ' << attr;
        out << '\n';
    };
    list("kept", keptAttributes);
    list("lost", lostAttributes);
    list("gained", gainedAttributes);
    if (relocated)
        out << "  relocates " << before.range().toString() << " -> " << after.range().toString()
            << '\n';
    out << issuesToText(issues);
    return out.str();
}

} // namespace lumen::patch2

#include "lumen/patch3/exchange.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "internal.hpp"

namespace lumen::patch3 {

std::string exchangeMatchName(ExchangeMatch match) {
    switch (match) {
        case ExchangeMatch::ById: return "by-id";
        case ExchangeMatch::ByName: return "by-name";
        case ExchangeMatch::ByOrder: return "by-order";
        case ExchangeMatch::ByTypeThenOrder: return "by-type-then-order";
    }
    return "unknown";
}

// ------------------------------------------------------------ full exchange
std::string ExchangePreview::explain() const {
    std::ostringstream out;
    out << "exchange #" << beforeA.id << " '" << beforeA.name << "' (" << beforeA.profileId
        << ") <-> #" << beforeB.id << " '" << beforeB.name << "' (" << beforeB.profileId
        << "); addresses stay, group membership follows fixture id"
        << (footprintChanged ? "; footprints differ" : "") << (ok ? "" : " (invalid)");
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

ExchangePreview previewExchangeFixtures(const std::vector<PatchedFixture>& fixtures, int fixtureA,
                                        int fixtureB, int capacity) {
    ExchangePreview preview;
    preview.preExistingErrors = patch2::detectConflicts(fixtures, capacity).errorCount;
    const PatchedFixture* a = detail::findFixture(fixtures, fixtureA);
    const PatchedFixture* b = detail::findFixture(fixtures, fixtureB);
    if (!a || !b) {
        preview.issues.push_back(detail::makeIssue(Severity::Error, "fixture-missing",
                                                   "both fixtures must exist to exchange",
                                                   {fixtureA, fixtureB}));
        return preview;
    }
    if (fixtureA == fixtureB) {
        preview.issues.push_back(detail::makeIssue(Severity::Error, "same-fixture",
                                                   "cannot exchange a fixture with itself",
                                                   {fixtureA}));
        return preview;
    }
    preview.beforeA = *a;
    preview.beforeB = *b;
    preview.afterA = *b;
    preview.afterA.universe = a->universe;
    preview.afterA.address = a->address;
    preview.afterB = *a;
    preview.afterB.universe = b->universe;
    preview.afterB.address = b->address;
    preview.footprintChanged = a->footprint != b->footprint;
    if (a->footprint <= 0 || b->footprint <= 0) {
        preview.issues.push_back(detail::makeIssue(Severity::Error, "unknown-footprint",
                                                   "footprint unknown; exchange not validated",
                                                   {fixtureA, fixtureB}));
        return preview;
    }
    std::vector<PatchedFixture> finalState;
    for (const auto& f : fixtures)
        if (f.id != fixtureA && f.id != fixtureB) finalState.push_back(f);
    finalState.push_back(preview.afterA);
    finalState.push_back(preview.afterB);
    const auto report = patch2::detectConflicts(finalState, capacity);
    for (const auto& conflict : report.conflicts) {
        if (conflict.severity != Severity::Error) continue;
        bool touches = false;
        for (int id : conflict.fixtureIds)
            if (id == fixtureA || id == fixtureB) touches = true;
        if (touches)
            preview.issues.push_back(detail::makeIssue(
                Severity::Error, patch2::conflictKindName(conflict.kind), conflict.message,
                conflict.fixtureIds));
    }
    preview.ok = preview.issues.empty();
    return preview;
}

OpResult applyExchangeFixtures(std::vector<PatchedFixture>& fixtures, int fixtureA, int fixtureB,
                               int capacity) {
    const auto preview = previewExchangeFixtures(fixtures, fixtureA, fixtureB, capacity);
    if (!preview.ok) return OpResult::fail("exchange invalid: " + preview.explain());
    for (auto& f : fixtures) {
        if (f.id == fixtureA) f = preview.afterB; // B's address now holds A's identity
        else if (f.id == fixtureB) f = preview.afterA;
    }
    // The loop above keyed on original ids; afterA carries id B at A's
    // address and afterB carries id A at B's address, which is the exchange.
    return OpResult::success(0);
}

namespace {

// Restore group membership for `wanted` (groupId -> fixture ids) using only
// ids that currently exist; returns manager calls made.
int restoreGroups(core::PatchManager& manager,
                  const std::map<int, std::vector<int>>& wanted,
                  const std::map<int, std::string>& groupNames) {
    int calls = 0;
    for (const auto& [groupId, members] : wanted) {
        if (!manager.group(groupId)) {
            if (manager.createGroup(groupId, groupNames.count(groupId) ? groupNames.at(groupId)
                                                                       : "Group")
                    .ok)
                ++calls;
        }
        const auto* group = manager.group(groupId);
        if (!group) continue;
        const std::set<int> present(group->fixtureIds.begin(), group->fixtureIds.end());
        for (int id : members) {
            if (present.count(id) || !manager.fixture(id)) continue;
            if (manager.addToGroup(groupId, id).ok) ++calls;
        }
    }
    return calls;
}

std::map<int, std::vector<int>> groupSnapshot(core::PatchManager& manager,
                                              std::map<int, std::string>& names) {
    std::map<int, std::vector<int>> wanted;
    for (const auto& group : manager.groups()) {
        wanted[group.id] = group.fixtureIds;
        names[group.id] = group.name;
    }
    return wanted;
}

} // namespace

OpResult applyExchangeFixtures(core::PatchManager& manager, int fixtureA, int fixtureB) {
    const auto snapshot = patch2::snapshot(manager);
    const auto preview = previewExchangeFixtures(snapshot, fixtureA, fixtureB);
    if (!preview.ok) return OpResult::fail("exchange invalid: " + preview.explain());
    std::map<int, std::string> groupNames;
    const auto groups = groupSnapshot(manager, groupNames);
    int undoSteps = 0;
    auto rollback = [&]() {
        for (int id : {fixtureA, fixtureB})
            if (manager.fixture(id)) manager.unpatch(id);
        manager.patchBatch({preview.beforeA.toInstance(), preview.beforeB.toInstance()});
        restoreGroups(manager, groups, groupNames);
    };
    for (int id : {fixtureA, fixtureB}) {
        const auto removed = manager.unpatch(id);
        if (!removed.ok) {
            rollback();
            return OpResult::fail("unpatch failed, original restored: " + removed.error);
        }
        ++undoSteps;
    }
    const auto patched =
        manager.patchBatch({preview.afterA.toInstance(), preview.afterB.toInstance()});
    if (!patched.ok) {
        rollback();
        return OpResult::fail("exchange patch failed, original restored: " + patched.error);
    }
    ++undoSteps;
    undoSteps += restoreGroups(manager, groups, groupNames);
    return OpResult::success(undoSteps);
}

// ------------------------------------------------------------- rig exchange
std::string RigExchangePlan::explain() const {
    std::ostringstream out;
    int placed = 0, relocated = 0, added = 0;
    for (const auto& e : entries) {
        if (e.placed()) ++placed;
        if (e.relocated) ++relocated;
        if (e.matchedCurrentId == 0) ++added;
    }
    out << "rig exchange: " << placed << "/" << entries.size() << " placed (" << relocated
        << " relocated, " << added << " added), " << removedIds.size() << " removed"
        << (ok ? "" : " (incomplete)");
    for (const auto& e : entries) {
        out << "\n  #" << e.incomingId << " '" << e.name << "'";
        if (e.matchedCurrentId) out << " replaces #" << e.matchedCurrentId;
        if (e.placed())
            out << " @ U" << e.toUniverse << "." << e.toAddress
                << (e.relocated ? " (relocated)" : "");
        else
            out << " UNPLACED";
        if (e.footprintDelta != 0)
            out << " footprint " << (e.footprintDelta > 0 ? "+" : "") << e.footprintDelta;
    }
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

RigExchangePlan planRigExchange(const std::vector<PatchedFixture>& current,
                                const std::vector<PatchedFixture>& incoming,
                                const RigExchangeOptions& options) {
    RigExchangePlan plan;
    auto checkDuplicates = [&](const std::vector<PatchedFixture>& list, const char* which) {
        std::set<int> seen;
        for (const auto& f : list)
            if (!seen.insert(f.id).second)
                plan.issues.push_back(detail::makeIssue(
                    Severity::Error, "duplicate-id",
                    std::string(which) + " list repeats fixture id " + std::to_string(f.id),
                    {f.id}));
    };
    checkDuplicates(current, "current");
    checkDuplicates(incoming, "incoming");

    // One-to-one matching; first occurrence in current wins each key.
    std::vector<int> matchedCurrent(incoming.size(), -1); // index into current
    std::vector<bool> currentUsed(current.size(), false);
    auto claim = [&](std::size_t incomingIndex, int currentIndex) {
        matchedCurrent[incomingIndex] = currentIndex;
        currentUsed[currentIndex] = true;
    };
    switch (options.match) {
        case ExchangeMatch::ById: {
            std::map<int, int> byId;
            for (int i = 0; i < static_cast<int>(current.size()); ++i)
                byId.emplace(current[i].id, i);
            for (std::size_t i = 0; i < incoming.size(); ++i) {
                const auto it = byId.find(incoming[i].id);
                if (it != byId.end() && !currentUsed[it->second]) claim(i, it->second);
            }
            break;
        }
        case ExchangeMatch::ByName: {
            std::map<std::string, std::vector<int>> byName;
            for (int i = 0; i < static_cast<int>(current.size()); ++i)
                byName[current[i].name].push_back(i);
            for (std::size_t i = 0; i < incoming.size(); ++i) {
                auto& queue = byName[incoming[i].name];
                while (!queue.empty() && currentUsed[queue.front()]) queue.erase(queue.begin());
                if (!queue.empty()) claim(i, queue.front());
            }
            break;
        }
        case ExchangeMatch::ByOrder:
            for (std::size_t i = 0; i < incoming.size() && i < current.size(); ++i)
                claim(i, static_cast<int>(i));
            break;
        case ExchangeMatch::ByTypeThenOrder: {
            std::map<std::string, std::vector<int>> byType;
            for (int i = 0; i < static_cast<int>(current.size()); ++i)
                byType[current[i].profileId + "|" + current[i].modeName].push_back(i);
            for (std::size_t i = 0; i < incoming.size(); ++i) {
                auto& queue = byType[incoming[i].profileId + "|" + incoming[i].modeName];
                while (!queue.empty() && currentUsed[queue.front()]) queue.erase(queue.begin());
                if (!queue.empty()) claim(i, queue.front());
            }
            break;
        }
    }
    for (std::size_t i = 0; i < current.size(); ++i)
        if (!currentUsed[i]) {
            plan.removedIds.push_back(current[i].id);
            plan.issues.push_back(detail::makeIssue(Severity::Info, "fixture-removed",
                                                    "current fixture #" +
                                                        std::to_string(current[i].id) + " '" +
                                                        current[i].name + "' has no incoming match",
                                                    {current[i].id}));
        }

    plan.entries.resize(incoming.size());
    for (std::size_t i = 0; i < incoming.size(); ++i) {
        RigExchangeEntry& e = plan.entries[i];
        e.incomingId = incoming[i].id;
        e.name = incoming[i].name;
        e.profileId = incoming[i].profileId;
        e.modeName = incoming[i].modeName;
        e.footprint = incoming[i].footprint;
        e.fromUniverse = incoming[i].universe;
        e.fromAddress = incoming[i].address;
        if (matchedCurrent[i] >= 0) {
            const PatchedFixture& slot = current[matchedCurrent[i]];
            e.matchedCurrentId = slot.id;
            e.footprintDelta = incoming[i].footprint - slot.footprint;
            if (options.keepCurrentNames) e.name = slot.name;
        }
        if (incoming[i].footprint <= 0)
            plan.issues.push_back(detail::makeIssue(Severity::Error, "unknown-footprint",
                                                    "incoming fixture #" +
                                                        std::to_string(incoming[i].id) +
                                                        " footprint is unknown",
                                                    {incoming[i].id}));
    }

    std::vector<PatchedFixture> blockers;
    auto placeAt = [&](RigExchangeEntry& e, int universe, int address, bool relocated) {
        e.toUniverse = universe;
        e.toAddress = address;
        e.relocated = relocated;
        blockers.push_back(e.toPatched());
    };
    auto firstFit = [&](const RigExchangeEntry& e, int& universe, int& address) {
        for (int u = 1; u <= options.maxUniverse; ++u) {
            const int found = detail::firstFreeFrom(blockers, u, e.footprint, options.alignment,
                                                    options.capacity);
            if (found > 0) {
                universe = u;
                address = found;
                return true;
            }
        }
        return false;
    };

    // Phase 1: matched fixtures whose incoming footprint fits the matched
    // slot without colliding with any other matched slot (checked against
    // the full set of candidate exact placements, not just placed-so-far).
    std::vector<bool> exactOk(incoming.size(), false);
    for (std::size_t i = 0; i < incoming.size(); ++i) {
        if (matchedCurrent[i] < 0 || incoming[i].footprint <= 0) continue;
        const PatchedFixture& slot = current[matchedCurrent[i]];
        const SlotRange want{slot.universe, slot.address,
                             slot.address + incoming[i].footprint - 1};
        if (slot.address < 1 || want.end > options.capacity) continue;
        bool collides = false;
        for (std::size_t j = 0; j < incoming.size() && !collides; ++j) {
            if (j == i || matchedCurrent[j] < 0 || incoming[j].footprint <= 0) continue;
            const PatchedFixture& other = current[matchedCurrent[j]];
            const SlotRange otherRange{other.universe, other.address,
                                       other.address + incoming[j].footprint - 1};
            if (want.overlaps(otherRange)) collides = true;
        }
        exactOk[i] = !collides;
    }
    for (std::size_t i = 0; i < incoming.size(); ++i)
        if (exactOk[i]) {
            const PatchedFixture& slot = current[matchedCurrent[i]];
            placeAt(plan.entries[i], slot.universe, slot.address, false);
        }
    // Phase 2: matched but not exact -> relocate or unplaced.
    for (std::size_t i = 0; i < incoming.size(); ++i) {
        if (matchedCurrent[i] < 0 || exactOk[i] || incoming[i].footprint <= 0) continue;
        RigExchangeEntry& e = plan.entries[i];
        int universe = 0, address = 0;
        if (options.allowRelocate && firstFit(e, universe, address)) {
            placeAt(e, universe, address, true);
            plan.issues.push_back(detail::makeIssue(
                Severity::Warning, "fixture-relocated",
                "incoming #" + std::to_string(e.incomingId) + " does not fit matched slot; "
                "relocated to U" + std::to_string(universe) + "." + std::to_string(address),
                {e.incomingId}));
        } else {
            plan.issues.push_back(detail::makeIssue(
                Severity::Error, "fixture-unplaced",
                "incoming #" + std::to_string(e.incomingId) +
                    " does not fit its matched slot and relocation is " +
                    (options.allowRelocate ? "impossible (no room)" : "disabled"),
                {e.incomingId}));
        }
    }
    // Phase 3: unmatched incoming fixtures.
    for (std::size_t i = 0; i < incoming.size(); ++i) {
        if (matchedCurrent[i] >= 0 || incoming[i].footprint <= 0) continue;
        RigExchangeEntry& e = plan.entries[i];
        int universe = 0, address = 0;
        if (options.allowAdd && firstFit(e, universe, address)) {
            placeAt(e, universe, address, false);
            plan.issues.push_back(detail::makeIssue(Severity::Info, "fixture-added",
                                                    "incoming #" + std::to_string(e.incomingId) +
                                                        " added at U" + std::to_string(universe) +
                                                        "." + std::to_string(address),
                                                    {e.incomingId}));
        } else {
            plan.issues.push_back(detail::makeIssue(
                Severity::Error, "fixture-unplaced",
                "incoming #" + std::to_string(e.incomingId) + " has no match and adding is " +
                    (options.allowAdd ? "impossible (no room)" : "disabled"),
                {e.incomingId}));
        }
    }

    for (const auto& e : plan.entries)
        if (e.placed()) plan.resulting.push_back(e.toPatched());
    plan.remaining = patch2::detectConflicts(plan.resulting, options.capacity);
    bool allPlaced = true;
    for (const auto& e : plan.entries)
        if (!e.placed()) allPlaced = false;
    bool hasError = false;
    for (const auto& i : plan.issues)
        if (i.severity == Severity::Error) hasError = true;
    plan.ok = allPlaced && !hasError && plan.remaining.clean();
    return plan;
}

OpResult applyRigExchange(core::PatchManager& manager, const RigExchangePlan& plan) {
    if (!plan.ok) return OpResult::fail("rig exchange plan is incomplete; not applying");
    // Profile/footprint re-validation before touching the live patch.
    for (const auto& f : plan.resulting) {
        const auto* profile = manager.profile(f.profileId);
        if (!profile) return OpResult::fail("unknown profile '" + f.profileId + "'");
        const auto* mode = profile->findMode(f.modeName);
        if (!mode) return OpResult::fail("unknown mode '" + f.modeName + "'");
        if (mode->footprint() != f.footprint)
            return OpResult::fail("footprint mismatch for " + f.name);
    }
    const auto originals = manager.fixtures();
    std::map<int, std::string> groupNames;
    const auto groups = groupSnapshot(manager, groupNames);
    int undoSteps = 0;
    auto rollback = [&]() {
        for (const auto& f : manager.fixtures()) manager.unpatch(f.id);
        manager.patchBatch(originals);
        restoreGroups(manager, groups, groupNames);
    };
    for (const auto& f : originals) {
        const auto removed = manager.unpatch(f.id);
        if (!removed.ok) {
            rollback();
            return OpResult::fail("unpatch failed, original restored: " + removed.error);
        }
        ++undoSteps;
    }
    std::vector<core::FixtureInstance> instances;
    for (const auto& f : plan.resulting) instances.push_back(f.toInstance());
    if (!instances.empty()) {
        const auto patched = manager.patchBatch(instances);
        if (!patched.ok) {
            rollback();
            return OpResult::fail("exchange patch failed, original restored: " + patched.error);
        }
        ++undoSteps;
    }
    undoSteps += restoreGroups(manager, groups, groupNames);
    return OpResult::success(undoSteps);
}

} // namespace lumen::patch3

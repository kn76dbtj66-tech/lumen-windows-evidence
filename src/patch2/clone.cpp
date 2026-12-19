#include "lumen/patch2/clone.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace lumen::patch2 {
namespace {

std::string renderName(const std::string& pattern, const PatchedFixture& source, int sequence,
                       int newId) {
    std::string out;
    for (std::size_t i = 0; i < pattern.size();) {
        if (pattern.compare(i, 6, "{name}") == 0) { out += source.name; i += 6; }
        else if (pattern.compare(i, 3, "{n}") == 0) { out += std::to_string(sequence); i += 3; }
        else if (pattern.compare(i, 4, "{id}") == 0) { out += std::to_string(newId); i += 4; }
        else if (pattern.compare(i, 8, "{source}") == 0) {
            out += std::to_string(source.id);
            i += 8;
        } else {
            out += pattern[i++];
        }
    }
    return out;
}

int alignUp(int address, int alignment) {
    const int align = std::max(alignment, 1);
    const int rem = (address - 1) % align;
    return rem == 0 ? address : address + (align - rem);
}

// First aligned free slot at or after (universe, address), spilling into
// later universes up to maxUniverse when spill is allowed.
bool findFrom(const std::vector<PatchedFixture>& occupied, int footprint, int alignment, int gap,
              int startUniverse, int startAddress, int maxUniverse, bool spill,
              int& outUniverse, int& outAddress) {
    const int lastUniverse = spill ? maxUniverse : startUniverse;
    for (int universe = startUniverse; universe <= lastUniverse; ++universe) {
        const int first = universe == startUniverse ? alignUp(std::max(startAddress, 1), alignment)
                                                    : alignUp(1, alignment);
        for (int addr = first; addr + footprint - 1 <= kUniverseCapacity;
             addr = alignUp(addr + 1, alignment)) {
            const SlotRange range{universe, addr, addr + footprint - 1};
            if (!rangeIsFree(occupied, range)) continue;
            // Keep the gap free too, unless it runs past the universe end.
            if (gap > 0 && addr + footprint + gap - 1 <= kUniverseCapacity &&
                !rangeIsFree(occupied,
                             SlotRange{universe, addr + footprint, addr + footprint + gap - 1}))
                continue;
            outUniverse = universe;
            outAddress = addr;
            return true;
        }
    }
    return false;
}

ClonePlan planCloneImpl(const std::vector<PatchedFixture>& fixtures,
                        const std::vector<int>& sourceIds, const CloneOptions& options,
                        const std::map<int, std::vector<int>>& groupsByFixture) {
    ClonePlan plan;
    if (options.copiesPerSource < 1) {
        plan.issues.push_back(Issue{Severity::Error, "invalid-clone-options",
                                    "copiesPerSource must be >= 1", {}, std::nullopt});
        return plan;
    }
    const int alignment = std::max(options.alignment, 1);
    const int gap = std::max(options.gap, 0);
    const int maxUniverse = std::clamp(options.maxUniverse, 1, kMaxUniverse);
    const int idStep = std::max(options.idStep, 1);

    std::map<int, PatchedFixture> byId;
    std::set<int> takenIds;
    std::set<std::string> takenNames;
    int maxId = 0;
    for (const auto& f : fixtures) {
        byId[f.id] = f;
        takenIds.insert(f.id);
        if (!f.name.empty()) takenNames.insert(f.name);
        maxId = std::max(maxId, f.id);
    }
    int nextId = options.firstNewId > 0 ? options.firstNewId : maxId + 1;
    std::vector<PatchedFixture> occupied = fixtures;
    int sequence = 0;
    bool allPlaced = true;

    // ExplicitStart packs every clone from one cursor; the other modes keep
    // a cursor per source (sequential) or search fresh (first-free).
    int explicitUniverse = std::max(options.startUniverse, 1);
    int explicitAddress = std::max(options.startAddress, 1);

    for (int sourceId : sourceIds) {
        auto sourceIt = byId.find(sourceId);
        if (sourceIt == byId.end()) {
            plan.issues.push_back(Issue{Severity::Error, "missing-source",
                                        "cannot clone missing fixture " +
                                            std::to_string(sourceId),
                                        {sourceId}, std::nullopt});
            allPlaced = false;
            continue;
        }
        const PatchedFixture source = sourceIt->second;
        if (source.footprint <= 0) {
            plan.issues.push_back(Issue{Severity::Error, "unknown-footprint",
                                        "cannot clone fixture " + std::to_string(sourceId) +
                                            ": unknown footprint",
                                        {sourceId}, std::nullopt});
            allPlaced = false;
            continue;
        }

        int cursorUniverse = source.universe;
        int cursorAddress = source.endAddress() + 1 + gap;
        for (int copy = 0; copy < options.copiesPerSource; ++copy) {
            ++sequence;
            while (takenIds.count(nextId)) nextId += idStep;
            const int newId = nextId;

            int universe = 0, address = 0;
            bool placed = false;
            switch (options.addressing) {
                case CloneAddressing::SequentialAfterSource:
                    placed = findFrom(occupied, source.footprint, alignment, gap, cursorUniverse,
                                      cursorAddress, maxUniverse, true, universe, address);
                    break;
                case CloneAddressing::FirstFree: {
                    std::set<int> universes;
                    for (const auto& f : occupied)
                        if (f.universe >= 1) universes.insert(f.universe);
                    if (universes.empty()) universes.insert(1);
                    for (int candidate : universes) {
                        if (findFrom(occupied, source.footprint, alignment, gap, candidate, 1,
                                     candidate, false, universe, address)) {
                            placed = true;
                            break;
                        }
                    }
                    if (!placed)
                        placed = findFrom(occupied, source.footprint, alignment, gap,
                                          *universes.rbegin() + 1, 1, maxUniverse, true, universe,
                                          address);
                    break;
                }
                case CloneAddressing::SameUniverseFirstFree:
                    placed = findFrom(occupied, source.footprint, alignment, gap, source.universe,
                                      1, source.universe, false, universe, address);
                    break;
                case CloneAddressing::ExplicitStart:
                    placed = findFrom(occupied, source.footprint, alignment, gap, explicitUniverse,
                                      explicitAddress, maxUniverse, true, universe, address);
                    break;
            }
            if (!placed) {
                plan.issues.push_back(Issue{Severity::Error, "no-room",
                                            "no room for clone " + std::to_string(sequence) +
                                                " of fixture " + std::to_string(sourceId) +
                                                " (" + std::to_string(source.footprint) +
                                                " slots)",
                                            {sourceId}, std::nullopt});
                allPlaced = false;
                continue;
            }

            std::string name = renderName(options.namePattern, source, sequence, newId);
            if (name.empty()) name = source.name + " copy " + std::to_string(sequence);
            if (takenNames.count(name)) {
                if (options.failOnNameCollision) {
                    plan.issues.push_back(Issue{Severity::Error, "name-collision",
                                                "clone name '" + name + "' already exists",
                                                {sourceId}, std::nullopt});
                    allPlaced = false;
                    continue;
                }
                int suffix = 2;
                std::string unique = name + " (" + std::to_string(suffix) + ")";
                while (takenNames.count(unique))
                    unique = name + " (" + std::to_string(++suffix) + ")";
                plan.issues.push_back(Issue{Severity::Warning, "name-uniquified",
                                            "clone name '" + name + "' taken; using '" + unique +
                                                "'",
                                            {sourceId}, std::nullopt});
                name = unique;
            }

            CloneEntry entry;
            entry.sourceId = sourceId;
            entry.newId = newId;
            entry.name = name;
            entry.profileId = source.profileId;
            entry.modeName = source.modeName;
            entry.universe = universe;
            entry.address = address;
            entry.footprint = source.footprint;
            if (options.copyGroups) {
                auto groupsIt = groupsByFixture.find(sourceId);
                if (groupsIt != groupsByFixture.end()) entry.groupIds = groupsIt->second;
            }
            plan.entries.push_back(entry);
            occupied.push_back(entry.toPatched());
            takenIds.insert(newId);
            takenNames.insert(name);
            nextId += idStep;

            cursorUniverse = universe;
            cursorAddress = address + source.footprint + gap;
            explicitUniverse = universe;
            explicitAddress = address + source.footprint + gap;
        }
    }
    plan.ok = allPlaced;
    return plan;
}

} // namespace

std::string cloneAddressingName(CloneAddressing addressing) {
    switch (addressing) {
        case CloneAddressing::SequentialAfterSource: return "sequential-after-source";
        case CloneAddressing::FirstFree: return "first-free";
        case CloneAddressing::SameUniverseFirstFree: return "same-universe-first-free";
        case CloneAddressing::ExplicitStart: return "explicit-start";
    }
    return "sequential-after-source";
}

ClonePlan planClone(const core::PatchManager& manager, const std::vector<int>& sourceIds,
                    const CloneOptions& options) {
    std::map<int, std::vector<int>> groupsByFixture;
    if (options.copyGroups) {
        for (const auto& group : manager.groups())
            for (int fixtureId : group.fixtureIds) groupsByFixture[fixtureId].push_back(group.id);
    }
    return planCloneImpl(snapshot(manager), sourceIds, options, groupsByFixture);
}

ClonePlan planClone(const std::vector<PatchedFixture>& fixtures,
                    const std::vector<int>& sourceIds, const CloneOptions& options) {
    return planCloneImpl(fixtures, sourceIds, options, {});
}

OpResult applyClone(core::PatchManager& manager, const ClonePlan& plan) {
    if (plan.entries.empty()) return OpResult::success(0);
    // Re-validate against current state; the plan may be stale.
    for (const auto& entry : plan.entries) {
        if (manager.fixture(entry.newId))
            return OpResult::fail("clone id " + std::to_string(entry.newId) + " is now taken");
        if (!manager.isFree(entry.universe, entry.address, entry.footprint))
            return OpResult::fail("clone target " + entry.range().toString() + " is no longer free");
        for (int groupId : entry.groupIds)
            if (!manager.group(groupId))
                return OpResult::fail("group " + std::to_string(groupId) + " no longer exists");
    }
    std::vector<core::FixtureInstance> batch;
    for (const auto& entry : plan.entries)
        batch.push_back(entry.toPatched().toInstance());
    auto patched = manager.patchBatch(batch); // atomic, one undo step
    if (!patched.ok) return OpResult::fail(patched.error);
    int undoSteps = 1;
    for (const auto& entry : plan.entries) {
        for (int groupId : entry.groupIds) {
            auto added = manager.addToGroup(groupId, entry.newId);
            if (added.ok) ++undoSteps;
        }
    }
    return OpResult::success(undoSteps);
}

std::string ClonePlan::explain() const {
    std::ostringstream out;
    out << "Clone plan: " << entries.size() << " clone(s)";
    if (!ok) out << " (incomplete)";
    out << ".\n";
    for (const auto& entry : entries) {
        out << "  fixture " << entry.sourceId << " -> new fixture " << entry.newId << " '"
            << entry.name << "' at " << entry.range().toString();
        if (!entry.groupIds.empty()) {
            out << ", joins group(s)";
            for (int groupId : entry.groupIds) out << ' ' << groupId;
        }
        out << '\n';
    }
    out << issuesToText(issues);
    return out.str();
}

} // namespace lumen::patch2

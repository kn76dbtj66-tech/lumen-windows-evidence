#include "lumen/patch3/clone_swap.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

#include "internal.hpp"

namespace lumen::patch3 {

std::string arrayFillName(ArrayFill fill) {
    return fill == ArrayFill::RowMajor ? "row-major" : "column-major";
}
std::string arrayAddressingName(ArrayAddressing addressing) {
    switch (addressing) {
        case ArrayAddressing::Sequential: return "sequential";
        case ArrayAddressing::UniversePerRow: return "universe-per-row";
        case ArrayAddressing::UniversePerColumn: return "universe-per-column";
    }
    return "unknown";
}
std::string groupPairingName(GroupPairing pairing) {
    switch (pairing) {
        case GroupPairing::ByOrder: return "by-order";
        case GroupPairing::ByAddress: return "by-address";
        case GroupPairing::ByName: return "by-name";
    }
    return "unknown";
}

std::string ArrayClonePlan::explain() const {
    std::ostringstream out;
    out << "array clone of fixture " << sourceId << ": " << entries.size() << " cell(s)"
        << (ok ? "" : " (incomplete)");
    for (const auto& e : entries)
        out << "\n  R" << e.row << "C" << e.col << " #" << e.newId << " '" << e.name << "' @ "
            << e.range().toString();
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

ArrayClonePlan planArrayClone(const std::vector<PatchedFixture>& fixtures, int sourceId,
                              const ArrayCloneOptions& options) {
    ArrayClonePlan plan;
    plan.sourceId = sourceId;
    const PatchedFixture* source = detail::findFixture(fixtures, sourceId);
    if (!source) {
        plan.issues.push_back(detail::makeIssue(Severity::Error, "source-missing",
                                                "source fixture " + std::to_string(sourceId) +
                                                    " not in patch",
                                                {sourceId}));
        return plan;
    }
    if (source->footprint <= 0) {
        plan.issues.push_back(detail::makeIssue(Severity::Error, "unknown-footprint",
                                                "source fixture footprint is unknown",
                                                {sourceId}));
        return plan;
    }
    if (options.rows < 1 || options.cols < 1 || options.alignment < 1 || options.idStep < 1 ||
        options.startUniverse < 1 || options.maxUniverse < options.startUniverse) {
        plan.issues.push_back(detail::makeIssue(Severity::Error, "invalid-options",
                                                "rows/cols/alignment/idStep/universes invalid"));
        return plan;
    }

    std::set<int> takenIds;
    std::set<std::string> takenNames;
    for (const auto& f : fixtures) {
        takenIds.insert(f.id);
        if (!f.name.empty()) takenNames.insert(f.name);
    }
    int nextId = options.firstNewId > 0 ? options.firstNewId
                                        : (takenIds.empty() ? 1 : *takenIds.rbegin() + 1);

    // Cells in fill order.
    std::vector<std::pair<int, int>> cells;
    if (options.fill == ArrayFill::RowMajor) {
        for (int r = 1; r <= options.rows; ++r)
            for (int c = 1; c <= options.cols; ++c) cells.emplace_back(r, c);
    } else {
        for (int c = 1; c <= options.cols; ++c)
            for (int r = 1; r <= options.rows; ++r) cells.emplace_back(r, c);
    }

    std::vector<PatchedFixture> blockers = fixtures;
    // Packing cursors: Sequential uses one run; per-row/column one per line.
    std::map<int, int> cursorAddress; // line key -> next address to try
    int sequentialUniverse = options.startUniverse;
    int sequentialAddress = options.startAddress;
    int sequence = 0;
    bool complete = true;

    for (const auto& [row, col] : cells) {
        ++sequence;
        if (options.sourceIsFirstCell && row == 1 && col == 1) continue;
        while (takenIds.count(nextId)) nextId += options.idStep;
        const int newId = nextId;
        nextId += options.idStep;

        std::string name = options.namePattern;
        name = detail::replaceAll(name, "{name}", source->name);
        name = detail::replaceAll(name, "{r}", std::to_string(row));
        name = detail::replaceAll(name, "{c}", std::to_string(col));
        name = detail::replaceAll(name, "{n}", std::to_string(sequence));
        name = detail::replaceAll(name, "{id}", std::to_string(newId));
        if (takenNames.count(name)) {
            if (options.failOnNameCollision) {
                plan.issues.push_back(detail::makeIssue(Severity::Error, "name-collision",
                                                        "clone name '" + name + "' already used"));
                complete = false;
                continue;
            }
            name = detail::uniquifyName(name, takenNames);
        }

        int universe = -1, address = -1;
        if (options.addressing == ArrayAddressing::Sequential) {
            for (int u = sequentialUniverse; u <= options.maxUniverse && universe < 0; ++u) {
                const int from = u == sequentialUniverse ? sequentialAddress : 1;
                const int found = detail::firstFreeFrom(blockers, u, source->footprint,
                                                        options.alignment, kUniverseCapacity, from);
                if (found > 0) {
                    universe = u;
                    address = found;
                }
            }
            if (universe > 0) {
                sequentialUniverse = universe;
                sequentialAddress = address + source->footprint + std::max(0, options.gap);
            }
        } else {
            const int line = options.addressing == ArrayAddressing::UniversePerRow ? row : col;
            const int lineUniverse = options.startUniverse + line - 1;
            if (lineUniverse <= options.maxUniverse) {
                const int from = cursorAddress.count(line) ? cursorAddress[line]
                                                           : options.startAddress;
                const int found = detail::firstFreeFrom(blockers, lineUniverse, source->footprint,
                                                        options.alignment, kUniverseCapacity, from);
                if (found > 0) {
                    universe = lineUniverse;
                    address = found;
                    cursorAddress[line] = address + source->footprint + std::max(0, options.gap);
                }
            }
        }
        if (universe < 0) {
            plan.issues.push_back(detail::makeIssue(
                Severity::Error, "no-room",
                "no room for cell R" + std::to_string(row) + "C" + std::to_string(col) + " (" +
                    std::to_string(source->footprint) + " slots, " +
                    arrayAddressingName(options.addressing) + ", max universe " +
                    std::to_string(options.maxUniverse) + ")"));
            complete = false;
            continue;
        }
        ArrayCloneEntry entry;
        entry.row = row;
        entry.col = col;
        entry.newId = newId;
        entry.name = name;
        entry.profileId = source->profileId;
        entry.modeName = source->modeName;
        entry.universe = universe;
        entry.address = address;
        entry.footprint = source->footprint;
        plan.entries.push_back(entry);
        takenIds.insert(newId);
        takenNames.insert(name);
        blockers.push_back(entry.toPatched());
    }
    plan.ok = complete;
    return plan;
}

OpResult applyArrayClone(core::PatchManager& manager, const ArrayClonePlan& plan) {
    if (!plan.ok) return OpResult::fail("array clone plan is incomplete; not applying");
    if (plan.entries.empty()) return OpResult::success(0);
    std::vector<PatchedFixture> toPatch;
    for (const auto& e : plan.entries) toPatch.push_back(e.toPatched());
    if (const std::string error = detail::validateForManager(manager, toPatch); !error.empty())
        return OpResult::fail(error);
    std::vector<core::FixtureInstance> instances;
    for (const auto& f : toPatch) instances.push_back(f.toInstance());
    const auto patched = manager.patchBatch(instances);
    if (!patched.ok) return OpResult::fail(patched.error);
    return OpResult::success(1);
}

// ------------------------------------------------------------- permutations
std::string PermutationPlan::explain() const {
    std::ostringstream out;
    out << "permutation: " << assignments.size() << " participant(s), " << moves.size()
        << " move(s)" << (ok ? "" : " (invalid)");
    for (const auto& m : moves)
        out << "\n  #" << m.fixtureId << " U" << m.fromUniverse << "." << m.fromAddress << " -> U"
            << m.toUniverse << "." << m.toAddress;
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

PermutationPlan planPermuteAddresses(const std::vector<PatchedFixture>& fixtures,
                                     const std::vector<std::pair<int, int>>& assignments,
                                     int capacity) {
    PermutationPlan plan;
    plan.assignments = assignments;
    plan.preExistingErrors = patch2::detectConflicts(fixtures, capacity).errorCount;
    std::set<int> participants, sources;
    for (const auto& [id, takesFrom] : assignments) {
        if (!participants.insert(id).second)
            plan.issues.push_back(detail::makeIssue(Severity::Error, "duplicate-participant",
                                                    "fixture " + std::to_string(id) +
                                                        " assigned twice",
                                                    {id}));
        if (!sources.insert(takesFrom).second)
            plan.issues.push_back(detail::makeIssue(Severity::Error, "duplicate-source",
                                                    "address of fixture " +
                                                        std::to_string(takesFrom) +
                                                        " taken twice",
                                                    {takesFrom}));
        if (!detail::findFixture(fixtures, id))
            plan.issues.push_back(detail::makeIssue(Severity::Error, "fixture-missing",
                                                    "fixture " + std::to_string(id) + " not in patch",
                                                    {id}));
        if (!detail::findFixture(fixtures, takesFrom))
            plan.issues.push_back(detail::makeIssue(Severity::Error, "fixture-missing",
                                                    "fixture " + std::to_string(takesFrom) +
                                                        " not in patch",
                                                    {takesFrom}));
    }
    if (participants != sources)
        plan.issues.push_back(detail::makeIssue(
            Severity::Error, "not-a-permutation",
            "assignments must be a bijection over their participant set"));
    if (!plan.issues.empty()) return plan;

    // Final state: participants at their new addresses, everyone else fixed.
    std::map<int, const PatchedFixture*> byId;
    for (const auto& f : fixtures) byId[f.id] = &f;
    std::vector<PatchedFixture> finalState;
    for (const auto& f : fixtures)
        if (!participants.count(f.id)) finalState.push_back(f);
    for (const auto& [id, takesFrom] : assignments) {
        const PatchedFixture* fixture = byId[id];
        const PatchedFixture* donor = byId[takesFrom];
        if (fixture->footprint <= 0 || donor->footprint <= 0) {
            plan.issues.push_back(detail::makeIssue(Severity::Error, "unknown-footprint",
                                                    "footprint unknown for fixture " +
                                                        std::to_string(id),
                                                    {id}));
            continue;
        }
        PatchedFixture moved = *fixture;
        moved.universe = donor->universe;
        moved.address = donor->address;
        finalState.push_back(moved);
        if (moved.universe != fixture->universe || moved.address != fixture->address)
            plan.moves.push_back(Move{id, fixture->universe, fixture->address, moved.universe,
                                      moved.address});
    }
    if (!plan.issues.empty()) {
        plan.moves.clear();
        return plan;
    }
    // Only conflicts touching a participant block the permutation; unrelated
    // pre-existing conflicts are reported via preExistingErrors, not hidden.
    const auto report = patch2::detectConflicts(finalState, capacity);
    for (const auto& conflict : report.conflicts) {
        if (conflict.severity != Severity::Error) continue;
        bool touches = false;
        for (int id : conflict.fixtureIds)
            if (participants.count(id)) touches = true;
        if (touches)
            plan.issues.push_back(detail::makeIssue(Severity::Error,
                                                    patch2::conflictKindName(conflict.kind),
                                                    conflict.message, conflict.fixtureIds));
    }
    if (!plan.issues.empty()) plan.moves.clear();
    plan.ok = plan.issues.empty();
    return plan;
}

PermutationPlan planRotateAddresses(const std::vector<PatchedFixture>& fixtures,
                                    const std::vector<int>& ids, bool reverse, int capacity) {
    if (ids.size() < 2) {
        PermutationPlan plan;
        plan.issues.push_back(detail::makeIssue(Severity::Error, "too-few-fixtures",
                                                "rotation needs at least 2 fixtures"));
        return plan;
    }
    std::vector<std::pair<int, int>> assignments;
    const int n = static_cast<int>(ids.size());
    for (int i = 0; i < n; ++i) {
        const int donor = reverse ? ids[(i + n - 1) % n] : ids[(i + 1) % n];
        assignments.emplace_back(ids[i], donor);
    }
    return planPermuteAddresses(fixtures, assignments, capacity);
}

OpResult applyPermutation(std::vector<PatchedFixture>& fixtures, const PermutationPlan& plan) {
    if (!plan.ok) return OpResult::fail("permutation plan is invalid; not applying");
    std::map<int, Move> byId;
    for (const auto& m : plan.moves) byId[m.fixtureId] = m;
    // Stale-plan check: every participant must still sit at its planned from.
    for (const auto& [id, takesFrom] : plan.assignments) {
        (void)takesFrom;
        const PatchedFixture* f = detail::findFixture(fixtures, id);
        if (!f) return OpResult::fail("fixture " + std::to_string(id) + " no longer in patch");
        const auto it = byId.find(id);
        if (it != byId.end() &&
            (f->universe != it->second.fromUniverse || f->address != it->second.fromAddress))
            return OpResult::fail("stale plan: fixture " + std::to_string(id) + " has moved");
    }
    for (auto& f : fixtures) {
        const auto it = byId.find(f.id);
        if (it != byId.end()) {
            f.universe = it->second.toUniverse;
            f.address = it->second.toAddress;
        }
    }
    return OpResult::success(0);
}

OpResult applyPermutation(core::PatchManager& manager, const PermutationPlan& plan) {
    if (!plan.ok) return OpResult::fail("permutation plan is invalid; not applying");
    return patch2::applyMoves(manager, plan.moves);
}

// --------------------------------------------------------------- group swap
std::string GroupSwapPlan::explain() const {
    std::ostringstream out;
    out << "group swap (" << pairs.size() << " pair(s))" << (ok ? "" : " (invalid)");
    for (const auto& [a, b] : pairs) out << "\n  #" << a << " <-> #" << b;
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

GroupSwapPlan planGroupSwap(const std::vector<PatchedFixture>& fixtures,
                            const std::vector<int>& groupA, const std::vector<int>& groupB,
                            const GroupSwapOptions& options) {
    GroupSwapPlan plan;
    std::set<int> inA(groupA.begin(), groupA.end()), inB(groupB.begin(), groupB.end());
    for (int id : inA)
        if (inB.count(id))
            plan.issues.push_back(detail::makeIssue(Severity::Error, "group-overlap",
                                                    "fixture " + std::to_string(id) +
                                                        " is in both groups",
                                                    {id}));
    if (groupA.size() != inA.size() || groupB.size() != inB.size())
        plan.issues.push_back(detail::makeIssue(Severity::Error, "duplicate-in-group",
                                                "a group lists a fixture twice"));
    if (groupA.empty() || groupB.empty())
        plan.issues.push_back(detail::makeIssue(Severity::Error, "empty-group",
                                                "both groups need at least one fixture"));
    if (groupA.size() != groupB.size() && !options.allowPartial)
        plan.issues.push_back(detail::makeIssue(
            Severity::Error, "group-size-mismatch",
            "group sizes differ (" + std::to_string(groupA.size()) + " vs " +
                std::to_string(groupB.size()) + "); pass allowPartial to pair a subset"));
    if (!plan.issues.empty()) return plan;

    auto ordered = [&](std::vector<int> ids) {
        if (options.pairing == GroupPairing::ByAddress)
            std::sort(ids.begin(), ids.end(), [&](int a, int b) {
                const auto* fa = detail::findFixture(fixtures, a);
                const auto* fb = detail::findFixture(fixtures, b);
                if (!fa || !fb) return a < b;
                return std::tie(fa->universe, fa->address, a) <
                       std::tie(fb->universe, fb->address, b);
            });
        else if (options.pairing == GroupPairing::ByName)
            std::sort(ids.begin(), ids.end(), [&](int a, int b) {
                const auto* fa = detail::findFixture(fixtures, a);
                const auto* fb = detail::findFixture(fixtures, b);
                const std::string na = fa ? fa->name : "";
                const std::string nb = fb ? fb->name : "";
                return std::tie(na, a) < std::tie(nb, b);
            });
        return ids;
    };
    const auto a = ordered(groupA);
    const auto b = ordered(groupB);
    const std::size_t pairCount = std::min(a.size(), b.size());
    std::vector<std::pair<int, int>> assignments;
    for (std::size_t i = 0; i < pairCount; ++i) {
        plan.pairs.emplace_back(a[i], b[i]);
        assignments.emplace_back(a[i], b[i]);
        assignments.emplace_back(b[i], a[i]);
    }
    plan.permutation = planPermuteAddresses(fixtures, assignments, options.capacity);
    plan.issues.insert(plan.issues.end(), plan.permutation.issues.begin(),
                       plan.permutation.issues.end());
    plan.ok = plan.permutation.ok && plan.issues.empty();
    return plan;
}

OpResult applyGroupSwap(core::PatchManager& manager, const GroupSwapPlan& plan) {
    if (!plan.ok) return OpResult::fail("group swap plan is invalid; not applying");
    return applyPermutation(manager, plan.permutation);
}
OpResult applyGroupSwap(std::vector<PatchedFixture>& fixtures, const GroupSwapPlan& plan) {
    if (!plan.ok) return OpResult::fail("group swap plan is invalid; not applying");
    return applyPermutation(fixtures, plan.permutation);
}

} // namespace lumen::patch3

#include "lumen/patch3/solver.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "internal.hpp"

namespace lumen::patch3 {

double relocationCost(int fromUniverse, int fromAddress, int toUniverse, int toAddress,
                      const SolverWeights& weights) {
    if (fromUniverse == toUniverse && fromAddress == toAddress) return 0.0;
    if (fromUniverse != toUniverse) return weights.perMove + weights.universeChange;
    return weights.perMove + weights.perSlotDisplaced * std::abs(toAddress - fromAddress);
}

std::string SolverAlternative::explain() const {
    std::ostringstream out;
    out << "cost " << totalCost << ": " << moves.size() << " move(s), " << renumberings.size()
        << " renumbering(s)";
    for (const auto& m : moves)
        out << "\n  #" << m.fixtureId << " U" << m.fromUniverse << "." << m.fromAddress << " -> U"
            << m.toUniverse << "." << m.toAddress << " (" << m.reason << ", cost " << m.cost
            << ")";
    for (const auto& r : renumberings)
        out << "\n  renumber #" << r.oldId << " (occurrence " << r.occurrence << ") -> #"
            << r.newId;
    return out.str();
}

std::string SolverPlan::explain() const {
    std::ostringstream out;
    out << "solver: " << (ok ? "repaired" : "not fully repaired") << ", cost " << totalCost
        << ", " << moves.size() << " move(s), " << renumberings.size() << " renumbering(s), "
        << (optimal ? "proven optimal" : truncated ? "truncated (best-so-far)" : "not proven")
        << ", " << nodesExplored << " nodes, " << alternatives.size() << " alternative(s), "
        << remaining.errorCount << " error(s) remaining";
    for (const auto& i : issues) out << "\n  [" << i.code << "] " << i.message;
    return out.str();
}

namespace {

struct Problem {
    int index = -1; // into effective fixtures
    int occurrence = 0;
    bool locked = false;
    int degree = 0;
    std::string reason;
};

struct Search {
    const std::vector<PatchedFixture>& effective;
    const std::vector<Problem>& problems; // search order
    const std::vector<PatchedFixture>& fixed;
    const SolverOptions& options;
    double renumberCost = 0.0;
    int nodes = 0;
    bool truncated = false;
    // Kept solutions: (totalCost, placements per problem in search order)
    std::vector<std::pair<double, std::vector<std::pair<int, int>>>> solutions;
    std::set<std::string> signatures;

    std::vector<int> candidateUniverses(const PatchedFixture& f) const {
        std::set<int> universes;
        if (f.universe >= 1 && f.universe <= patch2::kMaxUniverse) universes.insert(f.universe);
        if (options.allowUniverseChange) {
            std::set<int> present;
            for (const auto& other : effective)
                if (other.universe >= 1) present.insert(other.universe);
            for (int u : present)
                if (u <= options.maxUniverse) universes.insert(u);
            // Any empty universe is cost-equivalent; offer the smallest one.
            for (int u = 1; u <= options.maxUniverse; ++u)
                if (!present.count(u)) {
                    universes.insert(u);
                    break;
                }
        }
        return {universes.begin(), universes.end()};
    }

    // Legal placements for one problem fixture against fixed+placed, cheapest
    // first. Boundary addresses only (see solver.hpp for the optimality note).
    std::vector<std::tuple<double, int, int>> candidates(
        const Problem& problem, const std::vector<PatchedFixture>& placed) const {
        const PatchedFixture& f = effective[problem.index];
        std::vector<PatchedFixture> obstacles = fixed;
        obstacles.insert(obstacles.end(), placed.begin(), placed.end());
        std::set<std::pair<int, int>> seen;
        std::vector<std::tuple<double, int, int>> out;
        auto consider = [&](int universe, int address) {
            if (!seen.emplace(universe, address).second) return;
            if (!detail::slotFree(obstacles, universe, address, f.footprint, options.capacity))
                return;
            out.emplace_back(
                relocationCost(f.universe, f.address, universe, address, options.weights),
                universe, address);
        };
        // Staying put is always a candidate when legal (locked or not);
        // alignment applies to relocations, not to keeping an address.
        consider(f.universe, f.address);
        if (problem.locked) {
            std::vector<std::tuple<double, int, int>> stayOnly;
            for (const auto& c : out)
                if (std::get<1>(c) == f.universe && std::get<2>(c) == f.address)
                    stayOnly.push_back(c);
            return stayOnly;
        }
        for (int universe : candidateUniverses(f)) {
            for (const auto& block :
                 patch2::freeRanges(obstacles, universe, options.capacity)) {
                const int first = detail::alignUp(block.start, options.alignment);
                const int lastStart = block.end - f.footprint + 1;
                if (first > lastStart) continue;
                consider(universe, first);
                // Largest aligned start inside the block.
                int last = lastStart;
                while (last > first && !detail::isAligned(last, options.alignment)) --last;
                consider(universe, last);
                // Aligned start nearest the original address inside the block.
                if (universe == f.universe) {
                    const int clamped = std::clamp(f.address, first, lastStart);
                    consider(universe, detail::alignUp(clamped, options.alignment));
                    int down = clamped;
                    while (down > first && !detail::isAligned(down, options.alignment)) --down;
                    consider(universe, down);
                }
            }
        }
        std::sort(out.begin(), out.end());
        // Cheapest boundary candidates only; optimality is proven within
        // this candidate set (see solver.hpp).
        if (out.size() > 24) out.resize(24);
        return out;
    }

    void record(double cost, const std::vector<std::pair<int, int>>& placements) {
        std::ostringstream sig;
        // Signature in fixture-index order so search order cannot duplicate.
        std::vector<std::tuple<int, int, int>> parts;
        for (std::size_t i = 0; i < problems.size(); ++i)
            parts.emplace_back(problems[i].index, placements[i].first, placements[i].second);
        std::sort(parts.begin(), parts.end());
        for (const auto& [index, u, a] : parts) sig << index << '@' << u << '.' << a << ';';
        if (!signatures.insert(sig.str()).second) return;
        solutions.emplace_back(cost, placements);
        std::sort(solutions.begin(), solutions.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        const int keep = std::max(1, options.maxAlternatives);
        if (static_cast<int>(solutions.size()) > keep) solutions.resize(keep);
    }

    void dfs(std::size_t depth, std::vector<PatchedFixture>& placed,
             std::vector<std::pair<int, int>>& placements, double costSoFar) {
        if (truncated) return;
        if (++nodes > options.nodeBudget) {
            truncated = true;
            return;
        }
        const int keep = std::max(1, options.maxAlternatives);
        if (static_cast<int>(solutions.size()) >= keep &&
            costSoFar + renumberCost >= solutions.back().first)
            return;
        if (depth == problems.size()) {
            record(costSoFar + renumberCost, placements);
            return;
        }
        const Problem& problem = problems[depth];
        const PatchedFixture& f = effective[problem.index];
        for (const auto& [cost, universe, address] : candidates(problem, placed)) {
            PatchedFixture moved = f;
            moved.universe = universe;
            moved.address = address;
            placed.push_back(moved);
            placements.emplace_back(universe, address);
            dfs(depth + 1, placed, placements, costSoFar + cost);
            placements.pop_back();
            placed.pop_back();
            if (truncated) return;
        }
    }
};

} // namespace

SolverPlan solveConflicts(const std::vector<PatchedFixture>& fixtures,
                          const SolverOptions& options) {
    SolverPlan plan;
    // Occurrence numbers and duplicate-id renumbering.
    std::vector<int> occurrence(fixtures.size(), 0);
    std::map<int, int> seenCount;
    std::set<int> allIds;
    for (const auto& f : fixtures) allIds.insert(f.id);
    std::vector<PatchedFixture> effective = fixtures;
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        occurrence[i] = seenCount[fixtures[i].id]++;
        if (occurrence[i] > 0) {
            if (options.renumberDuplicates) {
                int newId = 1;
                while (allIds.count(newId)) ++newId;
                allIds.insert(newId);
                plan.renumberings.push_back({fixtures[i].id, newId, occurrence[i]});
                effective[i].id = newId;
            } else {
                plan.issues.push_back(detail::makeIssue(
                    Severity::Error, "duplicate-id",
                    "duplicate fixture id " + std::to_string(fixtures[i].id) +
                        " and renumbering is disabled",
                    {fixtures[i].id}));
            }
        }
    }
    const double renumberCost =
        options.weights.perRenumber * static_cast<double>(plan.renumberings.size());

    const auto report = patch2::detectConflicts(effective, options.capacity);
    std::map<int, Problem> problemByIndex;
    std::set<int> locked(options.lockedIds.begin(), options.lockedIds.end());
    for (const auto& conflict : report.conflicts) {
        if (conflict.kind == patch2::ConflictKind::UnknownFootprint) {
            plan.issues.push_back(detail::makeIssue(
                Severity::Error, "unknown-footprint",
                conflict.message + " (cannot be solved by relocation)", conflict.fixtureIds));
            continue;
        }
        if (conflict.kind != patch2::ConflictKind::Overlap &&
            conflict.kind != patch2::ConflictKind::OutOfBounds &&
            conflict.kind != patch2::ConflictKind::InvalidUniverse)
            continue;
        for (std::size_t i = 0; i < effective.size(); ++i) {
            if (std::find(conflict.fixtureIds.begin(), conflict.fixtureIds.end(),
                          effective[i].id) == conflict.fixtureIds.end())
                continue;
            // Duplicate-id lists: conflict ids cannot tell copies apart, so
            // every copy of a conflicting id is treated as a problem fixture.
            Problem& p = problemByIndex[static_cast<int>(i)];
            p.index = static_cast<int>(i);
            p.occurrence = occurrence[i];
            p.locked = locked.count(fixtures[i].id) > 0;
            p.degree++;
            if (p.reason.empty()) p.reason = patch2::conflictKindName(conflict.kind);
        }
    }

    std::vector<PatchedFixture> fixed;
    for (std::size_t i = 0; i < effective.size(); ++i)
        if (!problemByIndex.count(static_cast<int>(i)) && effective[i].footprint > 0)
            fixed.push_back(effective[i]);

    std::vector<Problem> problems;
    for (const auto& [index, p] : problemByIndex) {
        (void)index;
        problems.push_back(p);
    }
    std::sort(problems.begin(), problems.end(), [&](const Problem& a, const Problem& b) {
        if (a.locked != b.locked) return a.locked;
        if (a.degree != b.degree) return a.degree > b.degree;
        return effective[a.index].footprint > effective[b.index].footprint;
    });
    for (const auto& p : problems)
        if (p.locked)
            plan.issues.push_back(detail::makeIssue(
                Severity::Info, "locked-fixture",
                "fixture #" + std::to_string(effective[p.index].id) +
                    " is locked and will not move",
                {effective[p.index].id}));

    Search search{effective, problems, fixed, options, renumberCost, 0, false, {}, {}};
    std::vector<PatchedFixture> placed;
    std::vector<std::pair<int, int>> placements;
    search.dfs(0, placed, placements, 0.0);
    plan.nodesExplored = search.nodes;
    plan.truncated = search.truncated;
    if (search.truncated)
        plan.issues.push_back(detail::makeIssue(
            Severity::Warning, "solver-truncated",
            "node budget " + std::to_string(options.nodeBudget) +
                " exhausted; result is best-so-far, not proven optimal"));

    auto buildAlternative = [&](const std::pair<double, std::vector<std::pair<int, int>>>& sol) {
        SolverAlternative alt;
        alt.totalCost = sol.first;
        alt.renumberings = plan.renumberings;
        for (std::size_t i = 0; i < problems.size(); ++i) {
            const PatchedFixture& f = effective[problems[i].index];
            const auto [universe, address] = sol.second[i];
            if (universe == f.universe && address == f.address) continue;
            SolverMove move;
            move.fixtureId = f.id;
            move.occurrence = problems[i].occurrence;
            move.fromUniverse = f.universe;
            move.fromAddress = f.address;
            move.toUniverse = universe;
            move.toAddress = address;
            move.cost = relocationCost(f.universe, f.address, universe, address, options.weights);
            move.reason = problems[i].reason;
            alt.moves.push_back(move);
        }
        std::sort(alt.moves.begin(), alt.moves.end(),
                  [](const SolverMove& a, const SolverMove& b) { return a.fixtureId < b.fixtureId; });
        return alt;
    };

    if (search.solutions.empty()) {
        plan.ok = false;
        plan.optimal = false;
        plan.totalCost = renumberCost;
        plan.repaired = effective;
        plan.remaining = patch2::detectConflicts(plan.repaired, options.capacity);
        plan.issues.push_back(detail::makeIssue(
            Severity::Error, "no-solution",
            search.truncated ? "no repair found before the node budget ran out"
                             : "no legal repair exists under the locked/constraint settings"));
        return plan;
    }

    for (const auto& sol : search.solutions) plan.alternatives.push_back(buildAlternative(sol));
    plan.totalCost = plan.alternatives.front().totalCost;
    plan.moves = plan.alternatives.front().moves;
    plan.optimal = !search.truncated;

    plan.repaired = effective;
    const auto& bestPlacements = search.solutions.front().second;
    for (std::size_t i = 0; i < problems.size(); ++i) {
        plan.repaired[problems[i].index].universe = bestPlacements[i].first;
        plan.repaired[problems[i].index].address = bestPlacements[i].second;
    }
    plan.remaining = patch2::detectConflicts(plan.repaired, options.capacity);
    plan.ok = plan.remaining.clean();
    return plan;
}

OpResult applySolverPlan(core::PatchManager& manager, const SolverPlan& plan, bool allowPartial) {
    if (!plan.ok && !allowPartial)
        return OpResult::fail("solver plan does not fully repair the patch; pass allowPartial "
                              "to apply it anyway");
    int undoSteps = 0;
    // Renumber first (manager cannot hold duplicate ids, so this covers the
    // single-copy case; imported duplicate lists are repaired at list level).
    for (const auto& r : plan.renumberings) {
        const auto* existing = manager.fixture(r.oldId);
        if (!existing) continue; // nothing live to renumber
        if (manager.fixture(r.newId))
            return OpResult::fail("renumber target id " + std::to_string(r.newId) +
                                  " already patched");
        core::FixtureInstance renamed = *existing;
        renamed.id = r.newId;
        std::vector<int> groupsOf;
        for (const auto& group : manager.groups())
            if (std::find(group.fixtureIds.begin(), group.fixtureIds.end(), r.oldId) !=
                group.fixtureIds.end())
                groupsOf.push_back(group.id);
        const auto removed = manager.unpatch(r.oldId);
        if (!removed.ok) return OpResult::fail(removed.error);
        ++undoSteps;
        const auto patched = manager.patch(renamed);
        if (!patched.ok) {
            manager.patch(*existing);
            return OpResult::fail("renumber re-patch failed, original restored: " + patched.error);
        }
        ++undoSteps;
        for (int groupId : groupsOf) {
            const auto* group = manager.group(groupId);
            if (group && std::find(group->fixtureIds.begin(), group->fixtureIds.end(), r.newId) ==
                             group->fixtureIds.end())
                if (manager.addToGroup(groupId, r.newId).ok) ++undoSteps;
        }
    }
    std::vector<Move> moves;
    for (const auto& m : plan.moves) moves.push_back(m.toMove());
    if (!moves.empty()) {
        const auto moved = patch2::applyMoves(manager, moves);
        if (!moved.ok) return OpResult::fail(moved.error);
        undoSteps += moved.undoSteps;
    }
    return OpResult::success(undoSteps);
}

} // namespace lumen::patch3

#include "lumen/patch3/planner.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

#include "internal.hpp"

namespace lumen::patch3 {
namespace {


// Free blocks in one universe by sweeping occupied intervals (cheaper than
// patch2::freeRanges in the planner hot loop; same result).
std::vector<SlotRange> freeBlocks(const std::vector<PatchedFixture>& fixtures, int universe,
                                  int capacity, const std::vector<SlotRange>& reserved) {
    std::vector<std::pair<int, int>> occupied;
    for (const auto& f : fixtures)
        if (f.universe == universe && f.footprint > 0)
            occupied.emplace_back(std::max(1, f.address),
                                  std::min(capacity, f.address + f.footprint - 1));
    for (const auto& r : reserved)
        if (r.universe == universe)
            occupied.emplace_back(std::max(1, r.start), std::min(capacity, r.end));
    std::sort(occupied.begin(), occupied.end());
    std::vector<SlotRange> blocks;
    int cursor = 1;
    for (const auto& [start, end] : occupied) {
        if (end < cursor) continue;
        if (start > cursor) blocks.push_back({universe, cursor, std::min(start - 1, capacity)});
        cursor = std::max(cursor, end + 1);
        if (cursor > capacity) break;
    }
    if (cursor <= capacity) blocks.push_back({universe, cursor, capacity});
    return blocks;
}

struct Copy {
    int itemIndex = -1;
    int copyIndex = 0;
    const PlanItem3* item = nullptr;
    std::string name;
    bool pinned() const {
        return copyIndex == 0 && item->pinnedUniverse > 0 && item->pinnedAddress > 0;
    }
};

struct Pool {
    std::map<int, UniverseConstraint> byUniverse; // enabled and disabled alike
    std::vector<int> order;                       // sorted universe numbers
};

bool universeAllowed(const PlanItem3& item, int universe) {
    if (std::find(item.forbiddenUniverses.begin(), item.forbiddenUniverses.end(), universe) !=
        item.forbiddenUniverses.end())
        return false;
    return item.allowedUniverses.empty() ||
           std::find(item.allowedUniverses.begin(), item.allowedUniverses.end(), universe) !=
               item.allowedUniverses.end();
}

Pool buildPool(const std::vector<PlanItem3>& items,
               const std::vector<UniverseConstraint>& universes,
               const PlannerOptions3& options, std::vector<Issue>& issues) {
    Pool pool;
    for (const auto& u : universes) {
        if (u.universe < 1 || u.universe > patch2::kMaxUniverse) {
            issues.push_back(detail::makeIssue(Severity::Error, "invalid-universe",
                                               "universe constraint out of range: " +
                                                   std::to_string(u.universe)));
            continue;
        }
        if (!pool.byUniverse.emplace(u.universe, u).second)
            issues.push_back(detail::makeIssue(Severity::Warning, "duplicate-universe",
                                               "duplicate constraint for universe " +
                                                   std::to_string(u.universe) +
                                                   "; first one wins"));
    }
    if (options.allowNewUniverses) {
        auto open = [&](int universe) {
            if (universe >= 1 && universe <= options.maxUniverses &&
                !pool.byUniverse.count(universe)) {
                UniverseConstraint c;
                c.universe = universe;
                pool.byUniverse[universe] = c;
            }
        };
        // Open only as many fresh universes as the list could plausibly
        // need (slots, count and power budgets), not the whole range:
        // enumerating 64 universes per copy is the planner's hot path.
        long long totalSlots = 0;
        long long totalCopies = 0;
        double totalWatts = 0.0;
        for (const auto& item : items) {
            if (item.footprint < 1 || item.count < 1) continue;
            totalSlots += static_cast<long long>(item.footprint + std::max(0, item.gapAfter)) *
                          item.count;
            totalCopies += item.count;
            totalWatts += item.watts * item.count;
        }
        long long needed = totalSlots / kUniverseCapacity + 2;
        for (const auto& [u, uc] : pool.byUniverse) {
            (void)u;
            if (uc.maxFixtures > 0)
                needed = std::max(needed, totalCopies / uc.maxFixtures + 2);
            if (uc.maxWatts > 0 && totalWatts > 0)
                needed = std::max(needed,
                                  static_cast<long long>(totalWatts / uc.maxWatts) + 2);
        }
        needed = std::min<long long>(needed, std::max<long long>(totalCopies, 1) + 2);
        const int first = std::max(1, options.firstUniverse);
        for (long long i = 0; i < needed; ++i) open(first + static_cast<int>(i));
        for (const auto& item : items) {
            open(item.preferredUniverse);
            open(item.pinnedUniverse);
            for (int u : item.allowedUniverses) open(u);
            // A heavily-forbidden item still needs somewhere legal to go.
            int opened = 0;
            for (int u = first; u <= options.maxUniverses && opened < 2; ++u)
                if (universeAllowed(item, u)) {
                    open(u);
                    ++opened;
                }
        }
    }
    for (const auto& [u, c] : pool.byUniverse) {
        (void)c;
        pool.order.push_back(u);
    }
    return pool;
}

// Mutable placement state shared by the heuristic and exact searches.
struct State {
    std::vector<PatchedFixture> blockers; // existing + placed (+gap blockers)
    std::vector<Placement3> placements;
    std::map<int, int> plannedCount;
    std::map<int, double> plannedWatts;
    std::map<int, int> existingCount;
    std::map<std::string, std::set<int>> groupUniverses;
    std::map<std::string, int> groupLock; // groupTogether: universe chosen
    int nextDummyId = -1;

    explicit State(const std::vector<PatchedFixture>& existing) : blockers(existing) {
        for (const auto& f : existing) existingCount[f.universe]++;
    }
    void place(const Copy& copy, int universe, int address, const UniverseConstraint& uc) {
        const PlanItem3& item = *copy.item;
        Placement3 p;
        p.itemIndex = copy.itemIndex;
        p.copyIndex = copy.copyIndex;
        p.name = copy.name;
        p.profileId = item.profileId;
        p.modeName = item.modeName;
        p.universe = universe;
        p.address = address;
        p.footprint = item.footprint;
        p.watts = item.watts;
        p.group = item.group;
        p.preferredMiss = item.preferredUniverse > 0 && item.preferredUniverse != universe;
        p.pinned = copy.pinned();
        placements.push_back(p);
        const int blocked =
            std::min(item.footprint + std::max(0, item.gapAfter), uc.capacity - address + 1);
        blockers.push_back(PatchedFixture{nextDummyId--, p.name, p.profileId, p.modeName,
                                          universe, address, blocked});
        plannedCount[universe]++;
        plannedWatts[universe] += item.watts;
        if (!item.group.empty()) {
            groupUniverses[item.group].insert(universe);
            if (item.groupTogether) groupLock[item.group] = universe;
        }
    }
};

bool budgetOk(const State& state, const PlanItem3& item, const UniverseConstraint& uc) {
    if (uc.maxFixtures > 0) {
        const int existing = state.existingCount.count(uc.universe)
                                 ? state.existingCount.at(uc.universe)
                                 : 0;
        const int planned =
            state.plannedCount.count(uc.universe) ? state.plannedCount.at(uc.universe) : 0;
        if (existing + planned + 1 > uc.maxFixtures) return false;
    }
    if (uc.maxWatts > 0) {
        const double planned =
            state.plannedWatts.count(uc.universe) ? state.plannedWatts.at(uc.universe) : 0.0;
        if (planned + item.watts > uc.maxWatts + 1e-9) return false;
    }
    return true;
}

struct Option {
    int universe = 0;
    int address = 0;
    int blockSize = 0;
};

// Every legal (universe, block-start address) for a copy right now.
std::vector<Option> legalOptions(const State& state, const Copy& copy, const Pool& pool) {
    const PlanItem3& item = *copy.item;
    std::vector<Option> out;
    if (copy.pinned()) {
        const auto it = pool.byUniverse.find(item.pinnedUniverse);
        if (it != pool.byUniverse.end() && it->second.enabled &&
            universeAllowed(item, item.pinnedUniverse) && budgetOk(state, item, it->second) &&
            detail::slotFree(state.blockers, item.pinnedUniverse, item.pinnedAddress,
                             item.footprint, it->second.capacity, it->second.reserved))
            out.push_back({item.pinnedUniverse, item.pinnedAddress, item.footprint});
        return out;
    }
    for (int universe : pool.order) {
        const UniverseConstraint& uc = pool.byUniverse.at(universe);
        if (!uc.enabled || !universeAllowed(item, universe) || !budgetOk(state, item, uc))
            continue;
        if (item.groupTogether && !item.group.empty()) {
            const auto lock = state.groupLock.find(item.group);
            if (lock != state.groupLock.end() && lock->second != universe) continue;
        }
        for (const auto& block : freeBlocks(state.blockers, universe, uc.capacity, uc.reserved)) {
            const int start = detail::alignUp(block.start, item.alignment);
            if (start + item.footprint - 1 <= block.end)
                out.push_back({universe, start, block.size()});
        }
    }
    return out;
}

std::string unplacedReason(const State& state, const Copy& copy, const Pool& pool) {
    const PlanItem3& item = *copy.item;
    if (copy.pinned())
        return "pinned slot U" + std::to_string(item.pinnedUniverse) + "." +
               std::to_string(item.pinnedAddress) +
               " is occupied, reserved, disabled or over budget";
    bool anyAllowed = false, anyBudget = false;
    for (int universe : pool.order) {
        const UniverseConstraint& uc = pool.byUniverse.at(universe);
        if (!uc.enabled || !universeAllowed(item, universe)) continue;
        anyAllowed = true;
        if (budgetOk(state, item, uc)) anyBudget = true;
    }
    if (!anyAllowed) return "no enabled universe passes allowed/forbidden constraints";
    if (!anyBudget) return "per-universe fixture/power budget exhausted everywhere allowed";
    if (item.groupTogether && !item.group.empty() && state.groupLock.count(item.group))
        return "keep-together group '" + item.group + "' universe U" +
               std::to_string(state.groupLock.at(item.group)) + " has no room for " +
               std::to_string(item.footprint) + " slots";
    return "no free block of " + std::to_string(item.footprint) +
           " slots (alignment " + std::to_string(item.alignment) + ") in any allowed universe";
}

std::vector<UniverseStats> candidateStats(const std::vector<Placement3>& placements,
                                          const std::vector<PatchedFixture>& existing,
                                          const Pool& pool) {
    auto all = existing;
    int id = -100000;
    std::set<int> touched;
    for (const auto& p : placements) {
        all.push_back(p.toPatched(id--));
        touched.insert(p.universe);
    }
    std::vector<UniverseStats> stats;
    for (int universe : pool.order) {
        const UniverseConstraint& uc = pool.byUniverse.at(universe);
        const bool known = !uc.label.empty() || uc.capacity != kUniverseCapacity ||
                           !uc.reserved.empty() || !uc.enabled || uc.maxFixtures > 0 ||
                           uc.maxWatts > 0;
        if (!touched.count(universe) && !known) continue;
        stats.push_back(
            patch2::universeStats(all, universe, uc.capacity, uc.reserved, uc.label));
    }
    return stats;
}

ScoreBreakdown scoreWithPool(const std::vector<Placement3>& placements, int unplacedCount,
                             const std::vector<PatchedFixture>& existing, const Pool& pool,
                             const ScoreWeights& w) {
    ScoreBreakdown s;
    s.unplaced = unplacedCount;
    std::set<int> touched;
    std::map<std::string, std::set<int>> groups;
    for (const auto& p : placements) {
        touched.insert(p.universe);
        if (p.preferredMiss) s.preferredMisses++;
        if (!p.group.empty()) groups[p.group].insert(p.universe);
    }
    s.universesUsed = static_cast<int>(touched.size());
    for (const auto& [name, universes] : groups) {
        (void)name;
        if (universes.size() > 1) s.groupSplits += static_cast<int>(universes.size()) - 1;
    }
    if (!touched.empty()) {
        auto all = existing;
        int id = -100000;
        for (const auto& p : placements) all.push_back(p.toPatched(id--));
        double fragSum = 0.0, minUtil = 1.0, maxUtil = 0.0;
        for (int universe : touched) {
            const auto it = pool.byUniverse.find(universe);
            const int capacity = it == pool.byUniverse.end() ? kUniverseCapacity : it->second.capacity;
            const auto reserved =
                it == pool.byUniverse.end() ? std::vector<SlotRange>{} : it->second.reserved;
            const auto st = patch2::universeStats(all, universe, capacity, reserved, {});
            fragSum += st.fragmentation;
            minUtil = std::min(minUtil, st.utilization);
            maxUtil = std::max(maxUtil, st.utilization);
        }
        s.fragmentation = fragSum / static_cast<double>(touched.size());
        s.loadImbalance = touched.size() > 1 ? maxUtil - minUtil : 0.0;
    }
    s.total = w.unplaced * s.unplaced + w.universeUsed * s.universesUsed +
              w.fragmentation * s.fragmentation + w.loadImbalance * s.loadImbalance +
              w.preferredMiss * s.preferredMisses + w.groupSplit * s.groupSplits;
    return s;
}

CandidatePlan finishCandidate(std::string label, bool exact, bool truncated, const State& state,
                              std::vector<Unplaced3> unplaced,
                              const std::vector<PatchedFixture>& existing, const Pool& pool,
                              const ScoreWeights& weights) {
    CandidatePlan c;
    c.label = std::move(label);
    c.exact = exact;
    c.truncated = truncated;
    c.placements = state.placements;
    std::sort(c.placements.begin(), c.placements.end(),
              [](const Placement3& a, const Placement3& b) {
                  return std::tie(a.itemIndex, a.copyIndex) < std::tie(b.itemIndex, b.copyIndex);
              });
    std::sort(unplaced.begin(), unplaced.end(), [](const Unplaced3& a, const Unplaced3& b) {
        return std::tie(a.itemIndex, a.copyIndex) < std::tie(b.itemIndex, b.copyIndex);
    });
    c.unplaced = std::move(unplaced);
    c.score = scoreWithPool(c.placements, static_cast<int>(c.unplaced.size()), existing, pool,
                            weights);
    c.stats = candidateStats(c.placements, existing, pool);
    return c;
}

std::vector<Copy> orderCopies(std::vector<Copy> copies, Ordering3 ordering) {
    std::stable_sort(copies.begin(), copies.end(), [&](const Copy& a, const Copy& b) {
        if (a.pinned() != b.pinned()) return a.pinned();
        switch (ordering) {
            case Ordering3::Input: return false;
            case Ordering3::LargestFirst: return a.item->footprint > b.item->footprint;
            case Ordering3::SmallestFirst: return a.item->footprint < b.item->footprint;
            case Ordering3::PriorityFirst:
                if (a.item->priority != b.item->priority)
                    return a.item->priority > b.item->priority;
                return a.item->footprint > b.item->footprint;
            case Ordering3::GroupedLargest:
                if (a.item->group != b.item->group) return a.item->group < b.item->group;
                return a.item->footprint > b.item->footprint;
        }
        return false;
    });
    return copies;
}

CandidatePlan runHeuristic(const std::vector<Copy>& copies, Strategy3 strategy,
                           Ordering3 ordering, const std::vector<PatchedFixture>& existing,
                           const Pool& pool, const ScoreWeights& weights,
                           const std::vector<Unplaced3>& preUnplaced) {
    State state(existing);
    std::vector<Unplaced3> unplaced = preUnplaced;
    std::map<int, Placement3> lastOfItem;
    for (const auto& copy : orderCopies(copies, ordering)) {
        const PlanItem3& item = *copy.item;
        // Copies after a pinned first copy pack directly behind it when free.
        bool placed = false;
        if (copy.copyIndex > 0 && item.pinnedUniverse > 0 && lastOfItem.count(copy.itemIndex)) {
            const Placement3& prev = lastOfItem[copy.itemIndex];
            const int address = detail::alignUp(prev.address + prev.footprint +
                                                    std::max(0, item.gapAfter),
                                                item.alignment);
            const auto it = pool.byUniverse.find(prev.universe);
            if (it != pool.byUniverse.end() && universeAllowed(item, prev.universe) &&
                budgetOk(state, item, it->second) &&
                detail::slotFree(state.blockers, prev.universe, address, item.footprint,
                                 it->second.capacity, it->second.reserved)) {
                state.place(copy, prev.universe, address, it->second);
                placed = true;
            }
        }
        if (!placed) {
            const auto options = legalOptions(state, copy, pool);
            if (options.empty()) {
                unplaced.push_back({copy.itemIndex, copy.copyIndex, copy.name,
                                    unplacedReason(state, copy, pool)});
                continue;
            }
            std::map<int, int> usedByUniverse;
            if (strategy == Strategy3::BalancedLoad)
                for (const auto& f : state.blockers)
                    if (f.footprint > 0) usedByUniverse[f.universe] += f.footprint;
            auto key = [&](const Option& o) {
                const int prefMiss =
                    (item.preferredUniverse > 0 && item.preferredUniverse != o.universe) ? 1 : 0;
                const int groupMiss =
                    (!item.group.empty() && state.groupUniverses.count(item.group) &&
                     !state.groupUniverses.at(item.group).count(o.universe))
                        ? 1
                        : 0;
                double primary = 0.0;
                switch (strategy) {
                    case Strategy3::FirstFit: primary = o.universe * 10000.0 + o.address; break;
                    case Strategy3::BestFit:
                        primary = (o.blockSize - item.footprint) * 100000.0 + o.universe * 1000.0 +
                                  o.address;
                        break;
                    case Strategy3::WorstFit:
                        primary = -(o.blockSize - item.footprint) * 100000.0 +
                                  o.universe * 1000.0 + o.address;
                        break;
                    case Strategy3::BalancedLoad: {
                        const UniverseConstraint& uc = pool.byUniverse.at(o.universe);
                        const int used = usedByUniverse.count(o.universe)
                                             ? usedByUniverse.at(o.universe)
                                             : 0;
                        primary = (used + item.footprint) / static_cast<double>(uc.capacity) *
                                      100000.0 +
                                  o.universe * 1000.0 + o.address;
                        break;
                    }
                }
                return std::tuple(prefMiss, groupMiss, primary);
            };
            const Option best =
                *std::min_element(options.begin(), options.end(),
                                  [&](const Option& a, const Option& b) { return key(a) < key(b); });
            state.place(copy, best.universe, best.address, pool.byUniverse.at(best.universe));
        }
        lastOfItem[copy.itemIndex] = state.placements.back();
    }
    return finishCandidate(strategy3Name(strategy) + "/" + ordering3Name(ordering), false, false,
                           state, std::move(unplaced), existing, pool, weights);
}

struct ExactSearch {
    const std::vector<Copy>& copies; // largest-first
    const std::vector<PatchedFixture>& existing;
    const Pool& pool;
    const ScoreWeights& weights;
    const std::vector<Unplaced3>& preUnplaced;
    int budget;
    int nodes = 0;
    bool truncated = false;
    double bestTotal = 1e100;
    CandidatePlan best;

    void dfs(std::size_t index, State& state, std::vector<Unplaced3>& unplaced) {
        if (truncated) return;
        if (++nodes > budget) {
            truncated = true;
            return;
        }
        // Lower bound: terms that can only grow as more copies are placed.
        std::set<int> touched;
        int prefMiss = 0;
        std::map<std::string, std::set<int>> groups;
        for (const auto& p : state.placements) {
            touched.insert(p.universe);
            if (p.preferredMiss) prefMiss++;
            if (!p.group.empty()) groups[p.group].insert(p.universe);
        }
        int splits = 0;
        for (const auto& [name, universes] : groups) {
            (void)name;
            if (universes.size() > 1) splits += static_cast<int>(universes.size()) - 1;
        }
        const double bound = weights.unplaced * static_cast<double>(unplaced.size()) +
                             weights.universeUsed * static_cast<double>(touched.size()) +
                             weights.preferredMiss * prefMiss + weights.groupSplit * splits;
        if (bound >= bestTotal) return;
        if (index == copies.size()) {
            CandidatePlan c = finishCandidate("exact", true, false, state, unplaced, existing,
                                              pool, weights);
            if (c.score.total < bestTotal) {
                bestTotal = c.score.total;
                best = std::move(c);
            }
            return;
        }
        const Copy& copy = copies[index];
        auto options = legalOptions(state, copy, pool);
        std::sort(options.begin(), options.end(), [&](const Option& a, const Option& b) {
            const int pa = (copy.item->preferredUniverse > 0 &&
                            copy.item->preferredUniverse != a.universe)
                               ? 1
                               : 0;
            const int pb = (copy.item->preferredUniverse > 0 &&
                            copy.item->preferredUniverse != b.universe)
                               ? 1
                               : 0;
            return std::tie(pa, a.universe, a.address) < std::tie(pb, b.universe, b.address);
        });
        options.erase(std::unique(options.begin(), options.end(),
                                  [](const Option& a, const Option& b) {
                                      return a.universe == b.universe && a.address == b.address;
                                  }),
                      options.end());
        for (const auto& option : options) {
            State next = state;
            next.place(copy, option.universe, option.address, pool.byUniverse.at(option.universe));
            dfs(index + 1, next, unplaced);
            if (truncated) return;
        }
        unplaced.push_back({copy.itemIndex, copy.copyIndex, copy.name,
                            unplacedReason(state, copy, pool)});
        dfs(index + 1, state, unplaced);
        unplaced.pop_back();
    }
};

std::string signature(const CandidatePlan& c) {
    std::vector<std::tuple<int, int, int, int>> parts;
    for (const auto& p : c.placements)
        parts.emplace_back(p.itemIndex, p.copyIndex, p.universe, p.address);
    std::sort(parts.begin(), parts.end());
    std::ostringstream out;
    for (const auto& [i, copy, u, a] : parts) out << i << ':' << copy << '@' << u << '.' << a << ';';
    out << 'u' << c.unplaced.size();
    return out.str();
}

} // namespace

std::string strategy3Name(Strategy3 strategy) {
    switch (strategy) {
        case Strategy3::FirstFit: return "first-fit";
        case Strategy3::BestFit: return "best-fit";
        case Strategy3::WorstFit: return "worst-fit";
        case Strategy3::BalancedLoad: return "balanced-load";
    }
    return "unknown";
}
std::string ordering3Name(Ordering3 ordering) {
    switch (ordering) {
        case Ordering3::Input: return "input";
        case Ordering3::LargestFirst: return "largest-first";
        case Ordering3::SmallestFirst: return "smallest-first";
        case Ordering3::PriorityFirst: return "priority-first";
        case Ordering3::GroupedLargest: return "grouped-largest";
    }
    return "unknown";
}

std::string ScoreBreakdown::explain() const {
    std::ostringstream out;
    out << "score " << total << " (unplaced " << unplaced << ", universes " << universesUsed
        << ", fragmentation " << fragmentation << ", load imbalance " << loadImbalance
        << ", preferred misses " << preferredMisses << ", group splits " << groupSplits << ")";
    return out.str();
}

std::string CandidatePlan::explain() const {
    std::ostringstream out;
    out << label << (exact ? (truncated ? " [exact, truncated]" : " [exact]") : "") << ": "
        << placements.size() << " placed, " << unplaced.size() << " unplaced, "
        << score.explain();
    for (const auto& u : unplaced) out << "\n  unplaced " << u.name << ": " << u.reason;
    return out.str();
}

std::string PlannerResult3::explain() const {
    std::ostringstream out;
    out << "planner: " << candidatesTried << " candidates, best " << best.explain() << ", "
        << alternatives.size() << " Pareto alternative(s)";
    for (const auto& issue : issues) out << "\n  [" << issue.code << "] " << issue.message;
    return out.str();
}

PlannerResult3 planConstrained(const std::vector<PlanItem3>& items,
                               const std::vector<PatchedFixture>& existing,
                               const std::vector<UniverseConstraint>& universes,
                               const PlannerOptions3& options) {
    PlannerResult3 result;
    const Pool pool = buildPool(items, universes, options, result.issues);
    bool anyWattsBudget = false;
    for (const auto& [u, uc] : pool.byUniverse) {
        (void)u;
        if (uc.maxWatts > 0) anyWattsBudget = true;
        if (uc.capacity < 1 || uc.capacity > kUniverseCapacity)
            result.issues.push_back(detail::makeIssue(
                Severity::Warning, "invalid-capacity",
                "universe " + std::to_string(uc.universe) + " capacity " +
                    std::to_string(uc.capacity) + " outside 1..512"));
    }
    if (anyWattsBudget)
        result.issues.push_back(detail::makeIssue(
            Severity::Info, "watts-planned-only",
            "power budgets count planned fixtures only; existing fixture wattage is unknown"));

    std::vector<Copy> copies;
    std::vector<Unplaced3> preUnplaced;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const PlanItem3& item = items[i];
        std::string invalid;
        if (item.footprint < 1) invalid = "footprint must be >= 1";
        else if (item.count < 1) invalid = "count must be >= 1";
        else if (item.alignment < 1) invalid = "alignment must be >= 1";
        else if (item.watts < 0) invalid = "watts must be >= 0";
        else if ((item.pinnedUniverse > 0) != (item.pinnedAddress > 0))
            invalid = "pinnedUniverse and pinnedAddress must be set together";
        else if (item.pinnedUniverse > 0 && !universeAllowed(item, item.pinnedUniverse))
            invalid = "pinned universe is forbidden/not allowed";
        if (!invalid.empty()) {
            result.issues.push_back(detail::makeIssue(
                Severity::Error, "invalid-item", "item '" + item.name + "': " + invalid));
            for (int c = 0; c < std::max(0, item.count); ++c)
                preUnplaced.push_back({i, c, item.name, invalid});
            continue;
        }
        for (int c = 0; c < item.count; ++c) {
            Copy copy;
            copy.itemIndex = i;
            copy.copyIndex = c;
            copy.item = &item;
            copy.name = item.count > 1 ? item.name + " " + std::to_string(c + 1) : item.name;
            copies.push_back(copy);
        }
    }

    const std::vector<Strategy3> strategies =
        options.strategies.empty()
            ? std::vector<Strategy3>{Strategy3::FirstFit, Strategy3::BestFit, Strategy3::WorstFit,
                                     Strategy3::BalancedLoad}
            : options.strategies;
    const std::vector<Ordering3> orderings =
        options.orderings.empty()
            ? std::vector<Ordering3>{Ordering3::Input, Ordering3::LargestFirst,
                                     Ordering3::SmallestFirst, Ordering3::PriorityFirst,
                                     Ordering3::GroupedLargest}
            : options.orderings;

    std::vector<CandidatePlan> candidates;
    for (Strategy3 strategy : strategies)
        for (Ordering3 ordering : orderings)
            candidates.push_back(runHeuristic(copies, strategy, ordering, existing, pool,
                                              options.weights, preUnplaced));

    if (options.exactSearch) {
        if (static_cast<int>(copies.size()) > options.exactCopyLimit) {
            result.issues.push_back(detail::makeIssue(
                Severity::Warning, "exact-skipped",
                "exact search skipped: " + std::to_string(copies.size()) + " copies > limit " +
                    std::to_string(options.exactCopyLimit)));
        } else {
            const auto ordered = orderCopies(copies, Ordering3::LargestFirst);
            ExactSearch search{ordered, existing, pool, options.weights, preUnplaced,
                               options.nodeBudget, 0, false, 1e100, {}};
            State state(existing);
            std::vector<Unplaced3> unplaced = preUnplaced;
            search.dfs(0, state, unplaced);
            if (search.bestTotal < 1e99) {
                search.best.truncated = search.truncated;
                candidates.push_back(std::move(search.best));
            }
            if (search.truncated)
                result.issues.push_back(detail::makeIssue(
                    Severity::Warning, "exact-truncated",
                    "exact search hit node budget " + std::to_string(options.nodeBudget) +
                        "; result is best-so-far, not proven optimal"));
        }
    }
    result.candidatesTried = static_cast<int>(candidates.size());
    if (candidates.empty()) return result;

    const auto bestIt = std::min_element(
        candidates.begin(), candidates.end(), [](const CandidatePlan& a, const CandidatePlan& b) {
            return std::tie(a.score.total, a.score.unplaced, a.label) <
                   std::tie(b.score.total, b.score.unplaced, b.label);
        });
    result.best = *bestIt;
    result.ok = (result.best.complete() && !result.best.placements.empty()) || copies.empty();
    if (!preUnplaced.empty()) result.ok = false;
    if (copies.empty() && preUnplaced.empty()) result.ok = true;

    result.alternatives = paretoFront(candidates);
    std::sort(result.alternatives.begin(), result.alternatives.end(),
              [](const CandidatePlan& a, const CandidatePlan& b) {
                  return std::tie(a.score.total, a.label) < std::tie(b.score.total, b.label);
              });
    // Guarantee best is element 0 even if signature dedupe kept a twin.
    const std::string bestSig = signature(result.best);
    result.alternatives.erase(
        std::remove_if(result.alternatives.begin(), result.alternatives.end(),
                       [&](const CandidatePlan& c) { return signature(c) == bestSig; }),
        result.alternatives.end());
    result.alternatives.insert(result.alternatives.begin(), result.best);
    return result;
}

ScoreBreakdown scorePlacements(const std::vector<Placement3>& placements, int unplacedCount,
                               const std::vector<PatchedFixture>& existing,
                               const std::vector<UniverseConstraint>& universes,
                               const ScoreWeights& weights) {
    std::vector<Issue> issues;
    PlannerOptions3 options;
    const Pool pool = buildPool({}, universes, options, issues);
    // Placements may touch universes outside the pool; add them for stats.
    Pool extended = pool;
    for (const auto& p : placements)
        if (!extended.byUniverse.count(p.universe)) {
            UniverseConstraint c;
            c.universe = p.universe;
            extended.byUniverse[p.universe] = c;
            extended.order.push_back(p.universe);
        }
    return scoreWithPool(placements, unplacedCount, existing, extended, weights);
}

std::vector<CandidatePlan> paretoFront(const std::vector<CandidatePlan>& candidates) {
    std::vector<CandidatePlan> unique;
    std::set<std::string> seen;
    for (const auto& c : candidates)
        if (seen.insert(signature(c)).second) unique.push_back(c);
    auto dominates = [](const ScoreBreakdown& a, const ScoreBreakdown& b) {
        const bool le = a.unplaced <= b.unplaced && a.universesUsed <= b.universesUsed &&
                        a.fragmentation <= b.fragmentation + 1e-12 &&
                        a.loadImbalance <= b.loadImbalance + 1e-12 &&
                        a.preferredMisses <= b.preferredMisses && a.groupSplits <= b.groupSplits;
        const bool lt = a.unplaced < b.unplaced || a.universesUsed < b.universesUsed ||
                        a.fragmentation < b.fragmentation - 1e-12 ||
                        a.loadImbalance < b.loadImbalance - 1e-12 ||
                        a.preferredMisses < b.preferredMisses || a.groupSplits < b.groupSplits;
        return le && lt;
    };
    std::vector<CandidatePlan> front;
    for (const auto& c : unique) {
        bool dominated = false;
        for (const auto& other : unique)
            if (&other != &c && dominates(other.score, c.score)) dominated = true;
        if (!dominated) front.push_back(c);
    }
    return front;
}

OpResult applyConstrainedPlan(core::PatchManager& manager, const CandidatePlan& plan,
                              int firstId, bool allowPartial) {
    if (!plan.unplaced.empty() && !allowPartial)
        return OpResult::fail("plan has " + std::to_string(plan.unplaced.size()) +
                              " unplaced copies; pass allowPartial to patch the rest");
    if (plan.placements.empty()) return OpResult::success(0);
    std::set<int> taken;
    for (const auto& f : manager.fixtures()) taken.insert(f.id);
    int nextId = firstId;
    if (nextId <= 0) nextId = taken.empty() ? 1 : *taken.rbegin() + 1;
    std::vector<PatchedFixture> toPatch;
    for (const auto& p : plan.placements) {
        while (taken.count(nextId)) ++nextId;
        toPatch.push_back(p.toPatched(nextId));
        taken.insert(nextId++);
    }
    if (const std::string error = detail::validateForManager(manager, toPatch); !error.empty())
        return OpResult::fail(error);
    std::vector<core::FixtureInstance> instances;
    for (const auto& f : toPatch) instances.push_back(f.toInstance());
    const auto patched = manager.patchBatch(instances);
    if (!patched.ok) return OpResult::fail(patched.error);
    return OpResult::success(1);
}

} // namespace lumen::patch3

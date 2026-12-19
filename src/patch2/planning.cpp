#include "lumen/patch2/planning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace lumen::patch2 {
namespace {

// Mutable per-universe occupancy while planning. Gap slots are marked with a
// sentinel so later placements respect them without owning them.
struct UniverseState {
    UniverseSpec spec;
    std::array<bool, kUniverseCapacity> occupied{};
    int fixtureCount = 0;

    explicit UniverseState(UniverseSpec s) : spec(std::move(s)) {
        occupied.fill(false);
        spec.capacity = std::clamp(spec.capacity, 1, kUniverseCapacity);
        for (const auto& r : spec.reserved)
            if (r.universe == spec.universe) mark(r.start, r.end);
    }
    void mark(int start, int end) {
        for (int slot = std::max(start, 1); slot <= std::min(end, spec.capacity); ++slot)
            occupied[static_cast<std::size_t>(slot - 1)] = true;
    }
    [[nodiscard]] int usedSlots() const {
        int n = 0;
        for (int i = 0; i < spec.capacity; ++i)
            if (occupied[static_cast<std::size_t>(i)]) ++n;
        return n;
    }
    // All aligned candidate addresses that fit footprint (+gap kept free,
    // truncated at the universe end), with their containing free block size.
    [[nodiscard]] std::vector<std::pair<int, int>> candidates(int footprint, int alignment,
                                                               int gap) const {
        std::vector<std::pair<int, int>> out;
        const int align = std::max(alignment, 1);
        int slot = 1;
        while (slot <= spec.capacity) {
            if (occupied[static_cast<std::size_t>(slot - 1)]) { ++slot; continue; }
            const int blockStart = slot;
            while (slot <= spec.capacity && !occupied[static_cast<std::size_t>(slot - 1)]) ++slot;
            const int blockEnd = slot - 1;
            for (int addr = blockStart; addr + footprint - 1 <= blockEnd; ++addr) {
                if ((addr - 1) % align != 0) continue;
                // Gap must stay free too, unless it runs past the universe end.
                if (addr + footprint + gap - 1 > blockEnd &&
                    addr + footprint + gap - 1 <= spec.capacity)
                    continue;
                out.emplace_back(addr, blockEnd - blockStart + 1);
                break; // lowest aligned address per block is enough
            }
        }
        return out;
    }
};

int alignUp(int address, int alignment) {
    const int align = std::max(alignment, 1);
    const int rem = (address - 1) % align;
    return rem == 0 ? address : address + (align - rem);
}

} // namespace

std::string strategyName(PlanStrategy strategy) {
    switch (strategy) {
        case PlanStrategy::FirstFit: return "first-fit";
        case PlanStrategy::BestFit: return "best-fit";
        case PlanStrategy::BalancedLoad: return "balanced-load";
    }
    return "first-fit";
}

PlanResult planUniverses(const std::vector<PlanItem>& items,
                         const std::vector<PatchedFixture>& existing,
                         const std::vector<UniverseSpec>& universes,
                         const PlanOptions& options) {
    PlanResult result;
    const int maxUniverses = std::max(options.maxUniverses, 1);
    const int firstUniverse = std::max(options.firstUniverse, 1);

    // Build the universe pool: explicit specs first (enabled only), then
    // universes already present in the existing patch.
    std::map<int, UniverseState> pool;
    auto ensureUniverse = [&](int universe, const UniverseSpec* spec) -> UniverseState* {
        auto it = pool.find(universe);
        if (it != pool.end()) return &it->second;
        if (static_cast<int>(pool.size()) >= maxUniverses) return nullptr;
        UniverseSpec s = spec ? *spec : UniverseSpec{};
        s.universe = universe;
        auto inserted = pool.emplace(universe, UniverseState(std::move(s)));
        return &inserted.first->second;
    };
    for (const auto& spec : universes) {
        if (!spec.enabled) continue;
        if (spec.universe < 1 || spec.universe > kMaxUniverse) {
            result.issues.push_back(Issue{Severity::Warning, "invalid-universe-spec",
                                          "ignoring universe spec " +
                                              std::to_string(spec.universe),
                                          {}, std::nullopt});
            continue;
        }
        ensureUniverse(spec.universe, &spec);
    }
    for (const auto& f : existing) {
        if (f.universe < 1 || f.universe > kMaxUniverse) continue;
        if (UniverseState* state = ensureUniverse(f.universe, nullptr)) {
            if (f.footprint > 0) {
                state->mark(f.address, f.endAddress());
                ++state->fixtureCount;
            } else {
                result.issues.push_back(Issue{Severity::Warning, "unknown-footprint",
                                              "fixture " + std::to_string(f.id) +
                                                  " has unknown footprint; its slots are "
                                                  "treated as free",
                                              {f.id}, std::nullopt});
            }
        }
    }
    auto openNextUniverse = [&]() -> UniverseState* {
        if (!options.allowNewUniverses) return nullptr;
        for (int u = firstUniverse; u <= kMaxUniverse; ++u)
            if (!pool.count(u)) return ensureUniverse(u, nullptr);
        return nullptr;
    };

    std::map<std::string, int> groupUniverse; // group -> universe first used
    std::vector<PatchedFixture> planned = existing; // for final stats

    for (std::size_t itemIndex = 0; itemIndex < items.size(); ++itemIndex) {
        const PlanItem& item = items[itemIndex];
        const std::string baseName = item.name.empty() ? "Fixture" : item.name;
        if (item.footprint < 1 || item.count < 1) {
            result.issues.push_back(Issue{Severity::Error, "invalid-plan-item",
                                          "plan item '" + baseName +
                                              "' has invalid footprint/count",
                                          {}, std::nullopt});
            for (int copy = 0; copy < std::max(item.count, 0); ++copy)
                result.unplaced.push_back(UnplacedItem{static_cast<int>(itemIndex), copy,
                                                       baseName, "invalid footprint/count"});
            continue;
        }
        for (int copy = 0; copy < item.count; ++copy) {
            const std::string name = item.count > 1
                                         ? baseName + " " + std::to_string(copy + 1)
                                         : baseName;
            auto unplace = [&](std::string reason) {
                result.unplaced.push_back(
                    UnplacedItem{static_cast<int>(itemIndex), copy, name, std::move(reason)});
            };
            if (item.footprint > kUniverseCapacity) {
                unplace("footprint " + std::to_string(item.footprint) +
                        " exceeds a whole universe");
                continue;
            }

            // Candidate universe order. Preference and group affinity come
            // first; strategy decides among the rest.
            int preferred = item.preferredUniverse;
            if (preferred == 0 && !item.group.empty()) {
                auto it = groupUniverse.find(item.group);
                if (it != groupUniverse.end()) preferred = it->second;
            }
            if (preferred >= 1 && !pool.count(preferred) && options.allowNewUniverses)
                ensureUniverse(preferred, nullptr);

            struct Choice { int universe; int address; int blockSize; int used; };
            std::vector<Choice> choices;
            auto collect = [&](UniverseState& state) {
                for (const auto& [addr, block] :
                     state.candidates(item.footprint, item.alignment, item.gapAfter))
                    choices.push_back(Choice{state.spec.universe, addr, block, state.usedSlots()});
            };
            if (preferred >= 1 && pool.count(preferred)) collect(pool.at(preferred));
            const bool preferredFits = !choices.empty();
            if (!preferredFits || !options.strictPreferred) {
                if (!(options.strictPreferred && preferred >= 1)) {
                    for (auto& [universe, state] : pool)
                        if (universe != preferred) collect(state);
                }
            }
            if (choices.empty() && options.allowNewUniverses &&
                !(options.strictPreferred && preferred >= 1)) {
                // Open fresh universes one at a time until one fits (a fresh
                // universe always fits footprint <= capacity, so at most one
                // extra beyond specs with small capacities).
                for (int guard = 0; guard < maxUniverses && choices.empty(); ++guard) {
                    UniverseState* fresh = openNextUniverse();
                    if (!fresh) break;
                    collect(*fresh);
                }
            }
            if (choices.empty()) {
                unplace(preferred >= 1 && options.strictPreferred
                            ? "no room in preferred universe " + std::to_string(preferred)
                            : "no universe has " + std::to_string(item.footprint) +
                                  " contiguous free slots");
                continue;
            }

            // Group strictness: if the group already lives somewhere and this
            // copy cannot join it, it stays unplaced instead of spilling.
            if (options.strictGroups && !item.group.empty() && groupUniverse.count(item.group)) {
                const int home = groupUniverse[item.group];
                const bool canJoin = std::any_of(choices.begin(), choices.end(),
                                                 [&](const Choice& c) { return c.universe == home; });
                if (!canJoin) {
                    unplace("group '" + item.group + "' does not fit in universe " +
                            std::to_string(home));
                    continue;
                }
                choices.erase(std::remove_if(choices.begin(), choices.end(),
                                             [&](const Choice& c) { return c.universe != home; }),
                              choices.end());
            }

            Choice best = choices.front();
            for (const auto& choice : choices) {
                bool better = false;
                if (preferred >= 1 && choice.universe == preferred && best.universe != preferred)
                    better = true; // preference beats strategy
                else if (best.universe == preferred && choice.universe != preferred)
                    better = false;
                else {
                    switch (options.strategy) {
                        case PlanStrategy::FirstFit:
                            better = choice.universe < best.universe ||
                                     (choice.universe == best.universe &&
                                      choice.address < best.address);
                            break;
                        case PlanStrategy::BestFit: {
                            const int leftover = choice.blockSize - item.footprint;
                            const int bestLeftover = best.blockSize - item.footprint;
                            better = leftover < bestLeftover ||
                                     (leftover == bestLeftover &&
                                      (choice.universe < best.universe ||
                                       (choice.universe == best.universe &&
                                        choice.address < best.address)));
                            break;
                        }
                        case PlanStrategy::BalancedLoad:
                            better = choice.used < best.used ||
                                     (choice.used == best.used &&
                                      (choice.universe < best.universe ||
                                       (choice.universe == best.universe &&
                                        choice.address < best.address)));
                            break;
                    }
                }
                if (better) best = choice;
            }

            UniverseState& state = pool.at(best.universe);
            state.mark(best.address, best.address + item.footprint - 1 + item.gapAfter);
            ++state.fixtureCount;
            if (!item.group.empty() && !groupUniverse.count(item.group))
                groupUniverse[item.group] = best.universe;
            else if (!item.group.empty() && groupUniverse[item.group] != best.universe)
                result.issues.push_back(Issue{Severity::Warning, "group-spill",
                                              "group '" + item.group + "' spilled from universe " +
                                                  std::to_string(groupUniverse[item.group]) +
                                                  " to universe " + std::to_string(best.universe),
                                              {}, std::nullopt});

            Placement placement;
            placement.itemIndex = static_cast<int>(itemIndex);
            placement.copyIndex = copy;
            placement.name = name;
            placement.profileId = item.profileId;
            placement.modeName = item.modeName;
            placement.universe = best.universe;
            placement.address = best.address;
            placement.footprint = item.footprint;
            result.placements.push_back(placement);
            planned.push_back(PatchedFixture{0, name, item.profileId, item.modeName,
                                             best.universe, best.address, item.footprint});
        }
    }

    for (const auto& [universe, state] : pool) {
        result.stats.push_back(universeStats(planned, universe, state.spec.capacity,
                                             state.spec.reserved, state.spec.label));
    }
    result.ok = result.unplaced.empty();
    return result;
}

UniverseEstimate estimateUniverses(const std::vector<PlanItem>& items, int capacity) {
    UniverseEstimate estimate;
    const int cap = std::clamp(capacity, 1, kUniverseCapacity);
    std::vector<int> sizes;
    for (const auto& item : items) {
        if (item.footprint < 1 || item.count < 1) continue;
        estimate.totalSlots += item.footprint * item.count;
        for (int i = 0; i < item.count; ++i) sizes.push_back(item.footprint);
    }
    estimate.lowerBound = estimate.totalSlots == 0
                              ? 0
                              : (estimate.totalSlots + cap - 1) / cap;
    std::sort(sizes.begin(), sizes.end(), std::greater<>());
    std::vector<int> bins; // remaining slots per universe
    for (int size : sizes) {
        bool placed = false;
        for (int& remaining : bins) {
            if (remaining >= size) { remaining -= size; placed = true; break; }
        }
        if (!placed) bins.push_back(cap - size);
    }
    estimate.firstFitDecreasing = static_cast<int>(bins.size());
    return estimate;
}

OpResult applyPlan(core::PatchManager& manager, const PlanResult& plan, int firstId) {
    if (plan.placements.empty()) return OpResult::success(0);
    std::set<int> taken;
    int maxId = 0;
    for (const auto& f : manager.fixtures()) {
        taken.insert(f.id);
        maxId = std::max(maxId, f.id);
    }
    int nextId = firstId > 0 ? firstId : maxId + 1;
    std::vector<core::FixtureInstance> batch;
    for (const auto& placement : plan.placements) {
        while (taken.count(nextId)) ++nextId;
        core::FixtureInstance instance{nextId, placement.name, placement.profileId,
                                       placement.modeName, placement.universe,
                                       placement.address};
        const int footprint = manager.footprintOf(instance);
        if (footprint < 0)
            return OpResult::fail("unknown profile/mode for '" + placement.name + "': " +
                                  placement.profileId + "/" + placement.modeName);
        if (footprint != placement.footprint)
            return OpResult::fail("footprint changed for '" + placement.name + "': planned " +
                                  std::to_string(placement.footprint) + ", profile now " +
                                  std::to_string(footprint));
        taken.insert(nextId);
        ++nextId;
        batch.push_back(std::move(instance));
    }
    auto patched = manager.patchBatch(batch); // atomic, one undo step
    if (!patched.ok) return OpResult::fail(patched.error);
    return OpResult::success(1);
}

DefragPlan defragUniverse(const std::vector<PatchedFixture>& fixtures, int universe,
                          int alignment, int gap, int capacity) {
    DefragPlan plan;
    const int cap = std::clamp(capacity, 1, kUniverseCapacity);
    plan.fragmentationBefore = universeStats(fixtures, universe, cap).fragmentation;

    std::vector<PatchedFixture> here;
    for (const auto& f : fixtures) {
        if (f.universe != universe) continue;
        if (f.footprint <= 0) {
            plan.issues.push_back(Issue{Severity::Error, "unknown-footprint",
                                        "fixture " + std::to_string(f.id) +
                                            " has unknown footprint; cannot defrag",
                                        {f.id}, std::nullopt});
            continue;
        }
        here.push_back(f);
    }
    std::sort(here.begin(), here.end(), [](const PatchedFixture& a, const PatchedFixture& b) {
        return a.address != b.address ? a.address < b.address : a.id < b.id;
    });

    int cursor = alignUp(1, alignment);
    std::vector<PatchedFixture> after = fixtures;
    for (const auto& f : here) {
        if (cursor + f.footprint - 1 > cap) {
            plan.issues.push_back(Issue{Severity::Error, "defrag-overflow",
                                        "fixtures do not fit packed in universe " +
                                            std::to_string(universe),
                                        {f.id}, std::nullopt});
            plan.fragmentationAfter = plan.fragmentationBefore;
            return plan;
        }
        if (cursor != f.address) {
            plan.moves.push_back(Move{f.id, universe, f.address, universe, cursor});
            for (auto& entry : after)
                if (entry.id == f.id && entry.universe == universe) entry.address = cursor;
        }
        cursor = alignUp(cursor + f.footprint + std::max(gap, 0), alignment);
    }
    plan.fragmentationAfter = universeStats(after, universe, cap).fragmentation;
    plan.ok = plan.issues.empty();
    return plan;
}

std::string PlanResult::explain() const {
    std::ostringstream out;
    out << "Plan: " << placements.size() << " placed, " << unplaced.size() << " unplaced";
    if (!stats.empty()) out << " across " << stats.size() << " universe(s)";
    out << ".\n";
    for (const auto& p : placements)
        out << "  " << p.name << " -> " << p.range().toString() << " (" << p.footprint
            << " slots)\n";
    for (const auto& u : unplaced)
        out << "  UNPLACED " << u.name << ": " << u.reason << '\n';
    for (const auto& s : stats) {
        out << "  U" << s.universe;
        if (!s.label.empty()) out << " (" << s.label << ')';
        out << ": " << s.usedSlots << '/' << s.capacity << " slots, " << s.fixtureCount
            << " fixtures, largest free block " << s.largestFreeBlock << ", fragmentation "
            << static_cast<int>(std::round(s.fragmentation * 100.0)) << "%\n";
    }
    out << issuesToText(issues);
    return out.str();
}

std::string DefragPlan::explain() const {
    std::ostringstream out;
    out << "Defrag: " << moves.size() << " move(s), fragmentation "
        << static_cast<int>(std::round(fragmentationBefore * 100.0)) << "% -> "
        << static_cast<int>(std::round(fragmentationAfter * 100.0)) << "%.\n";
    for (const auto& move : moves)
        out << "  fixture " << move.fixtureId << ": U" << move.fromUniverse << '.'
            << move.fromAddress << " -> U" << move.toUniverse << '.' << move.toAddress << '\n';
    out << issuesToText(issues);
    return out.str();
}

} // namespace lumen::patch2

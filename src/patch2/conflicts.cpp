#include "lumen/patch2/conflicts.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace lumen::patch2 {

std::string conflictKindName(ConflictKind kind) {
    switch (kind) {
        case ConflictKind::Overlap: return "overlap";
        case ConflictKind::DuplicateId: return "duplicate-id";
        case ConflictKind::DuplicateName: return "duplicate-name";
        case ConflictKind::InvalidUniverse: return "invalid-universe";
        case ConflictKind::OutOfBounds: return "out-of-bounds";
        case ConflictKind::UnknownFootprint: return "unknown-footprint";
    }
    return "overlap";
}

Issue Conflict::toIssue() const {
    return Issue{severity, conflictKindName(kind), message, fixtureIds, range};
}

std::vector<Conflict> ConflictReport::ofKind(ConflictKind kind) const {
    std::vector<Conflict> out;
    for (const auto& conflict : conflicts)
        if (conflict.kind == kind) out.push_back(conflict);
    return out;
}

ConflictReport detectConflicts(const std::vector<PatchedFixture>& fixtures, int capacity) {
    ConflictReport report;
    const int cap = std::clamp(capacity, 1, kUniverseCapacity);
    auto add = [&](Conflict conflict) {
        if (conflict.severity == Severity::Error) ++report.errorCount;
        else if (conflict.severity == Severity::Warning) ++report.warningCount;
        report.conflicts.push_back(std::move(conflict));
    };

    // Duplicate ids / names.
    std::map<int, std::vector<const PatchedFixture*>> byId;
    std::map<std::string, std::vector<int>> byName;
    for (const auto& f : fixtures) {
        byId[f.id].push_back(&f);
        if (!f.name.empty()) byName[f.name].push_back(f.id);
    }
    for (const auto& [id, group] : byId) {
        if (group.size() < 2) continue;
        add(Conflict{ConflictKind::DuplicateId, Severity::Error, {id}, std::nullopt,
                     "fixture id " + std::to_string(id) + " is used " +
                         std::to_string(group.size()) + " times"});
    }
    for (const auto& [name, ids] : byName) {
        if (ids.size() < 2) continue;
        std::vector<int> sorted = ids;
        std::sort(sorted.begin(), sorted.end());
        add(Conflict{ConflictKind::DuplicateName, Severity::Warning, sorted, std::nullopt,
                     "name '" + name + "' is used by " + std::to_string(ids.size()) +
                         " fixtures"});
    }

    // Per-fixture validity.
    for (const auto& f : fixtures) {
        if (f.universe < 1 || f.universe > kMaxUniverse)
            add(Conflict{ConflictKind::InvalidUniverse, Severity::Error, {f.id}, std::nullopt,
                         "fixture " + std::to_string(f.id) + " is in invalid universe " +
                             std::to_string(f.universe)});
        if (f.footprint <= 0) {
            add(Conflict{ConflictKind::UnknownFootprint, Severity::Error, {f.id}, std::nullopt,
                         "fixture " + std::to_string(f.id) + " (" + f.profileId + "/" +
                             f.modeName + ") has unknown footprint"});
            continue; // bounds/overlap are meaningless without a footprint
        }
        if (f.address < 1 || f.endAddress() > cap)
            add(Conflict{ConflictKind::OutOfBounds, Severity::Error, {f.id}, f.range(),
                         "fixture " + std::to_string(f.id) + " at " + f.range().toString() +
                             " runs outside the " + std::to_string(cap) + "-slot universe"});
    }

    // Overlaps: sweep per universe so each pair is reported once, with the
    // exact shared slot range.
    std::vector<const PatchedFixture*> sorted;
    for (const auto& f : fixtures)
        if (f.footprint > 0 && f.universe >= 1) sorted.push_back(&f);
    std::sort(sorted.begin(), sorted.end(),
              [](const PatchedFixture* a, const PatchedFixture* b) {
                  if (a->universe != b->universe) return a->universe < b->universe;
                  if (a->address != b->address) return a->address < b->address;
                  return a->id < b->id;
              });
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        for (std::size_t j = i + 1; j < sorted.size(); ++j) {
            const PatchedFixture& a = *sorted[i];
            const PatchedFixture& b = *sorted[j];
            if (b.universe != a.universe || b.address > a.endAddress()) break;
            auto shared = a.range().intersection(b.range());
            if (!shared) continue;
            std::vector<int> ids{a.id, b.id};
            std::sort(ids.begin(), ids.end());
            std::string message = "fixtures " + std::to_string(ids[0]) + " and " +
                                  std::to_string(ids[1]) + " overlap on " +
                                  shared->toString() + " (" + std::to_string(shared->size()) +
                                  " slot" + (shared->size() == 1 ? "" : "s") + ")";
            if (a.address == b.address) message += "; same start address";
            add(Conflict{ConflictKind::Overlap, Severity::Error, ids, shared, message});
        }
    }

    // Errors first, then warnings; stable within each severity so reports
    // are deterministic and diff-friendly.
    std::stable_sort(report.conflicts.begin(), report.conflicts.end(),
                     [](const Conflict& a, const Conflict& b) {
                         return static_cast<int>(a.severity) > static_cast<int>(b.severity);
                     });
    return report;
}

namespace {

// Nearest free address for `mover` in its own universe, searching outward
// from its current address (lower address wins ties). -1 when none.
int nearestFreeInUniverse(const std::vector<PatchedFixture>& fixtures,
                          const PatchedFixture& mover, int alignment, int capacity) {
    const int align = std::max(alignment, 1);
    for (int distance = 0; distance <= capacity; ++distance) {
        for (int candidate : {mover.address - distance, mover.address + distance}) {
            if (distance == 0 && candidate != mover.address) continue;
            if (candidate < 1 || candidate + mover.footprint - 1 > capacity) continue;
            if ((candidate - 1) % align != 0) continue;
            const SlotRange range{mover.universe, candidate, candidate + mover.footprint - 1};
            // `fixtures` excludes the mover itself (caller passes the rest),
            // so no id-based ignoring: a duplicate id must still block.
            bool free = true;
            for (const auto& f : fixtures)
                if (f.footprint > 0 && f.range().overlaps(range)) { free = false; break; }
            if (free) return candidate;
        }
    }
    return -1;
}

} // namespace

ResolutionPlan suggestResolutions(const std::vector<PatchedFixture>& fixtures,
                                  const ResolutionOptions& options) {
    ResolutionPlan plan;
    plan.repaired = fixtures;
    const int cap = std::clamp(options.capacity, 1, kUniverseCapacity);
    const int maxUniverse = std::clamp(options.maxUniverse, 1, kMaxUniverse);

    // Each pass fixes one conflict; bounded so pathological input terminates.
    const std::size_t maxPasses = fixtures.size() * 4 + 16;
    for (std::size_t pass = 0; pass < maxPasses; ++pass) {
        ConflictReport report = detectConflicts(plan.repaired, cap);
        const Conflict* target = nullptr;
        for (const auto& conflict : report.conflicts) {
            if (conflict.kind == ConflictKind::Overlap ||
                conflict.kind == ConflictKind::OutOfBounds ||
                conflict.kind == ConflictKind::InvalidUniverse) {
                target = &conflict;
                break;
            }
        }
        if (!target) break;

        // Mover: for overlaps keep the lower id, move the higher one; for
        // bounds/universe problems the fixture itself moves.
        int moverId = target->fixtureIds.back();
        if (target->kind == ConflictKind::Overlap && target->fixtureIds.size() >= 2)
            moverId = std::max(target->fixtureIds[0], target->fixtureIds[1]);
        auto moverIt = std::find_if(plan.repaired.begin(), plan.repaired.end(),
                                    [&](const PatchedFixture& f) { return f.id == moverId; });
        if (moverIt == plan.repaired.end() || moverIt->footprint <= 0) break;
        PatchedFixture mover = *moverIt;
        const std::string reason = target->message;

        Resolution resolution;
        resolution.fixtureId = mover.id;
        resolution.fromUniverse = mover.universe;
        resolution.fromAddress = mover.address;
        resolution.reason = reason;

        // Occupancy without the mover element itself (identity, not id, so
        // duplicate-id entries still block their slots).
        std::vector<PatchedFixture> others;
        for (auto it = plan.repaired.begin(); it != plan.repaired.end(); ++it)
            if (it != moverIt) others.push_back(*it);

        bool placed = false;
        if (mover.universe >= 1 && mover.universe <= kMaxUniverse) {
            const int address = nearestFreeInUniverse(others, mover, options.alignment, cap);
            if (address > 0 && address != mover.address) {
                resolution.toUniverse = mover.universe;
                resolution.toAddress = address;
                resolution.distance = std::abs(address - mover.address);
                placed = true;
            }
        }
        if (!placed && options.allowUniverseChange) {
            // Existing universes first (sorted), then fresh ones.
            std::set<int> candidates;
            for (const auto& f : plan.repaired)
                if (f.universe >= 1 && f.universe <= maxUniverse && f.universe != mover.universe)
                    candidates.insert(f.universe);
            for (int u = 1; u <= maxUniverse; ++u) candidates.insert(u);
            for (int universe : candidates) {
                if (universe == mover.universe) continue;
                const int address = findFreeAddress(others, universe, mover.footprint,
                                                    options.alignment, cap);
                if (address > 0) {
                    resolution.toUniverse = universe;
                    resolution.toAddress = address;
                    resolution.distance = -1;
                    placed = true;
                    break;
                }
            }
        }
        if (!placed) break; // nowhere to go; remaining report will say so

        moverIt->universe = resolution.toUniverse;
        moverIt->address = resolution.toAddress;
        // Coalesce repeated moves of the same fixture into one resolution.
        auto existing = std::find_if(plan.resolutions.begin(), plan.resolutions.end(),
                                     [&](const Resolution& r) { return r.fixtureId == mover.id; });
        if (existing != plan.resolutions.end()) {
            existing->toUniverse = resolution.toUniverse;
            existing->toAddress = resolution.toAddress;
            existing->distance = existing->fromUniverse == existing->toUniverse
                                     ? std::abs(existing->toAddress - existing->fromAddress)
                                     : -1;
        } else {
            plan.resolutions.push_back(resolution);
        }
    }

    plan.remaining = detectConflicts(plan.repaired, cap);
    plan.ok = plan.remaining.clean();
    return plan;
}

OpResult applyResolutions(core::PatchManager& manager,
                          const std::vector<Resolution>& resolutions) {
    std::vector<Move> moves;
    for (const auto& resolution : resolutions) moves.push_back(resolution.toMove());
    return applyMoves(manager, moves);
}

std::string ConflictReport::explain() const {
    std::ostringstream out;
    if (conflicts.empty()) {
        out << "No address conflicts.\n";
        return out.str();
    }
    out << errorCount << " error(s), " << warningCount << " warning(s):\n";
    for (const auto& conflict : conflicts)
        out << "  [" << severityName(conflict.severity) << "] " << conflict.message << '\n';
    return out.str();
}

std::string ResolutionPlan::explain() const {
    std::ostringstream out;
    if (resolutions.empty()) out << "No relocations proposed.\n";
    for (const auto& r : resolutions) {
        out << "  move fixture " << r.fixtureId << ": U" << r.fromUniverse << '.' << r.fromAddress
            << " -> U" << r.toUniverse << '.' << r.toAddress;
        if (r.distance >= 0) out << " (" << r.distance << " slots)";
        out << " -- " << r.reason << '\n';
    }
    out << (ok ? "Repaired patch is conflict-free.\n" : "Some conflicts remain:\n");
    if (!ok) out << remaining.explain();
    return out.str();
}

} // namespace lumen::patch2

#include "lumen/net2/conflict.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace lumen::net2 {

const char* mergeModeName(MergeMode m) {
    switch (m) {
        case MergeMode::Htp: return "HTP";
        case MergeMode::Ltp: return "LTP";
        case MergeMode::PriorityOnly: return "priority";
    }
    return "?";
}
const char* conflictKindName(ConflictKind k) {
    switch (k) {
        case ConflictKind::DuplicateOutput: return "duplicate-output";
        case ConflictKind::PriorityShadowed: return "priority-shadowed";
        case ConflictKind::MergeModeMismatch: return "merge-mode-mismatch";
        case ConflictKind::CrossProtocolOverlap: return "cross-protocol-overlap";
        case ConflictKind::InvalidClaim: return "invalid-claim";
    }
    return "?";
}
const char* severityName(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Critical: return "critical";
    }
    return "?";
}

Result UniverseClaim::validate() const {
    if (claimantId.empty()) return Result::fail("claim: empty claimant id");
    if (protocol == Protocol::Sacn) {
        if (universe == 0 || universe > kSacnMaxUniverse)
            return Result::fail("claim: sACN universe out of range 1..63999");
        if (priority > kSacnMaxPriority)
            return Result::fail("claim: sACN priority > 200");
    } else if (universe > 0x7FFF) {
        return Result::fail("claim: Art-Net Port-Address > 15 bits");
    }
    return Result::success();
}

static std::string universeLabel(Protocol p, std::uint32_t u) {
    if (p == Protocol::Sacn) return "sACN universe " + std::to_string(u);
    auto a = ArtNetPortAddress::from15Bit(static_cast<std::uint16_t>(u));
    return "Art-Net " + (a ? a->toString() : std::to_string(u));
}
static std::string namesOf(const std::vector<const UniverseClaim*>& cs) {
    std::string out;
    for (auto* c : cs) {
        if (!out.empty()) out += ", ";
        out += c->claimantName.empty() ? c->claimantId : c->claimantName;
    }
    return out;
}
static std::vector<std::string> idsOf(
    const std::vector<const UniverseClaim*>& cs) {
    std::vector<std::string> ids;
    for (auto* c : cs) ids.push_back(c->claimantId);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::vector<UniverseConflict> detectConflicts(
    const std::vector<UniverseClaim>& claims, const ConflictOptions& options) {
    std::vector<UniverseConflict> out;
    // Group enabled, valid claims by (protocol, universe). A claimant
    // repeating its own claim (e.g. two ports, same universe) is one voice.
    std::map<std::pair<Protocol, std::uint32_t>,
             std::vector<const UniverseClaim*>>
        groups;
    for (const auto& c : claims) {
        if (auto r = c.validate(); !r) {
            out.push_back({ConflictKind::InvalidClaim, Severity::Warning,
                           c.protocol, c.universe, {c.claimantId},
                           "Invalid claim from " + c.claimantId + ": " + r.error,
                           "Fix the claim's universe/priority before enabling it."});
            continue;
        }
        if (!c.enabled) continue;
        auto& g = groups[{c.protocol, c.universe}];
        if (std::none_of(g.begin(), g.end(), [&](const UniverseClaim* o) {
                return o->claimantId == c.claimantId;
            }))
            g.push_back(&c);
    }

    for (auto& [key, g] : groups) {
        if (g.size() < 2) continue;
        const auto [protocol, universe] = key;
        const std::uint8_t top =
            (*std::max_element(g.begin(), g.end(),
                               [](const UniverseClaim* a,
                                  const UniverseClaim* b) {
                                   return a->priority < b->priority;
                               }))
                ->priority;
        std::vector<const UniverseClaim*> winners, shadowed;
        for (auto* c : g)
            (c->priority == top ? winners : shadowed).push_back(c);
        const std::string label = universeLabel(protocol, universe);

        if (winners.size() >= 2) {
            out.push_back(
                {ConflictKind::DuplicateOutput, Severity::Critical, protocol,
                 universe, idsOf(winners),
                 namesOf(winners) + " all drive " + label + " at priority " +
                     std::to_string(top) +
                     "; receivers will merge or flap between them.",
                 "Keep one source, renumber the others, or separate them by "
                 "priority (sACN) so exactly one wins."});
            std::set<MergeMode> modes;
            for (auto* c : winners) modes.insert(c->merge);
            if (modes.size() > 1)
                out.push_back(
                    {ConflictKind::MergeModeMismatch, Severity::Warning,
                     protocol, universe, idsOf(winners),
                     "Tied sources on " + label +
                         " expect different merge behaviour (HTP/LTP/priority); "
                         "the result depends on each receiver.",
                     "Agree one merge mode for every source on this universe."});
        }
        if (options.reportShadowed && !shadowed.empty())
            out.push_back(
                {ConflictKind::PriorityShadowed, Severity::Info, protocol,
                 universe, idsOf(shadowed),
                 namesOf(shadowed) + " can never win " + label +
                     ": a priority-" + std::to_string(top) +
                     " source is present. Useful as a standby, dead weight "
                     "otherwise.",
                 "Leave as standby, raise its priority, or disable it."});
    }

    if (options.treatProtocolsAsSameLogical) {
        std::map<std::uint32_t, std::vector<const UniverseClaim*>> byNumber;
        for (auto& [key, g] : groups) byNumber[key.second].insert(
            byNumber[key.second].end(), g.begin(), g.end());
        for (auto& [universe, g] : byNumber) {
            bool hasArt = false, hasSacn = false;
            for (auto* c : g)
                (c->protocol == Protocol::ArtNet ? hasArt : hasSacn) = true;
            if (hasArt && hasSacn)
                out.push_back(
                    {ConflictKind::CrossProtocolOverlap, Severity::Warning,
                     Protocol::Sacn, universe, idsOf(g),
                     "Logical universe " + std::to_string(universe) +
                         " is driven over both Art-Net and sACN (" +
                         namesOf(g) +
                         "); nodes listening to both see two masters.",
                     "Pick one protocol per logical universe, or renumber "
                     "one side so the ranges do not overlap."});
        }
    }

    std::sort(out.begin(), out.end(),
              [](const UniverseConflict& a, const UniverseConflict& b) {
                  if (a.severity != b.severity) return a.severity > b.severity;
                  if (a.protocol != b.protocol) return a.protocol < b.protocol;
                  if (a.universe != b.universe) return a.universe < b.universe;
                  return a.kind < b.kind;
              });
    return out;
}

std::vector<UniverseClaim> claimsFromDiscovery(const DiscoveryRegistry& reg) {
    std::vector<UniverseClaim> claims;
    for (const auto& node : reg.nodes()) {
        if (node.artnet) {
            for (auto addr : node.artnet->outputUniverses()) {
                UniverseClaim c;
                c.claimantId = node.key;
                c.claimantName = node.displayName();
                c.protocol = Protocol::ArtNet;
                c.universe = addr.to15Bit();
                c.priority = kSacnDefaultPriority; // Art-Net has no priority
                claims.push_back(std::move(c));
            }
        }
        if (node.sacn && !node.sacn->previewData) {
            for (auto u : node.sacn->universes) {
                UniverseClaim c;
                c.claimantId = node.key;
                c.claimantName = node.displayName();
                c.protocol = Protocol::Sacn;
                c.universe = u;
                c.priority = node.sacn->priority;
                claims.push_back(std::move(c));
            }
        }
    }
    return claims;
}

std::string explainConflicts(const std::vector<UniverseConflict>& conflicts) {
    if (conflicts.empty())
        return "No universe conflicts: every universe has at most one "
               "winning source.";
    std::string out = std::to_string(conflicts.size()) +
                      " universe conflict(s) found:\n";
    for (const auto& c : conflicts)
        out += "- [" + std::string(severityName(c.severity)) + "] " +
               c.explanation + " Suggested: " + c.suggestedAction + "\n";
    out += "Nothing was changed automatically; apply a fix explicitly.";
    return out;
}

} // namespace lumen::net2

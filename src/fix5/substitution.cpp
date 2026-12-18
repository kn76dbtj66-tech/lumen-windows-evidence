#include "lumen/fix5/substitution.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "common.hpp"

namespace lumen::fix5 {
namespace {

struct SlotEntry {
    std::string channelKey;
    std::string attribute;
    int slot = 0; // 1-based
    int resolutionBits = 8;
};

// Coarse, defined, non-empty slots of a mode, in slot order. Fine channels
// ride along with their coarse channel's resolution, they are not mapped
// separately (a 16-bit pan maps to a pan, downgrade noted on the mapping).
std::vector<SlotEntry> coarseSlots(const FixtureDefinition& def,
                                   const fixtures::Mode& mode) {
    std::vector<SlotEntry> out;
    for (std::size_t i = 0; i < mode.channels.size(); ++i) {
        if (!mode.channels[i]) continue;
        const auto* ch = def.channel(*mode.channels[i]);
        if (!ch || ch->isFine()) continue;
        out.push_back({ch->key, ch->attribute, static_cast<int>(i) + 1,
                       ch->resolutionBits});
    }
    return out;
}

std::string familyOf(const std::string& attribute) {
    const auto pos = attribute.find('_');
    return pos == std::string::npos ? std::string() : attribute.substr(0, pos);
}

} // namespace

const char* toString(MapKind kind) {
    switch (kind) {
        case MapKind::Exact: return "exact";
        case MapKind::Alias: return "alias";
        case MapKind::Family: return "family";
        case MapKind::Unmapped: return "unmapped";
    }
    return "unmapped";
}

const char* toString(SubstitutionVerdict verdict) {
    switch (verdict) {
        case SubstitutionVerdict::DropIn: return "drop-in";
        case SubstitutionVerdict::CompatibleWithLoss: return "compatible-with-loss";
        case SubstitutionVerdict::Risky: return "risky";
        case SubstitutionVerdict::Incompatible: return "incompatible";
    }
    return "incompatible";
}

std::string canonicalAttribute(const std::string& attribute) {
    static const std::map<std::string, std::string> kAliases = {
        {"Intensity", "Dimmer"},       {"ColorAdd_White", "ColorAdd_W"},
        {"ColorAdd_Red", "ColorAdd_R"}, {"ColorAdd_Green", "ColorAdd_G"},
        {"ColorAdd_Blue", "ColorAdd_B"}, {"ColorAdd_Amber", "ColorAdd_A"},
        {"ColorAdd_Cyan", "ColorAdd_C"}, {"ColorAdd_Magenta", "ColorAdd_M"},
        {"ColorAdd_Yellow", "ColorAdd_Y"}, {"ColorAdd_Lime", "ColorAdd_Lime"},
        {"GoboWheel", "Gobo"},         {"Color", "ColorWheel"},
        {"Beam", "BeamAngle"},         {"Strobe", "Shutter"},
    };
    const auto it = kAliases.find(attribute);
    return it == kAliases.end() ? attribute : it->second;
}

std::optional<SubstitutionReport> compareSubstitution(
    const FixtureDefinition& source, std::size_t sourceModeIndex,
    const FixtureDefinition& target, std::size_t targetModeIndex,
    const SubstitutionOptions& options) {
    if (sourceModeIndex >= source.modes.size() ||
        targetModeIndex >= target.modes.size())
        return std::nullopt;
    const auto& sMode = source.modes[sourceModeIndex];
    const auto& tMode = target.modes[targetModeIndex];

    SubstitutionReport r;
    r.sourceName = source.displayName();
    r.targetName = target.displayName();
    r.sourceMode = sMode.name;
    r.targetMode = tMode.name;
    r.sourceFootprint = sMode.footprint();
    r.targetFootprint = tMode.footprint();
    r.footprintDelta = r.targetFootprint - r.sourceFootprint;
    const int start = std::max(1, options.startAddress);
    const int universe = std::max(1, options.universeSize);
    r.endAddress = start + r.targetFootprint - 1;
    r.fitsAtStartAddress = r.targetFootprint > 0 && r.endAddress <= universe;

    const auto sSlots = coarseSlots(source, sMode);
    const auto tSlots = coarseSlots(target, tMode);
    std::vector<bool> tUsed(tSlots.size(), false);

    auto findTarget = [&](const SlotEntry& s, MapKind kind) -> int {
        for (std::size_t i = 0; i < tSlots.size(); ++i) {
            if (tUsed[i]) continue;
            const std::string& t = tSlots[i].attribute;
            bool ok = false;
            if (kind == MapKind::Exact) ok = (t == s.attribute);
            else if (kind == MapKind::Alias)
                ok = canonicalAttribute(t) == canonicalAttribute(s.attribute);
            else if (kind == MapKind::Family) {
                const std::string fam = familyOf(canonicalAttribute(s.attribute));
                ok = !fam.empty() && familyOf(canonicalAttribute(t)) == fam;
            }
            if (ok) return static_cast<int>(i);
        }
        return -1;
    };

    int mapped = 0, exact = 0, downgrades = 0;
    for (const auto& s : sSlots) {
        AttributeMapping m;
        m.sourceAttribute = s.attribute;
        m.sourceChannelKey = s.channelKey;
        m.sourceSlot = s.slot;
        m.sourceResolutionBits = s.resolutionBits;
        int ti = findTarget(s, MapKind::Exact);
        m.kind = MapKind::Exact;
        if (ti < 0) { ti = findTarget(s, MapKind::Alias); m.kind = MapKind::Alias; }
        if (ti < 0 && options.allowFamilyMapping) {
            ti = findTarget(s, MapKind::Family);
            m.kind = MapKind::Family;
        }
        if (ti < 0) {
            m.kind = MapKind::Unmapped;
            m.note = "no equivalent attribute on target; programming is lost";
            detail::pushUnique(r.lostAttributes, s.attribute);
        } else {
            tUsed[static_cast<std::size_t>(ti)] = true;
            const auto& t = tSlots[static_cast<std::size_t>(ti)];
            m.targetAttribute = t.attribute;
            m.targetChannelKey = t.channelKey;
            m.targetSlot = t.slot;
            m.targetResolutionBits = t.resolutionBits;
            m.resolutionDowngrade = t.resolutionBits < s.resolutionBits;
            if (m.resolutionDowngrade) {
                ++downgrades;
                m.note = "resolution downgrade " +
                         std::to_string(s.resolutionBits) + "-bit -> " +
                         std::to_string(t.resolutionBits) + "-bit";
            } else if (m.kind == MapKind::Family) {
                m.note = "family substitute; colour/beam meaning changes";
            } else if (m.kind == MapKind::Alias) {
                m.note = "alias attribute name, same meaning";
            }
            ++mapped;
            if (m.kind == MapKind::Exact) ++exact;
        }
        r.mappings.push_back(std::move(m));
    }
    for (std::size_t i = 0; i < tSlots.size(); ++i)
        if (!tUsed[i]) detail::pushUnique(r.gainedAttributes, tSlots[i].attribute);

    const double total = sSlots.empty() ? 1.0 : static_cast<double>(sSlots.size());
    r.coveragePercent = sSlots.empty() ? 0.0 : mapped * 100.0 / total;
    r.exactPercent = sSlots.empty() ? 0.0 : exact * 100.0 / total;

    for (const auto& req : options.requiredAttributes) {
        const std::string canon = canonicalAttribute(req);
        bool present = false;
        for (const auto& m : r.mappings)
            if (m.kind != MapKind::Unmapped &&
                canonicalAttribute(m.sourceAttribute) == canon)
                present = true;
        // A required attribute the source never had is still required of
        // the target (the show may drive it via a generic attribute).
        if (!present)
            for (const auto& t : tSlots)
                if (canonicalAttribute(t.attribute) == canon) present = true;
        if (!present) detail::pushUnique(r.missingRequired, req);
    }

    const bool sourceHadDimmer = std::any_of(
        sSlots.begin(), sSlots.end(), [](const SlotEntry& s) {
            return canonicalAttribute(s.attribute) == "Dimmer";
        });
    const bool dimmerMapped = std::any_of(
        r.mappings.begin(), r.mappings.end(), [](const AttributeMapping& m) {
            return m.kind != MapKind::Unmapped &&
                   canonicalAttribute(m.sourceAttribute) == "Dimmer";
        });

    double score = 0.70 * r.coveragePercent + 0.20 * r.exactPercent -
                   4.0 * downgrades -
                   std::min(10, 2 * std::abs(r.footprintDelta));
    if (r.coveragePercent >= 100.0 && r.exactPercent >= 100.0 && downgrades == 0)
        score += 10.0; // perfect attribute carry-over
    r.score = std::clamp(score, 0.0, 100.0);

    const bool incompatible = !r.missingRequired.empty() ||
                              r.coveragePercent < 50.0 ||
                              (sourceHadDimmer && !dimmerMapped) || sSlots.empty();
    if (incompatible) {
        r.verdict = SubstitutionVerdict::Incompatible;
        r.score = std::min(r.score, 49.0);
    } else if (r.coveragePercent >= 100.0 && r.exactPercent >= 100.0 &&
               downgrades == 0 && r.footprintDelta == 0 && r.fitsAtStartAddress) {
        r.verdict = SubstitutionVerdict::DropIn;
    } else if (r.coveragePercent >= 85.0) {
        r.verdict = SubstitutionVerdict::CompatibleWithLoss;
    } else {
        r.verdict = SubstitutionVerdict::Risky;
    }

    if (!r.fitsAtStartAddress)
        r.warnings.push_back("target footprint ends at address " +
                             std::to_string(r.endAddress) + ", past universe size " +
                             std::to_string(universe) + "; re-patch required");
    if (r.footprintDelta != 0)
        r.warnings.push_back("footprint changes by " +
                             std::to_string(r.footprintDelta) +
                             " slot(s); check neighbours in the patch");
    for (const auto& lost : r.lostAttributes)
        r.warnings.push_back("attribute lost: " + lost);
    if (downgrades > 0)
        r.warnings.push_back(std::to_string(downgrades) +
                             " attribute(s) lose resolution (fine channel gone)");

    r.migrationSteps.push_back("patch " + r.targetName + " (" + r.targetMode +
                               ") at address " + std::to_string(start));
    for (const auto& m : r.mappings) {
        if (m.kind == MapKind::Unmapped)
            r.migrationSteps.push_back("drop programming for " + m.sourceAttribute +
                                       " (slot " + std::to_string(m.sourceSlot) + ")");
        else if (m.sourceSlot != m.targetSlot || m.kind != MapKind::Exact)
            r.migrationSteps.push_back("move " + m.sourceAttribute + " slot " +
                                       std::to_string(m.sourceSlot) + " -> " +
                                       m.targetAttribute + " slot " +
                                       std::to_string(m.targetSlot) + " (" +
                                       toString(m.kind) + ")");
    }
    if (!r.gainedAttributes.empty())
        r.migrationSteps.push_back("review gained attributes at home values before "
                                   "the show: " +
                                   std::to_string(r.gainedAttributes.size()) +
                                   " new attribute(s)");
    r.migrationSteps.push_back("re-check home/highlight and shutter behaviour on "
                               "the virtual rig before any physical output");
    return r;
}

std::vector<SubstitutionReport> rankSubstitutes(
    const FixtureDefinition& source, std::size_t sourceModeIndex,
    const std::vector<FixtureDefinition>& library,
    const SubstitutionOptions& options, int limit) {
    std::vector<SubstitutionReport> out;
    if (sourceModeIndex >= source.modes.size()) return out;
    for (const auto& cand : library) {
        if (detail::equalCi(cand.manufacturer, source.manufacturer) &&
            detail::equalCi(cand.model, source.model))
            continue; // same type: not a substitution
        std::optional<SubstitutionReport> best;
        for (std::size_t i = 0; i < cand.modes.size(); ++i) {
            auto rep = compareSubstitution(source, sourceModeIndex, cand, i, options);
            if (rep && (!best || rep->score > best->score)) best = std::move(rep);
        }
        if (best) out.push_back(std::move(*best));
    }
    std::sort(out.begin(), out.end(),
              [](const SubstitutionReport& a, const SubstitutionReport& b) {
                  if (a.score != b.score) return a.score > b.score;
                  const int da = std::abs(a.footprintDelta);
                  const int db = std::abs(b.footprintDelta);
                  if (da != db) return da < db;
                  return a.targetName < b.targetName;
              });
    if (limit > 0 && static_cast<int>(out.size()) > limit) out.resize(limit);
    return out;
}

ValueTranslation translateValue(const FixtureDefinition& source,
                                const std::string& sourceChannelKey, int sourceValue,
                                const FixtureDefinition& target,
                                const std::string& targetChannelKey) {
    ValueTranslation out;
    const auto* sCh = source.channel(sourceChannelKey);
    const auto* tCh = target.channel(targetChannelKey);
    if (!sCh || !tCh) {
        out.note = "unknown channel key; value not translated";
        return out;
    }
    const int v = detail::clamp255(sourceValue);
    const fixtures::ChannelFunction* sFn = nullptr;
    for (const auto& fn : sCh->functions)
        if (v >= fn.dmxRange[0] && v <= fn.dmxRange[1]) { sFn = &fn; break; }
    if (sFn && (sFn->type == "Maintenance" || sFn->type == "NoFunction")) {
        out.note = "source value is in a " + sFn->type +
                   " range; never carried onto another fixture type";
        return out;
    }
    auto recentre = [&](const fixtures::ChannelFunction& tFn) {
        double frac = 0.5;
        if (sFn && sFn->dmxRange[1] > sFn->dmxRange[0])
            frac = static_cast<double>(v - sFn->dmxRange[0]) /
                   static_cast<double>(sFn->dmxRange[1] - sFn->dmxRange[0]);
        const double tv = tFn.dmxRange[0] +
                          frac * static_cast<double>(tFn.dmxRange[1] - tFn.dmxRange[0]);
        return detail::clamp255(static_cast<int>(std::lround(tv)));
    };
    if (sFn) {
        for (const auto& tFn : tCh->functions) {
            const bool sameSlot = sFn->slotNumber && tFn.slotNumber &&
                                  *sFn->slotNumber == *tFn.slotNumber &&
                                  detail::equalCi(sFn->wheel, tFn.wheel) &&
                                  !sFn->wheel.empty();
            const bool sameShutter =
                (sFn->shutterOpen && tFn.shutterOpen) ||
                (sFn->shutterClosed && tFn.shutterClosed);
            // Same type+colour only counts for plain functions: wheel slots
            // must match by slot number and shutter ranges by state, or a
            // closed-shutter range would "match" an open one by type alone.
            const bool sameTyped = sFn->type == tFn.type &&
                                   detail::equalCi(sFn->color, tFn.color) &&
                                   !sFn->slotNumber && !tFn.slotNumber &&
                                   sFn->shutterOpen == tFn.shutterOpen &&
                                   sFn->shutterClosed == tFn.shutterClosed &&
                                   sFn->type != "NoFunction" &&
                                   sFn->type != "Maintenance";
            if (sameSlot || sameShutter || sameTyped) {
                out.targetValue = recentre(tFn);
                out.exact = true;
                out.note = sameSlot ? "same wheel slot on target"
                           : sameShutter ? "same shutter state on target"
                                         : "same function type/colour on target";
                return out;
            }
        }
    }
    out.targetValue = v;
    out.exact = false;
    out.note = "no matching function on target; 0..255 proportion carried over, "
               "meaning must be re-checked";
    return out;
}

} // namespace lumen::fix5

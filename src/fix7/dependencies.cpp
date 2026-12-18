// Attribute dependency / interlock analysis (see dependencies.hpp).
#include "lumen/fix7/dependencies.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "common.hpp"

namespace lumen::fix7 {
namespace {

using detail::channelAt;
using detail::containsCi;
using detail::functionAt;
using detail::startsWith;

bool isWheelFamily(AttributeFamily f) {
    return f == AttributeFamily::ColorWheel || f == AttributeFamily::Gobo;
}

} // namespace

const char* toString(AttributeFamily family) {
    switch (family) {
        case AttributeFamily::Intensity: return "intensity";
        case AttributeFamily::Shutter: return "shutter";
        case AttributeFamily::Position: return "position";
        case AttributeFamily::PositionSpeed: return "position-speed";
        case AttributeFamily::AdditiveColor: return "additive-colour";
        case AttributeFamily::SubtractiveColor: return "subtractive-colour";
        case AttributeFamily::ColorWheel: return "colour-wheel";
        case AttributeFamily::Gobo: return "gobo";
        case AttributeFamily::Beam: return "beam";
        case AttributeFamily::Effect: return "effect";
        case AttributeFamily::Maintenance: return "maintenance";
        case AttributeFamily::Generic: return "generic";
    }
    return "generic";
}

AttributeFamily attributeFamily(const std::string& attribute) {
    if (attribute == "Dimmer") return AttributeFamily::Intensity;
    if (attribute == "Shutter" || startsWith(attribute, "Strobe"))
        return AttributeFamily::Shutter;
    if (attribute == "Pan" || attribute == "Tilt" || attribute == "PanRotate" ||
        attribute == "TiltRotate")
        return AttributeFamily::Position;
    if (attribute == "PanTiltSpeed") return AttributeFamily::PositionSpeed;
    if (startsWith(attribute, "ColorAdd_")) return AttributeFamily::AdditiveColor;
    if (startsWith(attribute, "ColorSub_") || attribute == "CTO" || attribute == "CTC" ||
        attribute == "CTB" || attribute == "ColorTemp")
        return AttributeFamily::SubtractiveColor;
    if (attribute == "ColorWheel" || attribute == "ColorPreset")
        return AttributeFamily::ColorWheel;
    if (startsWith(attribute, "Gobo") || attribute == "AnimationWheel" ||
        startsWith(attribute, "Prism") || startsWith(attribute, "Wheel_"))
        return AttributeFamily::Gobo;
    if (attribute == "Zoom" || attribute == "Focus" || startsWith(attribute, "Iris") ||
        startsWith(attribute, "Frost") || attribute == "BeamAngle" ||
        attribute == "BeamPosition" || startsWith(attribute, "Blade"))
        return AttributeFamily::Beam;
    if (attribute == "Maintenance" || attribute == "NoFunction")
        return AttributeFamily::Maintenance;
    if (startsWith(attribute, "Effect") || startsWith(attribute, "Fog") ||
        attribute == "Rotation" || attribute == "Speed" || attribute == "Time" ||
        attribute == "SoundSensitivity")
        return AttributeFamily::Effect;
    return AttributeFamily::Generic;
}

bool isEmittingFamily(AttributeFamily family) {
    switch (family) {
        case AttributeFamily::AdditiveColor:
        case AttributeFamily::SubtractiveColor:
        case AttributeFamily::ColorWheel:
        case AttributeFamily::Gobo:
        case AttributeFamily::Beam:
        case AttributeFamily::Effect:
            return true;
        default:
            return false;
    }
}

const char* toString(EdgeKind kind) {
    switch (kind) {
        case EdgeKind::Gates: return "gates";
        case EdgeKind::Modulates: return "modulates";
        case EdgeKind::FineOf: return "fine-of";
        case EdgeKind::ColourConflict: return "colour-conflict";
        case EdgeKind::Isolated: return "isolated";
    }
    return "gates";
}

const char* toString(Severity severity) {
    switch (severity) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Hazard: return "hazard";
    }
    return "warning";
}

const DependencyNode* DependencyGraph::node(int slot) const {
    for (const auto& n : nodes)
        if (n.slot == slot) return &n;
    return nullptr;
}

std::vector<int> DependencyGraph::gatingChain(int slot) const {
    std::vector<int> chain;
    for (const auto& e : edges)
        if (e.kind == EdgeKind::Gates && e.toSlot == slot &&
            std::find(chain.begin(), chain.end(), e.fromSlot) == chain.end())
            chain.push_back(e.fromSlot);
    std::sort(chain.begin(), chain.end());
    return chain;
}

std::optional<DependencyGraph> dependencyGraph(const FixtureDefinition& def,
                                               std::size_t modeIndex) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const fixtures::Mode& mode = def.modes[modeIndex];
    DependencyGraph graph;
    graph.modeName = mode.name;
    graph.footprint = mode.footprint();

    std::map<std::string, int> slotOfKey;
    for (int slot = 1; slot <= mode.footprint(); ++slot) {
        const auto* ch = channelAt(def, mode, slot);
        if (!ch) continue;
        slotOfKey[ch->key] = slot;
        DependencyNode node;
        node.slot = slot;
        node.channelKey = ch->key;
        node.attribute = ch->attribute;
        node.family = attributeFamily(ch->attribute);
        node.fine = ch->isFine();
        graph.nodes.push_back(node);

        std::vector<std::string> types;
        for (const auto& fn : ch->functions)
            if (!fn.type.empty() &&
                std::find(types.begin(), types.end(), fn.type) == types.end())
                types.push_back(fn.type);
        if (ch->functions.size() > 1)
            graph.exclusions.push_back({slot, ch->key, types});
    }
    for (auto& node : graph.nodes) {
        const auto* ch = channelAt(def, mode, node.slot);
        if (ch && ch->isFine()) {
            auto it = slotOfKey.find(ch->fineOf);
            node.coarseSlot = it == slotOfKey.end() ? 0 : it->second;
            if (node.coarseSlot)
                graph.edges.push_back({node.slot, node.coarseSlot, EdgeKind::FineOf,
                                       "fine part of '" + ch->fineOf +
                                           "'; merge/fade as one value"});
            else
                graph.warnings.push_back("fine channel '" + ch->key +
                                         "' has no coarse channel in this mode");
        }
    }

    auto coarseNodes = [&] {
        std::vector<const DependencyNode*> out;
        for (const auto& n : graph.nodes)
            if (!n.fine) out.push_back(&n);
        return out;
    };
    const auto coarse = coarseNodes();
    auto firstOf = [&](AttributeFamily f) -> const DependencyNode* {
        for (const auto* n : coarse)
            if (n->family == f) return n;
        return nullptr;
    };
    const DependencyNode* dimmer = firstOf(AttributeFamily::Intensity);
    const DependencyNode* shutter = nullptr;
    for (const auto* n : coarse)
        if (n->attribute == "Shutter") shutter = n;

    for (const auto* n : coarse) {
        if (isEmittingFamily(n->family)) {
            if (dimmer && dimmer->slot != n->slot)
                graph.edges.push_back({dimmer->slot, n->slot, EdgeKind::Gates,
                                       "dimmer at 0 hides " + n->attribute});
            if (shutter && shutter->slot != n->slot)
                graph.edges.push_back({shutter->slot, n->slot, EdgeKind::Gates,
                                       "closed shutter hides " + n->attribute});
        }
        if (n->family == AttributeFamily::PositionSpeed)
            for (const auto* p : coarse)
                if (p->family == AttributeFamily::Position)
                    graph.edges.push_back({n->slot, p->slot, EdgeKind::Modulates,
                                           "pan/tilt speed changes how " + p->attribute +
                                               " moves"});
        if (n->family == AttributeFamily::Maintenance)
            graph.edges.push_back({n->slot, n->slot, EdgeKind::Isolated,
                                   n->attribute +
                                       " must be applied alone and last; never "
                                       "fade or merge it casually"});
    }
    // Strobe rate/duration modulate the shutter channel.
    for (const auto* n : coarse)
        if (startsWith(n->attribute, "Strobe") && shutter && shutter->slot != n->slot)
            graph.edges.push_back({n->slot, shutter->slot, EdgeKind::Modulates,
                                   n->attribute + " only matters while strobing"});

    // Two colour systems on one fixture can fight over the result.
    std::vector<const DependencyNode*> colourSystems;
    for (AttributeFamily f : {AttributeFamily::AdditiveColor,
                              AttributeFamily::SubtractiveColor,
                              AttributeFamily::ColorWheel})
        if (const auto* n = firstOf(f)) colourSystems.push_back(n);
    for (std::size_t i = 0; i < colourSystems.size(); ++i)
        for (std::size_t j = i + 1; j < colourSystems.size(); ++j)
            graph.edges.push_back(
                {colourSystems[i]->slot, colourSystems[j]->slot,
                 EdgeKind::ColourConflict,
                 std::string(toString(colourSystems[i]->family)) + " and " +
                     toString(colourSystems[j]->family) +
                     " both shape colour; programming both is ambiguous"});

    if (!dimmer && std::any_of(coarse.begin(), coarse.end(), [](const DependencyNode* n) {
            return isEmittingFamily(n->family);
        }))
        graph.warnings.push_back(
            "no dimmer in this mode: emitting attributes cannot be faded "
            "to black from the console (virtual dimmer candidate)");
    if (!shutter && std::any_of(coarse.begin(), coarse.end(), [](const DependencyNode* n) {
            return startsWith(n->attribute, "Strobe");
        }))
        graph.warnings.push_back(
            "strobe rate/duration present but no shutter channel to strobe");
    if (firstOf(AttributeFamily::PositionSpeed) && !firstOf(AttributeFamily::Position))
        graph.warnings.push_back("pan/tilt speed present but no pan/tilt in this mode");
    return graph;
}

std::vector<Companion> companionsFor(const FixtureDefinition& def, std::size_t modeIndex,
                                     int slot) {
    std::vector<Companion> out;
    auto graph = dependencyGraph(def, modeIndex);
    if (!graph) return out;
    const DependencyNode* node = graph->node(slot);
    if (!node) return out;
    if (node->fine && node->coarseSlot) {
        const auto* coarse = graph->node(node->coarseSlot);
        out.push_back({node->coarseSlot, coarse ? coarse->attribute : "",
                       "fine value is meaningless without its coarse channel"});
        return out;
    }
    for (int gate : graph->gatingChain(slot)) {
        const auto* g = graph->node(gate);
        if (!g) continue;
        out.push_back({gate, g->attribute,
                       g->family == AttributeFamily::Intensity
                           ? "Dimmer > 0 for " + node->attribute + " to be visible"
                           : "Shutter open (not closed) for " + node->attribute +
                                 " to be visible"});
    }
    if (node->attribute == "Shutter")
        for (const auto& n : graph->nodes)
            if (!n.fine && n.family == AttributeFamily::Intensity)
                out.push_back({n.slot, n.attribute,
                               "Dimmer > 0 for shutter/strobe to be visible"});
    if (node->family == AttributeFamily::Position)
        for (const auto& n : graph->nodes)
            if (!n.fine && n.family == AttributeFamily::PositionSpeed)
                out.push_back({n.slot, n.attribute,
                               "check pan/tilt speed: it changes move time"});
    return out;
}

std::optional<std::vector<SnapshotFinding>> analyzeSnapshot(
    const FixtureDefinition& def, std::size_t modeIndex,
    const std::vector<std::optional<int>>& values) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const fixtures::Mode& mode = def.modes[modeIndex];
    if (static_cast<int>(values.size()) != mode.footprint()) return std::nullopt;
    auto graph = dependencyGraph(def, modeIndex);
    std::vector<SnapshotFinding> findings;
    auto valueAt = [&](int slot) -> std::optional<int> {
        return values[static_cast<std::size_t>(slot - 1)];
    };

    const DependencyNode* dimmer = nullptr;
    const DependencyNode* shutter = nullptr;
    for (const auto& n : graph->nodes) {
        if (n.fine) continue;
        if (n.family == AttributeFamily::Intensity && !dimmer) dimmer = &n;
        if (n.attribute == "Shutter" && !shutter) shutter = &n;
    }
    const std::optional<int> dimmerValue = dimmer ? valueAt(dimmer->slot) : std::nullopt;
    bool shutterClosed = false, shutterStrobing = false;
    if (shutter) {
        if (auto v = valueAt(shutter->slot)) {
            if (const auto* ch = channelAt(def, mode, shutter->slot))
                if (const auto* fn = functionAt(*ch, *v)) {
                    shutterClosed = fn->shutterClosed;
                    shutterStrobing = fn->type == "ShutterStrobe" && !fn->shutterOpen &&
                                      !fn->shutterClosed;
                }
        }
    }

    bool additiveActive = false, wheelActive = false;
    for (const auto& n : graph->nodes) {
        if (n.fine) continue;
        const auto v = valueAt(n.slot);
        const auto* ch = channelAt(def, mode, n.slot);
        if (!v) {
            findings.push_back({"unknown-value", Severity::Info, n.slot,
                                n.attribute + " value is unknown (not zero)"});
            continue;
        }
        const fixtures::ChannelFunction* fn = ch ? functionAt(*ch, *v) : nullptr;
        if (n.family == AttributeFamily::Maintenance && fn &&
            fn->type == "Maintenance")
            findings.push_back({"maintenance-active", Severity::Hazard, n.slot,
                                "maintenance function selected on '" + n.channelKey +
                                    "'" +
                                    (fn->comment.empty() ? "" : " (" + fn->comment + ")") +
                                    "; confirm this is deliberate"});
        if (fn && fn->type == "NoFunction")
            findings.push_back({"nofunction-selected", Severity::Warning, n.slot,
                                "'" + n.channelKey +
                                    "' sits in a NoFunction range; the fixture "
                                    "ignores this channel here"});
        if (isEmittingFamily(n.family) && *v > 0) {
            if (dimmer && dimmerValue && *dimmerValue == 0)
                findings.push_back({"dimmer-zero-emitting", Severity::Warning, n.slot,
                                    n.attribute + " is up but the dimmer is at 0"});
            if (shutterClosed)
                findings.push_back({"shutter-closed-emitting", Severity::Warning, n.slot,
                                    n.attribute + " is up but the shutter is closed"});
        }
        if (n.family == AttributeFamily::AdditiveColor && *v > 0) additiveActive = true;
        if (n.family == AttributeFamily::ColorWheel && fn &&
            !(fn->slotNumber && *fn->slotNumber == 0) &&
            !containsCi(fn->comment, "open"))
            wheelActive = true;
        if (n.family == AttributeFamily::PositionSpeed && (*v == 0 || *v == 255))
            findings.push_back({"speed-extreme", Severity::Info, n.slot,
                                "pan/tilt speed at an extreme (" +
                                    std::to_string(*v) +
                                    "); moves may crawl or snap -- direction is "
                                    "fixture-dependent and not assumed"});
    }
    if (shutterStrobing && dimmer && dimmerValue && *dimmerValue == 0)
        findings.push_back({"strobe-without-dimmer", Severity::Warning, shutter->slot,
                            "strobe selected but the dimmer is at 0"});
    if (additiveActive && wheelActive)
        findings.push_back({"dual-colour-systems", Severity::Warning, 0,
                            "additive colour and a colour-wheel slot are both "
                            "active; the result is fixture-dependent"});
    if (dimmer && dimmerValue && *dimmerValue > 0 && shutterClosed)
        findings.push_back({"dimmer-up-shutter-closed", Severity::Info, dimmer->slot,
                            "dimmer is up behind a closed shutter (pre-set look, "
                            "or a blackout that will pop when the shutter opens)"});

    auto rank = [](Severity s) {
        return s == Severity::Hazard ? 0 : s == Severity::Warning ? 1 : 2;
    };
    std::stable_sort(findings.begin(), findings.end(),
                     [&](const SnapshotFinding& a, const SnapshotFinding& b) {
                         if (rank(a.severity) != rank(b.severity))
                             return rank(a.severity) < rank(b.severity);
                         return a.slot < b.slot;
                     });
    return findings;
}

std::optional<std::vector<ApplyStep>> applyOrder(const FixtureDefinition& def,
                                                 std::size_t modeIndex,
                                                 const std::vector<int>& changedSlots,
                                                 std::vector<int>* dropped) {
    auto graph = dependencyGraph(def, modeIndex);
    if (!graph) return std::nullopt;
    std::set<int> wanted;
    for (int slot : changedSlots) {
        if (graph->node(slot))
            wanted.insert(slot);
        else if (dropped)
            dropped->push_back(slot);
    }
    std::set<int> suggested;
    // Fine travels with coarse, in both directions.
    for (int slot : std::vector<int>(wanted.begin(), wanted.end())) {
        const auto* n = graph->node(slot);
        if (n->fine && n->coarseSlot && !wanted.count(n->coarseSlot)) {
            wanted.insert(n->coarseSlot);
            suggested.insert(n->coarseSlot);
        }
        if (!n->fine)
            for (const auto& m : graph->nodes)
                if (m.fine && m.coarseSlot == slot && !wanted.count(m.slot)) {
                    wanted.insert(m.slot);
                    suggested.insert(m.slot);
                }
    }
    // Wheel/gobo moves want the shutter closed first.
    bool wheelMoving = false;
    const DependencyNode* shutter = nullptr;
    for (int slot : wanted)
        if (isWheelFamily(graph->node(slot)->family)) wheelMoving = true;
    for (const auto& n : graph->nodes)
        if (!n.fine && n.attribute == "Shutter") shutter = &n;
    if (wheelMoving && shutter && !wanted.count(shutter->slot)) {
        wanted.insert(shutter->slot);
        suggested.insert(shutter->slot);
    }

    auto phase = [&](const DependencyNode& n) {
        if (n.fine) return 100; // reinserted after its coarse slot below
        switch (n.family) {
            case AttributeFamily::Shutter: return 0;
            case AttributeFamily::Intensity: return 1;
            case AttributeFamily::Position: return 2;
            case AttributeFamily::ColorWheel:
            case AttributeFamily::Gobo: return 3;
            case AttributeFamily::AdditiveColor:
            case AttributeFamily::SubtractiveColor: return 4;
            case AttributeFamily::Beam: return 5;
            case AttributeFamily::Effect: return 6;
            case AttributeFamily::PositionSpeed: return 7;
            case AttributeFamily::Generic: return 8;
            case AttributeFamily::Maintenance: return 9;
        }
        return 8;
    };
    std::vector<const DependencyNode*> coarse;
    for (int slot : wanted) {
        const auto* n = graph->node(slot);
        if (!n->fine) coarse.push_back(n);
    }
    std::stable_sort(coarse.begin(), coarse.end(),
                     [&](const DependencyNode* a, const DependencyNode* b) {
                         if (phase(*a) != phase(*b)) return phase(*a) < phase(*b);
                         return a->slot < b->slot;
                     });

    std::vector<ApplyStep> steps;
    auto reasonFor = [&](const DependencyNode& n, bool isSuggested) {
        if (isSuggested && n.attribute == "Shutter")
            return std::string("close shutter before wheel/gobo move");
        if (isSuggested && n.fine) return std::string("fine part travels with coarse");
        if (isSuggested) return std::string("coarse part travels with fine");
        switch (n.family) {
            case AttributeFamily::Shutter: return std::string("shutter state first");
            case AttributeFamily::Intensity: return std::string("dimmer before colour");
            case AttributeFamily::Position: return std::string("position before beam");
            case AttributeFamily::ColorWheel:
            case AttributeFamily::Gobo: return std::string("wheel/gobo behind closed shutter");
            case AttributeFamily::Maintenance:
                return std::string("maintenance last and alone");
            default: return std::string("apply ") + n.attribute;
        }
    };
    for (const auto* n : coarse) {
        steps.push_back({n->slot, n->attribute, suggested.count(n->slot) > 0,
                         reasonFor(*n, suggested.count(n->slot) > 0)});
        for (const auto& m : graph->nodes)
            if (m.fine && m.coarseSlot == n->slot && wanted.count(m.slot))
                steps.push_back({m.slot, m.attribute, suggested.count(m.slot) > 0,
                                 reasonFor(m, suggested.count(m.slot) > 0)});
    }
    return steps;
}

} // namespace lumen::fix7

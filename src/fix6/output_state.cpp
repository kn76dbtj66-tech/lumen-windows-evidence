#include "lumen/fix6/output_state.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "common.hpp"

namespace lumen::fix6 {
namespace {

struct SlotRef {
    const fixtures::Channel* channel;
    int value;
    int fineValue; // -1 when no fine slot in mode
};

double interpEndpoints(int value, const fixtures::ChannelFunction& fn,
                       double lo, double hi) {
    const double span = static_cast<double>(fn.dmxRange[1] - fn.dmxRange[0]);
    const double t = span > 0 ? (value - fn.dmxRange[0]) / span : 0.0;
    return lo + (hi - lo) * std::clamp(t, 0.0, 1.0);
}

} // namespace

const char* toString(Emitting e) {
    switch (e) {
        case Emitting::Yes: return "yes";
        case Emitting::No: return "no";
        case Emitting::Unknown: return "unknown";
    }
    return "unknown";
}

std::optional<OutputState> evaluateOutput(const FixtureDefinition& def,
                                          std::size_t modeIndex,
                                          const std::vector<int>& values) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const auto& mode = def.modes[modeIndex];
    if (static_cast<int>(values.size()) != mode.footprint()) return std::nullopt;

    std::map<std::string, int> slotByKey;
    for (int s = 0; s < mode.footprint(); ++s)
        if (mode.channels[s]) slotByKey[*mode.channels[s]] = s;
    std::map<std::string, std::vector<SlotRef>> byAttribute;
    for (int s = 0; s < mode.footprint(); ++s) {
        if (!mode.channels[s]) continue;
        const auto* ch = def.channel(*mode.channels[s]);
        if (!ch || ch->isFine()) continue;
        SlotRef ref{ch, detail::clamp255(values[s]), -1};
        for (const auto& alias : ch->fineChannelAliases) {
            const auto it = slotByKey.find(alias);
            if (it != slotByKey.end()) {
                ref.fineValue = detail::clamp255(values[it->second]);
                break;
            }
        }
        byAttribute[ch->attribute].push_back(ref);
    }
    auto slots = [&](const std::string& attr) -> const std::vector<SlotRef>* {
        const auto it = byAttribute.find(attr);
        return it == byAttribute.end() ? nullptr : &it->second;
    };

    OutputState out;
    bool hardBlocked = false;

    // Maintenance first: it outranks every other diagnosis.
    for (const auto& [attr, refs] : byAttribute) {
        (void)attr;
        for (const auto& ref : refs) {
            const auto* fn = detail::activeFunction(*ref.channel, ref.value);
            if (fn && fn->type == "Maintenance") {
                out.maintenanceActive = true;
                out.warnings.push_back("maintenance command active on '" +
                                       ref.channel->key + "'" +
                                       (fn->comment.empty()
                                            ? std::string()
                                            : " (" + fn->comment + ")"));
            }
        }
    }
    if (out.maintenanceActive) {
        out.blockers.push_back("maintenance-active");
        hardBlocked = true;
    }

    // Dimmer: brightest instance decides.
    out.hasDimmer = slots("Dimmer") != nullptr;
    if (out.hasDimmer) {
        int best = 0;
        for (const auto& r : *slots("Dimmer")) best = std::max(best, r.value);
        out.knownFactorProduct *= best / 255.0;
        if (best == 0) { out.blockers.push_back("dimmer-zero"); hardBlocked = true; }
    }

    // Shutter: open wins over closed (any instance emitting); strobe is
    // emitting but its duty cycle is not justified by the definition.
    out.hasShutter = slots("Shutter") != nullptr;
    if (out.hasShutter) {
        bool anyOpen = false, anyStrobe = false, allClosed = true;
        std::optional<double> hz;
        for (const auto& r : *slots("Shutter")) {
            const auto* fn = detail::activeFunction(*r.channel, r.value);
            if (!fn) { allClosed = false; continue; }
            if (fn->shutterOpen) { anyOpen = true; allClosed = false; }
            else if (fn->shutterClosed) { /* stays candidate */ }
            else if (fn->type == "ShutterStrobe") {
                anyStrobe = true;
                allClosed = false;
                if (fn->speedStartHz && fn->speedEndHz)
                    hz = interpEndpoints(r.value, *fn, *fn->speedStartHz,
                                         *fn->speedEndHz);
            } else {
                allClosed = false;
            }
        }
        if (allClosed) {
            out.blockers.push_back("shutter-closed");
            hardBlocked = true;
            out.knownFactorProduct = 0.0;
        } else if (anyStrobe && !anyOpen) {
            out.strobing = true;
            out.strobeHz = hz;
            detail::pushUnique(out.unknownFactors, "strobe-duty-cycle");
            if (!hz)
                out.warnings.push_back(
                    "strobing, but the definition declares no strobe speed");
        }
    }

    // Additive colour: brightest instance per component.
    std::map<std::string, int> component;
    bool hasAdditive = false;
    for (const auto& [attr, refs] : byAttribute) {
        if (attr.rfind("ColorAdd_", 0) != 0) continue;
        hasAdditive = true;
        int best = 0;
        for (const auto& r : refs) best = std::max(best, r.value);
        component[attr.substr(9)] = best;
    }
    if (hasAdditive) {
        int peak = 0;
        for (const auto& [k, v] : component) { (void)k; peak = std::max(peak, v); }
        out.knownFactorProduct *= peak / 255.0;
        if (peak == 0) { out.blockers.push_back("color-black"); hardBlocked = true; }
        auto comp = [&](const std::string& k) {
            const auto it = component.find(k);
            return it == component.end() ? 0 : it->second;
        };
        const int w = std::max({comp("W"), comp("WW"), comp("CW")});
        const int a = comp("A"), uv = comp("UV");
        out.colorRgb = std::array<int, 3>{
            detail::clamp255(comp("R") + w + a),
            detail::clamp255(comp("G") + w + a / 2),
            detail::clamp255(comp("B") + w + uv)};
    }

    // Subtractive CMY at full insertion on every component = black.
    if (slots("ColorSub_C") && slots("ColorSub_M") && slots("ColorSub_Y")) {
        auto minOf = [&](const std::string& attr) {
            int m = 255;
            for (const auto& r : *slots(attr)) m = std::min(m, r.value);
            return m;
        };
        if (minOf("ColorSub_C") == 255 && minOf("ColorSub_M") == 255 &&
            minOf("ColorSub_Y") == 255) {
            out.blockers.push_back("subtractive-black");
            hardBlocked = true;
        } else {
            detail::pushUnique(out.unknownFactors, "subtractive-transmission");
        }
    }

    // Colour wheel / iris: presence is known, transmission is not.
    out.colorWheelPresent = slots("ColorWheel") != nullptr;
    if (out.colorWheelPresent) {
        bool anyOpen = false;
        for (const auto& r : *slots("ColorWheel")) {
            const auto* fn = detail::activeFunction(*r.channel, r.value);
            if (fn && (detail::containsCi(fn->comment, "open") ||
                       detail::containsCi(fn->color, "open") ||
                       detail::containsCi(fn->color, "white")))
                anyOpen = true;
        }
        if (!anyOpen) {
            detail::pushUnique(out.unknownFactors, "color-wheel-transmission");
            out.warnings.push_back(
                "colour wheel is on a coloured/unknown slot; true colour and "
                "transmission are unknown");
        }
    }
    if (slots("Iris"))
        detail::pushUnique(out.unknownFactors, "iris-semantics");

    // Position.
    auto position = [&](const std::string& attr, std::optional<double>& pct,
                        std::optional<double>& deg) {
        const auto* refs = slots(attr);
        if (!refs || refs->empty()) return;
        const auto& r = refs->front();
        const double v = r.fineValue >= 0 ? r.value * 256.0 + r.fineValue
                                          : r.value * 257.0;
        pct = v / 65535.0 * 100.0;
        const auto* fn = detail::activeFunction(*r.channel, r.value);
        if (fn && fn->angleStartDeg && fn->angleEndDeg)
            deg = interpEndpoints(r.value, *fn, *fn->angleStartDeg,
                                  *fn->angleEndDeg);
    };
    position("Pan", out.panPercent, out.panDegrees);
    position("Tilt", out.tiltPercent, out.tiltDegrees);

    if (hardBlocked) {
        out.emitting = Emitting::No;
        out.relativeBrightness = 0.0;
    } else if (!out.unknownFactors.empty()) {
        out.emitting = out.knownFactorProduct > 0.0 ? Emitting::Yes
                                                    : Emitting::Unknown;
        // Brightness stays unknown; knownFactorProduct still reported.
    } else {
        out.relativeBrightness = std::clamp(out.knownFactorProduct, 0.0, 1.0);
        out.emitting = *out.relativeBrightness > 0.0 ? Emitting::Yes
                                                     : Emitting::Unknown;
        if (!out.hasDimmer && !hasAdditive && !out.hasShutter)
            out.warnings.push_back(
                "mode has no dimmer, shutter or additive colour; emission "
                "cannot be confirmed from values alone");
    }
    return out;
}

std::vector<std::string> OutputState::summaryLines() const {
    std::vector<std::string> lines;
    std::string head = std::string("emitting: ") + toString(emitting);
    if (relativeBrightness)
        head += ", brightness " +
                std::to_string(static_cast<int>(std::lround(*relativeBrightness * 100))) +
                "%";
    else
        head += ", brightness unknown";
    if (strobing) head += ", strobing";
    lines.push_back(head);
    for (const auto& b : blockers) lines.push_back("  blocked: " + b);
    for (const auto& u : unknownFactors) lines.push_back("  unknown factor: " + u);
    for (const auto& w : warnings) lines.push_back("  warning: " + w);
    return lines;
}

OutputDelta compareOutput(const OutputState& before, const OutputState& after) {
    OutputDelta delta;
    if (before.relativeBrightness && after.relativeBrightness)
        delta.brightnessDelta = *after.relativeBrightness - *before.relativeBrightness;
    delta.becameDark = before.emitting == Emitting::Yes &&
                       after.emitting == Emitting::No;
    delta.becameLit = before.emitting == Emitting::No &&
                      after.emitting == Emitting::Yes;
    for (const auto& b : after.blockers)
        if (!detail::contains(before.blockers, b)) delta.newBlockers.push_back(b);
    for (const auto& b : before.blockers)
        if (!detail::contains(after.blockers, b)) delta.clearedBlockers.push_back(b);
    return delta;
}

} // namespace lumen::fix6

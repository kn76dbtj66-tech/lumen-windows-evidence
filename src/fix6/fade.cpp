#include "lumen/fix6/fade.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "common.hpp"

namespace lumen::fix6 {
namespace {

bool startsWith(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

bool isContinuousAttribute(const std::string& a) {
    static const std::set<std::string> kContinuous = {
        "Dimmer", "Pan", "Tilt", "PanRotate", "TiltRotate", "Zoom", "Focus",
        "Iris", "Frost", "PrismRot", "GoboRot", "ColorTemp", "CTO", "CTC",
        "CTB", "PanTiltSpeed", "BeamAngle", "ShutterRate"};
    return kContinuous.count(a) || startsWith(a, "ColorAdd_") ||
           startsWith(a, "ColorSub_");
}
bool isSnapAttribute(const std::string& a) {
    static const std::set<std::string> kSnap = {
        "ColorWheel", "Gobo", "Prism", "AnimationWheel", "ColorPreset",
        "Macro", "EffectSelect"};
    return kSnap.count(a) > 0;
}
bool isSteppedAttribute(const std::string& a) {
    static const std::set<std::string> kStepped = {
        "Shutter", "StrobeRate", "StrobeDuration", "EffectSpeed"};
    return kStepped.count(a) > 0 || startsWith(a, "Effect");
}

} // namespace

const char* toString(FadeBehavior b) {
    switch (b) {
        case FadeBehavior::Continuous: return "continuous";
        case FadeBehavior::Stepped: return "stepped";
        case FadeBehavior::Snap: return "snap";
        case FadeBehavior::NeverFade: return "never-fade";
    }
    return "snap";
}
const char* toString(Easing e) {
    switch (e) {
        case Easing::Linear: return "linear";
        case Easing::EaseIn: return "ease-in";
        case Easing::EaseOut: return "ease-out";
        case Easing::EaseInOut: return "ease-in-out";
        case Easing::SCurve: return "s-curve";
    }
    return "linear";
}
const char* toString(SnapTiming t) {
    switch (t) {
        case SnapTiming::AtStart: return "at-start";
        case SnapTiming::AtMiddle: return "at-middle";
        case SnapTiming::AtEnd: return "at-end";
    }
    return "at-middle";
}

FadeBehavior classifyFade(const fixtures::Channel& channel) {
    if (channel.isFine()) return FadeBehavior::Continuous;
    const std::string& a = channel.attribute;
    bool allMaintenance = !channel.functions.empty();
    bool anyWheelSlot = false;
    for (const auto& fn : channel.functions) {
        if (fn.type != "Maintenance" && fn.type != "NoFunction")
            allMaintenance = false;
        if (fn.type == "WheelSlot" || fn.type == "WheelShake") anyWheelSlot = true;
    }
    if (a == "Maintenance" || a == "Control" || allMaintenance)
        return FadeBehavior::NeverFade;
    if (channel.constant) return FadeBehavior::NeverFade;
    if (isSnapAttribute(a) || anyWheelSlot) return FadeBehavior::Snap;
    if (isSteppedAttribute(a)) return FadeBehavior::Stepped;
    if (isContinuousAttribute(a)) return FadeBehavior::Continuous;
    return FadeBehavior::Snap; // unknown: conservative
}

std::vector<ChannelFadeAdvice> fadeAdvice(const FixtureDefinition& def,
                                          std::size_t modeIndex) {
    std::vector<ChannelFadeAdvice> out;
    if (modeIndex >= def.modes.size()) return out;
    const auto& mode = def.modes[modeIndex];
    for (std::size_t s = 0; s < mode.channels.size(); ++s) {
        if (!mode.channels[s]) continue;
        const auto* ch = def.channel(*mode.channels[s]);
        if (!ch) continue;
        ChannelFadeAdvice advice;
        advice.slot = static_cast<int>(s) + 1;
        advice.channelKey = ch->key;
        advice.attribute = ch->attribute;
        advice.behavior = classifyFade(*ch);
        switch (advice.behavior) {
            case FadeBehavior::Continuous:
                advice.reason = ch->isFine() ? "fine channel rides its coarse channel"
                                             : "continuous attribute";
                break;
            case FadeBehavior::Stepped:
                advice.reason = "banded function ranges; hold range centres";
                break;
            case FadeBehavior::Snap:
                advice.reason = isSnapAttribute(ch->attribute)
                                    ? "discrete selection; sweeping shows intermediates"
                                    : "unmodelled attribute; snap is the safe choice";
                break;
            case FadeBehavior::NeverFade:
                advice.reason = "maintenance/control/constant; a fade must not move it";
                break;
        }
        out.push_back(advice);
    }
    return out;
}

double easingValue(Easing easing, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (easing) {
        case Easing::Linear: return t;
        case Easing::EaseIn: return t * t;
        case Easing::EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
        case Easing::EaseInOut:
            return t < 0.5 ? 2.0 * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 2) / 2.0;
        case Easing::SCurve: return t * t * (3.0 - 2.0 * t);
    }
    return t;
}

int interpolateValue(int from, int to, double t, Easing easing) {
    from = detail::clamp255(from);
    to = detail::clamp255(to);
    const double v = from + (to - from) * easingValue(easing, t);
    return detail::clamp255(static_cast<int>(std::lround(v)));
}

std::optional<FadePlan> planFade(const FixtureDefinition& def, std::size_t modeIndex,
                                 const std::vector<int>& from,
                                 const std::vector<int>& to,
                                 const FadeOptions& options) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const auto& mode = def.modes[modeIndex];
    const int footprint = mode.footprint();
    if (static_cast<int>(from.size()) != footprint ||
        static_cast<int>(to.size()) != footprint)
        return std::nullopt;
    if (options.durationMs < 0 || options.fps < 1 || options.fps > 120)
        return std::nullopt;

    FadePlan plan;
    plan.modeName = mode.name;
    plan.footprint = footprint;
    plan.durationMs = options.durationMs;
    plan.behaviors.assign(footprint, FadeBehavior::Snap);
    std::vector<const fixtures::Channel*> channels(footprint, nullptr);
    std::map<std::string, int> slotByKey;
    for (int s = 0; s < footprint; ++s) {
        if (!mode.channels[s]) continue;
        channels[s] = def.channel(*mode.channels[s]);
        if (channels[s]) {
            plan.behaviors[s] = classifyFade(*channels[s]);
            slotByKey[channels[s]->key] = s;
        }
    }
    // Coarse slot -> fine slot (first fine alias present in the mode).
    std::map<int, int> fineOf;
    std::set<int> fineSlots;
    for (int s = 0; s < footprint; ++s) {
        if (!channels[s] || !channels[s]->isFine()) continue;
        const auto it = slotByKey.find(channels[s]->fineOf);
        if (it != slotByKey.end()) {
            fineOf[it->second] = s;
            fineSlots.insert(s);
        }
    }
    for (int s = 0; s < footprint; ++s)
        if (plan.behaviors[s] == FadeBehavior::NeverFade &&
            detail::clamp255(from[s]) != detail::clamp255(to[s])) {
            plan.heldSlots.push_back(s + 1);
            plan.warnings.push_back(
                "slot " + std::to_string(s + 1) + " (" +
                (channels[s] ? channels[s]->key : std::string("?")) +
                ") is never-fade; target value not applied");
        }

    const double snapAt = options.snapTiming == SnapTiming::AtStart ? 0.0
                          : options.snapTiming == SnapTiming::AtEnd ? 1.0 : 0.5;
    const int frameCount =
        options.durationMs == 0
            ? 1
            : std::max(2, static_cast<int>(std::lround(
                              options.durationMs * options.fps / 1000.0)) + 1);
    for (int f = 0; f < frameCount; ++f) {
        FadeFrame frame;
        frame.t = frameCount == 1 ? 1.0 : static_cast<double>(f) / (frameCount - 1);
        frame.timeMs = static_cast<int>(std::lround(frame.t * options.durationMs));
        frame.values.assign(footprint, -1);
        const double eased = easingValue(options.easing, frame.t);
        for (int s = 0; s < footprint; ++s) {
            if (!channels[s]) continue;
            if (fineSlots.count(s)) continue; // written with its coarse slot
            const int a = detail::clamp255(from[s]);
            const int b = detail::clamp255(to[s]);
            int value = a;
            switch (plan.behaviors[s]) {
                case FadeBehavior::NeverFade: value = a; break;
                case FadeBehavior::Snap:
                    value = frame.t >= snapAt ? b : a;
                    if (frameCount == 1) value = b;
                    break;
                case FadeBehavior::Continuous: {
                    const auto fit = fineOf.find(s);
                    if (fit != fineOf.end()) {
                        const int a16 = a * 256 + detail::clamp255(from[fit->second]);
                        const int b16 = b * 256 + detail::clamp255(to[fit->second]);
                        const int v16 = static_cast<int>(
                            std::lround(a16 + (b16 - a16) * eased));
                        value = std::clamp(v16, 0, 65535) >> 8;
                        frame.values[fit->second] = std::clamp(v16, 0, 65535) & 0xFF;
                    } else {
                        value = interpolateValue(a, b, frame.t, options.easing);
                    }
                    if (options.dipToBlack && channels[s]->attribute == "Dimmer") {
                        const double dip = 1.0 - std::sin(frame.t * 3.141592653589793);
                        value = detail::clamp255(
                            static_cast<int>(std::lround(value * dip)));
                        if (frame.t == 0.0) value = a;
                        if (frame.t == 1.0) value = b;
                    }
                    break;
                }
                case FadeBehavior::Stepped: {
                    if (frame.t == 0.0) value = a;
                    else if (frame.t == 1.0) value = b;
                    else {
                        const int raw = interpolateValue(a, b, frame.t, options.easing);
                        const auto* fn = detail::activeFunction(*channels[s], raw);
                        value = fn ? (fn->dmxRange[0] + fn->dmxRange[1]) / 2 : raw;
                    }
                    break;
                }
            }
            frame.values[s] = value;
        }
        // Fine slots whose coarse partner is absent: interpolate alone.
        for (int s = 0; s < footprint; ++s)
            if (channels[s] && frame.values[s] < 0)
                frame.values[s] = interpolateValue(from[s], to[s], frame.t,
                                                   options.easing);
        plan.frames.push_back(frame);
    }

    for (std::size_t f = 1; f < plan.frames.size(); ++f)
        for (int s = 0; s < footprint; ++s) {
            const int prev = plan.frames[f - 1].values[s];
            const int cur = plan.frames[f].values[s];
            if (prev >= 0 && cur >= 0)
                plan.maxStepPerFrame =
                    std::max(plan.maxStepPerFrame, std::abs(cur - prev));
        }

    // Hazardous intermediates: maintenance / strobe ranges neither
    // endpoint occupies, entered by an intermediate frame.
    auto inHazardRange = [](const fixtures::Channel& ch, int v) {
        const auto* fn = detail::activeFunction(ch, v);
        if (!fn) return false;
        if (fn->type == "Maintenance") return true;
        return fn->type == "ShutterStrobe" && !fn->shutterOpen &&
               !fn->shutterClosed;
    };
    for (int s = 0; s < footprint; ++s) {
        if (!channels[s] || plan.behaviors[s] == FadeBehavior::NeverFade) continue;
        if (inHazardRange(*channels[s], detail::clamp255(from[s])) ||
            inHazardRange(*channels[s], detail::clamp255(to[s])))
            continue; // endpoint already there: the operator asked for it
        for (std::size_t f = 1; f + 1 < plan.frames.size(); ++f) {
            if (inHazardRange(*channels[s], plan.frames[f].values[s])) {
                plan.hazardousSlots.push_back(s + 1);
                plan.warnings.push_back(
                    "fade passes through a maintenance/strobe range on slot " +
                    std::to_string(s + 1) + " (" + channels[s]->key +
                    "); consider snap or dip-to-black");
                break;
            }
        }
    }
    return plan;
}

std::vector<std::string> FadePlan::summaryLines() const {
    std::vector<std::string> lines;
    lines.push_back(modeName + " fade " + std::to_string(durationMs) + " ms, " +
                    std::to_string(frames.size()) + " frames, max step " +
                    std::to_string(maxStepPerFrame));
    for (const auto& w : warnings) lines.push_back("  warning: " + w);
    return lines;
}

} // namespace lumen::fix6

// Multi-source frame merge for one personality (see frame_merge.hpp).
#include "lumen/fix7/frame_merge.hpp"

#include <algorithm>
#include <cmath>

#include "common.hpp"
#include "lumen/fix7/dependencies.hpp"

namespace lumen::fix7 {
namespace {

using detail::channelAt;

struct Contender {
    const MergeSource* source;
    int value;
};

} // namespace

const char* toString(MergePolicy policy) {
    switch (policy) {
        case MergePolicy::Htp: return "HTP";
        case MergePolicy::Ltp: return "LTP";
        case MergePolicy::Priority: return "priority";
        case MergePolicy::Guarded: return "guarded";
        case MergePolicy::Held: return "held";
    }
    return "LTP";
}

MergePolicy mergePolicyFor(const std::string& attribute) {
    switch (attributeFamily(attribute)) {
        case AttributeFamily::Intensity:
        case AttributeFamily::AdditiveColor:
            return MergePolicy::Htp;
        case AttributeFamily::Shutter:
        case AttributeFamily::ColorWheel:
        case AttributeFamily::Gobo:
            return MergePolicy::Priority;
        case AttributeFamily::Maintenance:
            return MergePolicy::Guarded;
        default:
            return MergePolicy::Ltp;
    }
}

std::vector<std::optional<int>> MergeResult::frame() const {
    std::vector<std::optional<int>> out;
    out.reserve(slots.size());
    for (const auto& s : slots) out.push_back(s.value);
    return out;
}

std::optional<MergeResult> mergeFrame(const FixtureDefinition& def, std::size_t modeIndex,
                                      const std::vector<MergeSource>& sources,
                                      const MergeOptions& options,
                                      const std::vector<std::optional<int>>* previous) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    if (std::isnan(options.grandMaster) || options.grandMaster < 0.0 ||
        options.grandMaster > 1.0)
        return std::nullopt;
    const fixtures::Mode& mode = def.modes[modeIndex];
    const int footprint = mode.footprint();
    if (previous && static_cast<int>(previous->size()) != footprint) return std::nullopt;
    if (options.freeze && !previous) return std::nullopt;

    MergeResult result;
    result.modeName = mode.name;

    std::vector<const MergeSource*> usable;
    for (const auto& s : sources) {
        if (!s.enabled) continue;
        if (static_cast<int>(s.values.size()) != footprint) {
            result.warnings.push_back("source '" + s.name + "' ignored: " +
                                      std::to_string(s.values.size()) +
                                      " values for a " + std::to_string(footprint) +
                                      "-slot mode");
            continue;
        }
        usable.push_back(&s);
    }

    // Slot skeleton first so fine slots can be filled from their coarse win.
    result.slots.resize(static_cast<std::size_t>(footprint));
    for (int slot = 1; slot <= footprint; ++slot) {
        MergedSlot& ms = result.slots[static_cast<std::size_t>(slot - 1)];
        ms.slot = slot;
        if (const auto* ch = channelAt(def, mode, slot)) {
            ms.channelKey = ch->key;
            ms.attribute = ch->attribute;
            ms.policy = mergePolicyFor(ch->attribute);
        }
    }

    if (options.freeze) {
        for (int slot = 1; slot <= footprint; ++slot) {
            MergedSlot& ms = result.slots[static_cast<std::size_t>(slot - 1)];
            ms.value = (*previous)[static_cast<std::size_t>(slot - 1)];
            ms.source = "freeze";
            ms.policy = MergePolicy::Held;
            ms.reason = "output frozen; previous frame held verbatim";
        }
        return result;
    }

    auto contendersFor = [&](int slot) {
        std::vector<Contender> out;
        for (const MergeSource* s : usable) {
            auto v = s->values[static_cast<std::size_t>(slot - 1)];
            if (!v) continue;
            int value = *v;
            if (value < 0 || value > 255) {
                result.warnings.push_back("source '" + s->name + "' slot " +
                                          std::to_string(slot) + " value " +
                                          std::to_string(value) + " clamped to 0..255");
                value = std::clamp(value, 0, 255);
            }
            out.push_back({s, value});
        }
        return out;
    };

    // Parked value for a guarded slot nobody may drive: previous frame if
    // known, else the channel's declared default, else unknown -- never a
    // guessed "safe" number.
    auto parkedValue = [&](int slot, const fixtures::Channel& ch,
                           std::string& why) -> std::optional<int> {
        if (previous && (*previous)[static_cast<std::size_t>(slot - 1)]) {
            why = "guarded slot held at previous value (maintenance not enabled)";
            return (*previous)[static_cast<std::size_t>(slot - 1)];
        }
        if (ch.defaultValue) {
            why = "guarded slot parked at declared default (maintenance not enabled)";
            return ch.defaultValue;
        }
        why = "guarded slot unknown: no previous value or declared default, and "
              "maintenance is not enabled";
        return std::nullopt;
    };

    for (int slot = 1; slot <= footprint; ++slot) {
        const auto* ch = channelAt(def, mode, slot);
        MergedSlot& ms = result.slots[static_cast<std::size_t>(slot - 1)];
        if (!ch) {
            ms.reason = "empty slot";
            continue;
        }
        if (ch->isFine()) continue; // filled with its coarse slot below
        const MergePolicy policy = ms.policy;
        const auto contenders = contendersFor(slot);

        const Contender* winner = nullptr;
        if (policy == MergePolicy::Guarded && !options.maintenanceEnabled) {
            std::string why;
            ms.value = parkedValue(slot, *ch, why);
            ms.policy = MergePolicy::Held;
            ms.reason = why;
            if (!contenders.empty())
                result.warnings.push_back(
                    "slot " + std::to_string(slot) + " (" + ms.attribute + "): " +
                    std::to_string(contenders.size()) +
                    " source(s) tried to drive a guarded channel; refused");
        } else if (contenders.empty()) {
            if (policy == MergePolicy::Guarded) {
                std::string why;
                ms.value = parkedValue(slot, *ch, why);
                ms.policy = MergePolicy::Held;
                ms.reason = why;
            } else {
                ms.reason = "no source has an opinion";
            }
        } else {
            winner = &contenders.front();
            for (const auto& c : contenders) {
                bool better = false;
                switch (policy) {
                    case MergePolicy::Htp:
                        better = c.value > winner->value ||
                                 (c.value == winner->value &&
                                  c.source->priority > winner->source->priority);
                        break;
                    case MergePolicy::Ltp:
                        better = c.source->timestampMs > winner->source->timestampMs ||
                                 (c.source->timestampMs == winner->source->timestampMs &&
                                  c.source->priority > winner->source->priority);
                        break;
                    case MergePolicy::Priority:
                    case MergePolicy::Guarded:
                        better = c.source->priority > winner->source->priority ||
                                 (c.source->priority == winner->source->priority &&
                                  c.source->timestampMs > winner->source->timestampMs);
                        break;
                    case MergePolicy::Held:
                        break;
                }
                if (better) winner = &c;
            }
            ms.value = winner->value;
            ms.source = winner->source->name;
            ms.reason = std::string(toString(policy)) + " winner '" + winner->source->name +
                        "' (priority " + std::to_string(winner->source->priority) +
                        ", t=" + std::to_string(winner->source->timestampMs) + "ms)";

            // Stepped/priority disagreement is a conflict worth surfacing
            // even though the policy resolved it deterministically.
            if (policy == MergePolicy::Priority || policy == MergePolicy::Guarded) {
                std::string others;
                for (const auto& c : contenders)
                    if (&c != winner && c.value != winner->value)
                        others += (others.empty() ? "" : ", ") + c.source->name + "=" +
                                  std::to_string(c.value);
                if (!others.empty())
                    result.conflicts.push_back(
                        {slot, ms.attribute,
                         "'" + winner->source->name + "'=" +
                             std::to_string(winner->value) + " won over " + others +
                             " by " + toString(policy)});
            }
            if (policy == MergePolicy::Ltp) {
                for (const auto& c : contenders)
                    if (&c != winner && c.value != winner->value &&
                        c.source->timestampMs == winner->source->timestampMs &&
                        c.source->priority == winner->source->priority)
                        result.conflicts.push_back(
                            {slot, ms.attribute,
                             "exact LTP tie between '" + winner->source->name +
                                 "' and '" + c.source->name +
                                 "'; first declared source kept"});
            }
        }

        // Fine slots ride with the coarse winner.
        for (int fineSlot = 1; fineSlot <= footprint; ++fineSlot) {
            const auto* fineCh = channelAt(def, mode, fineSlot);
            if (!fineCh || !fineCh->isFine() || fineCh->fineOf != ch->key) continue;
            MergedSlot& fs = result.slots[static_cast<std::size_t>(fineSlot - 1)];
            fs.policy = policy;
            if (winner) {
                auto fv = winner->source->values[static_cast<std::size_t>(fineSlot - 1)];
                if (fv) {
                    fs.value = std::clamp(*fv, 0, 255);
                    fs.source = winner->source->name;
                    fs.reason = "fine part supplied by coarse winner '" +
                                winner->source->name + "'";
                } else {
                    fs.reason = "coarse winner '" + winner->source->name +
                                "' has no fine value; left unknown, not borrowed";
                    result.warnings.push_back("slot " + std::to_string(fineSlot) +
                                              ": fine value unknown (winner '" +
                                              winner->source->name + "' did not supply it)");
                }
            } else if (ms.policy == MergePolicy::Held && previous) {
                fs.value = (*previous)[static_cast<std::size_t>(fineSlot - 1)];
                fs.policy = MergePolicy::Held;
                fs.reason = "held with its coarse slot";
            } else {
                fs.reason = "no coarse winner to supply the fine part";
            }
        }
    }

    // Grand master: dimmer only, after HTP.
    if (options.grandMaster < 1.0)
        for (auto& ms : result.slots)
            if (ms.attribute == "Dimmer" && ms.value) {
                ms.value = static_cast<int>(std::lround(*ms.value * options.grandMaster));
                ms.reason += "; grand master " +
                             std::to_string(static_cast<int>(options.grandMaster * 100)) +
                             "% applied";
            }

    // Blackout last: dimmer to 0, shutter closed when a closed range is
    // declared; position/colour untouched so the look returns intact.
    if (options.blackout) {
        bool shutterHandled = false, hasShutter = false;
        for (int slot = 1; slot <= footprint; ++slot) {
            const auto* ch = channelAt(def, mode, slot);
            if (!ch || ch->isFine()) continue;
            MergedSlot& ms = result.slots[static_cast<std::size_t>(slot - 1)];
            if (ms.attribute == "Dimmer") {
                ms.value = 0;
                ms.source = "blackout";
                ms.reason = "blackout: dimmer forced to 0";
            }
            if (ms.attribute == "Shutter") {
                hasShutter = true;
                for (const auto& fn : ch->functions)
                    if (fn.shutterClosed) {
                        ms.value = (fn.dmxRange[0] + fn.dmxRange[1]) / 2;
                        ms.source = "blackout";
                        ms.reason = "blackout: shutter closed (centre of declared "
                                    "closed range)";
                        shutterHandled = true;
                        break;
                    }
            }
        }
        if (hasShutter && !shutterHandled)
            result.warnings.push_back(
                "blackout: shutter has no declared closed range; dimmer only");
    }
    return result;
}

} // namespace lumen::fix7

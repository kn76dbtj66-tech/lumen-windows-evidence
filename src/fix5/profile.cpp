#include "lumen/fix5/profile.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "common.hpp"
#include "lumen/fix5/substitution.hpp" // canonicalAttribute

namespace lumen::fix5 {
namespace {

bool isOpenSlot(const fixtures::ChannelFunction& fn) {
    return detail::containsCi(fn.comment, "open") ||
           detail::equalCi(fn.color, "white") || detail::equalCi(fn.color, "open") ||
           detail::equalCi(fn.comment, "white");
}

const fixtures::ChannelFunction* shutterRange(const fixtures::Channel& ch, bool open) {
    for (const auto& fn : ch.functions)
        if (open ? fn.shutterOpen : fn.shutterClosed) return &fn;
    return nullptr;
}
const fixtures::ChannelFunction* functionOfType(const fixtures::Channel& ch,
                                                const std::string& type) {
    for (const auto& fn : ch.functions)
        if (fn.type == type) return &fn;
    return nullptr;
}
int midOf(const fixtures::ChannelFunction& fn) {
    return detail::clamp255((fn.dmxRange[0] + fn.dmxRange[1]) / 2);
}

} // namespace

std::vector<WheelInventory> wheelInventory(const FixtureDefinition& def) {
    std::map<std::string, std::map<int, WheelSlot>> byWheel;
    for (const auto& [key, ch] : def.channels) {
        (void)key;
        for (const auto& fn : ch.functions) {
            if (fn.wheel.empty() || !fn.slotNumber) continue;
            WheelSlot slot;
            slot.wheel = fn.wheel;
            slot.slotNumber = *fn.slotNumber;
            slot.rangeLo = detail::clamp255(std::min(fn.dmxRange[0], fn.dmxRange[1]));
            slot.rangeHi = detail::clamp255(std::max(fn.dmxRange[0], fn.dmxRange[1]));
            slot.color = fn.color;
            slot.comment = fn.comment;
            slot.isOpen = isOpenSlot(fn);
            auto& slots = byWheel[fn.wheel];
            const auto it = slots.find(slot.slotNumber);
            // Duplicate declarations: keep the widest range (most evidence).
            if (it == slots.end() ||
                slot.rangeHi - slot.rangeLo > it->second.rangeHi - it->second.rangeLo)
                slots[slot.slotNumber] = slot;
        }
    }
    std::vector<WheelInventory> out;
    for (auto& [wheel, slots] : byWheel) {
        WheelInventory inv;
        inv.wheel = wheel;
        int lo = 0, hi = 0;
        bool first = true;
        for (auto& [num, slot] : slots) {
            inv.slots.push_back(slot);
            inv.hasOpenSlot = inv.hasOpenSlot || slot.isOpen;
            if (first) { lo = hi = num; first = false; }
            lo = std::min(lo, num);
            hi = std::max(hi, num);
        }
        for (int n = lo; n <= hi; ++n)
            if (!slots.count(n)) inv.missingSlotNumbers.push_back(n);
        out.push_back(std::move(inv));
    }
    return out; // std::map order: sorted by wheel name
}

std::optional<WheelSlot> wheelSlotForColor(const FixtureDefinition& def,
                                           const std::string& wheel,
                                           const std::string& color) {
    for (const auto& inv : wheelInventory(def)) {
        if (!detail::equalCi(inv.wheel, wheel)) continue;
        for (const auto& slot : inv.slots)
            if (!slot.color.empty() && detail::equalCi(slot.color, color)) return slot;
    }
    return std::nullopt;
}

const char* toString(PresetKind kind) {
    switch (kind) {
        case PresetKind::Home: return "home";
        case PresetKind::Blackout: return "blackout";
        case PresetKind::Highlight: return "highlight";
    }
    return "home";
}

const char* toString(CommandSafety safety) {
    switch (safety) {
        case CommandSafety::Safe: return "safe";
        case CommandSafety::Caution: return "caution";
        case CommandSafety::Hazardous: return "hazardous";
    }
    return "caution";
}

std::optional<ValuePlan> valuePlan(const FixtureDefinition& def, std::size_t modeIndex,
                                   PresetKind kind) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const auto& mode = def.modes[modeIndex];
    ValuePlan plan;
    plan.kind = kind;
    plan.modeName = mode.name;

    for (std::size_t i = 0; i < mode.channels.size(); ++i) {
        if (!mode.channels[i]) continue;
        const auto* ch = def.channel(*mode.channels[i]);
        if (!ch) {
            plan.cautions.push_back("slot " + std::to_string(i + 1) + " names undefined channel '" +
                                    *mode.channels[i] + "'; no value planned");
            continue;
        }
        SlotValue sv;
        sv.slot = static_cast<int>(i) + 1;
        sv.channelKey = ch->key;
        sv.attribute = ch->attribute;
        const std::string attr = canonicalAttribute(ch->attribute);

        if (ch->isFine()) {
            // Fine of a centred coarse (pan/tilt) is 0, giving exactly the
            // 16-bit centre; other fine channels follow their coarse to 0
            // unless a default is declared.
            sv.value = ch->defaultValue ? detail::clamp255(*ch->defaultValue) : 0;
            sv.reason = ch->defaultValue ? "declared default" : "fine channel at 0";
            plan.values.push_back(std::move(sv));
            continue;
        }

        auto set = [&](int value, bool known, std::string reason) {
            sv.value = detail::clamp255(value);
            sv.known = known;
            sv.reason = std::move(reason);
        };
        const bool maintenanceLike =
            functionOfType(*ch, "Maintenance") || functionOfType(*ch, "NoFunction") ||
            attr == "Maintenance";
        if (maintenanceLike && attr != "Dimmer" && attr != "Shutter") {
            if (const auto* fn = functionOfType(*ch, "NoFunction"))
                set(midOf(*fn), true, "parked in declared NoFunction range");
            else if (ch->defaultValue)
                set(*ch->defaultValue, true, "declared default (maintenance channel)");
            else {
                set(0, false, "maintenance channel without declared safe range");
                plan.cautions.push_back("channel '" + ch->key +
                                        "' is maintenance-like with no declared "
                                        "NoFunction range or default; value is a "
                                        "placeholder, verify before output");
            }
        } else if (attr == "Dimmer") {
            if (kind == PresetKind::Highlight) set(255, true, "highlight: dimmer full");
            else set(0, true, kind == PresetKind::Blackout ? "blackout: dimmer 0"
                                                            : "home: dimmer 0");
        } else if (attr == "Shutter") {
            const bool wantOpen = kind != PresetKind::Blackout;
            if (const auto* fn = shutterRange(*ch, wantOpen))
                set(midOf(*fn), true,
                    wantOpen ? "declared shutter-open range" : "declared shutter-closed range");
            else if (ch->defaultValue)
                set(*ch->defaultValue, true, "declared default (no shutter range declared)");
            else {
                set(0, false, "no shutter range or default declared");
                plan.cautions.push_back("shutter channel '" + ch->key +
                                        "' declares no " +
                                        (wantOpen ? "open" : "closed") +
                                        " range; value is a placeholder");
            }
        } else if (attr == "Pan" || attr == "Tilt") {
            set(128, true, "centred (fine channel 0 = exact 16-bit centre)");
        } else if (kind == PresetKind::Highlight &&
                   attr.rfind("ColorAdd_", 0) == 0) {
            set(255, true, "highlight: additive colour full");
        } else if (ch->defaultValue) {
            set(*ch->defaultValue, true, "declared default");
        } else {
            set(0, true, "home default 0 (no declared default)");
        }
        plan.values.push_back(std::move(sv));
    }
    return plan;
}

std::vector<MaintenanceCommand> maintenanceCommands(const FixtureDefinition& def) {
    std::vector<MaintenanceCommand> out;
    for (const auto& [key, ch] : def.channels) {
        for (const auto& fn : ch.functions) {
            if (fn.type == "NoFunction") continue; // explicitly not a command
            const std::string text = fn.comment + " " + fn.type;
            const bool named = detail::containsCi(text, "reset") ||
                               detail::containsCi(text, "lamp") ||
                               detail::containsCi(text, "fan") ||
                               detail::containsCi(text, "display");
            if (fn.type != "Maintenance" && !named) continue;
            MaintenanceCommand cmd;
            cmd.channelKey = key;
            cmd.label = detail::trim(fn.comment).empty() ? fn.type : fn.comment;
            cmd.rangeLo = detail::clamp255(std::min(fn.dmxRange[0], fn.dmxRange[1]));
            cmd.rangeHi = detail::clamp255(std::max(fn.dmxRange[0], fn.dmxRange[1]));
            cmd.midValue = (cmd.rangeLo + cmd.rangeHi) / 2;
            if (detail::containsCi(text, "lamp")) {
                cmd.safety = CommandSafety::Hazardous;
                cmd.suggestedHoldMs = 5000;
                cmd.caution = "lamp strike/off can damage the lamp and blacks out "
                              "the fixture; require explicit confirmation";
            } else if (detail::containsCi(text, "reset")) {
                cmd.safety = CommandSafety::Caution;
                cmd.suggestedHoldMs = 3000;
                cmd.caution = "reset moves the fixture to home and may take "
                              "seconds; never during a cue";
            } else if (detail::containsCi(text, "fan") ||
                       detail::containsCi(text, "display")) {
                cmd.safety = CommandSafety::Safe;
                cmd.suggestedHoldMs = 500;
                cmd.caution = "cosmetic/thermal setting; still confirm on the rig";
            } else {
                cmd.safety = CommandSafety::Caution;
                cmd.suggestedHoldMs = 1000;
                cmd.caution = "unclassified maintenance function; treat as caution";
            }
            out.push_back(std::move(cmd));
        }
    }
    std::sort(out.begin(), out.end(),
              [](const MaintenanceCommand& a, const MaintenanceCommand& b) {
                  if (a.channelKey != b.channelKey) return a.channelKey < b.channelKey;
                  return a.rangeLo < b.rangeLo;
              });
    return out;
}

OperationalProfile operationalProfile(const FixtureDefinition& def) {
    OperationalProfile p;
    p.displayName = def.displayName();
    p.distinctAttributes = def.distinctAttributes();
    std::sort(p.distinctAttributes.begin(), p.distinctAttributes.end());
    p.wheels = wheelInventory(def);
    p.commands = maintenanceCommands(def);
    p.modeCount = static_cast<int>(def.modes.size());
    p.minFootprint = def.minFootprint();
    p.maxFootprint = def.maxFootprint();
    bool hasPan = false, hasTilt = false;
    for (const auto& attr : p.distinctAttributes) {
        const std::string canon = canonicalAttribute(attr);
        if (canon == "Dimmer") p.hasDimmer = true;
        if (canon == "Shutter") p.hasShutter = true;
        if (canon == "Pan") hasPan = true;
        if (canon == "Tilt") hasTilt = true;
        if (canon.rfind("ColorAdd_", 0) == 0) p.hasAdditiveColor = true;
        if (canon == "ColorWheel") p.hasColorWheel = true;
    }
    p.hasPanTilt = hasPan && hasTilt;
    if (hasPan != hasTilt)
        p.cautions.push_back("only one of Pan/Tilt is present; position control is partial");
    for (const auto& [key, ch] : def.channels) {
        if (canonicalAttribute(ch.attribute) != "Shutter" || ch.isFine()) continue;
        if (!shutterRange(ch, true))
            p.cautions.push_back("shutter channel '" + key + "' declares no open range");
        if (!shutterRange(ch, false))
            p.cautions.push_back("shutter channel '" + key +
                                 "' declares no closed range; blackout relies on the dimmer");
    }
    for (const auto& inv : p.wheels)
        if (!inv.missingSlotNumbers.empty())
            p.cautions.push_back("wheel '" + inv.wheel + "' is missing slot number(s)");
    if (!p.hasDimmer && !def.channels.empty())
        p.cautions.push_back("no Dimmer attribute; intensity control may be via shutter only");
    return p;
}

} // namespace lumen::fix5

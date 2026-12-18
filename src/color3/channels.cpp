#include "lumen/color3/channels.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::color3 {
namespace {
double sane(double v, double fb = 0) { return std::isfinite(v) ? v : fb; }
std::uint8_t toByte(double v01) {
    return static_cast<std::uint8_t>(std::lround(color::clamp01(sane(v01)) * 255.0));
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
ChannelDef ch(ChannelRole r, const char* name, int bits = 8, double def = 0) {
    return {r, name, bits, def};
}
const char* emitterNameForRole(ChannelRole r) {
    switch (r) {
        case ChannelRole::Red: return "Red";
        case ChannelRole::Green: return "Green";
        case ChannelRole::Blue: return "Blue";
        case ChannelRole::White: return "White";
        case ChannelRole::Amber: return "Amber";
        case ChannelRole::Cyan: return "Cyan";
        case ChannelRole::Lime: return "Lime";
        case ChannelRole::Uv: return "UV";
        default: return "";
    }
}
} // namespace

const char* channelRoleName(ChannelRole r) {
    switch (r) {
        case ChannelRole::Dimmer: return "Dimmer";
        case ChannelRole::DimmerFine: return "Dimmer fine";
        case ChannelRole::Red: return "Red";
        case ChannelRole::Green: return "Green";
        case ChannelRole::Blue: return "Blue";
        case ChannelRole::White: return "White";
        case ChannelRole::Amber: return "Amber";
        case ChannelRole::Cyan: return "Cyan";
        case ChannelRole::Lime: return "Lime";
        case ChannelRole::Uv: return "UV";
        case ChannelRole::CyanFlag: return "Cyan flag";
        case ChannelRole::MagentaFlag: return "Magenta flag";
        case ChannelRole::YellowFlag: return "Yellow flag";
        case ChannelRole::Cto: return "CTO";
        case ChannelRole::Ctb: return "CTB";
        case ChannelRole::ColorWheel: return "Color wheel";
        case ChannelRole::Hue: return "Hue";
        case ChannelRole::Saturation: return "Saturation";
        case ChannelRole::XChromaticity: return "CIE x";
        case ChannelRole::YChromaticity: return "CIE y";
        case ChannelRole::Kelvin: return "Kelvin";
        case ChannelRole::Strobe: return "Strobe";
        case ChannelRole::Other: return "Other";
    }
    return "?";
}
std::optional<ChannelRole> channelRoleFromName(const std::string& name) {
    const std::string n = lower(name);
    using R = ChannelRole;
    if (n == "dimmer" || n == "intensity" || n == "master") return R::Dimmer;
    if (n == "dimmer fine" || n == "dimmerfine") return R::DimmerFine;
    if (n == "red" || n == "r") return R::Red;
    if (n == "green" || n == "g") return R::Green;
    if (n == "blue" || n == "b") return R::Blue;
    if (n == "white" || n == "w") return R::White;
    if (n == "amber" || n == "a") return R::Amber;
    if (n == "cyan" || n == "c") return R::Cyan;
    if (n == "lime" || n == "l") return R::Lime;
    if (n == "uv" || n == "ultraviolet") return R::Uv;
    if (n == "cyan flag" || n == "cmy cyan") return R::CyanFlag;
    if (n == "magenta flag" || n == "magenta" || n == "m") return R::MagentaFlag;
    if (n == "yellow flag" || n == "yellow" || n == "y") return R::YellowFlag;
    if (n == "cto") return R::Cto;
    if (n == "ctb") return R::Ctb;
    if (n == "color wheel" || n == "colour wheel" || n == "wheel") return R::ColorWheel;
    if (n == "hue" || n == "h") return R::Hue;
    if (n == "saturation" || n == "sat" || n == "s") return R::Saturation;
    if (n == "cie x" || n == "x") return R::XChromaticity;
    if (n == "cie y") return R::YChromaticity;
    if (n == "kelvin" || n == "cct" || n == "temperature") return R::Kelvin;
    if (n == "strobe" || n == "shutter") return R::Strobe;
    return std::nullopt;
}

int FixtureLayout::indexOf(ChannelRole r) const {
    for (std::size_t i = 0; i < channels.size(); ++i)
        if (channels[i].role == r) return static_cast<int>(i);
    return -1;
}
FixtureLayout layoutRgb() {
    return {"RGB", {ch(ChannelRole::Red, "Red"), ch(ChannelRole::Green, "Green"),
                    ch(ChannelRole::Blue, "Blue")}};
}
FixtureLayout layoutRgbw() {
    auto l = layoutRgb(); l.name = "RGBW";
    l.channels.push_back(ch(ChannelRole::White, "White"));
    return l;
}
FixtureLayout layoutRgbaw() {
    return {"RGBAW", {ch(ChannelRole::Red, "Red"), ch(ChannelRole::Green, "Green"),
                      ch(ChannelRole::Blue, "Blue"), ch(ChannelRole::Amber, "Amber"),
                      ch(ChannelRole::White, "White")}};
}
FixtureLayout layoutRgbawc() {
    auto l = layoutRgbaw(); l.name = "RGBAWC";
    l.channels.push_back(ch(ChannelRole::Cyan, "Cyan"));
    return l;
}
FixtureLayout layoutDimmerRgb16() {
    return {"Dimmer+RGB16",
            {ch(ChannelRole::Dimmer, "Dimmer", 16), ch(ChannelRole::Other, "Dimmer fine"),
             ch(ChannelRole::Red, "Red", 16), ch(ChannelRole::Other, "Red fine"),
             ch(ChannelRole::Green, "Green", 16), ch(ChannelRole::Other, "Green fine"),
             ch(ChannelRole::Blue, "Blue", 16), ch(ChannelRole::Other, "Blue fine")}};
}
FixtureLayout layoutCmyCto() {
    return {"Dimmer+CMY+CTO",
            {ch(ChannelRole::Dimmer, "Dimmer"), ch(ChannelRole::CyanFlag, "Cyan flag"),
             ch(ChannelRole::MagentaFlag, "Magenta flag"),
             ch(ChannelRole::YellowFlag, "Yellow flag"), ch(ChannelRole::Cto, "CTO")}};
}
FixtureLayout layoutColorWheel() {
    return {"Dimmer+ColorWheel",
            {ch(ChannelRole::Dimmer, "Dimmer"), ch(ChannelRole::ColorWheel, "Color wheel")}};
}
FixtureLayout layoutHueSat() {
    return {"Dimmer+HueSat",
            {ch(ChannelRole::Dimmer, "Dimmer"), ch(ChannelRole::Hue, "Hue"),
             ch(ChannelRole::Saturation, "Saturation")}};
}
FixtureLayout layoutXy() {
    return {"Dimmer+XY",
            {ch(ChannelRole::Dimmer, "Dimmer"), ch(ChannelRole::XChromaticity, "CIE x"),
             ch(ChannelRole::YChromaticity, "CIE y")}};
}
FixtureLayout layoutKelvin() {
    return {"Dimmer+Kelvin",
            {ch(ChannelRole::Dimmer, "Dimmer"), ch(ChannelRole::Kelvin, "Kelvin")}};
}
std::vector<FixtureLayout> standardLayouts() {
    return {layoutRgb(), layoutRgbw(), layoutRgbaw(), layoutRgbawc(),
            layoutDimmerRgb16(), layoutCmyCto(), layoutColorWheel(),
            layoutHueSat(), layoutXy(), layoutKelvin()};
}
std::optional<FixtureLayout> layoutByName(const std::string& name) {
    for (auto& l : standardLayouts())
        if (lower(l.name) == lower(name)) return l;
    return std::nullopt;
}

std::vector<WheelSlot> standardColorWheel() {
    // Original generic wheel: open white + saturated slots.
    std::vector<std::pair<const char*, Srgb>> defs = {
        {"Open", {1, 1, 1}}, {"Red", {1, 0.05, 0.05}}, {"Orange", {1, 0.45, 0.05}},
        {"Amber", {1, 0.72, 0.10}}, {"Yellow", {1, 0.92, 0.15}},
        {"Green", {0.10, 0.90, 0.25}}, {"Cyan", {0.10, 0.85, 0.90}},
        {"Blue", {0.10, 0.25, 1.0}}, {"Deep blue", {0.15, 0.10, 0.85}},
        {"Violet", {0.55, 0.15, 0.95}}, {"Magenta", {0.95, 0.15, 0.80}},
        {"Pink", {1.0, 0.55, 0.75}},
    };
    std::vector<WheelSlot> wheel;
    for (std::size_t i = 0; i < defs.size(); ++i)
        wheel.push_back({defs[i].first, defs[i].second,
                         (static_cast<double>(i) + 0.5) / static_cast<double>(defs.size())});
    return wheel;
}
std::size_t nearestWheelSlot(const std::vector<WheelSlot>& wheel, const Srgb& c,
                             double* deltaEOut) {
    std::size_t best = 0;
    double bestDe = 1e18;
    for (std::size_t i = 0; i < wheel.size(); ++i) {
        const double de = color::deltaE2000Srgb(wheel[i].color, c.clamped());
        if (de < bestDe) { bestDe = de; best = i; }
    }
    if (deltaEOut) *deltaEOut = wheel.empty() ? 0 : bestDe;
    return best;
}
std::uint8_t wheelChannelValue(const std::vector<WheelSlot>& wheel, std::size_t slot,
                               double splitTowardNext) {
    if (wheel.empty()) return 0;
    slot = std::min(slot, wheel.size() - 1);
    const double split = color::clampd(sane(splitTowardNext), 0.0, 1.0);
    double pos = wheel[slot].center01;
    if (split > 0 && slot + 1 < wheel.size())
        pos += (wheel[slot + 1].center01 - pos) * split;
    return toByte(pos);
}

std::uint8_t kelvinChannelValue(double kelvin, double minK, double maxK, bool zeroIsWarm) {
    const double lo = std::min(minK, maxK), hi = std::max(minK, maxK);
    const double k = color::clampd(sane(kelvin, lo), lo, hi);
    // Linear in mired (perceptually even).
    const double mired = 1e6 / k, mLo = 1e6 / hi, mHi = 1e6 / lo;
    double t = (mired - mLo) / std::max(1e-9, mHi - mLo); // 1 = warmest
    if (zeroIsWarm) t = 1 - t; // channel 0 = warmest
    return toByte(t);
}
double kelvinFromChannel(std::uint8_t v, double minK, double maxK, bool zeroIsWarm) {
    const double lo = std::min(minK, maxK), hi = std::max(minK, maxK);
    double t = v / 255.0;
    if (zeroIsWarm) t = 1 - t; // back to "1 = warmest"
    const double mired = (1e6 / hi) + t * (1e6 / lo - 1e6 / hi);
    return 1e6 / mired;
}
std::uint8_t ctoChannelValue(double fromKelvin, double toKelvin) {
    // Full CTO ~= +159 mired (see color::ctoMiredForStrength).
    const double deltaMired = 1e6 / std::max(1000.0, sane(toKelvin, 3200))
                            - 1e6 / std::max(1000.0, sane(fromKelvin, 5600));
    return toByte(color::clamp01(deltaMired / 159.0));
}
std::uint8_t xyChannelValue(double coord) {
    return toByte(color::clampd(sane(coord), 0.0, 0.8) / 0.8);
}
double xyFromChannel(std::uint8_t v) { return v / 255.0 * 0.8; }

namespace {
EmitterSet defaultSetFor(const FixtureLayout& layout) {
    if (layout.has(ChannelRole::Cyan)) return EmitterSet::rgbwac();
    if (layout.has(ChannelRole::Amber)) return EmitterSet::rgbaw();
    if (layout.has(ChannelRole::White)) return EmitterSet::rgbw();
    return EmitterSet::rgb();
}
bool isEmitterRole(ChannelRole r) {
    return emitterNameForRole(r)[0] != '\0';
}
} // namespace

EncodeResult encodeColor(const FixtureLayout& layout, const ColorRequest& req) {
    EncodeResult res;
    res.values.assign(layout.channels.size(), 0);
    for (std::size_t i = 0; i < layout.channels.size(); ++i)
        res.values[i] = toByte(layout.channels[i].defaultValue01);
    const double intensity = color::clamp01(sane(req.intensity, 1.0));
    const Srgb target = req.useKelvin && req.kelvin > 0
        ? color::kelvinToSrgb(req.kelvin) : req.color.clamped();
    auto setChannel = [&](ChannelRole role, double v01) {
        const int idx = layout.indexOf(role);
        if (idx < 0) return;
        const auto& def = layout.channels[static_cast<std::size_t>(idx)];
        if (def.bits >= 16 && idx + 1 < layout.footprint()) {
            const auto v16 = color::driveToDmx16(color::clamp01(v01));
            res.values[static_cast<std::size_t>(idx)] =
                static_cast<std::uint8_t>(v16 >> 8);
            res.values[static_cast<std::size_t>(idx) + 1] =
                static_cast<std::uint8_t>(v16 & 0xFF);
        } else {
            res.values[static_cast<std::size_t>(idx)] = toByte(v01);
        }
    };

    const bool hasDimmer = layout.has(ChannelRole::Dimmer);
    if (hasDimmer) setChannel(ChannelRole::Dimmer, intensity);
    const double colorLevel = hasDimmer ? 1.0 : intensity;

    bool handled = false;
    // Emitter layouts (RGB/RGBW/...).
    bool anyEmitter = false;
    for (const auto& c : layout.channels) anyEmitter = anyEmitter || isEmitterRole(c.role);
    if (anyEmitter) {
        const EmitterSet set = req.hasEmitters ? req.emitters : defaultSetFor(layout);
        color::MixOptions opts;
        opts.whiteStrategy = req.whiteStrategy;
        const auto mix = color::solveMixSrgb(set, target, colorLevel, opts);
        for (const auto& c : layout.channels) {
            if (!isEmitterRole(c.role)) continue;
            const int ei = set.indexOf(emitterNameForRole(c.role));
            const double drive = ei >= 0 && static_cast<std::size_t>(ei) < mix.drives.size()
                ? mix.drives[static_cast<std::size_t>(ei)] : 0.0;
            setChannel(c.role, drive);
        }
        res.achievedDeltaE = mix.deltaE;
        res.approximated = mix.deltaE > 2.0 || mix.rescaled;
        if (mix.rescaled) res.note = "target brighter than fixture; mix rescaled";
        handled = true;
    }
    // CMY flags.
    if (layout.has(ChannelRole::CyanFlag)) {
        const auto cmy = color::linearRgbToCmy(target.toLinear());
        setChannel(ChannelRole::CyanFlag, cmy.c);
        setChannel(ChannelRole::MagentaFlag, cmy.m);
        setChannel(ChannelRole::YellowFlag, cmy.y);
        const Srgb back = Srgb::fromLinear(color::cmyToLinearRgb(cmy));
        res.achievedDeltaE = color::deltaE2000Srgb(back, target);
        res.approximated = res.achievedDeltaE > 2.0;
        handled = true;
    }
    if (layout.has(ChannelRole::Cto) && req.useKelvin && req.kelvin > 0) {
        const int idx = layout.indexOf(ChannelRole::Cto);
        res.values[static_cast<std::size_t>(idx)] = ctoChannelValue(5600, req.kelvin);
    }
    // Colour wheel.
    if (layout.has(ChannelRole::ColorWheel)) {
        const auto wheel = standardColorWheel();
        double de = 0;
        const std::size_t slot = nearestWheelSlot(wheel, target, &de);
        const int idx = layout.indexOf(ChannelRole::ColorWheel);
        res.values[static_cast<std::size_t>(idx)] = wheelChannelValue(wheel, slot);
        res.achievedDeltaE = de;
        res.approximated = de > 2.0;
        res.note = "nearest wheel slot " + std::to_string(slot) + " ("
                 + wheel[slot].name + ")";
        handled = true;
    }
    // Hue/saturation.
    if (layout.has(ChannelRole::Hue)) {
        const auto hsv = color::srgbToHsv(target);
        setChannel(ChannelRole::Hue, hsv.hDeg / 360.0);
        setChannel(ChannelRole::Saturation, hsv.s);
        if (!hasDimmer) { /* value folded into saturation layout: note it */ }
        res.achievedDeltaE = 0;
        res.approximated = hsv.v < 0.99 && !hasDimmer;
        handled = true;
    }
    // XY chromaticity.
    if (layout.has(ChannelRole::XChromaticity)) {
        const auto xy = color::xyzToXy(color::srgbToXyz(target));
        const Xy v = xy.value_or(color::whiteXy(color::WhitePoint::D65));
        const int ix = layout.indexOf(ChannelRole::XChromaticity);
        const int iy = layout.indexOf(ChannelRole::YChromaticity);
        res.values[static_cast<std::size_t>(ix)] = xyChannelValue(v.x);
        if (iy >= 0) res.values[static_cast<std::size_t>(iy)] = xyChannelValue(v.y);
        res.approximated = !xy.has_value();
        handled = true;
    }
    // Kelvin channel.
    if (layout.has(ChannelRole::Kelvin)) {
        double kelvin = req.kelvin;
        if (!req.useKelvin || kelvin <= 0) {
            const auto xy = color::xyzToXy(color::srgbToXyz(target));
            kelvin = xy ? color::cctDuvFromXy(*xy).kelvin : 4000.0;
            res.approximated = true;
            res.note = "colour reduced to nearest kelvin";
        }
        const int idx = layout.indexOf(ChannelRole::Kelvin);
        res.values[static_cast<std::size_t>(idx)] = kelvinChannelValue(kelvin);
        handled = true;
    }
    if (!handled) {
        res.approximated = true;
        res.note = "layout has no colour channels";
        res.achievedDeltaE = color::deltaE2000Srgb(Srgb{0, 0, 0}, target);
    }
    return res;
}

bool encodeColorInto(std::vector<std::uint8_t>& frame, std::size_t offset,
                     const FixtureLayout& layout, const ColorRequest& req,
                     EncodeResult* report) {
    if (offset + layout.channels.size() > frame.size()) return false;
    EncodeResult res = encodeColor(layout, req);
    std::copy(res.values.begin(), res.values.end(),
              frame.begin() + static_cast<std::ptrdiff_t>(offset));
    if (report) *report = res;
    return true;
}

DecodedColor decodeColor(const FixtureLayout& layout, const std::uint8_t* values,
                         std::size_t count) {
    DecodedColor out;
    if (!values || count < layout.channels.size()) return out;
    auto channel01 = [&](ChannelRole role) -> std::optional<double> {
        const int idx = layout.indexOf(role);
        if (idx < 0) return std::nullopt;
        const auto& def = layout.channels[static_cast<std::size_t>(idx)];
        if (def.bits >= 16 && idx + 1 < layout.footprint()) {
            const std::uint16_t v = static_cast<std::uint16_t>(
                (values[idx] << 8) | values[idx + 1]);
            return color::dmx16ToDrive(v);
        }
        return values[idx] / 255.0;
    };
    out.intensity = channel01(ChannelRole::Dimmer).value_or(1.0);
    out.valid = true;
    bool anyEmitter = false;
    for (const auto& c : layout.channels) anyEmitter = anyEmitter || isEmitterRole(c.role);
    if (anyEmitter) {
        const EmitterSet set = defaultSetFor(layout);
        std::vector<double> drives(set.emitters.size(), 0.0);
        for (std::size_t i = 0; i < set.emitters.size(); ++i) {
            for (const auto& c : layout.channels)
                if (isEmitterRole(c.role)
                    && set.emitters[i].name == emitterNameForRole(c.role))
                    drives[i] = channel01(c.role).value_or(0.0);
        }
        const auto xyz = set.combined(drives);
        out.color = color::xyzToSrgb(xyz);
        if (!layout.has(ChannelRole::Dimmer))
            out.intensity = color::clamp01(std::max({out.color.r, out.color.g, out.color.b}));
    } else if (layout.has(ChannelRole::CyanFlag)) {
        color::Cmy cmy{channel01(ChannelRole::CyanFlag).value_or(0),
                       channel01(ChannelRole::MagentaFlag).value_or(0),
                       channel01(ChannelRole::YellowFlag).value_or(0)};
        out.color = Srgb::fromLinear(color::cmyToLinearRgb(cmy));
    } else if (layout.has(ChannelRole::ColorWheel)) {
        const auto wheel = standardColorWheel();
        const double pos = values[layout.indexOf(ChannelRole::ColorWheel)] / 255.0;
        std::size_t best = 0; double bestD = 1e9;
        for (std::size_t i = 0; i < wheel.size(); ++i) {
            const double d = std::abs(wheel[i].center01 - pos);
            if (d < bestD) { bestD = d; best = i; }
        }
        out.color = wheel[best].color;
    } else if (layout.has(ChannelRole::Hue)) {
        out.color = color::hsvToSrgb(
            {channel01(ChannelRole::Hue).value_or(0) * 360.0,
             channel01(ChannelRole::Saturation).value_or(0), 1.0});
    } else if (layout.has(ChannelRole::XChromaticity)) {
        const double x = xyFromChannel(values[layout.indexOf(ChannelRole::XChromaticity)]);
        const int iy = layout.indexOf(ChannelRole::YChromaticity);
        const double y = iy >= 0 ? xyFromChannel(values[iy]) : 0.329;
        out.color = color::xyzToSrgb(color::XyY{x, y, 0.8}.toXyz());
    } else if (layout.has(ChannelRole::Kelvin)) {
        out.kelvin = kelvinFromChannel(values[layout.indexOf(ChannelRole::Kelvin)]);
        out.color = color::kelvinToSrgb(out.kelvin);
        return out;
    } else {
        out.valid = false;
        return out;
    }
    const auto xy = color::xyzToXy(color::srgbToXyz(out.color));
    out.kelvin = xy ? color::cctDuvFromXy(*xy).kelvin : 0.0;
    return out;
}

} // namespace lumen::color3

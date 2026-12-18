// LUMEN color13 — flame & pyrotechnic colour planning. Virtual only;
// no compositions or construction information.
#include "lumen/color13/flame.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::color13 {
namespace {
constexpr double kPi = 3.14159265358979323846;
LinearRgb mixLin(const LinearRgb& a, const LinearRgb& b, double t) {
    t = color::clamp01(t);
    return a * (1.0 - t) + b * t;
}
} // namespace

Srgb flameColorForTemperature(double kelvin) {
    const double t = color::clampd(kelvin, 1000.0, 25000.0);
    // Kim et al. Planckian locus approximation.
    double x;
    if (t <= 4000.0)
        x = -0.2661239e9 / (t * t * t) - 0.2343589e6 / (t * t) +
            0.8776956e3 / t + 0.179910;
    else
        x = -3.0258469e9 / (t * t * t) + 2.1070379e6 / (t * t) +
            0.2226347e3 / t + 0.240390;
    double y;
    if (t <= 2222.0)
        y = -1.1063814 * x * x * x - 1.34811020 * x * x + 2.18555832 * x -
            0.20219683;
    else if (t <= 4000.0)
        y = -0.9549476 * x * x * x - 1.37418593 * x * x + 2.09137015 * x -
            0.16748867;
    else
        y = 3.0817580 * x * x * x - 5.87338670 * x * x + 3.75112997 * x -
            0.37001483;
    if (y <= 0.0) return {0, 0, 0};
    LinearRgb lin = color::xyzToLinearRgb(color::XyY{x, y, 1.0}.toXyz());
    const double m = lin.maxChannel();
    if (m > 0.0) lin = lin * (1.0 / m); // full-brightness preview
    return Srgb::fromLinear(lin.clamped());
}

std::optional<double> temperatureForFlameColor(const Srgb& c) {
    if (c.r < 0.05 || c.g > c.r * 1.05 || c.b > c.g * 1.10) return std::nullopt;
    // Green/red ratio rises monotonically with temperature (the blue
    // channel clamps to 0 at candle temperatures, so r/b is unusable).
    const double target = c.g / c.r;
    auto ratioAt = [](double k) {
        const Srgb f = flameColorForTemperature(k);
        return f.g / std::max(f.r, 1e-6);
    };
    double lo = 1200.0, hi = 6000.0;
    if (target <= ratioAt(lo)) return lo;
    if (target >= ratioAt(hi)) return hi;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (ratioAt(mid) < target) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

const char* flameKindName(FlameKind kind) {
    switch (kind) {
        case FlameKind::Candle: return "candle";
        case FlameKind::OilLamp: return "oil-lamp";
        case FlameKind::WoodFire: return "wood-fire";
        case FlameKind::GasBlue: return "gas-blue";
        case FlameKind::Magnesium: return "magnesium";
        case FlameKind::SodiumFlare: return "sodium-flare";
    }
    return "unknown";
}

FlamePreset flamePreset(FlameKind kind) {
    FlamePreset p;
    p.kind = kind;
    switch (kind) {
        case FlameKind::Candle:
            p.temperatureK = 1400; p.flickerDepth = 0.08; p.flickerRateHz = 10; break;
        case FlameKind::OilLamp:
            p.temperatureK = 1700; p.flickerDepth = 0.05; p.flickerRateHz = 8; break;
        case FlameKind::WoodFire:
            p.temperatureK = 1900; p.flickerDepth = 0.25; p.flickerRateHz = 6; break;
        case FlameKind::GasBlue: // CH/C2 band emission, not a blackbody
            p.temperatureK = 2200; p.flickerDepth = 0.03; p.flickerRateHz = 14;
            p.color = {0.20, 0.40, 1.0}; return p;
        case FlameKind::Magnesium:
            p.temperatureK = 3200; p.flickerDepth = 0.12; p.flickerRateHz = 20; break;
        case FlameKind::SodiumFlare: // Na D-line yellow, not a blackbody
            p.temperatureK = 2000; p.flickerDepth = 0.10; p.flickerRateHz = 9;
            p.color = {1.0, 0.72, 0.05}; return p;
    }
    p.color = flameColorForTemperature(p.temperatureK);
    return p;
}

std::vector<FlameKind> allFlameKinds() {
    return {FlameKind::Candle, FlameKind::OilLamp, FlameKind::WoodFire,
            FlameKind::GasBlue, FlameKind::Magnesium, FlameKind::SodiumFlare};
}

std::vector<Colourant> colourants() {
    return {
        {"strontium-red", "SrCl/SrOH bands", 606, {0.95, 0.12, 0.08}, 0.85},
        {"lithium-crimson", "Li 671 nm line", 671, {0.90, 0.05, 0.25}, 0.90},
        {"calcium-orange", "CaCl/CaOH bands", 622, {1.0, 0.45, 0.10}, 0.70},
        {"sodium-yellow", "Na D lines 589 nm", 589, {1.0, 0.75, 0.05}, 0.95},
        {"barium-green", "BaCl bands", 524, {0.15, 0.90, 0.25}, 0.75},
        {"copper-blue", "CuCl bands", 450, {0.10, 0.25, 0.95}, 0.80},
        {"copper-teal", "CuOH bands", 500, {0.05, 0.80, 0.70}, 0.70},
        {"potassium-lilac", "K 404/766 nm lines", 700, {0.65, 0.45, 0.90}, 0.45},
    };
}

std::optional<Colourant> colourantByName(const std::string& name) {
    for (const auto& c : colourants())
        if (c.name == name) return c;
    return std::nullopt;
}

Srgb colourantWithContinuum(const Colourant& c, double continuumFraction,
                            double continuumKelvin) {
    const LinearRgb cont = flameColorForTemperature(continuumKelvin).toLinear();
    return Srgb::fromLinear(mixLin(c.color.toLinear(), cont, continuumFraction));
}

double washoutDeltaE(const Colourant& c, double continuumFraction,
                     double continuumKelvin) {
    return color::deltaE2000Srgb(
        c.color, colourantWithContinuum(c, continuumFraction, continuumKelvin));
}

double continuumForWashout(const Colourant& c, double targetDeltaE,
                           double continuumKelvin) {
    if (targetDeltaE <= 0.0) return 0.0;
    if (washoutDeltaE(c, 1.0, continuumKelvin) <= targetDeltaE) return 1.0;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (washoutDeltaE(c, mid, continuumKelvin) < targetDeltaE) lo = mid;
        else hi = mid;
    }
    return 0.5 * (lo + hi);
}

Srgb blendColourants(const Colourant& a, const Colourant& b, double weightB) {
    return Srgb::fromLinear(mixLin(a.color.toLinear(), b.color.toLinear(), weightB));
}

double flameFlickerFactor(FlameKind kind, double timeSec) {
    const FlamePreset p = flamePreset(kind);
    const double w = 2.0 * kPi * p.flickerRateHz * timeSec;
    const double v = 0.6 * std::sin(w) + 0.4 * std::sin(2.7 * w + 1.3);
    return color::clampd(1.0 + p.flickerDepth * v, 0.2, 1.8);
}

Srgb flameColorAt(FlameKind kind, double timeSec) {
    const FlamePreset p = flamePreset(kind);
    return Srgb::fromLinear(p.color.toLinear() * flameFlickerFactor(kind, timeSec));
}

double flickerStrength(FlameKind kind, double windowSec) {
    const double win = std::max(windowSec, 0.01);
    double sum = 0.0;
    const int n = 400;
    for (int i = 0; i < n; ++i)
        sum += std::abs(flameFlickerFactor(kind, win * i / n) - 1.0);
    return sum / n;
}

std::string explainFlame(FlameKind kind) {
    const FlamePreset p = flamePreset(kind);
    std::ostringstream os;
    os << flameKindName(kind) << " flame: ~" << p.temperatureK << " K, colour "
       << p.color.toHex() << ", flicker depth " << p.flickerDepth << " at ~"
       << p.flickerRateHz << " Hz. Virtual colour planning only.";
    return os.str();
}

std::string explainColourant(const Colourant& c, double continuumFraction) {
    std::ostringstream os;
    os << c.name << " (" << c.emitter << ", dominant " << c.dominantNm
       << " nm, purity " << c.purity << "): with " << continuumFraction
       << " soot continuum the colour washes to "
       << colourantWithContinuum(c, continuumFraction).toHex() << " (delta-E "
       << washoutDeltaE(c, continuumFraction)
       << " from pure). Virtual colour planning only.";
    return os.str();
}

} // namespace lumen::color13

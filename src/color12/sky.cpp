#include "lumen/color12/sky.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace lumen::color12 {
namespace {
double sane(double v, double fallback = 0.0) {
    return std::isfinite(v) ? v : fallback;
}
LinearRgb toLin(const Srgb& c) { return c.toLinear(); }
Srgb fromLin(const LinearRgb& c) { return Srgb::fromLinear(c.clamped()); }
LinearRgb lerpLin(const LinearRgb& a, const LinearRgb& b, double t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t};
}
struct SkyKey { double elev; Srgb zenith; Srgb horizon; };
constexpr std::array<SkyKey, 8> kSkyKeys{{
    {-18, {0.004, 0.006, 0.020}, {0.010, 0.012, 0.030}},
    {-12, {0.010, 0.020, 0.090}, {0.100, 0.100, 0.180}},
    {-6,  {0.030, 0.070, 0.260}, {0.450, 0.300, 0.380}},
    {-4,  {0.050, 0.120, 0.380}, {0.850, 0.420, 0.300}},
    {0,   {0.100, 0.220, 0.580}, {1.000, 0.550, 0.250}},
    {2,   {0.120, 0.280, 0.680}, {0.980, 0.720, 0.420}},
    {10,  {0.140, 0.340, 0.800}, {0.700, 0.780, 0.920}},
    {60,  {0.160, 0.380, 0.850}, {0.620, 0.760, 0.950}},
}};
Srgb skyKeyColor(double elev, bool zenith) {
    elev = color::clampd(sane(elev), -18, 60);
    for (std::size_t i = 1; i < kSkyKeys.size(); ++i) {
        if (elev <= kSkyKeys[i].elev) {
            const auto& a = kSkyKeys[i - 1];
            const auto& b = kSkyKeys[i];
            const double t = (elev - a.elev) / (b.elev - a.elev);
            return fromLin(lerpLin(toLin(zenith ? a.zenith : a.horizon),
                                   toLin(zenith ? b.zenith : b.horizon), t));
        }
    }
    return zenith ? kSkyKeys.back().zenith : kSkyKeys.back().horizon;
}
} // namespace

const char* twilightPhaseName(TwilightPhase phase) {
    switch (phase) {
        case TwilightPhase::Day: return "day";
        case TwilightPhase::GoldenHour: return "golden-hour";
        case TwilightPhase::Sunset: return "sunset";
        case TwilightPhase::CivilTwilight: return "civil-twilight";
        case TwilightPhase::NauticalTwilight: return "nautical-twilight";
        case TwilightPhase::AstronomicalTwilight:
            return "astronomical-twilight";
        case TwilightPhase::Night: return "night";
    }
    return "night";
}
TwilightPhase twilightPhaseForElevation(double e) {
    e = sane(e, -18);
    if (e > 10) return TwilightPhase::Day;
    if (e > 0) return TwilightPhase::GoldenHour;
    if (e > -0.833) return TwilightPhase::Sunset;
    if (e > -6) return TwilightPhase::CivilTwilight;
    if (e > -12) return TwilightPhase::NauticalTwilight;
    if (e > -18) return TwilightPhase::AstronomicalTwilight;
    return TwilightPhase::Night;
}
bool isGoldenHour(double e) { e = sane(e, -99); return e >= -4 && e <= 6; }
bool isBlueHour(double e) { e = sane(e, -99); return e >= -6 && e <= 0; }

double airMass(double e) {
    e = sane(e, -18);
    if (e <= -1) return std::numeric_limits<double>::infinity();
    const double z = 90.0 - std::min(e, 90.0); // zenith angle, deg
    const double denom =
        std::cos(z * M_PI / 180.0) +
        0.50572 * std::pow(96.07995 - z, -1.6364);
    return denom > 0 ? 1.0 / denom
                     : std::numeric_limits<double>::infinity();
}
double rayleighTransmittance(double wavelengthNm, double e, double turbidity) {
    const double lambda = color::clampd(sane(wavelengthNm, 550), 380, 780);
    const double m = airMass(e);
    if (!std::isfinite(m)) return 0.0;
    const double tau = 0.09 * std::max(0.0, sane(turbidity, 1)) *
                       std::pow(550.0 / lambda, 4.0);
    return std::exp(-tau * m);
}
Srgb solarDiscColor(double e, double turbidity) {
    if (sane(e, -18) <= -0.833) return {0, 0, 0};
    const double tr = rayleighTransmittance(650, e, turbidity);
    const double tg = rayleighTransmittance(550, e, turbidity);
    const double tb = rayleighTransmittance(450, e, turbidity);
    const double mx = std::max({tr, tg, tb, 1e-12});
    const double scale = (0.35 + 0.65 * mx) / mx;
    return fromLin({tr * scale, tg * scale, tb * scale});
}
double solarRedBlueRatio(double e, double turbidity) {
    const double tb = rayleighTransmittance(450, e, turbidity);
    if (tb <= 0) return 1e4;
    return std::min(1e4, rayleighTransmittance(650, e, turbidity) / tb);
}

Srgb skyZenithColor(double e) { return skyKeyColor(e, true); }
Srgb skyHorizonColor(double e) { return skyKeyColor(e, false); }
Srgb skyColorAt(double e, double viewElev, double azimuthFromSun) {
    e = sane(e);
    const double v = color::clampd(sane(viewElev), 0, 90);
    const double t = std::pow(std::sin(v * M_PI / 180.0), 0.6);
    LinearRgb c = lerpLin(toLin(skyHorizonColor(e)), toLin(skyZenithColor(e)), t);
    // Forward-scattering glow around the sun near sunset.
    const double az = std::abs(color::normalizeHueDeg(sane(azimuthFromSun, 180) + 180) - 180);
    const double glow = std::exp(-std::pow(az / 45.0, 2.0)) *
                        std::exp(-std::pow(e / 6.0, 2.0)) *
                        std::max(0.0, 1.0 - v / 45.0);
    c.r += 0.45 * glow; c.g += 0.16 * glow; c.b += 0.03 * glow;
    return fromLin(c);
}
std::vector<Srgb> skyGradientStops(double e, int stops) {
    stops = std::max(2, std::min(stops, 256));
    std::vector<Srgb> out;
    out.reserve(static_cast<std::size_t>(stops));
    for (int i = 0; i < stops; ++i)
        out.push_back(skyColorAt(e, 90.0 * i / (stops - 1), 180));
    return out;
}

double skyBrightnessRelative(double e) {
    static constexpr std::array<std::pair<double, double>, 7> kAnchors{{
        {-18, -6.0}, {-12, -4.0}, {-6, -2.3}, {0, -0.9},
        {10, -0.15}, {30, -0.03}, {60, 0.0}}};
    e = color::clampd(sane(e, -18), -18, 60);
    for (std::size_t i = 1; i < kAnchors.size(); ++i) {
        if (e <= kAnchors[i].first) {
            const auto [x0, y0] = kAnchors[i - 1];
            const auto [x1, y1] = kAnchors[i];
            return std::pow(10.0, y0 + (y1 - y0) * (e - x0) / (x1 - x0));
        }
    }
    return 1.0;
}
double elevationForBrightness(double rel) {
    rel = sane(rel, 1e-6);
    if (rel >= 1) return 60;
    if (rel <= 1e-6) return -18;
    double lo = -18, hi = 60;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (lo + hi);
        (skyBrightnessRelative(mid) < rel ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}
double brightnessStopsBetween(double from, double to) {
    const double a = skyBrightnessRelative(from);
    const double b = skyBrightnessRelative(to);
    return std::log2(a / std::max(b, 1e-12));
}

std::string explainSky(double e, double turbidity) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(2)
       << "Sun elevation " << sane(e) << " deg (" << twilightPhaseName(twilightPhaseForElevation(e))
       << (isGoldenHour(e) ? ", golden hour" : "")
       << (isBlueHour(e) ? ", blue hour" : "")
       << "); air mass " << (std::isfinite(airMass(e)) ? airMass(e) : 0)
       << ", disc red/blue " << solarRedBlueRatio(e, turbidity)
       << ", sky brightness " << skyBrightnessRelative(e)
       << " of high-sun. Horizon " << skyHorizonColor(e).toHex()
       << " to zenith " << skyZenithColor(e).toHex()
       << ". Planning approximation, not measured sky radiance.";
    return os.str();
}
} // namespace lumen::color12

#include "lumen/color12/aurora.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::color12 {
namespace {
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double clampKp(double kp) { return color::clampd(sane(kp), 0, 9); }
// Activity amplitudes per line (green, red, purple, blue).
std::array<double, 4> lineAmplitudes(double kp) {
    kp = clampKp(kp);
    const double t = kp / 9.0;
    return {0.35 + 0.65 * t, 0.05 + 1.20 * t * t,
            0.10 + 0.90 * t * t, 0.05 + 0.50 * t * t};
}
constexpr std::array<color::LinearRgb, 4> kLineColors{{
    {0.10, 1.00, 0.25}, // OI green 557.7
    {1.00, 0.08, 0.05}, // OI red 630
    {0.55, 0.10, 0.80}, // N2 purple fringe
    {0.15, 0.30, 1.00}, // N2+ blue 427.8
}};
constexpr std::array<double, 4> kLineWidthsKm{{45, 90, 18, 25}};
} // namespace

std::vector<AuroraLine> auroraLines() {
    return {{"oxygen green", 557.7, 110, 1.00},
            {"oxygen red", 630.0, 240, 0.35},
            {"nitrogen purple", 670.0, 95, 0.22},
            {"nitrogen blue", 427.8, 100, 0.12}};
}

Srgb auroraColorAtAltitude(double altitudeKm, double kp) {
    const double alt = sane(altitudeKm, 110);
    const auto lines = auroraLines();
    const auto amps = lineAmplitudes(kp);
    const double scale = 0.15 + 0.85 * clampKp(kp) / 9.0;
    color::LinearRgb c{0, 0, 0};
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const double d = (alt - lines[i].peakAltitudeKm) / kLineWidthsKm[i];
        const double w = amps[i] * std::exp(-d * d) * scale;
        c.r += kLineColors[i].r * w;
        c.g += kLineColors[i].g * w;
        c.b += kLineColors[i].b * w;
    }
    const double mx = std::max({c.r, c.g, c.b});
    if (mx > 1) c = c * (1.0 / mx); // preserve hue instead of clipping it
    return Srgb::fromLinear(c.clamped());
}
std::vector<Srgb> auroraColumnProfile(double kp, int stops) {
    stops = std::max(2, std::min(stops, 256));
    std::vector<Srgb> out;
    out.reserve(static_cast<std::size_t>(stops));
    for (int i = 0; i < stops; ++i)
        out.push_back(auroraColorAtAltitude(80.0 + 320.0 * i / (stops - 1), kp));
    return out;
}
double auroraDominantWavelengthNm(double kp) {
    const auto lines = auroraLines();
    const auto amps = lineAmplitudes(kp);
    double num = 0, den = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const double w = amps[i] * lines[i].relativeIntensity;
        num += w * lines[i].wavelengthNm;
        den += w;
    }
    return den > 0 ? num / den : 557.7;
}
double auroraRedGreenRatio(double kp) {
    const auto amps = lineAmplitudes(kp);
    // Column-integrated: amplitude x layer width, red over green.
    return (amps[1] * kLineWidthsKm[1]) / (amps[0] * kLineWidthsKm[0]);
}

double auroraBrightnessRelative(double kp) {
    return std::pow(10.0, 0.45 * (clampKp(kp) - 2.0));
}
double kpForBrightness(double rel) {
    rel = sane(rel, 1);
    if (rel <= 0) return 0;
    return color::clampd(2.0 + std::log10(rel) / 0.45, 0, 9);
}

double minKpForLatitude(double latDeg) {
    static constexpr std::array<std::pair<double, double>, 7> kTable{{
        {40, 10}, {45, 9}, {52, 7}, {58, 5}, {62, 3}, {67, 1}, {75, 0}}};
    const double lat = std::abs(sane(latDeg));
    if (lat <= kTable.front().first) return 10;
    if (lat >= kTable.back().first) return 0;
    for (std::size_t i = 1; i < kTable.size(); ++i)
        if (lat <= kTable[i].first) {
            const auto [x0, y0] = kTable[i - 1];
            const auto [x1, y1] = kTable[i];
            return y0 + (y1 - y0) * (lat - x0) / (x1 - x0);
        }
    return 0;
}
bool auroraVisibleAt(double latDeg, double kp) {
    return clampKp(kp) >= minKpForLatitude(latDeg);
}
double auroraContrast(double kp, double skyBrightness) {
    const double b = auroraBrightnessRelative(kp);
    const double sky = std::max(0.0, sane(skyBrightness));
    return (b + sky) > 0 ? b / (b + sky) : 0;
}

double curtainBrightness(double x01, double timeSec, double kp) {
    const double x = sane(x01);
    const double t = sane(timeSec);
    const double rays =
        0.55 + 0.30 * std::sin(6.283185307 * (6 * x) + 0.7 * t) +
        0.15 * std::sin(6.283185307 * (17 * x) - 1.3 * t + 1.7);
    const double activity = 0.25 + 0.75 * clampKp(kp) / 9.0;
    return color::clamp01(rays * activity);
}

std::string explainAurora(double kp, double latDeg) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(2) << "Kp " << clampKp(kp)
       << ": brightness " << auroraBrightnessRelative(kp)
       << "x a quiet arc, dominant ~" << auroraDominantWavelengthNm(kp)
       << " nm, red/green " << auroraRedGreenRatio(kp)
       << ". At geomagnetic latitude " << sane(latDeg) << " deg it needs Kp "
       << minKpForLatitude(latDeg) << " ("
       << (auroraVisibleAt(latDeg, kp) ? "visible" : "not visible")
       << "). Planning approximation, not a space-weather forecast.";
    return os.str();
}
} // namespace lumen::color12

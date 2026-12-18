// LUMEN color14 — responsive materials. See header. Demo mode only.
#include "lumen/color14/responsive.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color14 {
namespace {
double clampd(double v, double lo, double hi) {
    return std::min(hi, std::max(lo, v));
}
Srgb blendLinear(const Srgb& a, const Srgb& b, double t) {
    const LinearRgb la = a.toLinear(), lb = b.toLinear();
    const double u = clampd(t, 0.0, 1.0);
    return Srgb::fromLinear({la.r + (lb.r - la.r) * u,
                             la.g + (lb.g - la.g) * u,
                             la.b + (lb.b - la.b) * u});
}
double logistic(double x) { return 1.0 / (1.0 + std::exp(-x)); }
} // namespace

std::vector<ThermoMaterial> thermoPresets() {
    return {
        {"leuco-blue-pink", {0.10, 0.25, 0.85}, {0.95, 0.45, 0.65}, 31, 4, 2},
        {"black-to-clear", {0.05, 0.05, 0.06}, {0.92, 0.92, 0.90}, 45, 6, 3},
        {"mood-ring", {0.15, 0.30, 0.75}, {0.95, 0.55, 0.15}, 33, 8, 1},
        {"cold-warning", {0.85, 0.15, 0.15}, {0.95, 0.90, 0.85}, 8, 3, 2},
    };
}

double thermoFraction(const ThermoMaterial& m, double tempC, bool heating) {
    const double mid = heating ? m.transitionC
                               : m.transitionC - m.hysteresisC;
    const double width = std::max(0.01, m.widthC);
    // Logistic whose 10%..90% span equals widthC: slope = 2 ln 9 / width.
    return logistic((tempC - mid) * 2.0 * std::log(9.0) / width);
}
Srgb thermoColor(const ThermoMaterial& m, double tempC, bool heating) {
    return blendLinear(m.cold, m.hot, thermoFraction(m, tempC, heating));
}
double tempForThermoFraction(const ThermoMaterial& m, double fraction,
                             bool heating) {
    const double f = clampd(fraction, 1e-9, 1.0 - 1e-9);
    const double mid = heating ? m.transitionC
                               : m.transitionC - m.hysteresisC;
    const double width = std::max(0.01, m.widthC);
    return mid + std::log(f / (1.0 - f)) * width / (2.0 * std::log(9.0));
}
double hysteresisDeltaE(const ThermoMaterial& m, double tempC) {
    return color::deltaE2000Srgb(thermoColor(m, tempC, true),
                                 thermoColor(m, tempC, false));
}

std::vector<PhotoMaterial> photoPresets() {
    return {
        {"lens-grey", {0.92, 0.92, 0.92}, {0.25, 0.25, 0.27}, 0.010, 0.004, 0.92},
        {"lens-brown", {0.94, 0.90, 0.85}, {0.35, 0.22, 0.12}, 0.008, 0.003, 0.88},
        {"uv-bead-purple", {0.95, 0.95, 0.95}, {0.55, 0.20, 0.80}, 0.030, 0.010, 1.0},
        {"uv-bead-orange", {0.95, 0.95, 0.95}, {0.98, 0.50, 0.10}, 0.025, 0.012, 1.0},
    };
}

double photoSteadyFraction(const PhotoMaterial& m, double uvIndex) {
    const double drive = m.darkenRate * std::max(0.0, uvIndex);
    if (drive + m.fadeRate <= 0) return 0.0;
    return m.maxDarkening * drive / (drive + m.fadeRate);
}
double photoFractionAfter(const PhotoMaterial& m, double fraction0,
                          double uvIndex, double seconds) {
    const double steady = photoSteadyFraction(m, uvIndex);
    const double rate = m.darkenRate * std::max(0.0, uvIndex) + m.fadeRate;
    if (rate <= 0) return fraction0;
    return steady + (fraction0 - steady) *
                        std::exp(-rate * std::max(0.0, seconds));
}
double photoTimeToFraction(const PhotoMaterial& m, double fraction0,
                           double uvIndex, double targetFraction) {
    const double steady = photoSteadyFraction(m, uvIndex);
    const double rate = m.darkenRate * std::max(0.0, uvIndex) + m.fadeRate;
    if (std::abs(fraction0 - targetFraction) < 1e-12) return 0.0;
    if (rate <= 0) return std::numeric_limits<double>::infinity();
    // Reachable only strictly between start and steady state.
    const double lo = std::min(fraction0, steady);
    const double hi = std::max(fraction0, steady);
    if (targetFraction <= lo || targetFraction >= hi)
        return std::numeric_limits<double>::infinity();
    return -std::log((targetFraction - steady) / (fraction0 - steady)) / rate;
}
Srgb photoColor(const PhotoMaterial& m, double fraction) {
    return blendLinear(m.clear, m.dark, fraction);
}
double uvForPhotoFraction(const PhotoMaterial& m, double fraction) {
    if (fraction <= 0) return 0.0;
    if (fraction >= m.maxDarkening || m.darkenRate <= 0)
        return std::numeric_limits<double>::infinity();
    // f = max * kU/(kU+fade)  =>  U = fade * f / (k (max - f))
    return m.fadeRate * fraction / (m.darkenRate * (m.maxDarkening - fraction));
}

std::vector<ElectroMaterial> electroPresets() {
    return {
        {"wo3-blue", {0.90, 0.93, 0.95}, {0.10, 0.25, 0.70}, 0.80, 60, 1.5},
        {"pedot-grey", {0.88, 0.88, 0.88}, {0.20, 0.20, 0.25}, 0.75, 120, 1.0},
        {"viologen-green", {0.92, 0.94, 0.90}, {0.15, 0.55, 0.30}, 0.78, 90, 1.2},
    };
}

double electroOpticalDensity(const ElectroMaterial& m,
                             double chargeDensityCPerCm2) {
    return m.colorationEfficiency * std::max(0.0, chargeDensityCPerCm2);
}
double electroTransmittance(const ElectroMaterial& m,
                            double chargeDensityCPerCm2) {
    return m.bleachedTransmittance *
           std::pow(10.0, -electroOpticalDensity(m, chargeDensityCPerCm2));
}
double chargeForTransmittance(const ElectroMaterial& m, double targetT) {
    if (targetT >= m.bleachedTransmittance) return 0.0;
    if (targetT <= 0 || m.colorationEfficiency <= 0)
        return std::numeric_limits<double>::infinity();
    const double od = std::log10(m.bleachedTransmittance / targetT);
    return od / m.colorationEfficiency;
}
double electroFraction(const ElectroMaterial& m,
                       double chargeDensityCPerCm2) {
    return 1.0 - std::pow(10.0,
                          -electroOpticalDensity(m, chargeDensityCPerCm2));
}
Srgb electroColor(const ElectroMaterial& m, double chargeDensityCPerCm2) {
    return blendLinear(m.bleached, m.colored,
                       electroFraction(m, chargeDensityCPerCm2));
}
double electroSwitchingEnergyJPerCm2(const ElectroMaterial& m,
                                     double chargeDensityCPerCm2) {
    return m.driveVoltage * std::max(0.0, chargeDensityCPerCm2);
}
double electroFractionForVoltage(double voltage, double thresholdV,
                                 double widthV) {
    const double width = std::max(1e-6, widthV);
    return logistic((voltage - thresholdV) * 2.0 * std::log(9.0) / width);
}

std::string explainResponsive(const ThermoMaterial& m) {
    std::ostringstream os;
    os << m.name << ": thermochromic transition at " << m.transitionC
       << " C (10-90% width " << m.widthC << " C, hysteresis "
       << m.hysteresisC << " C, loop deltaE at midpoint "
       << hysteresisDeltaE(m, m.transitionC - m.hysteresisC / 2) << ")";
    return os.str();
}
std::string explainPhoto(const PhotoMaterial& m, double uvIndex) {
    std::ostringstream os;
    os << m.name << ": at UV index " << uvIndex << " steady dark fraction "
       << photoSteadyFraction(m, uvIndex) << " (max " << m.maxDarkening
       << "), half-time to darken "
       << photoTimeToFraction(m, 0, uvIndex,
                              photoSteadyFraction(m, uvIndex) / 2)
       << " s";
    return os.str();
}
std::string explainElectro(const ElectroMaterial& m,
                           double chargeDensityCPerCm2) {
    std::ostringstream os;
    os << m.name << ": charge " << chargeDensityCPerCm2
       << " C/cm2 -> OD " << electroOpticalDensity(m, chargeDensityCPerCm2)
       << ", transmittance "
       << electroTransmittance(m, chargeDensityCPerCm2) << ", energy "
       << electroSwitchingEnergyJPerCm2(m, chargeDensityCPerCm2)
       << " J/cm2";
    return os.str();
}

} // namespace lumen::color14

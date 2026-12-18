// LUMEN color14 — pH indicator colour. See header. Demo mode only.
#include "lumen/color14/indicator.hpp"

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
} // namespace

std::vector<Indicator> indicatorPresets() {
    // Standard published pKa values; colours are approximations.
    return {
        {"methyl-orange", 3.7, {0.85, 0.15, 0.10}, {0.98, 0.80, 0.10}},
        {"bromocresol-green", 4.7, {0.95, 0.85, 0.15}, {0.10, 0.35, 0.80}},
        {"methyl-red", 5.1, {0.85, 0.10, 0.15}, {0.98, 0.85, 0.20}},
        {"litmus", 6.5, {0.85, 0.20, 0.20}, {0.15, 0.30, 0.85}},
        {"bromothymol-blue", 7.1, {0.95, 0.85, 0.15}, {0.10, 0.35, 0.85}},
        {"phenol-red", 7.9, {0.95, 0.80, 0.20}, {0.90, 0.15, 0.30}},
        {"phenolphthalein", 9.3, {0.96, 0.96, 0.96}, {0.95, 0.25, 0.60}},
        {"thymolphthalein", 10.0, {0.96, 0.96, 0.96}, {0.15, 0.35, 0.90}},
    };
}

double baseFraction(double ph, double pKa) {
    return 1.0 / (1.0 + std::pow(10.0, pKa - ph));
}
Srgb indicatorColor(const Indicator& ind, double ph) {
    return blendLinear(ind.acidColor, ind.baseColor,
                       baseFraction(ph, ind.pKa));
}
PhRange transitionRange(const Indicator& ind) {
    return {ind.pKa - 1.0, ind.pKa + 1.0};
}
bool inTransition(const Indicator& ind, double ph) {
    const PhRange r = transitionRange(ind);
    return ph >= r.low && ph <= r.high;
}
double fractionSensitivity(double ph, double pKa) {
    const double f = baseFraction(ph, pKa);
    return std::log(10.0) * f * (1.0 - f);
}
double deltaEPerPh(const Indicator& ind, double ph) {
    const double h = 0.01;
    return color::deltaE2000Srgb(indicatorColor(ind, ph - h),
                                 indicatorColor(ind, ph + h)) /
           (2 * h);
}

Srgb universalColor(double ph) {
    // Gradient stops (pH, colour): red -> orange -> yellow -> green ->
    // blue-green -> blue -> violet, the classic universal-indicator chart.
    static const std::pair<double, Srgb> stops[] = {
        {0, {0.85, 0.05, 0.05}},  {2, {0.95, 0.35, 0.05}},
        {4, {0.98, 0.65, 0.10}},  {6, {0.85, 0.85, 0.20}},
        {7, {0.20, 0.75, 0.25}},  {8, {0.10, 0.65, 0.55}},
        {10, {0.15, 0.35, 0.85}}, {12, {0.35, 0.20, 0.75}},
        {14, {0.55, 0.15, 0.65}},
    };
    const double p = clampd(ph, 0.0, 14.0);
    for (std::size_t i = 1; i < sizeof(stops) / sizeof(stops[0]); ++i) {
        if (p <= stops[i].first) {
            const double t = (p - stops[i - 1].first) /
                             (stops[i].first - stops[i - 1].first);
            return blendLinear(stops[i - 1].second, stops[i].second, t);
        }
    }
    return stops[sizeof(stops) / sizeof(stops[0]) - 1].second;
}

PhEstimate estimatePhUniversal(const Srgb& observed) {
    PhEstimate best{7, std::numeric_limits<double>::infinity(), false};
    for (double ph = 0; ph <= 14.0001; ph += 0.01) {
        const double d = color::deltaE2000Srgb(observed, universalColor(ph));
        if (d < best.deltaE) best = {ph, d, d <= 12.0};
    }
    return best;
}
PhEstimate estimatePh(const Indicator& ind, const Srgb& observed) {
    PhEstimate best{ind.pKa, std::numeric_limits<double>::infinity(), false};
    for (double ph = ind.pKa - 3; ph <= ind.pKa + 3.0001; ph += 0.01) {
        const double d =
            color::deltaE2000Srgb(observed, indicatorColor(ind, ph));
        if (d < best.deltaE) best = {ph, d, d <= 12.0};
    }
    return best;
}

IndicatorChoice bestIndicatorForPh(double targetPh) {
    IndicatorChoice best{};
    best.pKaDistance = std::numeric_limits<double>::infinity();
    for (const Indicator& ind : indicatorPresets()) {
        const double d = std::abs(ind.pKa - targetPh);
        if (d < best.pKaDistance) {
            best.indicator = ind;
            best.pKaDistance = d;
            best.suitable = d <= 1.0;
        }
    }
    return best;
}

std::vector<Srgb> titrationSweep(const Indicator& ind, double phFrom,
                                 double phTo, int steps) {
    std::vector<Srgb> out;
    const int n = std::max(1, steps);
    out.reserve(static_cast<std::size_t>(n) + 1);
    for (int i = 0; i <= n; ++i)
        out.push_back(indicatorColor(
            ind, phFrom + (phTo - phFrom) * i / n));
    return out;
}
EndpointJump sharpestEndpoint(const Indicator& ind, double phFrom,
                              double phTo, int steps) {
    const std::vector<Srgb> sweep = titrationSweep(ind, phFrom, phTo, steps);
    EndpointJump best{};
    const int n = std::max(1, steps);
    for (std::size_t i = 1; i < sweep.size(); ++i) {
        const double d = color::deltaE2000Srgb(sweep[i - 1], sweep[i]);
        if (d > best.deltaE)
            best = {d, phFrom + (phTo - phFrom) * static_cast<double>(i) / n};
    }
    return best;
}

std::string explainIndicator(const Indicator& ind, double ph) {
    std::ostringstream os;
    os << ind.name << " (pKa " << ind.pKa << ") at pH " << ph << ": "
       << baseFraction(ph, ind.pKa) * 100 << "% base form, "
       << (inTransition(ind, ph) ? "inside" : "outside")
       << " transition range, sensitivity " << deltaEPerPh(ind, ph)
       << " deltaE/pH";
    return os.str();
}

} // namespace lumen::color14

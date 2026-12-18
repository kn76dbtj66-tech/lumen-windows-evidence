#include "lumen/color15/browning.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color15 {
namespace {

Srgb mixLin(const Srgb& a, const Srgb& b, double t) {
    t = color::clamp01(t);
    const LinearRgb la = a.toLinear(), lb = b.toLinear();
    return Srgb::fromLinear({la.r + (lb.r - la.r) * t,
                             la.g + (lb.g - la.g) * t,
                             la.b + (lb.b - la.b) * t});
}

// Effective Maillard rate constant per minute at this composition.
double maillardK(double tempC, double sugar01, double protein01) {
    const double s = color::clamp01(sugar01);
    const double p = color::clamp01(protein01);
    return 0.12 * browningRate(tempC) * std::sqrt(s * p);
}

} // namespace

double browningRate(double tempC) {
    // Arrhenius with Ea ~ 120 kJ/mol, normalised to 1 at 180 C.
    constexpr double kEaOverR = 14430.0; // kelvin
    const double tK = std::max(200.0, tempC + 273.15);
    constexpr double kRefK = 180.0 + 273.15;
    return std::exp(-kEaOverR * (1.0 / tK - 1.0 / kRefK));
}

double maillardDegree(double minutes, double tempC, double sugar01,
                      double protein01) {
    if (minutes <= 0) return 0.0;
    return 1.0 - std::exp(-maillardK(tempC, sugar01, protein01) * minutes);
}

double caramelDegree(double minutes, double tempC, double sugar01) {
    if (minutes <= 0) return 0.0;
    const double gate = 1.0 / (1.0 + std::exp(-(tempC - 160.0) / 8.0));
    const double k = 0.10 * gate * color::clamp01(sugar01) *
                     std::exp((tempC - 180.0) / 45.0);
    return 1.0 - std::exp(-k * minutes);
}

Srgb browningColor(double degree) {
    const double d = color::clamp01(degree);
    const Srgb pale{0.93, 0.86, 0.72}, golden{0.72, 0.45, 0.18},
        dark{0.23, 0.12, 0.06};
    if (d < 0.5) return mixLin(pale, golden, d * 2.0);
    return mixLin(golden, dark, (d - 0.5) * 2.0);
}

double minutesForMaillard(double degree, double tempC, double sugar01,
                          double protein01) {
    if (degree <= 0) return 0.0;
    const double k = maillardK(tempC, sugar01, protein01);
    if (degree >= 1 || k <= 0)
        return std::numeric_limits<double>::infinity();
    return -std::log(1.0 - degree) / k;
}

double tempForMaillard(double degree, double minutes, double sugar01,
                       double protein01) {
    if (degree <= 0) return 20.0;
    if (minutes <= 0 || maillardDegree(minutes, 320.0, sugar01, protein01) <
                            degree)
        return std::numeric_limits<double>::infinity();
    if (maillardDegree(minutes, 20.0, sugar01, protein01) >= degree)
        return 20.0;
    double lo = 20.0, hi = 320.0;
    for (int i = 0; i < 70; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (maillardDegree(minutes, mid, sugar01, protein01) < degree)
            lo = mid;
        else
            hi = mid;
    }
    return (lo + hi) / 2.0;
}

std::vector<FruitPreset> fruitPresets() {
    return {
        {"banana", {0.45, 0.62, 0.25}, {0.95, 0.82, 0.25}, {0.45, 0.32, 0.18},
         5.0},
        {"apple", {0.55, 0.72, 0.35}, {0.78, 0.15, 0.15}, {0.45, 0.20, 0.15},
         9.0},
        {"tomato", {0.55, 0.68, 0.38}, {0.85, 0.18, 0.12}, {0.55, 0.12, 0.10},
         6.0},
        {"avocado", {0.35, 0.55, 0.25}, {0.18, 0.35, 0.18}, {0.12, 0.18, 0.10},
         4.0},
        {"pear", {0.50, 0.68, 0.32}, {0.82, 0.78, 0.42}, {0.55, 0.42, 0.22},
         7.0},
        {"mango", {0.45, 0.62, 0.30}, {0.96, 0.62, 0.18}, {0.65, 0.35, 0.15},
         6.0},
    };
}

std::optional<FruitPreset> fruitByName(const std::string& name) {
    for (const auto& f : fruitPresets())
        if (name == f.name) return f;
    return std::nullopt;
}

Srgb ripenessColor(const FruitPreset& fruit, double ripeness01) {
    const double r = color::clamp01(ripeness01);
    if (r < 0.5) return mixLin(fruit.unripe, fruit.ripe, r * 2.0);
    return mixLin(fruit.ripe, fruit.overripe, (r - 0.5) * 2.0);
}

RipenessEstimate estimateRipeness(const FruitPreset& fruit,
                                  const Srgb& observed) {
    auto cost = [&](double r) {
        return color::deltaE2000Srgb(ripenessColor(fruit, r), observed);
    };
    double a = 0.0, b = 1.0;
    const double gr = (std::sqrt(5.0) - 1.0) / 2.0;
    double c = b - gr * (b - a), d = a + gr * (b - a);
    for (int i = 0; i < 80; ++i) {
        if (cost(c) < cost(d))
            b = d;
        else
            a = c;
        c = b - gr * (b - a);
        d = a + gr * (b - a);
    }
    RipenessEstimate out;
    out.ripeness01 = (a + b) / 2.0;
    out.deltaE = cost(out.ripeness01);
    return out;
}

double daysToRipen(const FruitPreset& fruit, double storageTempC) {
    return fruit.daysToRipenAt20C /
           std::pow(2.0, (storageTempC - 20.0) / 10.0);
}

double ripenessAfterDays(const FruitPreset& fruit, double days,
                         double storageTempC) {
    if (days <= 0) return 0.0;
    // Ripe (0.5) at daysToRipen, overripe (1) at twice that.
    return color::clamp01(0.5 * days / daysToRipen(fruit, storageTempC));
}

double chlorophyllRetention(double minutes, double tempC) {
    if (minutes <= 0) return 1.0;
    if (tempC <= 60.0) return 1.0; // negligible below 60 C in this model
    const double k = 0.02 * std::pow(2.0, (tempC - 60.0) / 12.0);
    return std::exp(-k * minutes);
}

Srgb blanchedColor(double retention01) {
    return mixLin({0.42, 0.45, 0.20}, {0.15, 0.62, 0.22},
                  color::clamp01(retention01));
}

double minutesForRetention(double retention01, double tempC) {
    if (retention01 >= 1) return 0.0;
    if (retention01 <= 0 || tempC <= 60.0)
        return std::numeric_limits<double>::infinity();
    const double k = 0.02 * std::pow(2.0, (tempC - 60.0) / 12.0);
    return -std::log(retention01) / k;
}

std::string explainFruit(const FruitPreset& fruit) {
    std::ostringstream os;
    os << fruit.name << ": unripe -> ripe -> overripe over about "
       << fruit.daysToRipenAt20C
       << " days at 20 C (Q10 clock, parametric prop model, not "
          "calibrated).";
    return os.str();
}

} // namespace lumen::color15

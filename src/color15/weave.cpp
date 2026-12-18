#include "lumen/color15/weave.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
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

} // namespace

std::vector<WeaveKind> allWeaveKinds() {
    return {WeaveKind::Plain, WeaveKind::Basket, WeaveKind::Twill22,
            WeaveKind::Rib, WeaveKind::Satin5};
}

const char* weaveKindName(WeaveKind kind) {
    switch (kind) {
    case WeaveKind::Plain: return "plain";
    case WeaveKind::Basket: return "basket";
    case WeaveKind::Twill22: return "twill 2/2";
    case WeaveKind::Rib: return "rib";
    case WeaveKind::Satin5: return "satin 5";
    }
    return "plain";
}

double warpCoverage(WeaveKind kind) {
    switch (kind) {
    case WeaveKind::Plain:
    case WeaveKind::Basket:
    case WeaveKind::Twill22: return 0.50;
    case WeaveKind::Rib: return 0.65;
    case WeaveKind::Satin5: return 0.80;
    }
    return 0.50;
}

Srgb weaveColor(const Srgb& warp, const Srgb& weft, WeaveKind kind) {
    return mixLin(weft, warp, warpCoverage(kind));
}

double yarnCoverFactor(double yarnDiameterMm, double pitchMm) {
    if (pitchMm <= 0 || yarnDiameterMm <= 0) return 0.0;
    return color::clamp01(yarnDiameterMm / pitchMm);
}

std::vector<FabricPreset> fabricPresets() {
    return {
        {"denim", {0.13, 0.22, 0.45}, {0.85, 0.85, 0.82}, WeaveKind::Twill22},
        {"linen", {0.78, 0.70, 0.55}, {0.72, 0.63, 0.48}, WeaveKind::Plain},
        {"muslin", {0.92, 0.90, 0.84}, {0.90, 0.88, 0.82}, WeaveKind::Plain},
        {"tartan", {0.55, 0.10, 0.12}, {0.10, 0.25, 0.18}, WeaveKind::Twill22},
        {"satin curtain", {0.45, 0.08, 0.16}, {0.25, 0.05, 0.10},
         WeaveKind::Satin5},
        {"gold brocade", {0.80, 0.62, 0.20}, {0.45, 0.12, 0.14},
         WeaveKind::Satin5},
        {"canvas", {0.62, 0.55, 0.42}, {0.58, 0.51, 0.39}, WeaveKind::Basket},
        {"ribbed knit", {0.20, 0.35, 0.55}, {0.16, 0.28, 0.45},
         WeaveKind::Rib},
    };
}

std::optional<FabricPreset> fabricByName(const std::string& name) {
    for (const auto& f : fabricPresets())
        if (name == f.name) return f;
    return std::nullopt;
}

Srgb fabricColor(const FabricPreset& fabric) {
    return weaveColor(fabric.warp, fabric.weft, fabric.kind);
}

FabricMatch nearestFabric(const Srgb& color) {
    FabricMatch best{};
    best.deltaE = std::numeric_limits<double>::max();
    best.runnerUpDeltaE = std::numeric_limits<double>::max();
    for (const auto& f : fabricPresets()) {
        const double d = color::deltaE2000Srgb(color, fabricColor(f));
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.deltaE = d;
            best.fabric = f;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

namespace {
std::vector<double> normalisedWeights(const std::vector<Srgb>& fibres,
                                      const std::vector<double>& weights) {
    std::vector<double> w(fibres.size(), 0.0);
    double sum = 0;
    for (std::size_t i = 0; i < fibres.size(); ++i) {
        const double raw = i < weights.size() ? weights[i] : 0.0;
        w[i] = std::max(0.0, raw);
        sum += w[i];
    }
    if (sum <= 0) return {};
    for (double& x : w) x /= sum;
    return w;
}
} // namespace

Srgb heatherColor(const std::vector<Srgb>& fibres,
                  const std::vector<double>& weights) {
    const auto w = normalisedWeights(fibres, weights);
    if (w.empty()) return {0, 0, 0};
    LinearRgb acc{0, 0, 0};
    for (std::size_t i = 0; i < fibres.size(); ++i) {
        const LinearRgb l = fibres[i].toLinear();
        acc.r += w[i] * l.r;
        acc.g += w[i] * l.g;
        acc.b += w[i] * l.b;
    }
    return Srgb::fromLinear(acc);
}

double heatherSpread(const std::vector<Srgb>& fibres,
                     const std::vector<double>& weights) {
    const auto w = normalisedWeights(fibres, weights);
    if (w.empty()) return 0.0;
    const Srgb blend = heatherColor(fibres, weights);
    double acc = 0;
    for (std::size_t i = 0; i < fibres.size(); ++i)
        acc += w[i] * color::deltaE2000Srgb(fibres[i], blend);
    return acc;
}

Srgb napColor(const Srgb& base, double viewVsNapDeg, double pile01) {
    const double pile = color::clamp01(pile01);
    if (pile == 0) return base.clamped();
    // along = 1 looking with the nap (deep), -1 against it (pale sheen)
    const double along = std::cos(viewVsNapDeg * 3.141592653589793 / 180.0);
    const LinearRgb l = base.toLinear();
    if (along >= 0) {
        const double deep = 1.0 - 0.35 * pile * along;
        return Srgb::fromLinear({l.r * deep, l.g * deep, l.b * deep});
    }
    // Pale tint of the same hue: lift toward white in linear light.
    const Srgb pale = mixLin(base, {1, 1, 1}, 0.55);
    return mixLin(base, pale, pile * (-along));
}

double dyeUptake(double concentration, double affinity) {
    if (concentration <= 0 || affinity <= 0) return 0.0;
    return 1.0 - std::exp(-affinity * concentration);
}

double concentrationForUptake(double uptake, double affinity) {
    if (uptake <= 0) return 0.0;
    if (uptake >= 1 || affinity <= 0)
        return std::numeric_limits<double>::infinity();
    return -std::log(1.0 - uptake) / affinity;
}

Srgb dyedColor(const Srgb& substrate, const Srgb& dye, double concentration,
               double affinity) {
    const double u = dyeUptake(concentration, affinity);
    const LinearRgb s = substrate.toLinear(), d = dye.toLinear();
    auto chan = [u](double sub, double dyeLin) {
        return sub * (1.0 - u * (1.0 - dyeLin));
    };
    return Srgb::fromLinear({chan(s.r, d.r), chan(s.g, d.g), chan(s.b, d.b)});
}

double fadeFraction(double washes, double fadePerWash) {
    if (washes <= 0 || fadePerWash <= 0) return 0.0;
    const double rate = color::clamp01(fadePerWash);
    return 1.0 - std::pow(1.0 - rate, washes);
}

Srgb washFadedColor(const Srgb& color, double washes, double fadePerWash) {
    // Fully faded target: pale and desaturated, keeping a hint of hue.
    const double lum = color::relativeLuminance(color);
    const Srgb grey{std::sqrt(std::max(lum, 0.0)),
                    std::sqrt(std::max(lum, 0.0)),
                    std::sqrt(std::max(lum, 0.0))};
    const Srgb target = mixLin(mixLin(color, grey, 0.7), {1, 1, 1}, 0.45);
    return mixLin(color, target, fadeFraction(washes, fadePerWash));
}

double washesForFade(double fraction, double fadePerWash) {
    if (fraction <= 0) return 0.0;
    if (fraction >= 1 || fadePerWash <= 0)
        return std::numeric_limits<double>::infinity();
    if (fadePerWash >= 1) return 1.0;
    return std::log(1.0 - fraction) / std::log(1.0 - fadePerWash);
}

double moireBeatPeriodMm(double pitchAMm, double pitchBMm) {
    if (pitchAMm <= 0 || pitchBMm <= 0) return 0.0;
    const double diff = std::abs(1.0 / pitchAMm - 1.0 / pitchBMm);
    if (diff < 1e-12) return std::numeric_limits<double>::infinity();
    return 1.0 / diff;
}

double moireVisibility(double angleDeg) {
    // Fold into [0,90]: grids are symmetric under 90-degree rotation.
    double a = std::fmod(std::abs(angleDeg), 90.0);
    if (a > 45.0) a = 90.0 - a;
    return std::exp(-a / 12.0);
}

std::string explainFabric(const FabricPreset& fabric) {
    std::ostringstream os;
    os << fabric.name << ": " << weaveKindName(fabric.kind) << " weave, warp "
       << "covers " << static_cast<int>(warpCoverage(fabric.kind) * 100)
       << "% of the face (parametric scenic model, not calibrated).";
    return os.str();
}

} // namespace lumen::color15

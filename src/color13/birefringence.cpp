// LUMEN color13 — birefringence / Michel-Levy retardance colour.
// Spectral sin^2(pi*R/lambda) model; virtual colours only.
#include "lumen/color13/birefringence.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color13 {
namespace {
constexpr double kPi = 3.14159265358979323846;
// Gaussian preview sensitivities (documented approximation, cf. color8).
LinearRgb spectralWeights(double lambdaNm) {
    auto g = [](double x, double mu, double sigma) {
        const double d = (x - mu) / sigma;
        return std::exp(-d * d);
    };
    return {g(lambdaNm, 610, 55) + 0.35 * g(lambdaNm, 445, 25),
            g(lambdaNm, 540, 50), g(lambdaNm, 450, 45)};
}
LinearRgb retardanceLinear(double retardanceNm, bool crossed) {
    const double r = std::max(retardanceNm, 0.0);
    LinearRgb num{0, 0, 0}, den{0, 0, 0};
    for (double lambda = 380.0; lambda <= 780.0; lambda += 5.0) {
        const double s = std::sin(kPi * r / lambda);
        const double t = crossed ? s * s : 1.0 - s * s;
        const LinearRgb w = spectralWeights(lambda);
        num = num + w * t;
        den = den + w;
    }
    // Per-channel normalisation: parallel polarisers at R=0 give white,
    // and crossed + parallel = white at every retardance.
    return {num.r / den.r, num.g / den.g, num.b / den.b};
}
} // namespace

double retardanceNm(double birefringence, double thicknessUm) {
    return std::max(birefringence, 0.0) * std::max(thicknessUm, 0.0) * 1000.0;
}

double thicknessForRetardanceUm(double retardance, double birefringence) {
    if (birefringence <= 0.0) return std::numeric_limits<double>::infinity();
    return std::max(retardance, 0.0) / (birefringence * 1000.0);
}

int retardanceOrder(double retardance) {
    if (retardance <= 0.0) return 1;
    return static_cast<int>(retardance / 550.0) + 1;
}

double retardanceOrderFraction(double retardance) {
    if (retardance <= 0.0) return 0.0;
    const double within = retardance - 550.0 * std::floor(retardance / 550.0);
    return within / 550.0;
}

bool isSensitiveTint(double retardance) {
    if (retardance <= 40.0) return false;
    const double nearest = 550.0 * std::round(retardance / 550.0);
    return std::abs(retardance - nearest) <= 40.0;
}

Srgb retardanceColor(double retardance, bool crossedPolarisers) {
    return Srgb::fromLinear(retardanceLinear(retardance, crossedPolarisers));
}

double retardanceLuminance(double retardance, bool crossedPolarisers) {
    const LinearRgb lin = retardanceLinear(retardance, crossedPolarisers);
    return 0.2126 * lin.r + 0.7152 * lin.g + 0.0722 * lin.b;
}

std::vector<Srgb> retardanceSweep(double maxRetardanceNm, int samples,
                                  bool crossedPolarisers) {
    const int n = std::max(samples, 2);
    std::vector<Srgb> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        out.push_back(retardanceColor(
            std::max(maxRetardanceNm, 0.0) * i / (n - 1), crossedPolarisers));
    return out;
}

RetardanceMatch retardanceForColor(const Srgb& target, double maxRetardanceNm) {
    const double hi = std::max(maxRetardanceNm, 0.0);
    RetardanceMatch best;
    best.deltaE = std::numeric_limits<double>::infinity();
    auto consider = [&](double r) {
        const Srgb c = retardanceColor(r, true);
        const double de = color::deltaE2000Srgb(target, c);
        if (de < best.deltaE) best = {r, de, c};
    };
    for (double r = 0.0; r <= hi; r += 5.0) consider(r);
    double step = 5.0;
    for (int i = 0; i < 40 && step > 1e-4; ++i) {
        consider(std::max(0.0, best.retardanceNm - step));
        consider(std::min(hi, best.retardanceNm + step));
        step *= 0.5;
    }
    return best;
}

std::vector<BirefringentMaterial> birefringentMaterials() {
    // Planning deltaN values, not measured material data.
    return {
        {"cellophane", 0.010, 25},   {"adhesive-tape", 0.008, 50},
        {"polycarbonate", 0.010, 100}, {"stressed-acrylic", 0.005, 1000},
        {"ice", 0.0014, 1000},       {"quartz", 0.009, 30},
        {"mica", 0.040, 20},         {"calcite", 0.172, 10},
    };
}

std::optional<BirefringentMaterial> birefringentMaterialByName(
    const std::string& name) {
    for (const auto& m : birefringentMaterials())
        if (m.name == name) return m;
    return std::nullopt;
}

double stackedRetardanceNm(const BirefringentMaterial& m, int layers) {
    return retardanceNm(m.birefringence, m.typicalThicknessUm) *
           std::max(layers, 0);
}

Srgb stackedColor(const BirefringentMaterial& m, int layers, bool crossed) {
    return retardanceColor(stackedRetardanceNm(m, layers), crossed);
}

double rotationTransmission(double angleDeg) {
    const double s = std::sin(2.0 * angleDeg * kPi / 180.0);
    return s * s;
}

Srgb retardanceColorAtAngle(double retardance, double angleDeg) {
    return Srgb::fromLinear(retardanceLinear(retardance, true) *
                            rotationTransmission(angleDeg));
}

std::string explainRetardance(double retardance) {
    std::ostringstream os;
    os << "retardance " << retardance << " nm: order "
       << retardanceOrder(retardance) << " (fraction "
       << retardanceOrderFraction(retardance) << ")"
       << (isSensitiveTint(retardance) ? ", sensitive tint" : "")
       << ", crossed-polariser colour " << retardanceColor(retardance).toHex()
       << ", parallel " << retardanceColor(retardance, false).toHex()
       << " (complementary). Virtual colour only.";
    return os.str();
}

} // namespace lumen::color13

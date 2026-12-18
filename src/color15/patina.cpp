#include "lumen/color15/patina.hpp"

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

} // namespace

std::vector<PatinaPreset> patinaPresets() {
    return {
        {"copper", {0.72, 0.38, 0.25}, {0.35, 0.28, 0.22}, {0.30, 0.62, 0.55},
         6.0, 4.0},
        {"bronze", {0.55, 0.38, 0.20}, {0.30, 0.24, 0.16}, {0.28, 0.50, 0.42},
         10.0, 3.0},
        {"brass", {0.76, 0.60, 0.28}, {0.45, 0.38, 0.22}, {0.35, 0.52, 0.40},
         12.0, 2.5},
        {"iron", {0.45, 0.46, 0.48}, {0.50, 0.32, 0.20}, {0.42, 0.22, 0.12},
         1.5, 18.0},
        {"silver", {0.85, 0.86, 0.88}, {0.55, 0.50, 0.45}, {0.22, 0.20, 0.22},
         3.0, 1.2},
        {"zinc", {0.62, 0.65, 0.68}, {0.55, 0.58, 0.58}, {0.70, 0.72, 0.70},
         5.0, 6.0},
    };
}

std::optional<PatinaPreset> patinaByName(const std::string& name) {
    for (const auto& p : patinaPresets())
        if (name == p.name) return p;
    return std::nullopt;
}

double environmentFactor(double humidity01, double salt01, double coating01) {
    const double h = color::clamp01(humidity01);
    const double s = color::clamp01(salt01);
    const double coat = color::clamp01(coating01);
    return (0.25 + 1.5 * h) * (1.0 + 2.0 * s) * (1.0 - 0.9 * coat);
}

double effectiveAgeYears(double ageYears, double humidity01, double salt01,
                         double coating01) {
    return std::max(0.0, ageYears) *
           environmentFactor(humidity01, salt01, coating01);
}

double patinaCoverage(const PatinaPreset& metal, double ageYears,
                      double humidity01, double salt01, double coating01) {
    const double eff = effectiveAgeYears(ageYears, humidity01, salt01, coating01);
    if (eff <= 0 || metal.tauYears <= 0) return 0.0;
    return 1.0 - std::exp(-std::sqrt(eff / metal.tauYears));
}

double yearsForCoverage(const PatinaPreset& metal, double coverage,
                        double humidity01, double salt01, double coating01) {
    if (coverage <= 0) return 0.0;
    if (coverage >= 1) return std::numeric_limits<double>::infinity();
    const double eff = metal.tauYears *
                       std::pow(-std::log(1.0 - coverage), 2.0);
    return eff / environmentFactor(humidity01, salt01, coating01);
}

Srgb patinaColorAtCoverage(const PatinaPreset& metal, double coverage) {
    const double c = color::clamp01(coverage);
    if (c < 0.5) return mixLin(metal.substrate, metal.early, c * 2.0);
    return mixLin(metal.early, metal.mature, (c - 0.5) * 2.0);
}

Srgb patinaColor(const PatinaPreset& metal, double ageYears, double humidity01,
                 double salt01, double coating01) {
    return patinaColorAtCoverage(
        metal, patinaCoverage(metal, ageYears, humidity01, salt01, coating01));
}

double filmThicknessMicrons(const PatinaPreset& metal, double ageYears,
                            double humidity01, double salt01,
                            double coating01) {
    return metal.filmMicronsPerSqrtYear *
           std::sqrt(effectiveAgeYears(ageYears, humidity01, salt01, coating01));
}

double yearsForFilmThickness(const PatinaPreset& metal, double microns,
                             double humidity01, double salt01,
                             double coating01) {
    if (microns <= 0) return 0.0;
    const double eff =
        std::pow(microns / metal.filmMicronsPerSqrtYear, 2.0);
    return eff / environmentFactor(humidity01, salt01, coating01);
}

double polishedCoverage(double coverage, double polish01) {
    return color::clamp01(coverage) * (1.0 - color::clamp01(polish01));
}

Srgb polishedColor(const PatinaPreset& metal, double ageYears,
                   double humidity01, double salt01, double polish01,
                   double coating01) {
    return patinaColorAtCoverage(
        metal, polishedCoverage(patinaCoverage(metal, ageYears, humidity01,
                                               salt01, coating01),
                                polish01));
}

AgeEstimate estimateAge(const PatinaPreset& metal, const Srgb& observed,
                        double humidity01, double salt01, double coating01) {
    auto cost = [&](double coverage) {
        return color::deltaE2000Srgb(
            patinaColorAtCoverage(metal, coverage), observed);
    };
    // Golden-section search over coverage in [0, 0.999] (coverage 1 is
    // only reached asymptotically, so the age stays finite and honest).
    double a = 0.0, b = 0.999;
    const double gr = (std::sqrt(5.0) - 1.0) / 2.0;
    double c = b - gr * (b - a), d = a + gr * (b - a);
    for (int i = 0; i < 80; ++i) {
        if (cost(c) < cost(d)) {
            b = d;
        } else {
            a = c;
        }
        c = b - gr * (b - a);
        d = a + gr * (b - a);
    }
    AgeEstimate out;
    out.coverage = (a + b) / 2.0;
    out.deltaE = cost(out.coverage);
    out.ageYears = yearsForCoverage(metal, out.coverage, humidity01, salt01,
                                    coating01);
    return out;
}

std::string explainPatina(const PatinaPreset& metal) {
    std::ostringstream os;
    os << metal.name << ": fresh metal tarnishes, then matures to its "
       << "patina; reference coverage time constant " << metal.tauYears
       << " years, sped up by humidity/salt, slowed by clear coat "
       << "(parametric scenic ageing, not calibrated).";
    return os.str();
}

} // namespace lumen::color15

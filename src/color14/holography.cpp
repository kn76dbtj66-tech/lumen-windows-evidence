// LUMEN color14 — holography & diffraction colour. See header.
// Demo mode only: virtual holograms, no laser or display output.
#include "lumen/color14/holography.hpp"

#include "lumen/color14/bioluminescence.hpp" // wavelengthPreview

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color14 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    return std::min(hi, std::max(lo, v));
}
double deg2rad(double d) { return d * kPi / 180.0; }
double rad2deg(double r) { return r * 180.0 / kPi; }
} // namespace

double fringeSpacingNm(double lambdaNm, double angleBetweenBeamsDeg) {
    const double s = std::sin(deg2rad(std::abs(angleBetweenBeamsDeg)) / 2);
    if (s <= 0) return std::numeric_limits<double>::infinity();
    return lambdaNm / (2 * s);
}
double reflectionFringeSpacingNm(double lambdaNm, double refractiveIndex,
                                 double incidenceDeg) {
    const double si = std::sin(deg2rad(incidenceDeg));
    const double inside = refractiveIndex * refractiveIndex - si * si;
    if (inside <= 0) return std::numeric_limits<double>::infinity();
    return lambdaNm / (2 * std::sqrt(inside));
}
double linesPerMm(double spacingNm) {
    if (spacingNm <= 0) return std::numeric_limits<double>::infinity();
    return 1e6 / spacingNm;
}
double spacingNmForLinesPerMm(double linesPerMmValue) {
    if (linesPerMmValue <= 0) return std::numeric_limits<double>::infinity();
    return 1e6 / linesPerMmValue;
}

std::optional<double> gratingDiffractionAngleDeg(double lambdaNm,
                                                 double linesPerMmValue,
                                                 double incidenceDeg,
                                                 int order) {
    const double d = spacingNmForLinesPerMm(linesPerMmValue);
    if (!std::isfinite(d)) return std::nullopt;
    const double sinD = order * lambdaNm / d - std::sin(deg2rad(incidenceDeg));
    if (std::abs(sinD) > 1.0) return std::nullopt;
    return rad2deg(std::asin(sinD));
}
int maxGratingOrder(double lambdaNm, double linesPerMmValue) {
    const double d = spacingNmForLinesPerMm(linesPerMmValue);
    if (!std::isfinite(d) || lambdaNm <= 0) return 0;
    return static_cast<int>(std::floor(d / lambdaNm));
}
std::optional<double> angularDispersionDegPerNm(double lambdaNm,
                                                double linesPerMmValue,
                                                double incidenceDeg,
                                                int order) {
    const auto angle =
        gratingDiffractionAngleDeg(lambdaNm, linesPerMmValue, incidenceDeg,
                                   order);
    if (!angle) return std::nullopt;
    const double d = spacingNmForLinesPerMm(linesPerMmValue);
    const double cosD = std::cos(deg2rad(*angle));
    if (cosD <= 0) return std::nullopt;
    // d(theta)/d(lambda) = m / (d cos theta), radians per nm -> degrees.
    return rad2deg(order / (d * cosD));
}

double spectralSelectivityNm(double lambdaNm, double thicknessUm,
                             double refractiveIndex) {
    const double lNm = std::max(1.0, thicknessUm) * 1000.0;
    return lambdaNm * lambdaNm /
           (2 * std::max(1.0, refractiveIndex) * lNm);
}
double angularSelectivityDeg(double lambdaNm, double thicknessUm,
                             double refractiveIndex) {
    const double spacing = reflectionFringeSpacingNm(lambdaNm,
                                                     refractiveIndex);
    const double lNm = std::max(1.0, thicknessUm) * 1000.0;
    return rad2deg(spacing / lNm);
}
double multiplexCapacity(double angularRangeDeg, double lambdaNm,
                         double thicknessUm, double refractiveIndex) {
    const double sel = angularSelectivityDeg(lambdaNm, thicknessUm,
                                             refractiveIndex);
    if (sel <= 0) return std::numeric_limits<double>::infinity();
    return std::max(0.0, angularRangeDeg) / sel;
}

double diffractionEfficiency(double indexModulation, double thicknessUm,
                             double lambdaNm, double incidenceDeg) {
    const double cosT = std::cos(deg2rad(clampd(incidenceDeg, -89, 89)));
    const double arg = kPi * std::abs(indexModulation) *
                       std::max(0.0, thicknessUm) * 1000.0 /
                       (lambdaNm * cosT);
    const double t = std::tanh(arg);
    return t * t;
}
double indexModulationForEfficiency(double targetEta, double thicknessUm,
                                    double lambdaNm, double incidenceDeg) {
    if (targetEta <= 0) return 0.0;
    if (targetEta >= 1 || thicknessUm <= 0)
        return std::numeric_limits<double>::infinity();
    const double cosT = std::cos(deg2rad(clampd(incidenceDeg, -89, 89)));
    const double arg = std::atanh(std::sqrt(targetEta));
    return arg * lambdaNm * cosT / (kPi * thicknessUm * 1000.0);
}

double shrunkReplayNm(double lambdaNm, double shrinkFraction) {
    return lambdaNm * (1.0 - clampd(shrinkFraction, 0.0, 0.99));
}
double recordingNmForTarget(double targetNm, double shrinkFraction) {
    return targetNm / (1.0 - clampd(shrinkFraction, 0.0, 0.99));
}

double rainbowWavelengthNm(double viewAngleDeg, double redAngleDeg,
                           double blueAngleDeg) {
    if (blueAngleDeg == redAngleDeg) return 550.0;
    const double t = clampd((viewAngleDeg - redAngleDeg) /
                                (blueAngleDeg - redAngleDeg),
                            0.0, 1.0);
    return 650.0 + (450.0 - 650.0) * t;
}
double rainbowAngleForWavelength(double lambdaNm, double redAngleDeg,
                                 double blueAngleDeg) {
    const double t = clampd((650.0 - lambdaNm) / 200.0, 0.0, 1.0);
    return redAngleDeg + (blueAngleDeg - redAngleDeg) * t;
}
Srgb rainbowColor(double viewAngleDeg, double redAngleDeg,
                  double blueAngleDeg) {
    return wavelengthPreview(
        rainbowWavelengthNm(viewAngleDeg, redAngleDeg, blueAngleDeg), 0.08);
}
double rainbowSeatDeltaE(double viewAngleDeg, double separationDeg) {
    return color::deltaE2000Srgb(rainbowColor(viewAngleDeg),
                                 rainbowColor(viewAngleDeg + separationDeg));
}

std::string explainHologram(double lambdaNm, double thicknessUm) {
    std::ostringstream os;
    os << "reflection hologram at " << lambdaNm << " nm, emulsion "
       << thicknessUm << " um: fringe spacing "
       << reflectionFringeSpacingNm(lambdaNm, 1.5) << " nm ("
       << linesPerMm(reflectionFringeSpacingNm(lambdaNm, 1.5))
       << " lines/mm), bandwidth " << spectralSelectivityNm(lambdaNm, thicknessUm)
       << " nm, angular selectivity "
       << angularSelectivityDeg(lambdaNm, thicknessUm) << " deg";
    return os.str();
}

} // namespace lumen::color14

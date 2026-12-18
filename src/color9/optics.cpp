// LUMEN color9 — optical glass, dispersion, lenses, polarisation.
#include "lumen/color9/optics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::color9 {
namespace {

double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
constexpr double kPi = 3.141592653589793;
double rad(double deg) { return deg * kPi / 180.0; }
double deg(double radv) { return radv * 180.0 / kPi; }

double sellmeier(double lambdaUm, const double b[3], const double c[3]) {
    const double l2 = lambdaUm * lambdaUm;
    double n2 = 1.0;
    for (int i = 0; i < 3; ++i) n2 += b[i] * l2 / (l2 - c[i]);
    return std::sqrt(std::max(1.0, n2));
}

MuellerMatrix rotationMueller(double angleDeg) {
    // Mueller rotation matrix R(theta) for reference-frame rotation.
    const double c = std::cos(2.0 * rad(angleDeg));
    const double s = std::sin(2.0 * rad(angleDeg));
    return {{{1, 0, 0, 0}, {0, c, s, 0}, {0, -s, c, 0}, {0, 0, 0, 1}}};
}

} // namespace

const char* glassName(Glass g) {
    switch (g) {
        case Glass::Bk7: return "BK7";
        case Glass::FusedSilica: return "fused silica";
        case Glass::Sf10: return "SF10";
        case Glass::Acrylic: return "acrylic";
        case Glass::Water: return "water";
    }
    return "BK7";
}

std::optional<Glass> glassFromName(const std::string& s) {
    if (s == "BK7" || s == "bk7") return Glass::Bk7;
    if (s == "fused silica" || s == "silica") return Glass::FusedSilica;
    if (s == "SF10" || s == "sf10") return Glass::Sf10;
    if (s == "acrylic" || s == "PMMA") return Glass::Acrylic;
    if (s == "water") return Glass::Water;
    return std::nullopt;
}

double refractiveIndex(Glass g, double wavelengthNm) {
    const double nm = clamp(sane(wavelengthNm, 587.6), 300.0, 2000.0);
    const double um = nm / 1000.0;
    switch (g) {
        case Glass::Bk7: {
            static const double b[3] = {1.03961212, 0.231792344, 1.01046945};
            static const double c[3] = {0.00600069867, 0.0200179144, 103.560653};
            return sellmeier(um, b, c);
        }
        case Glass::FusedSilica: {
            static const double b[3] = {0.6961663, 0.4079426, 0.8974794};
            static const double c[3] = {0.00467914826, 0.0135120631, 97.9340025};
            return sellmeier(um, b, c);
        }
        case Glass::Sf10: {
            static const double b[3] = {1.61625977, 0.259229334, 1.07762312};
            static const double c[3] = {0.0127534559, 0.0581983954, 116.607680};
            return sellmeier(um, b, c);
        }
        case Glass::Acrylic: return 1.478 + 0.0048 / (um * um); // Cauchy fit
        case Glass::Water: return 1.324 + 0.0031 / (um * um);   // Cauchy fit
    }
    return 1.5;
}

double abbeNumber(Glass g) {
    const double nd = refractiveIndex(g, 587.6);
    const double nf = refractiveIndex(g, 486.1);
    const double nc = refractiveIndex(g, 656.3);
    return (nd - 1.0) / std::max(1e-12, nf - nc);
}

double dispersionPerNm(Glass g, double wavelengthNm) {
    const double nm = clamp(sane(wavelengthNm, 587.6), 310.0, 1990.0);
    return (refractiveIndex(g, nm + 1.0) - refractiveIndex(g, nm - 1.0)) / 2.0;
}

std::optional<double> snellAngleDeg(double n1, double n2, double incidenceDeg) {
    const double a = clamp(sane(n1, 1.0), 0.1, 10.0);
    const double b = clamp(sane(n2, 1.0), 0.1, 10.0);
    const double s = a / b * std::sin(rad(clamp(sane(incidenceDeg), 0.0, 90.0)));
    if (s > 1.0) return std::nullopt;
    return deg(std::asin(s));
}

std::optional<double> criticalAngleDeg(double n1, double n2) {
    const double a = sane(n1, 1.0), b = sane(n2, 1.0);
    if (a <= b || a <= 0.0) return std::nullopt;
    return deg(std::asin(clamp(b / a, 0.0, 1.0)));
}

std::optional<double> prismDeviationDeg(double n, double apexDeg,
                                        double incidenceDeg) {
    const double idx = clamp(sane(n, 1.5), 1.0, 3.0);
    const double apex = clamp(sane(apexDeg, 60.0), 1.0, 120.0);
    const double i1 = clamp(sane(incidenceDeg, 45.0), 0.0, 89.0);
    const auto r1 = snellAngleDeg(1.0, idx, i1);
    if (!r1) return std::nullopt;
    const double r2 = apex - *r1;
    if (r2 < 0.0) return std::nullopt;
    const auto i2 = snellAngleDeg(idx, 1.0, r2);
    if (!i2) return std::nullopt; // TIR at exit face
    return i1 + *i2 - apex;
}

double prismMinimumDeviationDeg(double n, double apexDeg) {
    const double idx = clamp(sane(n, 1.5), 1.0, 3.0);
    const double apex = clamp(sane(apexDeg, 60.0), 1.0, 120.0);
    const double s = clamp(idx * std::sin(rad(apex / 2.0)), 0.0, 1.0);
    return 2.0 * deg(std::asin(s)) - apex;
}

double prismMinDeviationIncidenceDeg(double n, double apexDeg) {
    return (prismMinimumDeviationDeg(n, apexDeg) +
            clamp(sane(apexDeg, 60.0), 1.0, 120.0)) /
           2.0;
}

std::optional<double> prismAngularDispersionDeg(Glass g, double apexDeg,
                                                 double incidenceDeg,
                                                 double lambda1Nm,
                                                 double lambda2Nm) {
    const auto d1 = prismDeviationDeg(refractiveIndex(g, lambda1Nm), apexDeg,
                                      incidenceDeg);
    const auto d2 = prismDeviationDeg(refractiveIndex(g, lambda2Nm), apexDeg,
                                      incidenceDeg);
    if (!d1 || !d2) return std::nullopt;
    return std::abs(*d1 - *d2);
}

double lensmakerFocalMm(double n, double radius1Mm, double radius2Mm) {
    const double idx = sane(n, 1.5);
    auto inv = [](double r) {
        return std::abs(r) < 1e-9 ? 0.0 : 1.0 / r;
    };
    const double power = (idx - 1.0) * (inv(sane(radius1Mm, 1e9)) -
                                        inv(sane(radius2Mm, -1e9)));
    if (std::abs(power) < 1e-15)
        return std::numeric_limits<double>::infinity();
    return 1.0 / power;
}

double focalAtWavelengthMm(Glass g, double focalAtDMm, double wavelengthNm) {
    const double nd = refractiveIndex(g, 587.6);
    const double nl = refractiveIndex(g, wavelengthNm);
    return sane(focalAtDMm) * (nd - 1.0) / std::max(1e-9, nl - 1.0);
}

double chromaticFocalSpreadMm(Glass g, double focalAtDMm) {
    return std::abs(focalAtWavelengthMm(g, focalAtDMm, 486.1) -
                    focalAtWavelengthMm(g, focalAtDMm, 656.3));
}

double airyRadiusUm(double fNumber, double wavelengthNm) {
    return 1.22 * clamp(sane(wavelengthNm, 550.0), 100.0, 5000.0) / 1000.0 *
           std::max(0.1, sane(fNumber, 2.8));
}

double diffractionCutoffCyclesPerMm(double fNumber, double wavelengthNm) {
    const double lambdaMm =
        clamp(sane(wavelengthNm, 550.0), 100.0, 5000.0) / 1e6;
    return 1.0 / (lambdaMm * std::max(0.1, sane(fNumber, 2.8)));
}

double hyperfocalMm(double focalMm, double fNumber, double circleOfConfusionMm) {
    const double f = std::max(0.1, sane(focalMm, 50.0));
    return f * f / (std::max(0.1, sane(fNumber, 2.8)) *
                    std::max(1e-4, sane(circleOfConfusionMm, 0.03))) +
           f;
}

DepthOfField depthOfFieldMm(double focalMm, double fNumber, double focusMm,
                            double circleOfConfusionMm) {
    const double f = std::max(0.1, sane(focalMm, 50.0));
    const double s = std::max(f + 0.1, sane(focusMm, 2000.0));
    const double h = hyperfocalMm(f, fNumber, circleOfConfusionMm);
    DepthOfField d;
    d.nearMm = s * (h - f) / (h + s - 2.0 * f);
    d.farMm = s >= h ? std::numeric_limits<double>::infinity()
                     : s * (h - f) / (h - s);
    d.totalMm = d.farMm - d.nearMm;
    return d;
}

double fiberNumericalAperture(double nCore, double nClad) {
    const double a = sane(nCore, 1.48), b = sane(nClad, 1.46);
    return std::sqrt(std::max(0.0, a * a - b * b));
}

double fiberAcceptanceAngleDeg(double nCore, double nClad, double nAmbient) {
    const double na = fiberNumericalAperture(nCore, nClad);
    return deg(std::asin(clamp(na / std::max(0.1, sane(nAmbient, 1.0)), 0.0, 1.0)));
}

double etendueMm2Sr(double areaMm2, double solidAngleSr) {
    return std::max(0.0, sane(areaMm2)) * std::max(0.0, sane(solidAngleSr));
}

double etendueFromNaMm2Sr(double areaMm2, double numericalAperture) {
    const double na = clamp(sane(numericalAperture), 0.0, 2.0);
    return etendueMm2Sr(areaMm2, kPi * na * na); // cone solid angle ~ pi NA^2
}

Stokes stokesUnpolarized(double intensity) {
    return {std::max(0.0, sane(intensity, 1.0)), 0, 0, 0};
}
Stokes stokesLinear(double intensity, double angleDeg) {
    const double i = std::max(0.0, sane(intensity, 1.0));
    return {i, i * std::cos(2.0 * rad(sane(angleDeg))),
            i * std::sin(2.0 * rad(sane(angleDeg))), 0};
}
Stokes stokesCircular(double intensity, bool rightHanded) {
    const double i = std::max(0.0, sane(intensity, 1.0));
    return {i, 0, 0, rightHanded ? i : -i};
}

double degreeOfPolarization(const Stokes& s) {
    if (s.i <= 1e-15) return 0.0;
    return clamp(std::sqrt(s.q * s.q + s.u * s.u + s.v * s.v) / s.i, 0.0, 1.0);
}

double polarizationAngleDeg(const Stokes& s) {
    double d = 0.5 * deg(std::atan2(s.u, s.q));
    if (d < 0.0) d += 180.0;
    return d;
}

double ellipticityAngleDeg(const Stokes& s) {
    const double pol = std::sqrt(s.q * s.q + s.u * s.u + s.v * s.v);
    if (pol <= 1e-15) return 0.0;
    return 0.5 * deg(std::asin(clamp(s.v / pol, -1.0, 1.0)));
}

bool isPhysicalStokes(const Stokes& s, double eps) {
    return s.i >= -eps &&
           s.q * s.q + s.u * s.u + s.v * s.v <= s.i * s.i + eps;
}

MuellerMatrix muellerIdentity() {
    return {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
}

MuellerMatrix multiplyMueller(const MuellerMatrix& a, const MuellerMatrix& b) {
    MuellerMatrix out{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k) sum += a[i][k] * b[k][j];
            out[i][j] = sum;
        }
    return out;
}

MuellerMatrix muellerPolarizer(double angleDeg) {
    const MuellerMatrix base = {{{0.5, 0.5, 0, 0},
                                 {0.5, 0.5, 0, 0},
                                 {0, 0, 0, 0},
                                 {0, 0, 0, 0}}};
    return multiplyMueller(rotationMueller(-angleDeg),
                           multiplyMueller(base, rotationMueller(angleDeg)));
}

MuellerMatrix muellerRetarder(double retardanceDeg, double fastAxisDeg) {
    const double c = std::cos(rad(sane(retardanceDeg)));
    const double s = std::sin(rad(sane(retardanceDeg)));
    const MuellerMatrix base = {{{1, 0, 0, 0},
                                 {0, 1, 0, 0},
                                 {0, 0, c, s},
                                 {0, 0, -s, c}}};
    return multiplyMueller(rotationMueller(-fastAxisDeg),
                           multiplyMueller(base, rotationMueller(fastAxisDeg)));
}

MuellerMatrix muellerRotator(double angleDeg) {
    const double c = std::cos(2.0 * rad(sane(angleDeg)));
    const double s = std::sin(2.0 * rad(sane(angleDeg)));
    return {{{1, 0, 0, 0}, {0, c, -s, 0}, {0, s, c, 0}, {0, 0, 0, 1}}};
}

MuellerMatrix muellerDepolarizer(double depolarization01) {
    const double k = 1.0 - clamp(sane(depolarization01), 0.0, 1.0);
    return {{{1, 0, 0, 0}, {0, k, 0, 0}, {0, 0, k, 0}, {0, 0, 0, k}}};
}

Stokes applyMueller(const MuellerMatrix& m, const Stokes& s) {
    const double in[4] = {s.i, s.q, s.u, s.v};
    double out[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[i] += m[i][j] * in[j];
    return {out[0], out[1], out[2], out[3]};
}

double malusIntensity(double intensity, double angleDiffDeg,
                      double leakageFraction) {
    const double leak = clamp(sane(leakageFraction), 0.0, 1.0);
    const double c = std::cos(rad(sane(angleDiffDeg)));
    return std::max(0.0, sane(intensity, 1.0)) *
           (leak + (1.0 - leak) * c * c);
}

double waveplateRetardanceDeg(double birefringence, double thicknessUm,
                              double wavelengthNm) {
    const double lambdaUm =
        clamp(sane(wavelengthNm, 550.0), 100.0, 5000.0) / 1000.0;
    return 360.0 * std::abs(sane(birefringence)) *
           std::max(0.0, sane(thicknessUm)) / lambdaUm;
}

double quarterWaveThicknessUm(double birefringence, double wavelengthNm,
                              int order) {
    const double dn = std::abs(sane(birefringence));
    if (dn <= 1e-12) return 0.0;
    const double lambdaUm =
        clamp(sane(wavelengthNm, 550.0), 100.0, 5000.0) / 1000.0;
    return (std::max(0, order) + 0.25) * lambdaUm / dn;
}

double halfWaveThicknessUm(double birefringence, double wavelengthNm, int order) {
    const double dn = std::abs(sane(birefringence));
    if (dn <= 1e-12) return 0.0;
    const double lambdaUm =
        clamp(sane(wavelengthNm, 550.0), 100.0, 5000.0) / 1000.0;
    return (std::max(0, order) + 0.5) * lambdaUm / dn;
}

std::string explainOptics(Glass g) {
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "%s: nd %.4f, Abbe %.1f, dispersion %.2e /nm at 550 nm; "
                  "a 60-degree prism deviates green light by %.2f degrees "
                  "at minimum deviation.",
                  glassName(g), refractiveIndex(g, 587.6), abbeNumber(g),
                  dispersionPerNm(g, 550.0),
                  prismMinimumDeviationDeg(refractiveIndex(g, 550.0), 60.0));
    return buf;
}

} // namespace lumen::color9

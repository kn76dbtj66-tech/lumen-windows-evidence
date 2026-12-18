#pragma once
// LUMEN led18 -- LED-wall skyglow / light-pollution planning (demo).
// Models: Lambertian luminous flux (pi L A), upward fraction vs face
// tilt and shielding, an illustrative CCT blue-weighting (short
// wavelengths scatter far more strongly), Walker-law skyglow
// luminance at a receptor (proportional to effective upward flux,
// falling as distance^-2.5), sky brightness in mag/arcsec^2 with a
// Bortle-class proxy, brightening over the natural sky, and exact
// inverses for distance / luminance / shielding against a
// brightening budget. Distinct from led7 neighbour spill + curfew
// and led10 receptor trespass: this is the upward, sky-wide term.
// Planning estimate only: the skyglow coefficient is an illustrative
// clear-air default, not a radiative-transfer model or a permit.
#include "lumen/led18/common.hpp"

namespace lumen::led18 {

// Lambertian total luminous flux (lm) into the emitting hemisphere:
// pi * L(cd/m2) * A(m2). 0 invalid.
double lambertianFluxLm(double luminanceCdM2, double areaM2);
// Upward fraction of that flux. tiltFromVerticalDeg: 0 = vertical
// face (half the hemisphere is above horizontal), +90 = face-up
// (all upward), -90 = face-down (none). Unshielded fraction is
// 0.5 + 0.5 sin(tilt); shielding01 removes that share of the upward
// part (louvres/hood). 0 invalid.
double upwardFraction01(double tiltFromVerticalDeg, double shielding01 = 0.0);
// Upward luminous flux (lm). 0 invalid.
double upwardFluxLm(double luminanceCdM2, double areaM2,
                    double tiltFromVerticalDeg, double shielding01 = 0.0);

// Illustrative blue-scatter weight vs CCT, piecewise-linear through
// 2200K:0.55, 3000K:0.75, 4000K:1.00, 5000K:1.20, 6500K:1.45,
// clamped outside. 0 invalid.
double blueScatterWeight(double cctK);
// Blue-weighted effective upward flux (lm-equivalent). 0 invalid.
double effectiveUpwardFluxLm(double luminanceCdM2, double areaM2,
                             double tiltFromVerticalDeg, double shielding01,
                             double cctK);

// Walker-law skyglow luminance (cd/m2) at a receptor:
// k * effectiveUpwardFlux / distanceKm^2.5, k illustrative clear-air
// default 2.5e-7. 0 invalid.
double skyglowLuminanceCdM2(double effectiveUpwardFluxLm, double distanceKm,
                            double coefficient = 2.5e-7);
// Sky brightness mag/arcsec^2 from luminance: 12.58 - 2.5 log10(L).
// nullopt for L <= 0 / invalid.
std::optional<double> magPerArcsec2(double luminanceCdM2);
// Exact inverse: luminance from mag/arcsec^2.
std::optional<double> luminanceFromMagPerArcsec2(double mag);
// Bortle-class proxy 1 (pristine) .. 9 (inner city) from sky mag:
// >=21.7:1, >=21.3:2, >=20.8:3, >=20.1:4, >=19.1:5, >=18.0:6,
// >=17.0:7, >=16.0:8, else 9. 0 invalid.
int bortleClassProxy(double skyMagPerArcsec2);
// Artificial brightening as a fraction of the natural sky.
double skyBrightening01(double artificialCdM2, double naturalCdM2);
// Combined sky mag/arcsec^2 (natural + artificial).
std::optional<double> combinedSkyMagPerArcsec2(double artificialCdM2,
                                               double naturalCdM2);

// Inverse: distance (km) at which the contribution falls to a
// brightening budget fraction of natural sky. nullopt invalid.
std::optional<double> distanceForBrighteningKm(double effectiveUpwardFluxLm,
                                               double budget01,
                                               double naturalCdM2,
                                               double coefficient = 2.5e-7);
// Inverse: max face luminance (cd/m2) meeting the budget at a given
// distance/tilt/shielding/CCT. nullopt when no light goes upward
// (budget met at any luminance) or invalid.
std::optional<double> maxLuminanceForBrighteningCdM2(
    double budget01, double naturalCdM2, double distanceKm, double areaM2,
    double tiltFromVerticalDeg, double shielding01, double cctK,
    double coefficient = 2.5e-7);
// Inverse: shielding fraction needed so upward flux meets a lumen
// budget: 1 - budget/(unshielded upward), clamped 0..1 (0 = already
// meets it). nullopt invalid.
std::optional<double> requiredShielding01(double luminanceCdM2, double areaM2,
                                          double tiltFromVerticalDeg,
                                          double upwardBudgetLm);

// Annual upward light emission (Mlm*h): upward flux * hours/night *
// 365 * mean operating level (dimming profile average). 0 invalid.
double annualUpwardMlmHours(double upwardFluxLm, double hoursPerNight,
                            double meanLevel01 = 1.0);

struct SkySite {
    std::string id = "WALL1";
    double areaM2 = 40.0;
    double luminanceCdM2 = 800.0;       // night operating luminance
    double tiltFromVerticalDeg = 0.0;   // + face-up, - face-down
    double shielding01 = 0.3;
    double cctK = 4000.0;
    double receptorDistanceKm = 15.0;    // dark-site receptor
    double naturalSkyCdM2 = 0.00025;    // ~21.6 mag/arcsec^2
    double brighteningBudget01 = 0.10;  // +10% of natural allowed
    double hoursPerNight = 6.0;
    double meanLevel01 = 0.7;
};
IssueList validateSkySite(const SkySite& s);

struct SkySitePlan {
    std::string id;
    bool ok = false;
    double totalFluxLm = 0.0;
    double upwardFraction01 = 0.0;
    double upwardFluxLm = 0.0;
    double effectiveUpwardFluxLm = 0.0;
    double skyglowCdM2 = 0.0;           // at receptor
    double brightening01 = 0.0;         // fraction of natural
    std::optional<double> combinedMagPerArcsec2;
    int bortleClass = 0;                // combined-sky proxy
    std::optional<double> distanceForBudgetKm;
    std::optional<double> maxLuminanceCdM2;
    double annualUpwardMlmHours = 0.0;
};
struct SkyPlan {
    bool ok = false;
    std::vector<SkySitePlan> sites;  // valid sites, input order
    std::string worstSiteId;         // highest brightening
    double maxBrightening01 = 0.0;
    IssueList issues;
};
SkyPlan planSky(const std::vector<SkySite>& sites);
std::string skyCsv(const SkyPlan& plan);
std::string skyJson(const SkyPlan& plan);
std::string skyReportText(const SkyPlan& plan);
std::string explainSkyAI(const SkyPlan& plan);

}  // namespace lumen::led18

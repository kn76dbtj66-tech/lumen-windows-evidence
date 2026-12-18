#pragma once
// LUMEN led20 -- wind-blown sand / dust-storm planning (demo only).
// Models: Bagnold threshold friction velocity and log-profile wind,
// Lettau saltation mass flux, grain mass / kinetic energy / impact
// rate, Finnie-shaped power-law impact erosion (wear depth per
// storm-hour and over a horizon, with exact inverses), Stokes
// settling velocity and fall time, and Koschmieder visibility from
// an extinction coefficient or a PM mass-extinction efficiency.
// Distinct from led17 soiling deposition / cleaning abrasion and
// led12 wind load/ballast: this is grain-impact erosion of the face
// and storm visibility. Planning estimate only; unknown grain or
// wind inputs are errors, never within limits.
#include "lumen/led20/common.hpp"

namespace lumen::led20 {

// Threshold friction velocity (m/s), Bagnold form:
// u*t = A * sqrt(((rho_p - rho_a)/rho_a) * g * d), A ~ 0.1 dry sand.
// 0 invalid (non-positive densities/diameter, rho_p <= rho_a).
double thresholdFrictionVelocityMs(double grainDiameterM,
                                   double particleDensityKgM3 = 2650.0,
                                   double airDensityKgM3 = 1.225,
                                   double coefficientA = 0.1);
// Friction velocity from a reference wind via log profile:
// u* = kappa * U / ln(z/z0). 0 invalid (z <= z0, U < 0).
double frictionVelocityMs(double windSpeedMs, double heightM,
                          double roughnessLengthM,
                          double vonKarman = 0.41);
// Inverse: reference wind speed producing a given u*. 0 invalid.
double windSpeedForFrictionVelocityMs(double frictionVelocityMsValue,
                                      double heightM,
                                      double roughnessLengthM,
                                      double vonKarman = 0.41);
// Wind speed at another height under the same log profile.
double windSpeedAtHeightMs(double windSpeedMs, double fromHeightM,
                           double toHeightM, double roughnessLengthM);
// Mobility ratio u*/u*t; <= 1 means no saltation in this model.
// 0 invalid.
double mobilityRatio(double frictionVelocityMsValue,
                     double thresholdFrictionVelocityMsValue);

enum class GrainClass { Dust, FineSand, MediumSand, CoarseSand, Granule };
const char* toString(GrainClass g);
std::optional<GrainClass> parseGrainClass(const std::string& s);
// Wentworth-shaped classes by diameter (mm): <0.0625 dust,
// <0.25 fine, <0.5 medium, <2 coarse, >=2 granule.
// nullopt for diameter <= 0 / invalid (unknown, never a class).
std::optional<GrainClass> classifyGrain(double diameterMm);

// Lettau saltation mass flux (kg/m/s across a unit width):
// q = C * (rho_a/g) * u*^3 * (1 - (u*t/u*)^2), C ~ 4.2;
// 0 at/below threshold and on invalid input.
double saltationFluxKgPerMPerS(double frictionVelocityMsValue,
                               double thresholdFrictionVelocityMsValue,
                               double airDensityKgM3 = 1.225,
                               double coefficientC = 4.2);
// Mass (kg) of one spherical grain: rho_p * pi/6 * d^3.
double grainMassKg(double diameterM, double particleDensityKgM3 = 2650.0);
// Kinetic energy (J) of one grain at impact speed v: 0.5 m v^2.
double grainKineticEnergyJ(double diameterM, double impactSpeedMs,
                           double particleDensityKgM3 = 2650.0);
// Impact speed model: grains strike at a caller fraction of the
// reference wind (saltation grains lag the wind). 0 invalid.
double impactSpeedMs(double windSpeedMs, double speedFraction01);
// Kinetic-energy flux on a vertical face (W/m2) from a mass flux
// per unit area: 0.5 * massFlux * v^2. 0 invalid.
double kineticEnergyFluxWm2(double massFluxKgM2PerS, double impactSpeedMs);

// Erosion wear depth rate (um/h): k * massFlux * v^exponent,
// exponent ~2-3 (Finnie-shaped); k is a caller material factor in
// um/h per (kg/m2/s * (m/s)^exponent). 0 invalid / no flux.
double erosionRateUmPerHour(double massFluxKgM2PerS, double impactSpeedMs,
                            double materialK, double velocityExponent = 2.5);
// Wear depth (um) over storm hours at a constant rate.
double wearDepthUm(double rateUmPerHour, double stormHours);
// Inverse: storm hours consuming a wear budget. nullopt invalid /
// zero rate (budget never consumed in this model).
std::optional<double> stormHoursForWearUm(double wearBudgetUm,
                                          double rateUmPerHour);
// Inverse: mass flux that just meets a wear budget over the given
// storm hours at the given impact speed. nullopt invalid.
std::optional<double> massFluxForWearBudget(double wearBudgetUm,
                                            double stormHours,
                                            double impactSpeedMs,
                                            double materialK,
                                            double velocityExponent = 2.5);
// Remaining coating (um) after wear, floored at 0. 0 invalid.
double remainingCoatingUm(double coatingUm, double wearUm);
// Fraction of coating consumed, clamped 0..1. 0 invalid.
double coatingConsumed01(double coatingUm, double wearUm);

// Stokes settling velocity (m/s): (rho_p-rho_a) g d^2 / (18 mu).
// Valid only for small grains (Re << 1); caller checks regime.
double stokesSettlingVelocityMs(double diameterM,
                                double particleDensityKgM3 = 2650.0,
                                double airDensityKgM3 = 1.225,
                                double airViscosityPaS = 1.81e-5);
// Particle Reynolds number rho_a * v * d / mu (regime check).
double particleReynolds(double diameterM, double velocityMs,
                        double airDensityKgM3 = 1.225,
                        double airViscosityPaS = 1.81e-5);
// Fall time (s) from a height at a settling velocity, optionally
// shortened by a downward air motion. nullopt invalid / no fall.
std::optional<double> fallTimeS(double heightM, double settlingVelocityMs,
                                double downwardAirMs = 0.0);
// Horizontal drift (m) while falling: wind * fall time.
double driftDistanceM(double windSpeedMs, double fallTimeSValue);

// Koschmieder visibility (m): 3.912 / extinction(1/m) (2% contrast).
// 0 invalid. Inverse: extinction for a target visibility.
double visibilityM(double extinctionPerM);
std::optional<double> extinctionForVisibilityPerM(double visibilityMValue);
// Extinction (1/m) from PM mass concentration (ug/m3) and a mass
// extinction efficiency (m2/g): beta = conc * 1e-6 g/ug * eff.
double extinctionFromPmPerM(double concentrationUgM3,
                            double massExtinctionEfficiencyM2PerG);
// Transmittance over a path: exp(-beta * path). 0 invalid.
double pathTransmittance01(double extinctionPerM, double pathM);
// Contrast retained over a path equals transmittance in this model;
// path (m) at which contrast falls to a target. nullopt invalid.
std::optional<double> pathForContrastM(double extinctionPerM,
                                       double contrast01);

struct SandExposure {
    std::string id = "FACE1";
    // Unknown-critical inputs: nullopt = unknown, an error, and the
    // entry is excluded -- never treated as within limits.
    std::optional<double> windSpeedMs = 18.0;      // at reference height
    std::optional<double> grainDiameterMm = 0.25;
    double referenceHeightM = 3.0;
    double roughnessLengthM = 0.01;
    double particleDensityKgM3 = 2650.0;
    double airDensityKgM3 = 1.225;
    double impactSpeedFraction01 = 0.6;
    // Face mass flux per unit area (kg/m2/s); caller-supplied storm
    // value. nullopt = unknown.
    std::optional<double> faceMassFluxKgM2PerS = 0.002;
    double materialK = 0.05;        // erosion factor, see rate model
    double velocityExponent = 2.5;
    double coatingUm = 60.0;
    double stormHoursPerYear = 40.0;
    double horizonYears = 10.0;
    double wearLimitUm = 30.0;      // caller planning limit
    double pmConcentrationUgM3 = 800.0;
    double massExtinctionEfficiencyM2PerG = 4.0;
    double visibilityLimitM = 500.0;  // caller planning limit
};
IssueList validateSandExposure(const SandExposure& e);

struct SandExposurePlan {
    std::string id;
    bool ok = false;  // within caller limits only; not a certification
    double thresholdFrictionVelocityMs = 0.0;
    double frictionVelocityMs = 0.0;
    double mobilityRatio = 0.0;
    bool saltating = false;
    double saltationFluxKgPerMPerS = 0.0;
    double impactSpeedMs = 0.0;
    double grainKineticEnergyJ = 0.0;
    double erosionRateUmPerHour = 0.0;
    double wearOverHorizonUm = 0.0;
    double remainingCoatingUm = 0.0;
    std::optional<double> yearsToWearLimit;
    // Shelter factor (flux multiplier 0..1) that would just meet
    // the wear limit over the horizon; 1 = no shelter needed.
    std::optional<double> requiredShelterFactor01;
    double visibilityM = 0.0;
};
struct SandPlan {
    bool ok = false;
    std::vector<SandExposurePlan> exposures;  // valid, input order
    std::string worstExposureId;  // most coating consumed
    double maxWearOverHorizonUm = 0.0;
    IssueList issues;
};
SandPlan planSand(const std::vector<SandExposure>& exposures);
std::string sandCsv(const SandPlan& plan);
std::string sandJson(const SandPlan& plan);
std::string sandReportText(const SandPlan& plan);
std::string explainSandAI(const SandPlan& plan);

}  // namespace lumen::led20

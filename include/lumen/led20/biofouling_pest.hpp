#pragma once
// LUMEN led20 -- biological fouling & pest planning (demo only).
// Models: logistic algae/biofilm coverage with exact time inverse,
// a simplified mould-growth rate vs temperature and relative
// humidity (triangular temperature response, RH threshold), insect
// exclusion by mesh aperture vs body width (open-area and airflow
// penalty of the mesh), bird-perch deterrent coverage, guano acid
// load and neutralising dose, and vegetation encroachment growth
// with the shading geometry of a hedge/tree line in front of the
// wall. Distinct from led17 soiling/cleaning, led14 moisture
// ingress and led18 skyglow: this is living growth and pest access.
// Planning estimate only -- not a biological, health or pest-
// control certification. Unknown species/conditions are errors,
// never within limits.
#include "lumen/led20/common.hpp"

namespace lumen::led20 {

// Logistic coverage fraction: K / (1 + exp(-r (t - t0))), t in days,
// r per day, K carrying capacity (<=1). 0 invalid.
double logisticCoverage01(double days, double ratePerDay,
                          double midpointDays,
                          double carryingCapacity01 = 1.0);
// Inverse: days at which coverage reaches a target in (0,K).
// nullopt invalid / target outside (0,K).
std::optional<double> daysForCoverage(double coverage01, double ratePerDay,
                                      double midpointDays,
                                      double carryingCapacity01 = 1.0);
// Growth rate at peak (midpoint): r*K/4 per day. 0 invalid.
double peakGrowthRatePerDay(double ratePerDay,
                            double carryingCapacity01 = 1.0);
// Doubling time (days) in the exponential phase: ln2 / r.
std::optional<double> doublingTimeDays(double ratePerDay);
// Coverage after a cleaning that removes a fraction, then regrowth
// is modelled by re-seeding the logistic at the residual: returns
// the equivalent logistic time (days) for the residual coverage.
std::optional<double> equivalentAgeDays(double residualCoverage01,
                                        double ratePerDay,
                                        double midpointDays,
                                        double carryingCapacity01 = 1.0);

// Simplified mould growth rate (mm/day): base rate scaled by a
// triangular temperature factor (0 at tMin/tMax, 1 at tOpt) and an
// RH factor ((RH-RHcrit)/(100-RHcrit))^power above the critical
// RH, 0 below it. Illustrative shape, not a species model.
double mouldGrowthMmPerDay(double temperatureC, double relativeHumidity01,
                           double baseRateMmPerDay, double tMinC = 0.0,
                           double tOptC = 25.0, double tMaxC = 40.0,
                           double criticalRh01 = 0.8, double rhPower = 1.0);
// Temperature factor alone (triangular, 0..1). 0 invalid ordering.
double mouldTemperatureFactor01(double temperatureC, double tMinC = 0.0,
                                double tOptC = 25.0, double tMaxC = 40.0);
// RH factor alone. 0 at/below critical RH and on invalid input.
double mouldRhFactor01(double relativeHumidity01, double criticalRh01 = 0.8,
                       double rhPower = 1.0);
// Days for a colony radius to reach a size at a constant rate.
// nullopt invalid / zero rate.
std::optional<double> daysForColonyMm(double sizeMm, double rateMmPerDay);
// RH (fraction) that just holds growth to a target rate at a given
// temperature. nullopt invalid / unreachable (even saturated air
// grows slower, or dry air already exceeds the target).
std::optional<double> rhForMouldRate01(double targetRateMmPerDay,
                                       double temperatureC,
                                       double baseRateMmPerDay,
                                       double tMinC = 0.0, double tOptC = 25.0,
                                       double tMaxC = 40.0,
                                       double criticalRh01 = 0.8,
                                       double rhPower = 1.0);

enum class PestKind { Midge, Mosquito, Wasp, Rodent, Bird, Unknown };
const char* toString(PestKind p);
// Unknown/unrecognised names parse to nullopt -- never to a kind
// that could be treated as excluded or within limits.
std::optional<PestKind> parsePestKind(const std::string& s);
// Illustrative body width (mm) that must pass an aperture for the
// pest to enter; nullopt for Unknown (never assumed excluded).
std::optional<double> pestBodyWidthMm(PestKind p);

// Mesh aperture (mm) from pitch and wire diameter: pitch - wire.
// 0 invalid (wire >= pitch).
double meshApertureMm(double pitchMm, double wireDiameterMm);
// Open-area fraction of a square mesh: (aperture/pitch)^2.
double meshOpenArea01(double pitchMm, double wireDiameterMm);
// Exclusion margin: bodyWidth / aperture; > 1 excluded in this
// rigid-body model. 0 invalid; unknown body width -> nullopt.
std::optional<double> exclusionMargin(double bodyWidthMm, double apertureMm);
// Largest pitch (mm) that still excludes a body width with a given
// wire: bodyWidth + wire (aperture just equals body width).
std::optional<double> maxPitchForExclusionMm(double bodyWidthMm,
                                             double wireDiameterMm);
// Airflow penalty factor of a mesh from open area (screen loss
// shaped): velocity ratio ~ openArea / sqrt(2 - openArea^2)-ish
// simplified to openArea^1.5 here; caller planning value only.
double meshAirflowFactor01(double openArea01);

// Bird deterrent coverage: spikes/pins at a spacing along a perch
// length; coverage fraction = min(1, deterrentWidth/spacing).
double perchCoverage01(double deterrentWidthM, double spacingM);
// Number of deterrent units along a perch at a spacing (ceil).
std::optional<std::int64_t> deterrentUnits(double perchLengthM,
                                           double spacingM);
// Largest spacing (m) achieving a coverage target.
std::optional<double> spacingForCoverageM(double deterrentWidthM,
                                          double coverage01);
// Guano acid load (mol H+ /m2/yr): deposition kg/m2/yr * acid
// content mol/kg. 0 invalid.
double guanoAcidLoadMolM2Yr(double depositionKgM2Yr,
                            double acidContentMolPerKg);
// Neutralising wash dose (g/m2) of an alkali with a molar mass and
// equivalents per mole to neutralise an acid load. nullopt invalid.
std::optional<double> neutraliserDoseGM2(double acidLoadMolM2,
                                         double molarMassGPerMol,
                                         double equivalentsPerMol = 1.0);
// pH of a runoff film: -log10(H+ mol/L) from acid load dissolved
// in a rain depth. nullopt invalid / no acid / no rain.
std::optional<double> runoffPh(double acidLoadMolM2, double rainDepthMm);

// Vegetation height (m) after years of linear growth, capped.
double vegetationHeightM(double initialHeightM, double growthMPerYear,
                         double years, double maxHeightM);
// Years until vegetation reaches a height. nullopt invalid /
// already there returns 0; never (growth 0 or cap below) nullopt.
std::optional<double> yearsToVegetationHeight(double targetHeightM,
                                              double initialHeightM,
                                              double growthMPerYear,
                                              double maxHeightM);
// Shading geometry: shadow length (m) of vegetation of height h
// at sun elevation angle: h / tan(elev). 0 invalid / sun down.
double shadowLengthM(double vegetationHeightMValue, double sunElevationDeg);
// Fraction of a wall (bottom..top heights) shaded by vegetation at
// a distance, sun elevation given: shadow top height at the wall
// is h - distance*tan(elev); shaded fraction clamped 0..1.
double wallShadedFraction01(double vegetationHeightMValue, double distanceM,
                            double sunElevationDeg, double wallBottomM,
                            double wallTopM);
// Clearance (m) to keep: distance at which the shadow top just
// reaches the wall bottom. nullopt invalid / vegetation below
// wall bottom (no clearance needed in this geometry -> 0).
std::optional<double> clearanceDistanceM(double vegetationHeightMValue,
                                         double sunElevationDeg,
                                         double wallBottomM);
// Trim interval (years) to keep vegetation below a height given a
// post-trim height and growth rate. nullopt invalid / no growth.
std::optional<double> trimIntervalYears(double limitHeightM,
                                        double postTrimHeightM,
                                        double growthMPerYear);

struct BioExposure {
    std::string id = "FACE1";
    // Unknown-critical inputs: nullopt / Unknown = error, entry
    // excluded -- never treated as within limits.
    std::optional<double> algaeRatePerDay = 0.002;
    double algaeMidpointDays = 2500.0;
    double algaeCarryingCapacity01 = 0.9;
    double coverageLimit01 = 0.25;   // caller planning limit
    std::optional<double> temperatureC = 22.0;
    std::optional<double> relativeHumidity01 = 0.88;
    double mouldBaseRateMmPerDay = 1.2;
    double mouldLimitMmPerDay = 0.5;  // caller planning limit
    PestKind pest = PestKind::Mosquito;
    double meshPitchMm = 1.4;
    double meshWireMm = 0.3;
    double perchLengthM = 12.0;
    double deterrentWidthM = 0.15;
    double deterrentSpacingM = 0.2;
    double guanoDepositionKgM2Yr = 0.4;
    double guanoAcidMolPerKg = 0.8;
    double vegetationInitialM = 1.2;
    double vegetationGrowthMPerYear = 0.5;
    double vegetationMaxM = 6.0;
    double vegetationDistanceM = 4.0;
    double sunElevationDeg = 35.0;
    double wallBottomM = 2.0;
    double wallTopM = 7.0;
    double horizonYears = 5.0;
    double shadedLimit01 = 0.1;      // caller planning limit
};
IssueList validateBioExposure(const BioExposure& e);

struct BioExposurePlan {
    std::string id;
    bool ok = false;  // within caller limits only; not a certification
    std::optional<double> daysToCoverageLimit;
    double coverageAtHorizon01 = 0.0;
    double mouldRateMmPerDay = 0.0;
    std::optional<double> rhForMouldLimit01;
    double meshApertureMm = 0.0;
    std::optional<double> exclusionMargin;  // nullopt if pest unknown
    double meshOpenArea01 = 0.0;
    double perchCoverage01 = 0.0;
    double guanoAcidLoadMolM2Yr = 0.0;
    double vegetationHeightAtHorizonM = 0.0;
    double shadedFractionAtHorizon01 = 0.0;
    std::optional<double> yearsToShadeLimit;  // approx via height solve
};
struct BioPlan {
    bool ok = false;
    std::vector<BioExposurePlan> exposures;
    std::string worstExposureId;  // highest horizon coverage
    double maxCoverageAtHorizon01 = 0.0;
    IssueList issues;
};
BioPlan planBio(const std::vector<BioExposure>& exposures);
std::string bioCsv(const BioPlan& plan);
std::string bioJson(const BioPlan& plan);
std::string bioReportText(const BioPlan& plan);
std::string explainBioAI(const BioPlan& plan);

}  // namespace lumen::led20

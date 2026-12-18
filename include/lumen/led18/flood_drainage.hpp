#pragma once
// LUMEN led18 -- LED-wall flood & drainage planning (demo).
// Models: hydrostatic pressure/force/overturning moment on a flooded
// base or cabinet row, buoyancy uplift vs ballast with a safety
// factor, orifice ingress through seals/vents, rational-method storm
// runoff, Manning full-bore pipe and rectangular channel capacity
// with a closed-form required-diameter inverse, ponding storage /
// drain time, pump power/energy, and freeboard. Planning estimate
// only: flood depth, rainfall intensity and runoff coefficients are
// caller-supplied site values; nothing here is a drainage design,
// flood-risk assessment or structural certification.
#include "lumen/led18/common.hpp"

namespace lumen::led18 {

// Hydrostatic gauge pressure (kPa) at a depth: rho g h. 0 invalid.
double hydrostaticPressureKPa(double depthM,
                              double densityKgM3 = 1000.0);
// Resultant force (N) on a vertical face of width W flooded to depth
// H on one side: 0.5 rho g W H^2. 0 invalid.
double hydrostaticForceN(double widthM, double depthM,
                         double densityKgM3 = 1000.0);
// Overturning moment (N*m) about the base: force acts H/3 up.
double hydrostaticMomentNm(double widthM, double depthM,
                           double densityKgM3 = 1000.0);
// Depth whose resultant force equals a budget (exact inverse).
std::optional<double> depthForHydrostaticForceM(double forceN, double widthM,
                                                double densityKgM3 = 1000.0);

// Buoyancy uplift (N) on a submerged displaced volume: rho g V.
double buoyancyUpliftN(double submergedVolumeM3,
                       double densityKgM3 = 1000.0);
// Extra ballast mass (kg) so weight >= safetyFactor * uplift, given
// the structure's own mass. 0 when already heavy enough / invalid
// distinguished by validate; returns 0 on invalid input too.
double requiredBallastKg(double submergedVolumeM3, double structureMassKg,
                         double safetyFactor = 1.5,
                         double densityKgM3 = 1000.0);
// Net uplift margin (N): weight - uplift (negative = floats).
double netUpliftMarginN(double submergedVolumeM3, double totalMassKg,
                        double densityKgM3 = 1000.0);

// Orifice ingress flow (m3/s): Cd A sqrt(2 g h). 0 invalid.
double orificeFlowM3s(double areaM2, double headM,
                      double dischargeCoeff = 0.6);
// Ingress volume (litres) over a duration at constant head.
double ingressVolumeLitres(double areaM2, double headM, double durationMin,
                           double dischargeCoeff = 0.6);
// Minutes to fill a volume (litres) through the orifice (inverse).
std::optional<double> minutesToFillLitres(double volumeLitres, double areaM2,
                                          double headM,
                                          double dischargeCoeff = 0.6);

// Rational-method peak runoff (m3/s): C * i(mm/h) * A(m2) / 3.6e6.
double rationalRunoffM3s(double runoffCoeff01, double rainMmPerHour,
                         double catchmentAreaM2);
// Runoff volume (m3) over a storm of given depth: C * depth * A.
double runoffVolumeM3(double runoffCoeff01, double rainDepthMm,
                      double catchmentAreaM2);
// Rain intensity (mm/h) that produces a target peak flow (inverse).
std::optional<double> rainIntensityForRunoffMmH(double flowM3s,
                                                double runoffCoeff01,
                                                double catchmentAreaM2);

// Manning full-bore circular pipe capacity (m3/s):
// (1/n) A R^(2/3) sqrt(S), R = D/4. 0 invalid.
double manningPipeCapacityM3s(double diameterM, double slopeMPerM,
                              double manningN = 0.013);
// Mean velocity (m/s) at full bore. 0 invalid.
double manningPipeVelocityMs(double diameterM, double slopeMPerM,
                             double manningN = 0.013);
// Exact inverse (Q proportional to D^(8/3)): diameter for a flow.
std::optional<double> requiredPipeDiameterM(double flowM3s, double slopeMPerM,
                                            double manningN = 0.013);
// Manning rectangular channel capacity (m3/s) at flow depth d.
double manningChannelCapacityM3s(double widthM, double depthM,
                                 double slopeMPerM, double manningN = 0.03);

// Ponding storage (m3) needed when inflow exceeds outflow for a
// storm duration: max(0, Qin-Qout) * duration. 0 invalid.
double pondingStorageM3(double inflowM3s, double outflowM3s,
                        double durationMin);
// Ponding depth (m) of a stored volume over a footprint.
double pondingDepthM(double volumeM3, double footprintAreaM2);
// Minutes to drain a volume at a net outflow (out - in).
// nullopt when net outflow <= 0 (never drains) or invalid.
std::optional<double> drainMinutes(double volumeM3, double outflowM3s,
                                   double inflowM3s = 0.0);

// Pump shaft power (kW): rho g Q H / eta. 0 invalid.
double pumpPowerKw(double flowM3s, double headM, double efficiency01 = 0.7,
                   double densityKgM3 = 1000.0);
// Pump energy (kWh) over a run time.
double pumpEnergyKwh(double flowM3s, double headM, double hours,
                     double efficiency01 = 0.7);
// Flow (m3/s) needed to move a volume in a time budget (inverse).
std::optional<double> flowToDrainM3s(double volumeM3, double minutes);

// Freeboard (m): plinth/crest height above design flood depth
// (negative = overtopped). NaN-safe: 0 on invalid input.
double freeboardM(double crestHeightM, double floodDepthM);
// Plinth height (m) needed for a target freeboard: depth + target.
double requiredPlinthHeightM(double floodDepthM, double targetFreeboardM);

struct FloodSite {
    std::string id = "WALL1";
    double catchmentAreaM2 = 1000.0;
    double runoffCoeff01 = 0.9;
    double rainMmPerHour = 50.0;        // design intensity
    double stormDurationMin = 30.0;
    double pipeDiameterM = 0.15;
    double pipeSlopeMPerM = 0.01;
    double manningN = 0.013;
    double wallWidthM = 10.0;           // flooded face width
    double floodDepthM = 0.3;           // design flood depth
    double submergedVolumeM3 = 2.0;     // displaced volume at depth
    double structureMassKg = 3500.0;
    double safetyFactor = 1.5;          // against flotation
    double plinthHeightM = 0.6;         // cabinet base height
    double targetFreeboardM = 0.3;
    double pondingFootprintM2 = 100.0;
};
IssueList validateFloodSite(const FloodSite& s);

struct FloodSitePlan {
    std::string id;
    bool ok = false;
    double runoffM3s = 0.0;
    double pipeCapacityM3s = 0.0;
    double pipeUtilisation01 = 0.0;     // runoff / capacity (>1 floods)
    std::optional<double> requiredPipeDiameterM;
    double hydrostaticForceN = 0.0;
    double hydrostaticMomentNm = 0.0;
    double upliftN = 0.0;
    double requiredBallastKg = 0.0;
    double freeboardM = 0.0;
    double requiredPlinthHeightM = 0.0;
    double pondingStorageM3 = 0.0;      // inflow above pipe capacity
    double pondingDepthM = 0.0;
};
struct FloodPlan {
    bool ok = false;
    std::vector<FloodSitePlan> sites;  // valid sites, input order
    std::string worstSiteId;           // highest pipe utilisation
    double maxPipeUtilisation01 = 0.0;
    IssueList issues;
};
FloodPlan planFlood(const std::vector<FloodSite>& sites);
std::string floodCsv(const FloodPlan& plan);
std::string floodJson(const FloodPlan& plan);
std::string floodReportText(const FloodPlan& plan);
std::string explainFloodAI(const FloodPlan& plan);

}  // namespace lumen::led18

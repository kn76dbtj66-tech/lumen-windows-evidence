#pragma once
// LUMEN led18 -- LED-wall hail-impact planning (demo).
// Models: spherical stone mass, drag-balance terminal velocity
// v = sqrt(4 g d rhoIce / (3 Cd rhoAir)), kinetic energy (exactly
// proportional to d^4, hence a closed-form diameter inverse), the
// face-normal velocity component under tilt + wind drive, mean impact
// force/pressure over a stopping distance, a logistic damage law in
// normal energy, Poisson hit expectation over the projected face, and
// protective-screen attenuation. Planning estimate only: design hail
// size/frequency are site climatology the caller must supply; nothing
// here certifies a module, mask or screen against impact.
#include "lumen/led18/common.hpp"

namespace lumen::led18 {

enum class HailClass { Graupel, Small, Moderate, Large, VeryLarge, Giant };
const char* toString(HailClass c);
std::optional<HailClass> parseHailClass(const std::string& s);
// Planning size bands by diameter (mm): <5 graupel, <15 small,
// <25 moderate, <45 large, <75 very-large, else giant. nullopt <= 0.
std::optional<HailClass> classifyHailDiameterMm(double diameterMm);

// Spherical stone mass (kg). 0 on invalid input.
double hailStoneMassKg(double diameterMm, double iceDensityKgM3 = 917.0);
// Drag-balance terminal velocity (m/s). 0 on invalid input.
double hailTerminalVelocityMs(double diameterMm, double dragCoeff = 0.55,
                              double iceDensityKgM3 = 917.0,
                              double airDensityKgM3 = 1.225);
// Total kinetic energy at terminal velocity (J). 0 invalid.
double hailKineticEnergyJ(double diameterMm, double dragCoeff = 0.55,
                          double iceDensityKgM3 = 917.0,
                          double airDensityKgM3 = 1.225);
// KE per unit stone cross-section (J/m2) -- face loading proxy.
double hailEnergyPerAreaJM2(double diameterMm, double dragCoeff = 0.55,
                            double iceDensityKgM3 = 917.0,
                            double airDensityKgM3 = 1.225);
// Exact inverse of the d^4 law: diameter (mm) whose terminal KE is
// the budget. nullopt on invalid input.
std::optional<double> hailDiameterForEnergyMm(double energyJ,
                                              double dragCoeff = 0.55,
                                              double iceDensityKgM3 = 917.0,
                                              double airDensityKgM3 = 1.225);

// Face-normal impact speed (m/s): hail falls at terminal velocity,
// wind drives it horizontally onto the face. tiltFromVerticalDeg
// 0 = vertical face (only wind is normal), 90 = face-up (all of the
// fall is normal). vn = vt*sin(tilt) + wind*cos(tilt). 0 invalid.
double hailNormalSpeedMs(double diameterMm, double tiltFromVerticalDeg,
                         double windMs = 0.0, double dragCoeff = 0.55);
// Normal-component kinetic energy (J): 0.5 m vn^2 -- the part that
// dents/cracks; the tangential part glances off.
double hailNormalEnergyJ(double diameterMm, double tiltFromVerticalDeg,
                         double windMs = 0.0, double dragCoeff = 0.55);
// Inverse by bisection (monotone in d even with wind): diameter whose
// normal energy equals the budget. nullopt when unreachable/invalid
// (e.g. vertical face, no wind: normal energy is 0 at every size).
std::optional<double> hailDiameterForNormalEnergyMm(
    double energyJ, double tiltFromVerticalDeg, double windMs = 0.0,
    double dragCoeff = 0.55);

// Mean impact force (N) if the normal energy is absorbed over a
// stopping distance (mask flex / stone crush). 0 invalid.
double hailMeanImpactForceN(double normalEnergyJ, double stoppingDistanceMm);
// Mean pressure (kPa) over the contact patch: force /
// (contactFraction * stone cross-section). 0 invalid.
double hailMeanImpactPressureKPa(double diameterMm, double normalEnergyJ,
                                 double stoppingDistanceMm,
                                 double contactFraction01 = 0.5);

// Logistic damage probability per hit: 1/(1+(E50/E)^k), so E=E50 is
// 50% and each doubling multiplies the odds by 2^k. 0 invalid.
double hailDamageProbability01(double normalEnergyJ, double e50J,
                               double steepness = 2.0);
// Projected-face exposure factor for a vertical stone flux plus wind
// drive: sin(tilt) + (wind/vt)*cos(tilt), clamped >= 0. 0 invalid.
double hailExposureFactor(double diameterMm, double tiltFromVerticalDeg,
                          double windMs = 0.0, double dragCoeff = 0.55);
// Expected stones striking the face in one event:
// fluxPerM2 (per horizontal m2) * area * exposure. 0 invalid.
double hailExpectedHits(double stonesPerM2PerEvent, double areaM2,
                        double diameterMm, double tiltFromVerticalDeg,
                        double windMs = 0.0);
// Poisson P(at least one damaging hit) for a mean damaging-hit count.
double hailAtLeastOneDamage01(double meanDamagingHits);
// Expected damaged modules per event: modules spread the hits evenly,
// each module is damaged with 1-exp(-hitsPerModule * pDamage).
double hailExpectedDamagedModules(double expectedHits, int moduleCount,
                                  double damageProbability01);
// Mean years between events that damage at least one module:
// 1/(eventsPerYear * P). nullopt when either factor is 0/invalid.
std::optional<double> hailDamageReturnPeriodYears(
    double eventsPerYear, double atLeastOneDamage01);

// Protective screen: residual normal energy after a screen that
// transmits transmission01 of the energy. 0 invalid.
double hailScreenResidualEnergyJ(double normalEnergyJ,
                                 double transmission01);
// Transmission a screen must achieve to meet an energy budget:
// min(1, budget/energy). nullopt on invalid input.
std::optional<double> hailRequiredScreenTransmission01(double normalEnergyJ,
                                                       double budgetJ);

struct HailSite {
    std::string id = "WALL1";
    double areaM2 = 40.0;
    double tiltFromVerticalDeg = 0.0;   // 0 vertical, 90 face-up
    double designDiameterMm = 25.0;     // design stone
    double windMs = 10.0;               // storm wind onto the face
    double eventsPerYear = 0.2;         // design-size events / year
    double stonesPerM2PerEvent = 2.0;  // per horizontal m2
    int moduleCount = 200;
    double moduleCost = 180.0;          // replacement cost each
    double damageE50J = 2.0;            // normal energy at 50% damage
    double screenTransmission01 = 1.0;  // 1 = no screen fitted
    double energyBudgetJ = 1.0;         // residual-energy budget
    double stoppingDistanceMm = 2.0;
};
IssueList validateHailSite(const HailSite& s);

struct HailSitePlan {
    std::string id;
    bool ok = false;
    HailClass hailClass = HailClass::Moderate;
    double stoneMassKg = 0.0;
    double terminalVelocityMs = 0.0;
    double kineticEnergyJ = 0.0;
    double normalEnergyJ = 0.0;
    double residualEnergyJ = 0.0;       // after screen
    double meanImpactForceN = 0.0;
    double meanImpactPressureKPa = 0.0;
    double damageProbability01 = 0.0;   // per hit, at residual energy
    double expectedHitsPerEvent = 0.0;
    double expectedDamagedPerEvent = 0.0;
    double atLeastOneDamage01 = 0.0;    // per event
    std::optional<double> damageReturnPeriodYears;
    double annualExpectedCost = 0.0;
    std::optional<double> requiredScreenTransmission01;
    std::optional<double> maxDiameterForBudgetMm;  // no screen
};
struct HailPlan {
    bool ok = false;
    std::vector<HailSitePlan> sites;  // valid sites, input order
    std::string worstSiteId;          // highest annual expected cost
    double totalAnnualExpectedCost = 0.0;
    IssueList issues;
};
HailPlan planHail(const std::vector<HailSite>& sites);
std::string hailCsv(const HailPlan& plan);
std::string hailJson(const HailPlan& plan);
std::string hailReportText(const HailPlan& plan);
std::string explainHailAI(const HailPlan& plan);

}  // namespace lumen::led18

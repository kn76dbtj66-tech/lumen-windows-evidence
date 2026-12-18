#pragma once
// LUMEN led17 -- LED-wall soiling & cleaning planning (demo).
// Models: environment deposition rates, a saturating luminance-loss
// curve loss = maxLoss*(1-exp(-mass/massScale)) and its exact inverse
// (days to a loss budget), rain self-washing vs tilt, luminance /
// extra-power compensation, cleaning water/time/cost, the cost-optimal
// cleaning interval under a linear-loss penalty model
// (T* = sqrt(2*C/(P*a))), and coating abrasion over repeated cleans.
// Planning estimate only: deposition is site-specific (measure it);
// nothing here schedules a real crew or controls brightness.
#include "lumen/led17/common.hpp"

namespace lumen::led17 {

enum class SoilingEnvironment {
    IndoorClean, IndoorPublic, Urban, Industrial, CoastalSalt, DesertDust
};
const char* toString(SoilingEnvironment e);
std::optional<SoilingEnvironment> parseSoilingEnvironment(const std::string& s);
// Illustrative planning deposition rate (g/m2/day) per environment.
double depositionRateGPerM2Day(SoilingEnvironment e);

// Deposited mass (g/m2) after `days` at a constant rate. 0 invalid.
double depositedMassGPerM2(double rateGPerM2Day, double days);
// Saturating luminance-loss fraction 0..maxLoss01 for a deposited
// mass; massScaleGPerM2 is the mass reaching ~63% of maxLoss.
// 0 on invalid input (maxLoss in (0,1], scale > 0).
double soilingLoss01(double massGPerM2, double maxLoss01 = 0.35,
                     double massScaleGPerM2 = 2.0);
// Loss fraction after `days` at a constant deposition rate.
double soilingLossAfterDays01(double rateGPerM2Day, double days,
                              double maxLoss01 = 0.35,
                              double massScaleGPerM2 = 2.0);
// Exact inverse: days until loss reaches targetLoss01. nullopt when
// target >= maxLoss (asymptote, never reached) or input invalid.
std::optional<double> daysToLoss01(double rateGPerM2Day, double targetLoss01,
                                   double maxLoss01 = 0.35,
                                   double massScaleGPerM2 = 2.0);
// Mean loss fraction over a cleaning interval [0,T] (analytic integral
// of the saturating curve). 0 on invalid input.
double meanLoss01(double rateGPerM2Day, double intervalDays,
                  double maxLoss01 = 0.35, double massScaleGPerM2 = 2.0);

// Luminance retained after soiling: clean*(1-loss). 0 invalid.
double retainedLuminanceCdM2(double cleanCdM2, double loss01);
// Clean luminance needed so the soiled wall still meets a target:
// target/(1-loss). nullopt at loss >= 1 or invalid.
std::optional<double> requiredCleanLuminanceCdM2(double targetCdM2,
                                                 double loss01);
// Extra drive-power fraction to compensate a loss by over-driving:
// loss/(1-loss) (0.2 loss -> +25% power). nullopt at loss >= 1.
std::optional<double> compensationPowerFraction(double loss01);

// Fraction of deposited mass washed off by rain: saturating in rain
// depth, scaled by exposure (tiltFromVerticalDeg 0 = vertical face
// catches least, 90 = facing up catches all). 0..1, 0 invalid.
double rainWashFraction01(double rainMm, double tiltFromVerticalDeg);
// Mass remaining after a rain event. 0 on invalid input.
double massAfterRainGPerM2(double massGPerM2, double rainMm,
                           double tiltFromVerticalDeg);

// Cleaning logistics. All 0 on invalid input.
double cleaningWaterLitres(double areaM2, double litresPerM2);
double cleaningTimeHours(double areaM2, double rateM2PerHourPerPerson,
                         int crewSize);
// Cost of one clean: fixed + area*perM2 + crew*hours*hourlyRate.
double cleaningCost(double fixedCost, double areaM2, double costPerM2,
                    double crewHours, double hourlyRatePerPerson);

// Cost-optimal interval (days) minimising cleanCost/T + P*a*T/2,
// where a = early loss rate (fraction/day) and P = penalty cost per
// day at 100% loss (lost brightness value / extra power / complaints).
// T* = sqrt(2*C/(P*a)). nullopt on invalid input.
std::optional<double> optimalIntervalDays(double cleanCost,
                                          double penaltyPerDayFullLoss,
                                          double lossRatePerDay);
// Early (near-clean) loss rate a = maxLoss*rate/massScale (fraction/day).
double earlyLossRatePerDay(double rateGPerM2Day, double maxLoss01 = 0.35,
                           double massScaleGPerM2 = 2.0);
// Total annualised cost at a chosen interval under the same linear
// model: 365*(C/T + P*a*T/2). 0 on invalid input.
double annualCostAtInterval(double cleanCost, double penaltyPerDayFullLoss,
                            double lossRatePerDay, double intervalDays);
double cleansPerYear(double intervalDays);  // 365/T, 0 invalid

// Coating abrasion: cumulative wear fraction after n cleans at a
// per-clean wear (multiplicative): 1-(1-w)^n. 0 invalid.
double coatingWear01(int cleans, double wearPerClean01);
// Cleans until wear reaches a limit (exact inverse, rounded up).
// nullopt when wear per clean is 0/invalid or limit outside (0,1).
std::optional<int> cleansToWearLimit(double wearPerClean01, double limit01);

struct SoilingZone {
    std::string id = "WALL1";
    double areaM2 = 40.0;
    SoilingEnvironment environment = SoilingEnvironment::Urban;
    double customRateGPerM2Day = -1.0;  // >=0 overrides environment rate
    double maxLoss01 = 0.35;
    double massScaleGPerM2 = 2.0;
    double cleanLuminanceCdM2 = 1500.0;
    double minLuminanceCdM2 = 1100.0;   // must stay above this
    double plannedIntervalDays = 30.0;
    double cleanFixedCost = 250.0;
    double cleanCostPerM2 = 6.0;
    double waterLitresPerM2 = 2.0;
    double penaltyPerDayFullLoss = 400.0;
    double wearPerClean01 = 0.0002;
    double wearLimit01 = 0.10;
    double horizonYears = 10.0;
};
IssueList validateSoilingZone(const SoilingZone& z);

struct SoilingZonePlan {
    std::string id;
    bool ok = false;
    double rateGPerM2Day = 0.0;
    double lossAtPlanned01 = 0.0;
    double meanLossPlanned01 = 0.0;
    double retainedAtPlannedCdM2 = 0.0;
    std::optional<double> daysToMinLuminance;  // loss budget exhausted
    std::optional<double> optimalIntervalDaysValue;
    double recommendedIntervalDays = 0.0;  // min(optimal, days-to-min)
    double costPerClean = 0.0;
    double annualCostPlanned = 0.0;
    double annualCostRecommended = 0.0;
    double annualWaterLitres = 0.0;  // at recommended interval
    std::optional<int> cleansToWearLimitValue;
    double wearOverHorizon01 = 0.0;  // at recommended interval
};
struct SoilingPlan {
    bool ok = false;
    std::vector<SoilingZonePlan> zones;  // valid zones, input order
    std::string worstZoneId;             // shortest days-to-min
    double totalAnnualCostRecommended = 0.0;
    double totalAnnualWaterLitres = 0.0;
    IssueList issues;
};
SoilingPlan planSoiling(const std::vector<SoilingZone>& zones);
std::string soilingCsv(const SoilingPlan& plan);
std::string soilingJson(const SoilingPlan& plan);
std::string soilingReportText(const SoilingPlan& plan);
std::string explainSoilingAI(const SoilingPlan& plan);

}  // namespace lumen::led17

#pragma once
// LUMEN led22 -- indoor-air planning (demo only): single-zone
// well-mixed mass balance for VOC offgassing from LED wall
// materials/coatings and occupant CO2 ventilation. Distinct from
// led17 wall waste heat and led4 cooling airflow: this is
// pollutant concentration, not temperature. Planning estimates
// only -- not an indoor-air-quality assessment or certification.
// Unknown emission, airflow, occupancy or limit inputs are errors
// and are never treated as clean air.
#include "lumen/led22/common.hpp"

namespace lumen::led22 {

// Air changes per hour from airflow (m3/h) and volume (m3).
std::optional<double> airChangesPerHour(double airflowM3H, double volumeM3);
std::optional<double> airflowForAchM3H(double ach, double volumeM3);
// Effective airflow after a mixing factor in (0,1].
std::optional<double> effectiveAirflowM3H(double airflowM3H,
                                          double mixingFactor);

// Steady state C = E / (Q + k*V): E mg/h, Q m3/h, k 1/h decay/
// deposition, V m3 -> mg/m3. nullopt on invalid input.
std::optional<double> steadyStateMgM3(double emissionMgH, double airflowM3H,
                                      double decayPerH, double volumeM3);
// Inverses of the steady state.
std::optional<double> emissionForConcentrationMgH(double concMgM3,
                                                  double airflowM3H,
                                                  double decayPerH,
                                                  double volumeM3);
// Airflow needed for a target; 0 when decay alone already suffices.
std::optional<double> airflowForConcentrationM3H(double emissionMgH,
                                                 double targetMgM3,
                                                 double decayPerH,
                                                 double volumeM3);
// Transient C(t) = Css + (C0-Css)*exp(-(Q/V+k)*t), t in hours.
std::optional<double> concentrationAtTimeMgM3(double c0MgM3,
                                              double emissionMgH,
                                              double airflowM3H,
                                              double decayPerH,
                                              double volumeM3,
                                              double elapsedH);
// Purge time (h) from C0 down to target with no source; 0 if
// already at/below target, nullopt if it can never get there.
std::optional<double> purgeTimeH(double c0MgM3, double targetMgM3,
                                 double ach, double decayPerH);

// Source emission decay E(t) = E0*exp(-k*t), t in days.
std::optional<double> emissionAtDayMgH(double e0MgH, double decayPerDay,
                                       double day);
std::optional<double> emissionHalfLifeDays(double decayPerDay);
// Days until emission falls to a fraction (0,1) of initial.
std::optional<double> daysToEmissionFraction(double fraction,
                                             double decayPerDay);
// Sum of source emissions; nullopt if any entry is invalid
// (an unknown source is never silently dropped).
std::optional<double> totalEmissionMgH(const std::vector<double>& sourcesMgH);

// Occupant CO2: steady ppm = outdoor + G/Q * 1e6, G total L/s,
// Q in L/s. nullopt on invalid input.
std::optional<double> steadyCo2Ppm(double outdoorPpm, double generationLs,
                                   double airflowLs);
std::optional<double> airflowForCo2Ls(double outdoorPpm, double targetPpm,
                                      double generationLs);
// Whole occupants supportable at a CO2 target (floor). nullopt if
// target <= outdoor (unreachable) or inputs invalid.
std::optional<int> maxOccupantsForCo2(double outdoorPpm, double targetPpm,
                                     double perPersonLs, double airflowLs);
// Illustrative sedentary CO2 generation (L/s per person).
inline constexpr double kSedentaryCo2LsPerPerson = 0.0052;

// Unit conversion via ideal gas: mg/m3 = ppm * M / Vm, Vm molar
// volume (L/mol) at temperature/pressure. 0 on invalid.
double molarVolumeL(double tempC, double pressureKpa);
double ppmToMgM3(double ppm, double molarMassG, double tempC = 25.0,
                 double pressureKpa = 101.325);
double mgM3ToPpm(double mgM3, double molarMassG, double tempC = 25.0,
                 double pressureKpa = 101.325);

enum class Pollutant { Formaldehyde, Tvoc, CarbonDioxide };
const char* toString(Pollutant p);
std::optional<Pollutant> parsePollutant(const std::string& s);
// Illustrative planning limit (mg/m3; CO2 in ppm). Caller limits
// govern -- these defaults never certify air as acceptable.
double illustrativeLimit(Pollutant p);

enum class AirVerdict {
    Indeterminate,        // missing/unknown input -- never clean
    WithinPlanningLimits,
    VentilationRequired,  // above a limit, fixable by airflow plan
    ExceedsPlanningLimits // far above (>=2x) a limit
};
const char* toString(AirVerdict v);
int airVerdictRank(AirVerdict v);  // Indeterminate ranks worst

struct AirInput {
    std::string id;
    std::optional<double> volumeM3;
    std::optional<double> airflowM3H;
    std::optional<double> mixingFactor;       // (0,1], default 1 if set
    std::optional<double> emissionMgH;        // VOC source total
    std::optional<double> decayPerH;
    std::optional<double> vocLimitMgM3;
    std::optional<double> outdoorCo2Ppm;
    std::optional<int> occupants;
    std::optional<double> co2PerPersonLs;
    std::optional<double> co2LimitPpm;
};
struct AirReport {
    std::string id;
    AirVerdict verdict = AirVerdict::Indeterminate;
    std::optional<double> ach;
    std::optional<double> vocMgM3;
    std::optional<double> co2Ppm;
    std::optional<double> requiredAirflowM3H;  // max of VOC/CO2 needs
    IssueList issues;
};
AirReport assessIndoorAir(const AirInput& in);
std::vector<AirReport> assessIndoorAirBatch(const std::vector<AirInput>& ins);
std::optional<AirVerdict> worstAirVerdict(const std::vector<AirReport>& rs);
std::string airReportJson(const AirReport& r);
std::string airReportsCsv(const std::vector<AirReport>& rs);

}  // namespace lumen::led22

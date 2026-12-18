#pragma once
// LUMEN led21 -- crew heat-stress planning (demo only): WBGT
// (outdoor/indoor), Rothfusz heat index, Steadman apparent
// temperature, metabolic-rate and clothing adjustments, a planning
// work/rest allocation model with exact inverse, sweat/hydration
// estimates and an acclimatisation exposure ramp for LED install
// crews. Distinct from led17 wall waste heat and led16 fire/egress:
// this is physiological heat strain, as a planning estimate only
// -- not occupational-health advice or certification. Unknown
// temperature, humidity, workload or clothing inputs are errors
// and are never treated as safe to work.
#include "lumen/led21/common.hpp"

namespace lumen::led21 {

// Wet-bulb globe temperature (degC).
// Outdoor (solar): 0.7*Tnwb + 0.2*Tg + 0.1*Tdb.
// Indoor / no solar: 0.7*Tnwb + 0.3*Tg.
std::optional<double> wbgtOutdoorC(double naturalWetBulbC, double globeC,
                                   double dryBulbC);
std::optional<double> wbgtIndoorC(double naturalWetBulbC, double globeC);
// Inverse: dry-bulb that yields a target outdoor WBGT.
std::optional<double> dryBulbForWbgtOutdoorC(double targetWbgtC,
                                             double naturalWetBulbC,
                                             double globeC);
// Stull (2011) wet-bulb approximation from dry-bulb + RH% -- a
// planning stand-in when no wet-bulb reading exists; still an
// estimate, flagged as such by callers. nullopt outside validity.
std::optional<double> wetBulbStullC(double dryBulbC, double rhPercent);

// Rothfusz heat index (degC in/out, RH%). nullopt below ~27C or
// RH outside 0..100, where the regression is not valid.
std::optional<double> heatIndexC(double dryBulbC, double rhPercent);
// Steadman apparent temperature (shade): Ta + 0.33e - 0.70ws - 4,
// e = vapour pressure (hPa) via Magnus. nullopt on invalid input.
std::optional<double> apparentTemperatureC(double dryBulbC, double rhPercent,
                                           double windMs);
double vapourPressureHpa(double dryBulbC, double rhPercent);  // 0 invalid

enum class MetabolicClass { Rest, Light, Moderate, Heavy, VeryHeavy };
const char* toString(MetabolicClass m);
std::optional<MetabolicClass> parseMetabolicClass(const std::string& s);
// Illustrative metabolic rate (W, whole body) per class.
double metabolicRateW(MetabolicClass m);
// Illustrative continuous-work WBGT planning limit (degC,
// acclimatised crew) per class.
double continuousWbgtLimitC(MetabolicClass m);

enum class Clothing { Normal, DoubleLayer, Coveralls, ImpermeableSuit };
const char* toString(Clothing c);
std::optional<Clothing> parseClothing(const std::string& s);
// WBGT clothing adjustment (degC added) -- illustrative values.
double clothingAdjustmentC(Clothing c);
double effectiveWbgtC(double wbgtC, Clothing c);

// Planning work/rest model: full work at/below the class limit,
// work fraction falls linearly to 0 at limit+6C (stop-work point).
// Returns fraction of each hour that is work, in [0,1].
std::optional<double> workFraction(double effectiveWbgt, MetabolicClass m);
std::optional<double> restMinutesPerHour(double effectiveWbgt, MetabolicClass m);
// Exact inverse: highest effective WBGT allowing a work fraction.
std::optional<double> maxEffectiveWbgtForWorkFraction(double fraction,
                                                       MetabolicClass m);
// Total productive minutes over a shift at that allocation.
std::optional<double> productiveMinutes(double effectiveWbgt, MetabolicClass m,
                                        double shiftHours);

// Sweat-rate planning model (L/h): base by metabolic rate plus a
// WBGT term, clamped to [0.2, 1.8]. Illustrative only.
std::optional<double> sweatRateLPerH(double effectiveWbgt, MetabolicClass m);
// Fluid to plan per hour: sweat rate capped at 1.0 L/h intake.
std::optional<double> plannedIntakeLPerH(double effectiveWbgt, MetabolicClass m);
// Cumulative fluid deficit (L) over a shift at capped intake.
std::optional<double> fluidDeficitL(double effectiveWbgt, MetabolicClass m,
                                    double shiftHours);
// Sodium loss estimate (mg) at an assumed sweat concentration.
double sodiumLossMg(double sweatLitres, double mgPerLitre = 1000.0);

// Acclimatisation exposure ramp (% of full exposure) by day:
// new crew 20,40,60,80,100 (days 1..5+); returning crew
// 50,60,80,100 (days 1..4+). Day < 1 -> nullopt (unknown).
std::optional<double> acclimatisationExposurePercent(int day, bool returningCrew);
// Days until full exposure under the ramp (5 new / 4 returning).
int daysToFullExposure(bool returningCrew);

enum class HeatVerdict {
    Indeterminate,        // missing/unknown input -- never safe
    WithinPlanningLimits,
    WorkRestRequired,
    StopWorkPlanning      // model work fraction is zero
};
const char* toString(HeatVerdict v);
int heatVerdictRank(HeatVerdict v);

struct HeatInput {
    std::string id;
    std::optional<double> naturalWetBulbC;
    std::optional<double> globeC;
    std::optional<double> dryBulbC;   // omit for indoor (no solar)
    bool outdoor = true;
    std::optional<MetabolicClass> metabolic;
    std::optional<Clothing> clothing;
    std::optional<double> shiftHours;
};
struct HeatReport {
    std::string id;
    HeatVerdict verdict = HeatVerdict::Indeterminate;
    std::optional<double> wbgtC;
    std::optional<double> effectiveWbgtC;
    std::optional<double> workFraction;
    std::optional<double> restMinutesPerHour;
    std::optional<double> sweatRateLPerH;
    std::optional<double> fluidDeficitL;
    IssueList issues;
};
HeatReport assessHeatStress(const HeatInput& in);
std::vector<HeatReport> assessHeatStressBatch(const std::vector<HeatInput>& ins);
std::optional<HeatVerdict> worstHeatVerdict(const std::vector<HeatReport>& rs);
std::string heatReportJson(const HeatReport& r);
std::string heatReportsCsv(const std::vector<HeatReport>& rs);

}  // namespace lumen::led21

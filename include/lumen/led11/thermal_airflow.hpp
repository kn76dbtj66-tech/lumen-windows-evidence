#pragma once
// Thermal airflow planning (demo-mode arithmetic). Heat balance
// P = rho*cp*Q*dT with cp = 1005 J/(kg K); air density uses the
// exponential atmosphere rho = 1.225*exp(-altitude/8500) kg/m3
// (documented simplification). Fan curve is the standard quadratic
// p(Q) = p0*(1-(Q/qMax)^2); system resistance p = k*Q^2. Nothing is
// measured, driven or cooled.
#include "lumen/led11/common.hpp"

namespace lumen::led11 {

inline constexpr double kCpAir = 1005.0;        // J/(kg K)
inline constexpr double kRhoSeaLevel = 1.225;   // kg/m3
inline constexpr double kCfmPerM3s = 2118.880003289315;  // 60/0.028316846592
inline constexpr double kBtuPerHourPerWatt = 3.4121416331279417;
inline constexpr double kWattsPerTonCooling = 3516.8528420666677;

// Invalid altitude (non-finite, < -500 or > 10000 m) -> 0.
double airDensityKgM3(double altitudeM);
// Heat actually dumped into the air: electricalW * heatFraction01.
double heatWatts(double electricalW, double heatFraction01);
// Q = P/(rho*cp*dT). Invalid input -> 0.
double requiredAirflowM3s(double heatW, double deltaTK, double altitudeM = 0.0);
// Inverse: dT = P/(rho*cp*Q). Invalid input -> 0.
double airDeltaTK(double heatW, double airflowM3s, double altitudeM = 0.0);
double m3sToCfm(double m3s);
double cfmToM3s(double cfm);
double coolingTons(double heatW);
double btuPerHour(double heatW);

// ---------------------------------------------------------------- fan curve
struct FanSpec {
    double freeAirM3s = 0.50;    // qMax at zero static pressure
    double shutoffPa = 120.0;    // p0 at zero flow
    int count = 1;
    bool series = false;         // false: parallel (flow adds), true: pressure adds
};
IssueList validateFan(const FanSpec& fan);
// Combined curve endpoints after count/series/parallel composition.
double fanFreeAirM3s(const FanSpec& fan);
double fanShutoffPa(const FanSpec& fan);
// Static pressure the fan set develops at flow q (0 outside [0,qMax]).
double fanPressurePa(const FanSpec& fan, double flowM3s);
// Exact operating point against resistance k (Pa per (m3/s)^2):
// Q = sqrt(p0 / (k + p0/qMax^2)). k = 0 -> qMax. Invalid -> 0.
double fanOperatingFlowM3s(const FanSpec& fan, double resistanceK);
// Resistance implied by a design point (flow, pressure): k = p/Q^2.
double resistanceK(double flowM3s, double pressurePa);
// Filter clogging model: effective resistance k/(1-clog01)^2, clog in
// [0,1); clog >= 1 (fully blocked) or invalid -> nullopt.
std::optional<double> cloggedResistanceK(double cleanK, double clog01);
// Days until clog reaches threshold01 at a linear rate per day;
// already there -> 0, never (rate <= 0 and below) -> nullopt.
std::optional<double> daysToClog(double clogNow01, double ratePerDay,
                                 double threshold01);

// ------------------------------------------------------------ wall heat plan
struct ThermalSpec {
    int cabinets = 40;
    double wattsPerCabinet = 450.0;   // electrical draw at planned brightness
    double heatFraction01 = 0.92;     // rest leaves as light through the face
    double inletC = 24.0;
    double maxDeltaTK = 12.0;         // allowed air temperature rise
    double altitudeM = 0.0;
    double resistanceK = 400.0;       // duct/filter/cabinet resistance
    double clog01 = 0.0;              // current filter clogging
    FanSpec fan{};
};
struct ThermalPlan {
    bool ok = false;
    double totalHeatW = 0.0;
    double requiredM3s = 0.0, requiredCfm = 0.0;
    double fanFlowM3s = 0.0;          // operating point, clogging included
    double actualDeltaTK = 0.0;       // rise at the fan operating flow
    double outletC = 0.0;
    double flowMargin01 = 0.0;        // fanFlow/required - 1 (can be < 0)
    double coolingTonsNeeded = 0.0;
    bool sufficient = false;          // fanFlow >= required
    IssueList issues;
};
ThermalPlan planThermal(const ThermalSpec& spec);
// Hottest inlet air that keeps a hotspot at/below limitC when the
// hotspot sits riseFactor * dT above inlet (riseFactor >= 0, typically
// 0.5 mid-cabinet .. 1.5 behind a PSU). Invalid -> nullopt.
std::optional<double> maxInletC(double limitC, double heatW, double airflowM3s,
                                double riseFactor, double altitudeM = 0.0);
// Smallest fan count (parallel, 1..maxFans) whose operating flow meets
// requiredM3s against resistanceK; nullopt if even maxFans falls short
// (reported, never approximated).
std::optional<int> minParallelFans(const FanSpec& single, double resistanceK,
                                   double requiredM3s, int maxFans = 64);

std::string thermalCsv(const ThermalSpec& spec, const ThermalPlan& plan);
std::string thermalJson(const ThermalSpec& spec, const ThermalPlan& plan);
std::string thermalReport(const ThermalSpec& spec, const ThermalPlan& plan);
std::string explainThermalAI(const ThermalPlan& plan);

}  // namespace lumen::led11

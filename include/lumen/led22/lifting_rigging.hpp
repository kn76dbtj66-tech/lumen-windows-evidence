#pragma once
// LUMEN led22 -- lifting/rigging hardware planning (demo only):
// sling leg tension vs angle, two-leg asymmetric equilibrium,
// hitch/temperature/bend derating, crane load-chart interpolation
// (never extrapolated), dynamic hoist load, wind on the load and
// outrigger ground-bearing pressure. Distinct from led4 point
// loads / wind force on the wall: this is the gear that carries
// the lift. Planning estimates only -- not a lift plan approval
// or certification. Unknown load, angle, WLL, chart or ground
// inputs are errors and are never treated as safe to lift.
#include "lumen/led22/common.hpp"

#include <utility>

namespace lumen::led22 {

// Sling leg tension (kg-equivalent) sharing loadKg over `legs`
// legs at angleDeg from horizontal: T = W / (legs*sin(angle)).
// nullopt on invalid input (angle must be in (0,90]).
std::optional<double> slingLegTensionKg(double loadKg, int legs,
                                        double angleDeg);
// Angle factor 1/sin(angle); 1.0 vertical, 2.0 at 30 degrees.
std::optional<double> slingAngleFactor(double angleDeg);
// Inverse: largest load (kg) a set of legs at WLL each can carry.
std::optional<double> maxLoadForSlingsKg(double legWllKg, int legs,
                                         double angleDeg);
// Inverse: shallowest angle (deg) keeping leg tension <= WLL;
// nullopt when even vertical legs are overloaded.
std::optional<double> minSlingAngleDeg(double loadKg, int legs,
                                       double legWllKg);

// Two-leg asymmetric lift: legs at angles a/b from horizontal.
// Returns {T_a, T_b} kg-equivalent from static equilibrium.
std::optional<std::pair<double, double>> twoLegTensionsKg(double loadKg,
                                                          double angleADeg,
                                                          double angleBDeg);
// Load share at lift point A for CoG distance x from A over span L:
// shareA = W*(L-x)/L. nullopt if x outside [0,L].
std::optional<double> cogShareKg(double loadKg, double spanM,
                                 double cogFromAM);

enum class Hitch { Vertical, Choker, Basket };
const char* toString(Hitch h);
std::optional<Hitch> parseHitch(const std::string& s);
// Illustrative hitch capacity factor vs vertical WLL.
double hitchFactor(Hitch h);

enum class SlingMaterial { WireRope, Chain, SyntheticWeb };
const char* toString(SlingMaterial m);
std::optional<SlingMaterial> parseSlingMaterial(const std::string& s);
// Illustrative temperature derating factor (planning table,
// linear between breakpoints, clamped at the ends).
std::optional<double> temperatureFactor(SlingMaterial m, double tempC);
// Wire-rope bend efficiency vs D/d ratio (planning table,
// interpolated, clamped). nullopt on invalid ratio.
std::optional<double> bendEfficiency(double diameterRatio);
// Effective leg WLL after hitch + temperature (+ optional bend).
std::optional<double> effectiveWllKg(double ratedWllKg, Hitch hitch,
                                     SlingMaterial material, double tempC,
                                     std::optional<double> diameterRatio =
                                         std::nullopt);

// Crane load chart: (radius m, capacity kg) points, radius
// strictly increasing. Capacity at a radius by linear
// interpolation; nullopt outside the chart -- never extrapolated.
struct ChartPoint { double radiusM; double capacityKg; };
bool chartValid(const std::vector<ChartPoint>& chart);
std::optional<double> chartCapacityKg(const std::vector<ChartPoint>& chart,
                                      double radiusM);
// Utilisation = load / capacity at radius. nullopt if unknown.
std::optional<double> chartUtilisation(const std::vector<ChartPoint>& chart,
                                       double radiusM, double loadKg);

// Dynamic hoist load: m*(g+a)/g in kg-equivalent.
std::optional<double> dynamicLoadKg(double loadKg, double accelMs2);
// Wind force on the suspended load (N): 0.5*rho*v^2*A*Cd.
std::optional<double> windOnLoadN(double windMs, double areaM2,
                                  double dragCoeff = 1.2,
                                  double airDensity = 1.225);
// Resultant hang angle shift (deg) from horizontal wind force.
std::optional<double> hangAngleShiftDeg(double windForceN, double loadKg);

// Outrigger ground bearing: pressure kPa = load / pad area.
std::optional<double> bearingPressureKpa(double padLoadKg, double padAreaM2);
// Inverse: pad area (m2) needed for an allowable pressure.
std::optional<double> requiredPadAreaM2(double padLoadKg,
                                        double allowableKpa);
// Worst pad load from total mass + overturning moment over the
// outrigger spread: W/2 + M/spread (kg-equivalent, two-pad axis).
std::optional<double> worstPadLoadKg(double totalKg, double momentKgM,
                                     double spreadM);

enum class LiftVerdict {
    Indeterminate,        // missing/unknown input -- never safe
    WithinPlanningLimits,
    MarginLow,            // utilisation above planning threshold
    OverloadPlanning      // sling/chart/ground over its limit
};
const char* toString(LiftVerdict v);
int liftVerdictRank(LiftVerdict v);  // Indeterminate ranks worst

struct LiftInput {
    std::string id;
    std::optional<double> loadKg;
    std::optional<int> legs;
    std::optional<double> slingAngleDeg;
    std::optional<double> legWllKg;           // rated, per leg
    std::optional<Hitch> hitch;
    std::optional<SlingMaterial> material;
    std::optional<double> tempC;
    std::vector<ChartPoint> chart;            // empty = unknown
    std::optional<double> radiusM;
    std::optional<double> padLoadKg;
    std::optional<double> padAreaM2;
    std::optional<double> groundAllowableKpa;
    double marginThreshold = 0.85;            // planning default
};
struct LiftReport {
    std::string id;
    LiftVerdict verdict = LiftVerdict::Indeterminate;
    std::optional<double> legTensionKg;
    std::optional<double> effectiveWllKg;
    std::optional<double> slingUtilisation;
    std::optional<double> chartUtilisation;
    std::optional<double> bearingKpa;
    IssueList issues;
};
LiftReport assessLift(const LiftInput& in);
std::vector<LiftReport> assessLiftBatch(const std::vector<LiftInput>& ins);
std::optional<LiftVerdict> worstLiftVerdict(const std::vector<LiftReport>& rs);
std::string liftReportJson(const LiftReport& r);
std::string liftReportsCsv(const std::vector<LiftReport>& rs);

}  // namespace lumen::led22

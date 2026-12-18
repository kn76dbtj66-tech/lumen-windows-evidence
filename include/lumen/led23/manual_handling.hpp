#pragma once
// LUMEN led23 -- manual-handling planning (demo only): revised
// lifting-equation arithmetic (load constant, six multipliers,
// recommended weight limit, lifting index), multi-task composite
// index, team-lift sharing and push/pull cart forces for moving
// LED cabinets/modules by hand. Distinct from led22 lifting/
// rigging hardware (slings, charts, outriggers): this is the
// person, not the hardware. Planning estimates only -- not an
// ergonomic assessment or certification. Unknown load, geometry,
// frequency, duration or coupling inputs are errors and are never
// treated as a safe lift.
#include "lumen/led23/common.hpp"

namespace lumen::led23 {

inline constexpr double kLoadConstantKg = 23.0;

enum class Coupling { Good, Fair, Poor };
const char* toString(Coupling c);
std::optional<Coupling> parseCoupling(const std::string& s);

enum class LiftDuration { Short, Moderate, Long };  // <=1h, 1-2h, 2-8h
const char* toString(LiftDuration d);
std::optional<LiftDuration> parseLiftDuration(const std::string& s);

// Multipliers in [0,1]; nullopt on invalid input, exactly 0 when
// the geometry is outside the equation envelope (never clamped
// into a favourable value). H/V/D in cm, A in degrees.
std::optional<double> horizontalMultiplier(double hCm);   // 25/H
std::optional<double> verticalMultiplier(double vCm);     // 1-.003|V-75|
std::optional<double> distanceMultiplier(double dCm);     // .82+4.5/D
std::optional<double> asymmetryMultiplier(double aDeg);   // 1-.0032A
std::optional<double> couplingMultiplier(Coupling c, double vCm);
// Frequency table (lifts/min); a frequency between rows uses the
// next-higher row (conservative), >15/min yields 0.
std::optional<double> frequencyMultiplier(double liftsPerMin,
                                          LiftDuration duration,
                                          double vCm);

struct LiftGeometry {
    double horizontalCm = 40.0;  // hands to ankles midpoint
    double verticalCm = 75.0;    // hand height above floor
    double travelCm = 25.0;      // vertical travel distance
    double asymmetryDeg = 0.0;   // trunk twist
};
struct LiftMultipliers {
    double horizontal = 0.0, vertical = 0.0, distance = 0.0;
    double asymmetry = 0.0, frequency = 0.0, coupling = 0.0;
};
std::optional<LiftMultipliers> liftMultipliers(const LiftGeometry& g,
                                               double liftsPerMin,
                                               LiftDuration duration,
                                               Coupling coupling);
// RWL = 23 * HM*VM*DM*AM*FM*CM (kg). 0 = out of envelope.
std::optional<double> recommendedWeightLimitKg(const LiftGeometry& g,
                                               double liftsPerMin,
                                               LiftDuration duration,
                                               Coupling coupling);
// Frequency-independent RWL (FM taken as 1), for composite work.
std::optional<double> frequencyIndependentRwlKg(const LiftGeometry& g,
                                                Coupling coupling);
// LI = load / RWL; nullopt if RWL <= 0 (index undefined, not 0).
std::optional<double> liftingIndex(double loadKg, double rwlKg);
// Controlling (smaller) of origin/destination RWL.
std::optional<double> controllingRwlKg(double originRwlKg,
                                       double destinationRwlKg);
// Load moment about the ankles, N*m (posture comparison only).
std::optional<double> loadMomentNm(double loadKg, double horizontalCm);

// Multi-task composite lifting index. Each task supplies its
// frequency-independent RWL; tasks are ranked by single-task LI
// internally. nullopt if any task is invalid or a cumulative
// frequency multiplier reaches 0 (index undefined, never low).
struct CompositeTask {
    std::string id;
    double loadKg = 0.0;
    double frequencyIndependentRwlKg = 0.0;
    double liftsPerMin = 0.0;
    LiftDuration duration = LiftDuration::Short;
    double verticalCm = 75.0;
};
std::optional<double> compositeLiftingIndex(
    const std::vector<CompositeTask>& tasks);

// Team lift: capacity = RWL * people * coordinationFactor, the
// factor in (0,1] being caller-supplied (no built-in claim).
std::optional<double> teamCapacityKg(double rwlPerPersonKg, int people,
                                     double coordinationFactor);
// Heaviest share when the load splits unevenly: share01 in
// [1/people, 1] is the largest fraction one person carries.
std::optional<double> heaviestShareKg(double loadKg, int people,
                                      double largestShare01);

// Push/pull of a wheeled case: F = m*g*(mu*cos(slope)+sin(slope))
// + m*a. Slope positive uphill; result may be negative downhill
// (a restraining force), which is reported, not hidden.
std::optional<double> pushPullForceN(double massKg, double rollingCoeff,
                                     double slopeDeg,
                                     double accelMs2 = 0.0);
// Inverse: heaviest mass movable within a force budget on the
// flat/uphill; nullopt when the budget cannot overcome friction.
std::optional<double> maxMassForPushForceKg(double forceN,
                                            double rollingCoeff,
                                            double slopeDeg = 0.0);

enum class HandlingVerdict {
    Indeterminate,          // missing/unknown -- never safe
    WithinPlanningLimits,   // LI <= 1
    RedesignAdvised,        // 1 < LI <= 3
    ExceedsPlanningLimits   // LI > 3 or out of envelope
};
const char* toString(HandlingVerdict v);
int handlingVerdictRank(HandlingVerdict v);  // Indeterminate worst

struct HandlingInput {
    std::string id;
    std::optional<double> loadKg;
    std::optional<LiftGeometry> origin;
    std::optional<LiftGeometry> destination;  // absent = origin only
    std::optional<double> liftsPerMin;
    std::optional<LiftDuration> duration;
    std::optional<Coupling> coupling;
    std::optional<int> people;                // absent = 1 (conservative)
    std::optional<double> coordinationFactor; // required if people > 1
};
struct HandlingReport {
    std::string id;
    HandlingVerdict verdict = HandlingVerdict::Indeterminate;
    std::optional<double> originRwlKg;
    std::optional<double> destinationRwlKg;
    std::optional<double> controllingRwlKg;
    std::optional<double> capacityKg;   // after team sharing
    std::optional<double> liftingIndex;
    IssueList issues;
};
HandlingReport assessManualHandling(const HandlingInput& in);
std::vector<HandlingReport> assessManualHandlingBatch(
    const std::vector<HandlingInput>& ins);
std::optional<HandlingVerdict> worstHandlingVerdict(
    const std::vector<HandlingReport>& rs);
std::string handlingReportJson(const HandlingReport& r);
std::string handlingReportsCsv(const std::vector<HandlingReport>& rs);

}  // namespace lumen::led23

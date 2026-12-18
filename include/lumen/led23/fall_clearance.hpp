#pragma once
// LUMEN led23 -- fall-clearance planning (demo only): free-fall
// distance from anchor geometry, energy-absorber deceleration,
// the clearance stack below an anchor, swing-fall drop and
// horizontal-lifeline tension for work at height on LED
// structures. Distinct from led22 lifting/rigging (loads on
// hardware) and led7 safety advisories: this is the falling
// worker's clearance. Planning estimates only -- not a fall-
// protection design, assessment or certification. Unknown
// equipment, geometry or clearance inputs are errors and are
// never treated as adequate clearance.
#include "lumen/led23/common.hpp"

namespace lumen::led23 {

enum class FallSystem { Lanyard, SelfRetracting, Restraint };
const char* toString(FallSystem s);
std::optional<FallSystem> parseFallSystem(const std::string& s);

// Free-fall distance: connector length minus anchor height above
// the dorsal D-ring (negative offset = anchor below the ring,
// which adds to the fall). Floored at 0 (taut connector).
std::optional<double> freeFallDistanceM(double connectorLengthM,
                                        double anchorAboveDRingM);
// Fall factor = free fall / connector length, in [0, ~2].
std::optional<double> fallFactor(double freeFallM, double connectorLengthM);
std::optional<double> impactVelocityMs(double freeFallM);
std::optional<double> fallEnergyJ(double massKg, double totalDropM);
// Mean arrest force from work-energy: F = m*g*(ff+d)/d.
std::optional<double> averageArrestForceN(double massKg, double freeFallM,
                                          double decelerationM);
// Peak estimate = shapeFactor (>=1, caller-supplied) * mean.
std::optional<double> peakArrestForceN(double massKg, double freeFallM,
                                       double decelerationM,
                                       double shapeFactor);
// Deceleration distance needed to keep the mean force at/below a
// caller limit; nullopt when the limit is at/below body weight
// (the fall can never be arrested within it).
std::optional<double> requiredDecelerationM(double massKg, double freeFallM,
                                            double maxMeanForceN);

// Clearance stack below the anchor: connector + deceleration +
// harness stretch + D-ring shift + body below D-ring + margin.
// Every term must be known and non-negative; an unknown term is
// never silently taken as zero by the assessor below.
std::optional<double> requiredClearanceBelowAnchorM(
    double connectorLengthM, double decelerationM, double harnessStretchM,
    double dRingShiftM, double bodyBelowDRingM, double safetyMarginM);
// Same requirement measured from the walking surface: subtract
// the anchor height above that surface (may go negative when the
// anchor alone already clears, which is reported as-is).
std::optional<double> requiredClearanceBelowSurfaceM(
    double requiredBelowAnchorM, double anchorAboveSurfaceM);

// Swing fall: anchor offset horizontally by x from the worker,
// connector length L. Drop to the plumb point and swing angle.
std::optional<double> swingDropM(double connectorLengthM,
                                 double horizontalOffsetM);
std::optional<double> swingAngleDeg(double connectorLengthM,
                                    double horizontalOffsetM);
std::optional<double> swingSpeedMs(double connectorLengthM,
                                   double horizontalOffsetM);
// Horizontal lifeline tension for a point load at mid-span with
// sag angle theta: T = F / (2*sin(theta)). Explodes as sag -> 0.
std::optional<double> lifelineTensionN(double pointLoadN, double sagAngleDeg);
// Restraint: true only if the tether cannot reach the edge.
std::optional<bool> restraintPreventsReach(double tetherLengthM,
                                           double distanceToEdgeM,
                                           double bodyReachM);

enum class FallVerdict {
    Indeterminate,             // missing/unknown -- never adequate
    ClearanceAdequatePlanning, // margin >= caller low-margin band
    MarginLowPlanning,         // clears, but inside the band
    InsufficientClearance      // required > available, or force over
};
const char* toString(FallVerdict v);
int fallVerdictRank(FallVerdict v);  // Indeterminate worst

struct FallInput {
    std::string id;
    std::optional<FallSystem> system;
    std::optional<double> massKg;              // worker + tools
    std::optional<double> connectorLengthM;    // lanyard / SRL payout
    std::optional<double> anchorAboveDRingM;   // may be negative
    std::optional<double> decelerationM;       // absorber deployment
    std::optional<double> maxMeanForceN;       // derives decel. if absent
    std::optional<double> harnessStretchM;
    std::optional<double> dRingShiftM;
    std::optional<double> bodyBelowDRingM;
    std::optional<double> safetyMarginM;
    std::optional<double> availableBelowAnchorM;
    std::optional<double> horizontalOffsetM;   // swing check if present
    std::optional<double> lowMarginBandM;      // absent = 0.5 m planning
};
struct FallReport {
    std::string id;
    FallVerdict verdict = FallVerdict::Indeterminate;
    std::optional<double> freeFallM;
    std::optional<double> fallFactorValue;
    std::optional<double> decelerationUsedM;
    std::optional<double> meanArrestForceN;
    std::optional<double> requiredBelowAnchorM;
    std::optional<double> clearanceMarginM;  // available - required
    std::optional<double> swingDropMValue;
    IssueList issues;
};
FallReport assessFallClearance(const FallInput& in);
std::vector<FallReport> assessFallClearanceBatch(
    const std::vector<FallInput>& ins);
std::optional<FallVerdict> worstFallVerdict(
    const std::vector<FallReport>& rs);
std::string fallReportJson(const FallReport& r);
std::string fallReportsCsv(const std::vector<FallReport>& rs);

}  // namespace lumen::led23

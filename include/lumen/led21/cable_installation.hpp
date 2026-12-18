#pragma once
// LUMEN led21 -- cable installation planning (demo only): conduit
// fill and its inverses, minimum bend radius by cable kind, jam
// ratio for three equal cables, pulling tension over straight runs
// and capstan multiplication through bends, sidewall pressure,
// tray sag / catenary length and tray load. Distinct from led11
// signal integrity and led5 signal transport: this is physically
// getting cable through conduit and tray. Planning estimate only
// -- not an electrical or installation certification. Unknown
// cable, conduit, friction or limit inputs are errors, never fit.
#include "lumen/led21/common.hpp"

namespace lumen::led21 {

enum class CableKind { Power, DataCat, Fibre, Coax, Control };
const char* toString(CableKind k);
std::optional<CableKind> parseCableKind(const std::string& s);
// Illustrative minimum bend radius as a multiple of outer diameter.
double minBendRadiusFactor(CableKind k);
double minBendRadiusMm(CableKind k, double outerDiameterMm);
// Margin actual/minimum; >=1 meets the planning minimum. 0 invalid.
double bendMarginRatio(double actualRadiusMm, CableKind k, double outerDiameterMm);
// Largest OD that still meets the minimum at a given bend radius.
double maxOuterDiameterForBendMm(CableKind k, double actualRadiusMm);

// Cross-section areas (mm^2) and conduit fill percentage.
double circleAreaMm2(double diameterMm);
double conduitFillPercent(const std::vector<double>& cableOdMm,
                          double conduitInnerDiameterMm);
// Illustrative planning fill cap by cable count: 1->53%, 2->31%,
// >=3->40%. 0 cables -> 0 (no cap applies / unknown count).
double maxFillPercentForCount(std::size_t cableCount);
// Headroom in percentage points (cap - fill); negative = overfilled.
std::optional<double> fillHeadroomPercent(const std::vector<double>& cableOdMm,
                                          double conduitInnerDiameterMm);
// How many more cables of a given OD fit under the cap (floor).
std::optional<std::size_t> maxAdditionalCables(
    const std::vector<double>& cableOdMm, double conduitInnerDiameterMm,
    double addedCableOdMm);
// Conduit ID needed so the given cables sit at a target fill %.
double requiredConduitIdMm(const std::vector<double>& cableOdMm,
                           double targetFillPercent);

// Jam ratio = conduit ID / cable OD; three equal cables risk
// jamming around 2.8..3.2. nullopt unless exactly that case is
// fully known -- unknown is never "no jam risk".
double jamRatio(double conduitInnerDiameterMm, double cableOdMm);
std::optional<bool> jamRiskThreeEqual(std::size_t cableCount,
                                      double conduitInnerDiameterMm,
                                      double cableOdMm);

// Pulling tension. Straight run: T += mu * w * L (w in N/m).
// Bend (capstan): T *= exp(mu * theta). Segments apply in order;
// a segment is a straight length followed by an optional bend.
struct PullSegment {
    double lengthM = 0.0;
    double bendAngleDeg = 0.0;   // bend at the end of the segment
    double bendRadiusM = 0.0;    // needed for sidewall pressure
};
struct PullResult {
    double finalTensionN = 0.0;
    double maxTensionN = 0.0;
    double maxSidewallNPerM = 0.0;  // max over bends of T_out / R
    bool complete = false;          // false on any unknown/invalid input
    IssueList issues;
};
// weightNPerM = total bundle weight per metre; mu = friction coeff.
PullResult pullingTension(const std::vector<PullSegment>& segments,
                          double weightNPerM, double frictionMu,
                          double initialTensionN = 0.0);
// Capstan multiplier alone, and its inverse (angle for a multiplier).
double capstanMultiplier(double frictionMu, double bendAngleDeg);
double bendAngleForMultiplierDeg(double frictionMu, double multiplier);
// Longest straight pull (no bends) staying under a tension limit.
double maxStraightPullLengthM(double tensionLimitN, double weightNPerM,
                              double frictionMu, double initialTensionN = 0.0);
// Bend radius needed to keep sidewall pressure under a limit.
double requiredBendRadiusM(double tensionN, double sidewallLimitNPerM);
double sidewallPressureNPerM(double tensionN, double bendRadiusM);

// Tray / span sag (parabolic model): sag = w*L^2/(8*H), inverse
// horizontal tension H, and approximate catenary cable length.
double sagM(double weightNPerM, double spanM, double horizontalTensionN);
double horizontalTensionForSagN(double weightNPerM, double spanM, double sag);
double catenaryLengthApproxM(double spanM, double sag);
// Tray load utilisation: total kg/m over rated kg/m.
double trayUtilisation(const std::vector<double>& cableKgPerM,
                       double ratedKgPerM);

enum class CableVerdict {
    Indeterminate,        // missing/unknown input -- never fit
    WithinPlanningLimits,
    JamRisk,
    BendTooTight,
    Overfilled,
    SidewallExceeded,
    TensionExceeded
};
const char* toString(CableVerdict v);
int cableVerdictRank(CableVerdict v);

struct CablePlanInput {
    std::string id;
    std::optional<CableKind> kind;
    std::vector<double> cableOdMm;              // empty = unknown
    std::optional<double> conduitInnerDiameterMm;
    std::optional<double> tightestBendRadiusMm;
    std::vector<PullSegment> segments;          // empty = no pull plan
    std::optional<double> weightNPerM;
    std::optional<double> frictionMu;
    std::optional<double> tensionLimitN;
    std::optional<double> sidewallLimitNPerM;
};
struct CablePlanReport {
    std::string id;
    CableVerdict verdict = CableVerdict::Indeterminate;
    std::optional<double> fillPercent;
    std::optional<double> fillHeadroomPercent;
    std::optional<double> bendMargin;
    std::optional<bool> jamRisk;
    std::optional<PullResult> pull;
    IssueList issues;
};
CablePlanReport assessCablePlan(const CablePlanInput& in);
std::vector<CablePlanReport> assessCablePlanBatch(
    const std::vector<CablePlanInput>& ins);
std::optional<CableVerdict> worstCableVerdict(
    const std::vector<CablePlanReport>& rs);
std::string cableReportJson(const CablePlanReport& r);
std::string cableReportsCsv(const std::vector<CablePlanReport>& rs);

}  // namespace lumen::led21

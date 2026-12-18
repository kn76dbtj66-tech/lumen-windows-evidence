#pragma once
// LUMEN led26 -- powered-access (MEWP) planning (demo only):
// scissor/boom platform work on the LED wall -- platform load vs a
// caller rated capacity, ground bearing pressure under pads,
// wind sail force and overturning-vs-restoring moment screening,
// boom geometry, ground slope, overhead clearance and battery
// runtime. No machine rating, wind limit, ground-bearing value or
// crew-mass allowance is bundled; every rating/limit is caller
// supplied (from the machine plate / ground assessment on site).
// Distinct from led23 fall clearance (harness arrest), led22
// lifting-rigging hardware (slings) and led12 wind/ballast (the
// structure): this is the access machine's own envelope. Planning
// estimates only -- not a MEWP authorisation or certification.
// Unknown load, ground limit, wind or assessment state is an
// error, never a safe platform; the stability ratio is reported,
// never credited against load, ground or wind limits.
#include "lumen/led26/common.hpp"

namespace lumen::led26 {

// Platform load: crewCount * caller mass-per-person + tools + load.
std::optional<double> platformLoadKg(std::int64_t crewCount, double massPerCrewKg,
                                     double toolsKg, double materialsKg);
// Load as a fraction of a caller rated capacity (>1 = overloaded).
std::optional<double> loadFractionOfRated(double loadKg, double ratedKg);
// Ground pressure under n pads of given area, kPa: m*g/(n*A)/1000.
std::optional<double> groundPressureKPa(double totalMassKg, std::int64_t padCount,
                                        double padAreaM2);
// Pad area each needed to hold pressure at a caller ground limit.
std::optional<double> requiredPadAreaM2(double totalMassKg, std::int64_t padCount,
                                        double groundLimitKPa);
// Wind sail force, N: 0.5*rho*v^2*A*Cd, all caller supplied.
std::optional<double> windSailForceN(double windMps, double sailAreaM2,
                                     double dragCoefficient, double airDensityKgM3);
// Overturning moment of a horizontal force at a height, N*m, and
// restoring moment of a mass about a base edge at half-base, N*m.
std::optional<double> overturningMomentNm(double forceN, double heightM);
std::optional<double> restoringMomentNm(double massKg, double halfBaseM);
// Restoring/overturning ratio; nullopt when overturning is zero
// (unbounded -- never reported as a finite invented ratio).
std::optional<double> stabilityRatio(double restoringNm, double overturningNm);
// Boom geometry: platform height above pivot and horizontal outreach
// for a boom length at an elevation angle in degrees [0,90].
std::optional<double> boomHeightM(double boomLengthM, double angleDeg);
std::optional<double> boomOutreachM(double boomLengthM, double angleDeg);
// Working height: platform floor + caller reach allowance.
std::optional<double> workingHeightM(double platformHeightM, double reachAllowanceM);
// Ground slope percent from rise over run.
std::optional<double> slopePercent(double riseM, double runM);
// Battery runtime hours: capacity * usable fraction / average power.
std::optional<double> batteryRuntimeHours(double capacityWh, double usableFraction,
                                          double averagePowerW);

enum class MewpVerdict {
    Indeterminate,            // missing/unknown -- never within limits
    ExceedsCallerLimitsPlanning,  // load/ground/wind/slope/clearance over
    AssessmentIncompletePlanning, // ground/operator known-unassessed
    ConditionalStraddle,      // uncertainty interval crosses a limit
    WithinCallerLimitsPlanning
};
const char* toString(MewpVerdict v);
int mewpVerdictRank(MewpVerdict v);  // Indeterminate worst (0)

struct MewpInput {
    std::string id;
    std::optional<double> platformLoadKg;
    std::optional<double> totalMassKg;        // machine + load
    std::optional<std::int64_t> padCount;
    std::optional<double> padAreaM2;
    std::optional<double> windMps;
    std::optional<double> slopePercent;
    std::optional<double> overheadClearanceM;
    std::optional<bool> groundAssessed;
    std::optional<bool> operatorAuthorised;
    // Caller-supplied ratings/limits, all required (no defaults).
    std::optional<double> ratedCapacityKg;
    std::optional<double> groundLimitKPa;
    std::optional<double> maxWindMps;
    std::optional<double> maxSlopePercent;
    std::optional<double> minOverheadClearanceM;
    std::optional<double> uncertaintyFraction;  // [0,1), absent = 0
    // Context, reported only (never credited in the verdict).
    std::optional<double> sailAreaM2;
    std::optional<double> dragCoefficient;
    std::optional<double> airDensityKgM3;
    std::optional<double> sailHeightM;
    std::optional<double> halfBaseM;
};
struct MewpReport {
    std::string id;
    MewpVerdict verdict = MewpVerdict::Indeterminate;
    std::optional<double> loadFractionOfRated;
    std::optional<double> groundPressureKPa;
    std::optional<double> groundFractionOfLimit;
    std::optional<double> windFractionOfLimit;
    std::optional<double> slopeFractionOfLimit;
    std::optional<double> clearanceFractionOfMinimum;
    std::optional<double> windSailForceN;      // if sail context given
    std::optional<double> stabilityRatio;      // if sail context given
    IssueList issues;
};
MewpReport assessMewp(const MewpInput& in);
std::vector<MewpReport> assessMewpBatch(const std::vector<MewpInput>& ins);
std::optional<MewpVerdict> worstMewpVerdict(const std::vector<MewpReport>& rs);
std::string mewpReportJson(const MewpReport& r);
std::string mewpReportsCsv(const std::vector<MewpReport>& rs);

}  // namespace lumen::led26

#pragma once
// LUMEN led26 -- hot-work planning (demo only): welding, grinding
// and cutting LED mounts near the wall -- combustible clearance,
// radiant heat flux at the nearest combustible, weld heat input,
// fuel-gas budget, extinguisher coverage, fume capture airflow,
// cooling time and fire-watch / permit completeness. No clearance,
// flux, wind or fire-watch limit is bundled; every limit is caller
// supplied. Distinct from led16 fire/egress (building escape) and
// led24 arc-flash (electrical fault energy): this is ignition
// control at the workface. Planning estimates only -- not a
// hot-work permit or fire-safety certification. An unknown permit
// element is never in place; extinguishers and fire watch are
// permit completeness, never credited against clearance or flux.
#include "lumen/led26/common.hpp"

namespace lumen::led26 {

// Actual clearance as a fraction of a caller minimum (<1 = short).
std::optional<double> clearanceFractionOfMinimum(double clearanceM, double minimumM);
// Screening radiant flux at distance d from a source of power P with
// a caller radiant fraction in [0,1]: f*P/(4*pi*d^2), kW/m2.
std::optional<double> radiantHeatFluxKwM2(double powerKw, double distanceM,
                                          double radiantFraction);
// Inverse: distance at which flux falls to a caller target. Nullopt
// when the radiant power is zero (no such distance needed/finite).
std::optional<double> distanceForHeatFluxM(double powerKw, double targetKwM2,
                                           double radiantFraction);
// Weld heat input, kJ/mm: V*A*efficiency*60/(travel mm/min * 1000).
std::optional<double> weldHeatInputKjMm(double voltageV, double currentA,
                                        double efficiency, double travelMmMin);
// Fuel gas used / minutes a caller cylinder volume lasts at a flow.
std::optional<double> fuelGasUsedLitres(double flowLitresMin, double minutes);
std::optional<double> fuelGasMinutes(double cylinderLitres, double flowLitresMin);
// Whole extinguishers for an area at a caller coverage per unit.
std::optional<std::int64_t> extinguisherCount(double areaM2, double coverageM2Each);
// Capture airflow for a caller capture velocity over a hood face, m3/h.
std::optional<double> fumeCaptureAirflowM3H(double captureVelocityMps,
                                            double hoodFaceAreaM2);
// Newtonian cooling time to a target above ambient with caller time
// constant tau: tau*ln((T0-Tamb)/(Ttarget-Tamb)). Nullopt if the
// target is at/below ambient (never reached) or above the start.
std::optional<double> coolingTimeMinutes(double startC, double targetC,
                                         double ambientC, double tauMinutes);
// Fire-watch minutes still owed: max(0, caller minimum - planned).
std::optional<double> fireWatchShortfallMinutes(double plannedMinutes,
                                                double minimumMinutes);

enum class HotWorkVerdict {
    Indeterminate,            // missing/unknown -- never within limits
    ExceedsCallerLimitsPlanning,  // clearance/flux/wind past a caller limit
    PermitIncompletePlanning, // a permit element known-absent
    ConditionalStraddle,      // uncertainty interval crosses a limit
    WithinCallerLimitsPlanning
};
const char* toString(HotWorkVerdict v);
int hotWorkVerdictRank(HotWorkVerdict v);  // Indeterminate worst (0)

struct HotWorkInput {
    std::string id;
    std::optional<double> clearanceM;          // to nearest combustible
    std::optional<double> sourcePowerKw;
    std::optional<double> radiantFraction;     // [0,1], caller
    std::optional<double> combustibleDistanceM;
    std::optional<double> windMps;
    std::optional<double> fireWatchPlannedMinutes;
    std::optional<bool> flammablesRemovedOrCovered;
    std::optional<bool> extinguisherPresent;
    std::optional<bool> fireWatchAssigned;
    // Caller-supplied limits, all required (no bundled defaults).
    std::optional<double> minClearanceM;
    std::optional<double> maxHeatFluxKwM2;
    std::optional<double> maxWindMps;
    std::optional<double> minFireWatchMinutes;
    std::optional<double> uncertaintyFraction;  // [0,1), absent = 0
};
struct HotWorkReport {
    std::string id;
    HotWorkVerdict verdict = HotWorkVerdict::Indeterminate;
    std::optional<double> clearanceFractionOfMinimum;
    std::optional<double> heatFluxKwM2;
    std::optional<double> heatFluxFractionOfLimit;
    std::optional<double> windFractionOfLimit;
    std::optional<double> fireWatchShortfallMinutes;
    IssueList issues;
};
HotWorkReport assessHotWork(const HotWorkInput& in);
std::vector<HotWorkReport> assessHotWorkBatch(const std::vector<HotWorkInput>& ins);
std::optional<HotWorkVerdict> worstHotWorkVerdict(const std::vector<HotWorkReport>& rs);
std::string hotWorkReportJson(const HotWorkReport& r);
std::string hotWorkReportsCsv(const std::vector<HotWorkReport>& rs);

}  // namespace lumen::led26

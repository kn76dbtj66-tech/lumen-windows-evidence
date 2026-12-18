#pragma once
// LUMEN fixture depth-14: battery / wireless-fixture energy planning
// (lumen::fix14).
//
// Declared energy arithmetic only, from caller-entered capacity, draw,
// usable fraction, reserve and charger figures: runtime, energy a
// show needs, capacity required, charge time, state-of-charge after a
// run, equivalent full cycles, caller-declared derating, a fleet
// verdict against an entered show requirement, and a greedy
// longest-first charging schedule across entered chargers. No
// chemistry, temperature or ageing behaviour is invented: derating
// and usable fraction are factors the caller declares, and a missing
// usable fraction is Unknown, never assumed to be the full capacity.
//
// Demo mode only: watt-hours and schedules are data; nothing charges,
// powers or outputs anything. Unknown capacity/draw stays unknown and
// is never counted as sufficient for the show.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix14 {

struct BatteryIssue {
    std::string code;
    std::string detail;
};

// ------------------------------------------------------------ conversions
[[nodiscard]] std::optional<double> capacityWhFromAh(double ampHours, double volts);
[[nodiscard]] std::optional<double> ampHoursFromWh(double wattHours, double volts);
// Caller-declared derating (age/temperature/...): capacity * factor,
// factor in (0,1]. The reason for the factor is the caller's to state.
[[nodiscard]] std::optional<double> deratedCapacityWh(double capacityWh, double factor);

// ------------------------------------------------------------ runtime / show
// Runtime on the usable part of the capacity: cap*usable/draw hours.
// Draw 0 is nullopt (runtime unbounded, reported unknown, not
// infinity). Usable fraction in (0,1].
[[nodiscard]] std::optional<double> batteryRuntimeHours(double capacityWh, double drawW,
                                                        double usableFraction);
// Energy a show draws including a declared reserve fraction >= 0:
// draw * hours * (1+reserve).
[[nodiscard]] std::optional<double> showEnergyWh(double drawW, double hours,
                                                 double reserveFraction);
// Nameplate capacity required so the usable part covers the show:
// showEnergy / usableFraction.
[[nodiscard]] std::optional<double> requiredCapacityWh(double drawW, double hours,
                                                       double usableFraction,
                                                       double reserveFraction);
// State of charge (fraction of nameplate) after running `hours` from
// `startFraction` in [0,1]. Deliberately unclamped below 0: a negative
// result is the visible deficit, not a battery at zero.
[[nodiscard]] std::optional<double> socAfterHours(double startFraction, double capacityWh,
                                                  double drawW, double hours);
// Equivalent full cycles for an entered energy throughput.
[[nodiscard]] std::optional<double> equivalentCycles(double throughputWh, double capacityWh);

// ------------------------------------------------------------ charging
// Hours to charge from `fromFraction` to `toFraction` of nameplate at
// a charger power with declared efficiency in (0,1]:
// cap*(to-from)/(chargerW*efficiency). to == from is a real 0;
// to < from is nullopt (that is discharge, not charging).
[[nodiscard]] std::optional<double> chargeTimeHours(double capacityWh, double chargerW,
                                                    double efficiency, double fromFraction,
                                                    double toFraction);

// ------------------------------------------------------------ fleet verdict
struct BatteryFixture {
    std::string id;
    std::optional<double> capacityWh;     // unknown stays unknown
    std::optional<double> drawW;
    std::optional<double> usableFraction; // missing is Unknown, not 1.0
};
struct ShowRequirement {
    double hours = 0.0;           // > 0
    double reserveFraction = 0.0; // >= 0, caller-declared
};
enum class BatteryVerdict { Sufficient, Insufficient, Unknown, Invalid };
struct BatteryAssessment {
    std::string id;
    BatteryVerdict verdict = BatteryVerdict::Unknown;
    std::optional<double> runtimeHours;
    std::optional<double> requiredWh; // nameplate required
    // Usable energy minus show energy incl. reserve; negative = short.
    std::optional<double> marginWh;
    std::vector<BatteryIssue> issues;
};
struct BatteryReport {
    std::vector<BatteryAssessment> fixtures; // input order
    std::size_t sufficient = 0, insufficient = 0, unknown = 0, invalid = 0;
    // Pass rate over assessed (Sufficient+Insufficient) only; nullopt
    // when none could be assessed -- unknowns never inflate it.
    std::optional<double> passRate;
    std::optional<std::string> shortestRuntimeId; // smallest known runtime
    std::vector<BatteryIssue> issues;             // duplicates, bad requirement
};
[[nodiscard]] BatteryAssessment assessBattery(const BatteryFixture& fixture,
                                              const ShowRequirement& show);
[[nodiscard]] BatteryReport evaluateBatteries(const std::vector<BatteryFixture>& fixtures,
                                              const ShowRequirement& show);
[[nodiscard]] std::vector<BatteryIssue> validateShowRequirement(const ShowRequirement& show);

// ------------------------------------------------------------ charge schedule
struct ChargeJob {
    std::string id;
    std::optional<double> chargeHours; // unknown stays unknown
};
struct ChargerLoad {
    std::vector<std::string> fixtureIds; // assignment order
    double totalHours = 0.0;
};
enum class ChargeVerdict { Ready, Unknown, Invalid };
struct ChargePlan {
    ChargeVerdict verdict = ChargeVerdict::Unknown;
    std::vector<ChargerLoad> chargers; // one per entered charger
    // When the last fixture finishes; nullopt if any job is unknown
    // or invalid (a partial makespan would understate the wait).
    std::optional<double> makespanHours;
    std::size_t unknownJobs = 0, invalidJobs = 0;
    std::vector<BatteryIssue> issues;
};
// Greedy longest-processing-time-first list scheduling (declared
// model): jobs sorted by descending charge time, ties by input order,
// each assigned to the currently least-loaded charger (ties: lowest
// charger index). Unknown/invalid jobs are counted and named, never
// silently dropped or scheduled as zero. chargerCount must be >= 1.
[[nodiscard]] ChargePlan planCharging(const std::vector<ChargeJob>& jobs, int chargerCount);

} // namespace lumen::fix14

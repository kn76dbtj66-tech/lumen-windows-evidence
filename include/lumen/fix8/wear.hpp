#pragma once
// LUMEN fixture depth-8: usage counters, wear & service due (lumen::fix8).
//
// What a fixture has actually done -- lamp hours and strikes, shutter
// cycles, pan/tilt travel, wheel moves -- integrated from timestamped
// samples, then judged against service rules. Every counter is optional:
// a fixture that never reported lamp hours has *unknown* lamp wear, never
// zero, and is reported as such in every rollup. Sampling gaps are unknown
// time, not assumed-idle time. Demo mode only: counters and service plans
// are data; nothing here emits DMX or enables physical output.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix8 {

struct UsageCounters {
    std::optional<double> fixtureOnHours;
    std::optional<double> lampOnHours;
    std::optional<std::int64_t> lampStrikes;    // ignitions
    std::optional<std::int64_t> shutterCycles;  // closed -> open
    std::optional<double> panTravelDeg;
    std::optional<double> tiltTravelDeg;
    std::optional<std::int64_t> colourWheelMoves;
    std::optional<std::int64_t> goboWheelMoves;
    std::optional<double> fanHours;
    std::optional<std::int64_t> thermalCycles;  // lamp on -> off
};

enum class WearMetric {
    FixtureOnHours, LampOnHours, LampStrikes, ShutterCycles, PanTravelDeg,
    TiltTravelDeg, ColourWheelMoves, GoboWheelMoves, FanHours, ThermalCycles
};
[[nodiscard]] const char* toString(WearMetric metric);
[[nodiscard]] std::vector<WearMetric> allWearMetrics();
// Counter value as double; absent stays absent.
[[nodiscard]] std::optional<double> counterValue(const UsageCounters& counters, WearMetric metric);

// ------------------------------------------------------------ accumulation
struct UsageSample {
    double timestampSec = 0.0;
    std::optional<bool> fixtureOn;
    std::optional<bool> lampOn;
    std::optional<bool> shutterOpen;
    std::optional<double> panDeg, tiltDeg;
    std::optional<int> colourSlot, goboSlot; // change = one wheel move
    std::optional<bool> fanRunning;
};

struct AccumulationReport {
    UsageCounters counters; // only metrics the samples justified
    double observedSec = 0.0;  // time covered by integrated intervals
    double unknownSec = 0.0;   // gaps too large to integrate honestly
    std::int64_t samplesUsed = 0, samplesRejected = 0; // out-of-order etc.
    std::vector<std::string> notes; // named gaps/rejections, capped detail
};

// Integrate samples (any order on input; sorted by timestamp). Intervals
// longer than maxGapSec are unknown time: counters do not advance across
// them and edge events spanning a gap are not counted (a shutter that
// changed during a gap may have cycled many times -- unknown, not one).
[[nodiscard]] AccumulationReport accumulateUsage(std::vector<UsageSample> samples,
                                                 double maxGapSec = 60.0);

// Delta between two counter snapshots (e.g. before/after a show). A metric
// unknown on either side stays unknown; a decrease is named (counter reset
// or replacement part) and that metric's delta is unknown, never negative.
struct CounterDelta {
    UsageCounters delta;
    std::vector<std::string> decreasedMetrics;
    std::vector<std::string> unknownMetrics;
};
[[nodiscard]] CounterDelta counterDelta(const UsageCounters& before,
                                        const UsageCounters& after);

// ------------------------------------------------------------ service rules
struct ServiceRule {
    WearMetric metric = WearMetric::LampOnHours;
    double warnAt = 0.0; // >= warnAt: Warning
    double dueAt = 0.0;  // >= dueAt: Due (must exceed warnAt)
    std::string action;  // e.g. "replace lamp", shown in reports
};

enum class ServiceState { Ok, Warning, Due, Unknown };
[[nodiscard]] const char* toString(ServiceState state);

struct ServiceItem {
    WearMetric metric = WearMetric::LampOnHours;
    std::string action;
    ServiceState state = ServiceState::Unknown;
    std::optional<double> used;
    std::optional<double> fractionOfDue; // used/dueAt, may exceed 1
    std::optional<double> remaining;     // dueAt-used, floored at 0
};

struct ServiceReport {
    std::vector<ServiceItem> items; // rule order
    ServiceState worst = ServiceState::Unknown; // Due > Warning > Unknown > Ok
    // Metric closest to due by fraction (known metrics only); absent if none.
    std::optional<WearMetric> nextDueMetric;
    std::vector<std::string> invalidRules; // named, excluded from items
};
[[nodiscard]] ServiceReport evaluateService(const UsageCounters& counters,
                                            const std::vector<ServiceRule>& rules);

// Effective lamp wear: lamp hours plus a per-strike penalty the caller
// declares (short cycling ages discharge lamps). Absent if either input is
// unknown or the penalty is negative/non-finite -- no hidden default.
[[nodiscard]] std::optional<double> effectiveLampHours(const UsageCounters& counters,
                                                       double strikePenaltyHours);

// Projected shows/hours until a metric is due at a declared usage rate
// (units of the metric per show, or per hour -- caller's unit, echoed in
// the name). Absent when used/rate is unknown or rate <= 0. Already-due
// projects 0, not a negative number.
[[nodiscard]] std::optional<double> projectedUnitsRemaining(double dueAt,
                                                            std::optional<double> used,
                                                            std::optional<double> ratePerUnit);

// Applying a service: serviced metrics reset to a known 0, everything else
// is untouched (a lamp change does not reset shutter wear). Returns the
// new counters plus a log line per reset for the fixture's history.
struct ServiceApplication {
    UsageCounters counters;
    std::vector<std::string> log;
};
[[nodiscard]] ServiceApplication applyService(const UsageCounters& counters,
                                              const std::vector<WearMetric>& serviced,
                                              const std::string& note = "");

// ------------------------------------------------------------ fleet rollup
struct FixtureUsage {
    std::string id;
    UsageCounters counters;
};
struct FleetMetricTotal {
    WearMetric metric = WearMetric::LampOnHours;
    std::optional<double> total; // sum of known; absent if none known
    int knownFixtures = 0, unknownFixtures = 0;
    std::optional<std::string> highestId; // fixture with the largest value
    std::optional<double> highestValue;
};
struct FleetReport {
    std::vector<FleetMetricTotal> metrics; // allWearMetrics() order
    int fixtureCount = 0;
    // Fixtures due/warning under the given rules (empty rules: both empty,
    // and unknownStateIds lists every fixture -- nothing was judged).
    std::vector<std::string> dueIds, warningIds, unknownStateIds;
};
[[nodiscard]] FleetReport fleetRollup(const std::vector<FixtureUsage>& fleet,
                                      const std::vector<ServiceRule>& rules = {});

} // namespace lumen::fix8

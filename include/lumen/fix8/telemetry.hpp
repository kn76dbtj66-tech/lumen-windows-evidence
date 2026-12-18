#pragma once
// LUMEN fixture depth-8: sensor telemetry & alarms (lumen::fix8).
//
// Fixtures report temperatures, voltages, fan speeds, lamp hours and the
// like (however they were obtained -- RDM, front panel, manual entry).
// This layer evaluates those readings against declared thresholds with
// hysteresis (no alarm flapping at a boundary), optional debounce,
// staleness detection and rate-of-change projection. A missing or unknown
// reading is Unknown, never zero and never "fine"; a sensor never seen is
// listed as such. Demo mode only: telemetry is data; nothing here polls
// hardware, emits DMX or enables physical output.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix8 {

struct SensorDescriptor {
    std::string id;   // e.g. "head-temp"
    std::string name; // e.g. "Head temperature"
    std::string unit; // "C", "V", "A", "rpm", "h", ...
    // Physical plausibility range; readings outside are invalid, not clamped.
    std::optional<double> physicalMin, physicalMax;
    std::optional<double> warnLow, alarmLow;   // alarmLow <= warnLow
    std::optional<double> warnHigh, alarmHigh; // warnHigh <= alarmHigh
    double hysteresis = 0.0;      // release band inside each threshold
    double staleAfterSec = 0.0;   // 0 = never stale
    int debounceSamples = 1;      // consecutive breaches to escalate
};

struct SensorIssue {
    std::string code; // stable: empty-id, threshold-order, negative-hysteresis,
                      // negative-stale, bad-debounce, physical-range-order,
                      // threshold-outside-physical, duplicate-id
    std::string detail;
};
[[nodiscard]] std::vector<SensorIssue> validateSensor(const SensorDescriptor& sensor);
[[nodiscard]] std::vector<SensorIssue> validateSensors(const std::vector<SensorDescriptor>& sensors);

enum class SensorState { Unknown, Normal, Warning, Alarm, Stale, Invalid };
[[nodiscard]] const char* toString(SensorState state);
// Severity rank for "worst of": Alarm > Warning > Invalid > Stale >
// Unknown > Normal. Invalid/Stale/Unknown outrank Normal because an
// untrusted reading must not hide behind healthy ones.
[[nodiscard]] int severityRank(SensorState state);

struct Reading {
    std::string sensorId;
    double timestampSec = 0.0;          // caller clock, monotonic expected
    std::optional<double> value;        // absent = sensor reported unknown
};

struct StateTransition {
    std::string sensorId;
    SensorState from = SensorState::Unknown;
    SensorState to = SensorState::Unknown;
    double timestampSec = 0.0;
    std::optional<double> value; // value that caused it, if known
    std::string reason;          // threshold-high, threshold-low, released,
                                 // unknown-reading, invalid-reading, stale,
                                 // recovered, first-reading
};

struct SensorStatus {
    std::string id;
    SensorState state = SensorState::Unknown;
    std::optional<double> lastValue;     // last *valid known* value
    std::optional<double> lastTimestampSec;
    std::optional<double> minSeen, maxSeen, meanSeen; // valid known only
    std::int64_t knownCount = 0, unknownCount = 0, invalidCount = 0;
    bool everSeen = false;
};

struct TelemetrySummary {
    SensorState worst = SensorState::Unknown;
    int normal = 0, warning = 0, alarm = 0, stale = 0, unknown = 0, invalid = 0;
    std::vector<std::string> neverSeenIds;
    std::vector<std::string> alarmIds, warningIds;
};

class TelemetryMonitor {
public:
    // Invalid descriptors are kept but named via issues(); readings for
    // undeclared sensors are rejected and named, never silently adopted.
    explicit TelemetryMonitor(std::vector<SensorDescriptor> sensors);
    [[nodiscard]] const std::vector<SensorIssue>& issues() const { return issues_; }

    // Ingest one reading. Returns transitions it caused (usually 0 or 1).
    // Out-of-order timestamps (older than the sensor's last) are rejected:
    // no state change, named in lastRejection().
    std::vector<StateTransition> ingest(const Reading& reading);
    // Advance the clock: sensors past staleAfterSec go Stale.
    std::vector<StateTransition> tick(double nowSec);

    [[nodiscard]] std::optional<SensorStatus> status(const std::string& id) const;
    [[nodiscard]] std::vector<SensorStatus> statuses() const; // descriptor order
    [[nodiscard]] TelemetrySummary summary() const;
    [[nodiscard]] const std::vector<StateTransition>& transitions() const { return transitions_; }
    [[nodiscard]] const std::string& lastRejection() const { return lastRejection_; }

    // Least-squares slope (units/sec) over valid known readings inside the
    // trailing window; absent with <2 points or zero time span.
    [[nodiscard]] std::optional<double> slopePerSec(const std::string& id,
                                                    double windowSec) const;
    // Seconds until the current trend crosses the nearest threshold in its
    // direction of travel; absent when flat, moving away, already past, or
    // the slope is unknown. A projection, labelled as such -- not a promise.
    [[nodiscard]] std::optional<double> secondsToThreshold(const std::string& id,
                                                           double windowSec) const;

private:
    struct Slot {
        SensorDescriptor desc;
        SensorStatus st;
        int level = 0;        // signed: -2 alarm-low .. +2 alarm-high
        int pendingLevel = 0; // debounce candidate
        int pendingCount = 0;
        double sum = 0.0;
        std::vector<std::pair<double, double>> history; // (t, value) valid known
    };
    std::vector<Slot> slots_;
    std::map<std::string, std::size_t> byId_;
    std::vector<SensorIssue> issues_;
    std::vector<StateTransition> transitions_;
    std::string lastRejection_;
    Slot* find(const std::string& id);
    const Slot* find(const std::string& id) const;
};

// Unit conversion for the units fixtures actually report. Absent when the
// pair is unknown or dimensionally unrelated -- never a guessed factor.
[[nodiscard]] std::optional<double> convertUnit(double value, const std::string& from,
                                                const std::string& to);

} // namespace lumen::fix8

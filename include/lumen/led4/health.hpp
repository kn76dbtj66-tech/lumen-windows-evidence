#pragma once
// led4 health: in-show telemetry alarms (hysteresis + debounce), trend
// forecasting, dead/stuck-pixel defect analysis with clustering, spare-panel
// swap planning, maintenance-due tracking and a wall health score.
// Caller-supplied data only: nothing is polled, no output is produced.
#include "lumen/led4/common.hpp"

namespace lumen::led4 {

// ---------------------------------------------------------------- telemetry
struct TelemetrySample {
    std::string panelId;
    double tSec = 0.0;                    // seconds, any monotonic epoch
    double tempC = 0.0;                   // panel internal temperature
    double voltageV = 0.0;                // supply rail (e.g. 5.0 nominal)
    std::optional<double> fanRpm;         // absent = fanless / not reported
    std::int64_t linkErrors = 0;          // cumulative counter
    double brightnessPct = 100.0;         // drive level at sample time
};

struct AlarmThresholds {
    double tempWarnC = 65.0;
    double tempCritC = 80.0;
    double tempHysteresisC = 3.0;         // clear below warn - hysteresis
    double voltageMinV = 4.6;
    double voltageMaxV = 5.4;
    double voltageHysteresisV = 0.1;
    double fanMinRpm = 800.0;             // below this (if reported) = fault
    int debounceSamples = 3;              // consecutive samples to raise/clear
    double staleAfterSec = 120.0;         // no sample for this long = stale
    std::int64_t linkErrorBurst = 100;    // new errors between samples
};

enum class HealthState { Unknown, Ok, Warning, Critical, Stale };
const char* toString(HealthState s);

struct PanelHealth {
    std::string panelId;
    HealthState state = HealthState::Unknown;
    std::vector<std::string> activeAlarms;  // stable codes, sorted
    std::size_t samplesUsed = 0;
    double lastTempC = 0.0, peakTempC = 0.0, meanTempC = 0.0;
    double lastVoltageV = 0.0;
    double lastSampleSec = 0.0, ageSec = 0.0;
    std::int64_t linkErrorsTotal = 0;       // last cumulative value
    bool everCritical = false;
};

struct TelemetryReport {
    std::vector<PanelHealth> panels;        // sorted by panelId
    IssueList issues;
    std::size_t ok = 0, warning = 0, critical = 0, stale = 0, unknown = 0;
    [[nodiscard]] const PanelHealth* find(const std::string& id) const;
};

// Samples may arrive interleaved across panels and out of order; they are
// sorted per panel. Non-finite / duplicate-timestamp samples are reported
// and skipped, never silently merged. Alarms raise only after
// `debounceSamples` consecutive breaches and clear only after the same
// number of samples back inside the hysteresis band, so a value hovering on
// a threshold cannot flap the alarm. Critical temperature uses the same
// debounce but escalates the state while active.
TelemetryReport evaluateTelemetry(const std::vector<TelemetrySample>& samples,
                                  const AlarmThresholds& thresholds,
                                  double nowSec);

// ------------------------------------------------------------------- trends
struct LinearTrend {
    bool valid = false;
    double slopePerSec = 0.0, intercept = 0.0, r2 = 0.0;
    std::size_t points = 0;
};
// Least-squares fit of y vs t. Invalid for <2 points or zero time span.
LinearTrend linearTrend(const std::vector<double>& tSec,
                        const std::vector<double>& values);

struct LimitForecast {
    bool valid = false;          // a crossing is predicted with confidence
    bool alreadyOver = false;
    double secondsToLimit = 0.0; // from the last sample
    double slopePerMin = 0.0;
    double r2 = 0.0;
    std::string explain;
};
// Forecast when a rising series (e.g. temperature) crosses `limit`.
// Refuses (valid=false) when the trend is flat/falling or too noisy
// (r2 < minR2): a confident-sounding wrong ETA is worse than none.
LimitForecast forecastTimeToLimit(const std::vector<double>& tSec,
                                  const std::vector<double>& values,
                                  double limit, double minR2 = 0.5);

// ------------------------------------------------------------------ defects
enum class DefectKind { Dead, StuckOn, StuckColour, Dim };
const char* toString(DefectKind k);

struct PixelDefect {
    std::string panelId;
    std::int64_t x = 0, y = 0;   // pixel coordinates inside the panel
    DefectKind kind = DefectKind::Dead;
    std::string channel;         // "R"/"G"/"B"/"" (all)
};

struct PanelDefects {
    std::string panelId;
    std::size_t total = 0, dead = 0, stuckOn = 0, stuckColour = 0, dim = 0;
    double ppm = 0.0;                    // defects per million pixels
    std::size_t clusters = 0;            // 4-connected groups
    std::size_t largestCluster = 0;
    double severityScore = 0.0;          // weighted, see analyseDefects
    bool replaceRecommended = false;
};

struct DefectReport {
    std::vector<PanelDefects> panels;    // sorted by severity desc, then id
    IssueList issues;
    std::size_t totalDefects = 0;
    std::size_t panelsToReplace = 0;
};

// Duplicates (same panel/x/y/kind) and out-of-bounds coordinates are
// reported and de-duplicated/clipped out. Severity weights: stuck-on pixels
// are the most visible in a dark venue, then stuck-colour, dead, dim;
// clustered defects score extra because the eye finds a blob, not a point.
// Replace is recommended at >= replacePpm, a cluster >= replaceCluster, or
// any stuck-on cluster >= 2.
DefectReport analyseDefects(const std::vector<PixelDefect>& defects,
                            std::int64_t panelWidthPx, std::int64_t panelHeightPx,
                            double replacePpm = 50.0,
                            std::size_t replaceCluster = 4);

// ------------------------------------------------------------------- spares
struct SparePanel {
    std::string id;
    std::string batch;
    std::string firmware;
    bool calibrated = false;
    double hoursUsed = 0.0;
};
struct SwapRequest {
    std::string panelId;       // failed / to-be-replaced panel
    std::string batch;         // batch of the wall position ("" = any)
    std::string firmware;      // firmware of the wall ("" = any)
};
struct SwapOptions {
    bool requireSameBatch = false;
    bool requireSameFirmware = false;
    bool requireCalibrated = false;
};
struct SwapAssignment {
    std::string panelId, spareId;
    int matchScore = 0;        // higher = better match (batch/fw/calib/hours)
    std::vector<std::string> notes;
};
struct SwapPlan {
    std::vector<SwapAssignment> assignments;  // in request order
    std::vector<std::string> unfilled;        // panelIds with no spare
    std::vector<std::string> remainingSpares;
    IssueList issues;
    [[nodiscard]] double coverage() const;    // filled / requested (1 if none)
};
// Deterministic best-match assignment: requests in order, each takes the
// highest-scoring eligible spare (ties by spare id). Hard requirements in
// SwapOptions exclude spares; soft mismatches only lower the score and are
// noted, because a slightly-off spare beats a dark hole mid-show.
SwapPlan planSwaps(const std::vector<SwapRequest>& requests,
                   const std::vector<SparePanel>& spares,
                   const SwapOptions& options = {});

// Spares to carry so P(failures during the run > spares) <= 1-confidence,
// exact binomial with per-panel failure probability `pFailPerPanel` over the
// whole run. Returns -1 on invalid input. Advisory planning number.
int sparesNeeded(int panelCount, double pFailPerPanel, double confidence = 0.95);

// -------------------------------------------------------------- maintenance
struct MaintenanceRecord {
    std::string panelId;
    double lastServiceDay = 0.0;      // day number, any epoch
    double lastCalibrationDay = 0.0;
    double operatingHours = 0.0;
    double hoursAtLastService = 0.0;
};
struct MaintenancePolicy {
    double serviceIntervalDays = 180.0;
    double calibrationIntervalDays = 90.0;
    double serviceIntervalHours = 2000.0;
};
struct MaintenanceDue {
    std::string panelId;
    std::vector<std::string> reasons;  // "service-days", "calibration", ...
    double overdueDays = 0.0;          // worst day-based overdue amount
    double overdueHours = 0.0;
};
// Due list sorted most-overdue first (days, then hours, then id).
std::vector<MaintenanceDue> maintenanceDue(
    const std::vector<MaintenanceRecord>& records, double todayDay,
    const MaintenancePolicy& policy = {});

// -------------------------------------------------------------- wall score
struct WallHealth {
    double score = 100.0;              // 0..100
    std::string grade;                 // "A".."F"
    std::vector<std::string> deductions;
};
// Transparent deduction model (documented in the .cpp): critical/stale
// panels, active alarms, defect severity and overdue maintenance each cost
// points; the deduction list explains every point lost.
WallHealth wallHealthScore(const TelemetryReport& telemetry,
                           const DefectReport& defects,
                           std::size_t maintenanceDueCount);

// ------------------------------------------------------------------ exports
std::string telemetryCsv(const TelemetryReport& report);
std::string defectsCsv(const DefectReport& report);
std::string healthJson(const TelemetryReport& telemetry,
                       const DefectReport& defects, const WallHealth& wall);
std::string healthReport(const TelemetryReport& telemetry,
                         const DefectReport& defects, const WallHealth& wall);
// AI hook (read/suggest/explain only): deterministic plain-language summary
// with suggested operator actions. Applying anything is an explicit
// operator action elsewhere; this never mutates state.
std::string explainHealth(const TelemetryReport& telemetry,
                          const DefectReport& defects, const WallHealth& wall);

}  // namespace lumen::led4

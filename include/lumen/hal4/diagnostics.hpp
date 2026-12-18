#pragma once
// LUMEN hal4 -- adapter diagnostics (depth layer over hal/hal2/hal3).
//
// hal::AdapterDiagnostics is a cumulative counter snapshot and
// hal2::DiagnosticsTimeline is the history/health view over it. This module
// is the runtime layer in between: bounded per-adapter sample rings with
// sliding-window rates (fps, drop/error ratios, bytes/frame), counter-reset
// handling, stale-frame detection, an explainable health assessment with
// stable reason codes, descriptor/snapshot sanity checks, and transport
// error classification with operator remediation hints.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): diagnostics only. Nothing here opens
// a device, socket or serial port, sends a frame, or enables output.
// Output being OFF is the safe default and is never scored as a fault.
// All timestamps are caller-supplied milliseconds; no wall clock is read.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal4 {

enum class HealthState { Unknown, Healthy, Degraded, Critical, Offline };
[[nodiscard]] const char* healthStateName(HealthState s);
// Ordering for "worst of" aggregation: higher is worse. Unknown sits
// between Healthy and Degraded (no evidence is not evidence of health).
[[nodiscard]] int healthSeverityRank(HealthState s);
[[nodiscard]] HealthState worstHealth(HealthState a, HealthState b);

// Tunable assessment thresholds. Ratios are fractions in [0,1].
struct DiagThresholds {
    std::int64_t staleFrameWarnMs = 2000;   // enabled+connected, no frame
    std::int64_t staleFrameCritMs = 10000;
    std::int64_t sampleStaleMs = 5000;      // newest sample older than this
    double dropRatioWarn = 0.01;
    double dropRatioCrit = 0.10;
    double errorRatioWarn = 0.001;          // transport errors per attempt
    double errorRatioCrit = 0.02;
    std::uint64_t errorBurstWarn = 3;       // new errors inside the window
    std::uint64_t errorBurstCrit = 10;
    double minFpsWarn = 10.0;               // only when output enabled
    std::int64_t windowMs = 30000;          // default assessment window
    bool operator==(const DiagThresholds&) const = default;
};
[[nodiscard]] std::vector<hal2::Issue> validateThresholds(const DiagThresholds& t);

// One cumulative-counter sample. Build from hal::AdapterDiagnostics with
// fromDiagnostics(), or fabricate in tests/previews. Counters are expected
// monotonic per adapter; a decrease is treated as a counter reset
// (adapter re-created / process restart), never as negative traffic.
struct AdapterSample {
    std::string adapterId;
    std::int64_t atMs = 0;
    bool connected = false;
    bool outputEnabled = false;
    std::uint64_t framesSent = 0;
    std::uint64_t framesDropped = 0;        // all drop reasons summed
    std::uint64_t framesDroppedDisabled = 0;
    std::uint64_t framesDroppedWatchdog = 0;
    std::uint64_t framesDroppedDisconnected = 0;
    std::uint64_t bytesSent = 0;
    std::uint64_t transportErrors = 0;
    std::uint64_t failSafeBlackouts = 0;
    std::int64_t lastFrameMs = -1;
    std::string lastError;
    bool operator==(const AdapterSample&) const = default;
};
[[nodiscard]] AdapterSample fromDiagnostics(const std::string& adapterId,
                                            const hal::AdapterDiagnostics& diag,
                                            std::int64_t atMs);

// Deltas over a sliding window. Ratios/fps are nullopt when the window has
// no denominator (no attempts, zero span) instead of a fabricated 0.
struct WindowStats {
    std::size_t samples = 0;
    std::int64_t spanMs = 0;
    std::uint64_t framesDelta = 0;
    std::uint64_t droppedDelta = 0;
    std::uint64_t bytesDelta = 0;
    std::uint64_t errorsDelta = 0;
    std::uint64_t blackoutsDelta = 0;
    std::uint64_t counterResets = 0;        // resets seen inside the window
    std::optional<double> framesPerSecond;
    std::optional<double> dropRatio;        // dropped / (sent + dropped)
    std::optional<double> errorRatio;       // errors / (sent + dropped)
    std::optional<double> bytesPerFrame;
    std::uint64_t disconnects = 0;          // connected->false transitions
    std::uint64_t reconnects = 0;
    std::uint64_t enableTransitions = 0;
};

// One explainable deduction/finding behind an assessment.
struct HealthReason {
    std::string code;                       // stable, UI localizes by code
    hal2::Severity severity = hal2::Severity::Warning;
    double deduction = 0.0;                 // points taken off 100
    std::string message;
    bool operator==(const HealthReason&) const = default;
};

struct Assessment {
    std::string adapterId;
    HealthState state = HealthState::Unknown;
    double score = 0.0;                     // 0..100; 0 when Unknown
    std::vector<HealthReason> reasons;      // worst first
    WindowStats window;
    bool known = false;
    bool connected = false;
    bool outputEnabled = false;
    std::int64_t sampleAgeMs = -1;          // now - newest sample; -1 none
    std::int64_t frameAgeMs = -1;           // now - lastFrameMs; -1 none
    std::string lastError;
    [[nodiscard]] bool hasReason(const std::string& code) const;
};

// Bounded sample ring + assessment for one adapter.
class AdapterMonitor {
public:
    explicit AdapterMonitor(std::string adapterId, DiagThresholds thresholds = {},
                            std::size_t capacity = 1024)
        : adapterId_(std::move(adapterId)), thresholds_(thresholds),
          capacity_(capacity == 0 ? 1 : capacity) {}

    [[nodiscard]] const std::string& adapterId() const { return adapterId_; }
    [[nodiscard]] const DiagThresholds& thresholds() const { return thresholds_; }
    void setThresholds(DiagThresholds t) { thresholds_ = t; }
    [[nodiscard]] std::size_t size() const { return samples_.size(); }
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    [[nodiscard]] std::uint64_t evictedCount() const { return evicted_; }
    [[nodiscard]] std::uint64_t rejectedCount() const { return rejected_; }
    [[nodiscard]] const std::vector<AdapterSample>& samples() const { return samples_; }
    [[nodiscard]] std::optional<AdapterSample> latest() const;

    // Ingest one sample. Rejects (returns false, counted) a sample for a
    // different adapter or with atMs strictly before the newest sample
    // (out-of-order data would corrupt deltas). Equal timestamps replace
    // the newest sample (same-tick refresh). Oldest samples are evicted
    // beyond capacity (counted).
    bool ingest(AdapterSample sample);
    bool ingest(const hal::AdapterDiagnostics& diag, std::int64_t atMs) {
        return ingest(fromDiagnostics(adapterId_, diag, atMs));
    }
    void clear();

    // Window ending at nowMs, covering (nowMs-windowMs, nowMs]. The last
    // sample at/before the window start anchors the deltas as the counter
    // baseline, so edge traffic is neither lost nor double-counted;
    // counter resets clamp that leg to the
    // post-reset counter value.
    [[nodiscard]] WindowStats windowStats(std::int64_t nowMs,
                                          std::int64_t windowMs) const;
    [[nodiscard]] WindowStats windowStats(std::int64_t nowMs) const {
        return windowStats(nowMs, thresholds_.windowMs);
    }
    // Explainable assessment at nowMs. Disconnected => Offline (score 0)
    // regardless of history; no samples / stale samples => Unknown.
    [[nodiscard]] Assessment assess(std::int64_t nowMs) const;
private:
    std::string adapterId_;
    DiagThresholds thresholds_;
    std::size_t capacity_;
    std::vector<AdapterSample> samples_;    // chronological
    std::uint64_t evicted_ = 0;
    std::uint64_t rejected_ = 0;
};

// --- Static sanity checks (no samples needed) -------------------------------

// Descriptor plausibility per kind: id/name present, port count in range,
// USB kinds carry VID/PID + port path, network kinds carry a parseable
// IPv4 target or empty (broadcast/multicast), RDM only claimed where the
// kind can carry it, Mk2 has exactly 2 ports.
[[nodiscard]] std::vector<hal2::Issue> checkDescriptor(const hal::DeviceDescriptor& d);
[[nodiscard]] bool isPlausibleIpv4(const std::string& s);
// Snapshot internal consistency at nowMs: enabled-while-disconnected,
// frames sent without a last-frame stamp, stamps from the future,
// blackouts without errors/disconnects (informational).
[[nodiscard]] std::vector<hal2::Issue> checkSnapshot(const AdapterSample& s,
                                                     std::int64_t nowMs);

// --- Transport error classification -----------------------------------------

enum class ErrorCategory {
    None, Permission, DeviceGone, Busy, Timeout, InvalidConfig, Network, Unknown,
};
[[nodiscard]] const char* errorCategoryName(ErrorCategory c);
// Keyword classification of a transport error string (case-insensitive).
// Empty string => None. Order matters: permission/gone win over generic
// "failed" phrasing so remediation points at the actionable cause.
[[nodiscard]] ErrorCategory classifyError(const std::string& error);
// Operator-facing next step for a category (never "enable output").
[[nodiscard]] const char* errorRemediation(ErrorCategory c);

}  // namespace lumen::hal4

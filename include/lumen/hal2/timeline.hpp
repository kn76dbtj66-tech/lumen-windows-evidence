#pragma once
// Diagnostics timeline: a bounded, queryable history of what the HAL
// reported -- hot-plug lifecycle, output enable/disable, transport errors,
// watchdog trips, and periodic AdapterDiagnostics snapshots.
//
// Recording only: the timeline never sends, enables or reconfigures
// anything. All timestamps are caller-supplied milliseconds so tests and
// replays are deterministic; no wall clock is read here.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal2 {

enum class DiagCategory { Lifecycle, Output, Transport, Safety, Routing, Profile, System };
enum class DiagSeverity { Info, Warning, Error, Critical };
[[nodiscard]] const char* diagCategoryName(DiagCategory c);
[[nodiscard]] const char* diagSeverityName(DiagSeverity s);

struct TimelineEntry {
    std::int64_t atMs = 0;
    std::string adapterId;  // empty = system-wide entry
    DiagCategory category = DiagCategory::System;
    DiagSeverity severity = DiagSeverity::Info;
    std::string code;       // stable machine code, e.g. "transport-error"
    std::string message;
    std::uint64_t sequence = 0;  // assigned by the timeline on record()
    bool operator==(const TimelineEntry&) const = default;
};

struct TimelineQuery {
    std::string adapterId;                 // empty = any
    std::optional<DiagCategory> category;
    DiagSeverity minSeverity = DiagSeverity::Info;
    std::int64_t fromMs = INT64_MIN;       // inclusive
    std::int64_t toMs = INT64_MAX;         // inclusive
    std::string text;                      // substring of code/message, no-case
    std::size_t limit = 0;                 // 0 = unlimited; keeps the latest
};

// Explainable per-adapter health. Score starts at 100; every deduction is
// listed in words. Output being OFF is the safe default and is never a
// deduction. Ratios are nullopt when the timeline has no data for them.
struct AdapterHealth {
    std::string adapterId;
    double score = 100.0;                  // 0..100
    std::vector<std::string> deductions;
    bool known = false;                    // any entry/snapshot seen
    bool connected = false;                // latest known state
    bool outputEnabled = false;
    std::uint64_t disconnects = 0;
    std::uint64_t transportErrors = 0;     // from snapshots (max seen)
    std::uint64_t watchdogTrips = 0;
    std::optional<double> uptimeRatio;     // connected share of observed span
    std::optional<double> dropRatio;       // dropped / (sent + dropped)
    std::optional<double> framesPerSecond; // between first/last snapshot
    std::int64_t lastFrameMs = -1;
    std::string lastError;
};

class DiagnosticsTimeline {
public:
    // Ring capacity: oldest entries are evicted beyond this (counted).
    explicit DiagnosticsTimeline(std::size_t capacity = 10000)
        : capacity_(capacity == 0 ? 1 : capacity) {}

    // Record one entry; returns the stored entry (sequence assigned).
    TimelineEntry record(TimelineEntry entry);
    // Map a HAL hot-plug event onto the timeline.
    TimelineEntry recordHotPlug(const hal::HotPlugEvent& event);
    // Ingest a diagnostics snapshot. Deltas against the previous snapshot
    // of the same adapter become entries: new transport errors (Error),
    // new dropped frames (Warning), fail-safe blackouts (Critical),
    // connect/enable transitions (Info). The first snapshot is a baseline.
    // Returns how many entries the snapshot produced.
    int recordSnapshot(const std::string& adapterId,
                       const hal::AdapterDiagnostics& diag, std::int64_t atMs);

    [[nodiscard]] std::vector<TimelineEntry> entries() const;  // by (atMs, seq)
    [[nodiscard]] std::vector<TimelineEntry> query(const TimelineQuery& q) const;
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    [[nodiscard]] std::uint64_t evictedCount() const { return evicted_; }
    [[nodiscard]] std::vector<std::string> adapterIds() const;  // sorted, unique
    [[nodiscard]] std::map<DiagSeverity, std::size_t> countBySeverity() const;
    [[nodiscard]] std::map<DiagCategory, std::size_t> countByCategory() const;
    [[nodiscard]] std::optional<TimelineEntry> latest(
        const std::string& adapterId = "") const;

    [[nodiscard]] AdapterHealth health(const std::string& adapterId,
                                       std::int64_t nowMs) const;
    [[nodiscard]] std::vector<AdapterHealth> summary(std::int64_t nowMs) const;

    // Retention: drop entries older than the cutoff; returns count dropped.
    std::size_t pruneBefore(std::int64_t cutoffMs);
    void clear();

    [[nodiscard]] std::string exportText() const;  // one line per entry
    [[nodiscard]] std::string exportCsv() const;   // header + RFC4180 quoting
private:
    struct SnapshotMark {
        hal::AdapterDiagnostics diag;
        std::int64_t atMs = 0;
    };
    std::size_t capacity_;
    std::vector<TimelineEntry> entries_;  // insertion order
    std::uint64_t nextSequence_ = 1;
    std::uint64_t evicted_ = 0;
    std::map<std::string, SnapshotMark> firstSnapshot_;
    std::map<std::string, SnapshotMark> lastSnapshot_;
};

}  // namespace lumen::hal2

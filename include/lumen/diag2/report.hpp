#pragma once
// LUMEN diag2: combined diagnostics session + report.
// Feeds each virtual FrameSnapshot to both the DMX monitor and the frame
// timing tracker (using snapshot.timeSeconds), then folds the findings
// into one health score with text/JSON renderings. The explain() output
// is the AI hook surface (read/explain/suggest): plain-language causes
// and next checks. It never mutates show state -- suggestions only,
// consistent with the demo-mode / no-direct-mutation rules.
#include "lumen/diag2/dmx_monitor.hpp"
#include "lumen/diag2/frame_timing.hpp"

#include <string>
#include <vector>

namespace lumen::diag2 {

struct DiagReport {
    std::uint64_t framesObserved = 0;
    bool hasFrame = false;
    FrameAnalysis latest;        // valid when hasFrame
    bool hasDiff = false;
    FrameDiff lastDiff;          // valid when hasDiff
    TimingStats timing;
    std::vector<Issue> issues;   // blocker-first
    std::size_t blockers = 0, warnings = 0, infos = 0;
    int healthScore = 100;       // 0..100, see report.cpp for the formula
    [[nodiscard]] const char* grade() const;  // "A".."F"
    [[nodiscard]] bool showReady() const { return blockers == 0; }
};

class DiagnosticsSession {
public:
    DiagnosticsSession(MonitorOptions monitorOpts = {},
                       TimingOptions timingOpts = {})
        : monitor_(monitorOpts), timing_(timingOpts) {}

    // Observe one snapshot; returns its frame analysis. Timing uses
    // snapshot.timeSeconds (backwards timestamps are rejected by the
    // timing tracker and counted there, monitor still updates).
    FrameAnalysis observe(const core::FrameSnapshot& snap);
    void reset();

    // Report as of `nowSeconds` (drives stuck-channel ages). Timing
    // window: 0 = all retained intervals.
    [[nodiscard]] DiagReport report(double nowSeconds,
                                    double timingWindowSeconds = 0.0) const;
    [[nodiscard]] const DmxMonitor& monitor() const { return monitor_; }
    [[nodiscard]] const FrameTiming& timing() const { return timing_; }

private:
    DmxMonitor monitor_;
    FrameTiming timing_;
};

// Human-readable multi-line summary (operator / log friendly).
[[nodiscard]] std::string toText(const DiagReport& report);
// Compact JSON, stable keys, no external dependency. Numbers are plain;
// strings are escaped. Safe to diff in tests.
[[nodiscard]] std::string toJson(const DiagReport& report);
// AI explain/suggest hook: one line per finding with likely cause and a
// concrete next check, plus a timing verdict line. Empty-ish (single
// "all clear" line) when nothing is wrong.
[[nodiscard]] std::vector<std::string> explain(const DiagReport& report);

}  // namespace lumen::diag2

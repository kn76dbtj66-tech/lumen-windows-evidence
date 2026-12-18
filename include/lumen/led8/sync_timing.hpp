#pragma once
// LUMEN led8 frame synchronisation & latency alignment depth.
// Planning/preview only, demo mode: no genlock is driven, no clock is
// measured and nothing is transmitted (see common.hpp). Latency / jitter /
// drift figures are caller-supplied planning values (datasheet, measured
// elsewhere, or estimated); this layer does the alignment arithmetic:
// how far apart the walls land, what delay each one needs to line up,
// what a frame-quantised delay leaves behind, how much buffer the jitter
// demands, and how fast free-running clocks walk away from each other.
#include "lumen/led8/common.hpp"

namespace lumen::led8 {

// ------------------------------------------------------------ frame phase
// Frame period in ms; 0 on invalid fps.
double framePeriodMs(double fps);
// Position of an instant inside its frame, in ms [0, period). Negative
// times wrap into the frame. 0 on invalid input.
double phaseInFrameMs(double timeMs, double fps);
// Same as a fraction of the frame [0,1) -- where a tear line would sit if
// the picture updated at this phase during active scan-out.
double phaseFraction(double timeMs, double fps);
// Genlock phase error: an offset expressed in degrees of one frame
// (360 deg = one whole frame), wrapped to (-180, 180]. 0 on invalid fps.
double phaseErrorDeg(double offsetMs, double fps);
// Inverse: ms offset for a phase in degrees (not wrapped). 0 on bad fps.
double offsetMsForPhaseDeg(double deg, double fps);
// True when an update at this phase lands inside the active (non-blanking)
// part of scan-out and would tear. `blankingFraction` is the share of the
// frame at the end reserved for blanking/retrace, in [0,1).
bool updateWouldTear(double timeMs, double fps, double blankingFraction);

// --------------------------------------------------------------- node sync
// One independently-clocked output path: a processor + wall, a second
// wall on its own sender, a confidence monitor chain, ...
struct SyncNode {
    std::string id;
    double latencyMs = 0.0;    // glass-to-glass planning latency of the path
    double jitterMs = 0.0;     // peak-to-peak latency variation to absorb
    double driftPpm = 0.0;     // free-running clock error vs reference, ppm
    int bufferFrames = 0;      // frame buffer already configured (0 = bypass)
};

struct SyncSpec {
    double fps = 60.0;
    double skewBudgetMs = 2.0;        // max acceptable residual skew
    double showDurationMin = 120.0;   // for drift accumulation
    // Delay-line granularity: 0 = exact (sub-ms) delay available; set to
    // the frame period (or a hardware step) to model quantised delay.
    double compensationStepMs = 0.0;
    double maxCompensationMs = 0.0;   // 0 = no hardware limit stated
    // Align to this node instead of the slowest. Nodes slower than the
    // reference cannot be advanced, only reported.
    std::string referenceId;
    double jitterSafetyMarginMs = 0.0;
};

struct NodeSync {
    std::string id;
    double latencyMs = 0.0;
    double skewVsFastestMs = 0.0;
    double compensationDelayMs = 0.0;  // delay to apply (after quantising)
    double compensatedLatencyMs = 0.0; // latency + compensation
    double residualVsTargetMs = 0.0;   // compensated - alignment target
    int requiredBufferFrames = 0;      // to absorb jitter (+ safety margin)
    double bufferLatencyMs = 0.0;      // requiredBufferFrames * period
    double worstCaseLatencyMs = 0.0;   // compensated + buffer
    double driftOverShowMs = 0.0;      // |drift| accumulated over the show
    double driftFramesOverShow = 0.0;
    bool withinSkewBudget = false;     // |residual| <= budget
    bool bufferSufficient = false;     // configured >= required
};

struct SyncReport {
    double framePeriodMs = 0.0;
    double alignmentTargetMs = 0.0;
    std::string fastestId;
    std::string slowestId;
    double rawSkewMs = 0.0;            // slowest - fastest, uncompensated
    double residualSkewMs = 0.0;       // spread after compensation
    double meanLatencyMs = 0.0;
    double latencyStdDevMs = 0.0;
    double worstCaseLatencyMs = 0.0;   // max over nodes (comp + buffer)
    bool allWithinBudget = false;
    std::vector<NodeSync> nodes;       // input order
    IssueList issues;
};
// Invalid nodes (duplicate/empty id, negative or non-finite figures) are
// reported and excluded from the arithmetic -- never silently half-planned.
SyncReport evaluateSync(const std::vector<SyncNode>& nodes,
                        const SyncSpec& spec = {});

// Whole frames of buffer needed to absorb peak-to-peak jitter (+ margin).
// 0 when there is nothing to absorb or on invalid fps.
int requiredBufferFrames(double jitterMs, double fps,
                         double safetyMarginMs = 0.0);
// Delay rounded up to a whole number of frames (frame-store delay lines).
// 0 for non-positive delay / invalid fps.
double frameQuantizedDelayMs(double delayMs, double fps);

// ------------------------------------------------------------------- drift
// Signed drift accumulated over a duration: ppm * 1e-6 * duration.
double driftMsOver(double driftPpm, double durationSec);
// Seconds until |drift| reaches a budget; nullopt when drift is 0
// (never) or inputs are invalid.
std::optional<double> resyncIntervalSec(double driftPpm, double budgetMs);

// ----------------------------------------------------------- jitter samples
struct JitterStats {
    std::size_t count = 0;        // finite samples used
    std::size_t rejected = 0;     // non-finite samples excluded
    double meanMs = 0.0;
    double stdDevMs = 0.0;
    double minMs = 0.0;
    double maxMs = 0.0;
    double peakToPeakMs = 0.0;
    double p50Ms = 0.0;
    double p95Ms = 0.0;
    double p99Ms = 0.0;
    std::size_t outliers = 0;     // beyond mean +/- 3 sigma
    IssueList issues;
};
JitterStats analyseJitter(const std::vector<double>& samplesMs);

// ------------------------------------------------------------ latency chain
struct LatencyStage {
    std::string name;
    double fixedMs = 0.0;   // processing / transport delay
    double frames = 0.0;    // whole/fractional frames of buffering
};
struct LatencyChainReport {
    double totalMs = 0.0;
    double totalFrames = 0.0;          // totalMs / frame period
    std::string dominantStage;         // largest single contributor
    double dominantShare = 0.0;        // its fraction of the total [0,1]
    std::vector<double> stageMs;       // per stage, input order
    std::vector<double> cumulativeMs;  // running total, input order
    bool withinBudget = false;         // vs budgetMs (true if none stated)
    IssueList issues;
};
// budgetMs <= 0 means "no budget stated, just report".
LatencyChainReport evaluateLatencyChain(
    const std::vector<LatencyStage>& stages, double fps,
    double budgetMs = 0.0);

// --------------------------------------------------------------- lip sync
struct LipSyncReport {
    double offsetMs = 0.0;          // video - audio (positive = audio early)
    double audioDelayNeededMs = 0.0;  // delay to add to audio to line up
    double residualOffsetMs = 0.0;    // offset after that delay
    bool withinTolerance = false;     // |residual| <= tolerance
    IssueList issues;
};
// Audio can be delayed, video (usually) cannot be advanced: when audio is
// already later than video the residual stands and is reported.
LipSyncReport evaluateLipSync(double videoLatencyMs, double audioLatencyMs,
                              double toleranceMs = 40.0);

// ------------------------------------------------------------------ export
std::string syncCsv(const SyncReport& report);
std::string syncJson(const SyncReport& report, const JitterStats& jitter,
                     const LatencyChainReport& chain);
std::string syncReportText(const SyncReport& report,
                           const JitterStats& jitter,
                           const LatencyChainReport& chain);
// AI hook (read/suggest/explain only): plain-language reading of the plan
// plus the single most useful next step. Applying anything is an explicit
// operator action elsewhere.
std::string explainSync(const SyncReport& report);

}  // namespace lumen::led8

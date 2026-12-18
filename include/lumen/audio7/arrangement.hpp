// LUMEN audio7 — arrangement / DJ-transition depth (above audio2 structure
// and audio6 setlist): band-activity timeline, build/drop/breakdown
// detection, mix cue points, best-loop search, crossfade & transition
// planning, energy forecast. Preview-only suggestions; no output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio7 {

struct ActivityWindow {
    double timeSec = 0.0;
    double rmsDb = -120.0;
    double low01 = 0.0, mid01 = 0.0, high01 = 0.0; // band-energy fractions
    double flux01 = 0.0; // normalised spectral-flux proxy (onset density)
};
std::vector<ActivityWindow> activityTimeline(std::span<const float> mono,
                                             int sampleRate,
                                             double windowSec = 0.25);

struct ArrangementInfo {
    bool valid = false;
    double durationSec = 0.0;
    double introEndSec = 0.0;    // first sustained full-energy point
    double outroStartSec = 0.0;  // last sustained full-energy point
    double dropTimeSec = -1.0;   // largest energy rise, -1 if none
    double dropRiseDb = 0.0;
    double breakdownTimeSec = -1.0; // largest energy fall
    double breakdownFallDb = 0.0;
    double buildSlopeDbPerSec = 0.0; // energy slope in the 4 s before drop
    double peakTimeSec = 0.0;
    double meanRmsDb = -120.0;
};
ArrangementInfo analyzeArrangement(const std::vector<ActivityWindow>& timeline);

struct LoopCandidate {
    bool valid = false;
    double startSec = 0.0, lengthSec = 0.0;
    double score01 = 0.0; // self-similarity of segment vs. following segment
};
// Best seamless loop by feature self-similarity (1..8 s lengths).
LoopCandidate findBestLoop(const std::vector<ActivityWindow>& timeline,
                           double windowSec = 0.25);

enum class CrossfadeCurve { Linear, EqualPower, EqualGainDip };
const char* toString(CrossfadeCurve c);
struct CrossfadePoint { double position01 = 0, gainOut = 1, gainIn = 0; };
// Sampled gain pairs across a crossfade (position 0..1 inclusive).
std::vector<CrossfadePoint> crossfadeCurve(CrossfadeCurve curve, int points = 17);

struct TransitionPlan {
    double durationBars = 8.0;
    double durationSec = 0.0;
    CrossfadeCurve curve = CrossfadeCurve::EqualPower;
    bool bassSwap = false;      // suggest EQ bass swap (preview only)
    double startAtSec = 0.0;    // suggested mix-out point in outgoing track
    std::string explain;
};
// Plan a transition out of a track with the given arrangement at bpm.
TransitionPlan planTransition(const ArrangementInfo& outgoing, double bpm,
                              double incomingEnergy01 = 0.5,
                              double outgoingEnergy01 = 0.5);

struct EnergyForecast {
    double predictedRmsDb = -120.0;
    double slopeDbPerSec = 0.0;
    double confidence01 = 0.0; // regression R^2-ish, clamped
    std::string direction;     // "building"/"falling"/"steady"
};
// Linear extrapolation of recent energy (Director anticipation input).
EnergyForecast forecastEnergy(const std::vector<ActivityWindow>& timeline,
                              double horizonSec = 2.0, double lookbackSec = 4.0);

std::string explainArrangement(const ArrangementInfo& a, const LoopCandidate& loop);

} // namespace lumen::audio7

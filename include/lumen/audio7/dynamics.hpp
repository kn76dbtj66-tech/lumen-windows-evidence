// LUMEN audio7 — dynamics depth (above audio2 loudness): envelope/ADSR,
// transient shape, gate & compressor suggestions, sidechain-ducking and
// lookahead-limiter simulation. All processing is preview/simulation on
// copies — nothing is applied to any live output.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio7 {

// Attack/release peak envelope follower (one-pole, per-sample).
std::vector<float> envelopeFollow(std::span<const float> mono, int sampleRate,
                                  double attackMs = 1.0, double releaseMs = 100.0);

struct EnvelopeShape {
    bool valid = false;
    double peak = 0.0, peakTimeSec = 0.0;
    double attackSec = 0.0;    // 10% of peak -> peak
    double decaySec = 0.0;     // peak -> sustain level (or 10% if percussive)
    double sustain01 = 0.0;    // median level of the middle third / peak
    double releaseSec = 0.0;   // last fall from sustain/peak to 10%
    bool percussive = false;   // sustain < 0.15 of peak
};
EnvelopeShape analyzeEnvelope(std::span<const float> mono, int sampleRate);

struct DynamicsCurve {
    std::vector<double> windowRmsDb; // per window, dBFS (floor -120)
    double windowSec = 0.1;
    double dynamicRangeDb = 0.0;     // p95 - p10 of active windows
    double crestDb = 0.0;            // peak dB - overall RMS dB
    double peakDb = -120.0, rmsDb = -120.0;
    double noiseFloorDb = -120.0;    // p10 of window RMS
    double silenceFraction01 = 0.0;  // windows below -60 dBFS
};
DynamicsCurve analyzeDynamics(std::span<const float> mono, int sampleRate,
                              double windowSec = 0.1);

struct GateSuggestion {
    double thresholdDb = -50.0;
    double holdMs = 50.0, releaseMs = 120.0;
    std::string reason;
};
GateSuggestion suggestGate(const DynamicsCurve& d);

struct CompressorSuggestion {
    double thresholdDb = -18.0;
    double ratio = 2.0;
    double attackMs = 10.0, releaseMs = 150.0;
    double makeupDb = 0.0;
    std::string reason; // preview only — a human decides
};
CompressorSuggestion suggestCompressor(const DynamicsCurve& d,
                                       const EnvelopeShape& env);

// Sidechain ducking simulation: gain-reduction curve (dB, <=0) at
// controlRateHz, driven by trigger times/strengths (0..1).
std::vector<double> simulateDuckingDb(const std::vector<double>& triggerTimesSec,
                                      const std::vector<double>& triggerStrength01,
                                      double durationSec, double depthDb = 6.0,
                                      double releaseMs = 250.0,
                                      double controlRateHz = 100.0);

struct LimiterResult {
    std::vector<float> output;       // preview copy, peak <= ceiling
    double maxGainReductionDb = 0.0;
    double meanGainReductionDb = 0.0;
    double outputPeakDb = -120.0;
    double fractionLimited01 = 0.0;
};
// Lookahead peak limiter simulation (gain from future peak window,
// release-smoothed, never above the required gain => ceiling guaranteed).
LimiterResult simulateLimiter(std::span<const float> mono, int sampleRate,
                              double ceilingDb = -1.0, double lookaheadMs = 5.0,
                              double releaseMs = 80.0);

std::string explainDynamics(const DynamicsCurve& d, const EnvelopeShape& e);

} // namespace lumen::audio7

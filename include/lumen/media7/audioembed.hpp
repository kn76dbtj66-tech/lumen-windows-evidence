#pragma once
// LUMEN media7 — embedded-audio depth for media content: channel layouts
// and downmix/upmix matrices (mono/stereo/5.1/7.1), BS.1770-style gated
// loudness (integrated/momentary/short-term, loudness range), true-peak
// estimation by oversampling, normalization-gain suggestion (suggest-only),
// lip-sync delay compensation, waveform peaks, silence detection and
// crossfade gains. Pure math on caller-supplied planar samples: no audio
// device is opened and nothing is played or recorded.
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media7 {

enum class ChannelLayout { Mono, Stereo, Surround51, Surround71 };
std::string toString(ChannelLayout l);
std::optional<ChannelLayout> channelLayoutFromString(const std::string& s);
int channelCount(ChannelLayout l);
// Channel names in order, e.g. 5.1 -> L R C LFE Ls Rs.
std::vector<std::string> channelNames(ChannelLayout l);

// Downmix/upmix matrix [out][in]. Same layout -> identity. LFE is dropped
// on downmix to <= stereo (broadcast practice); centre folds at -3 dB.
// Upmix routes L/R (or mono) to front L/R and leaves the rest silent.
std::vector<std::vector<double>> mixMatrix(ChannelLayout from, ChannelLayout to);
// Apply to planar audio (one vector per input channel, equal lengths).
// Empty result on channel-count/length mismatch.
std::vector<std::vector<double>>
applyMix(const std::vector<std::vector<double>>& planar, ChannelLayout from,
         ChannelLayout to);

// ---- loudness -------------------------------------------------------------------
struct LoudnessReport {
    bool valid = false;
    double integratedLufs = 0;   // gated (absolute -70, relative -10 LU)
    double momentaryMaxLufs = 0; // 400 ms windows
    double shortTermMaxLufs = 0; // 3 s windows (or whole clip if shorter)
    double loudnessRangeLu = 0;  // P95-P10 of gated short-term values
    double samplePeakDb = 0;
    double truePeakDb = 0;       // 4x oversampled estimate
    double durationSec = 0;
    std::vector<std::string> warnings;
};
// Simplified BS.1770: channel-weighted mean square with the -0.691 offset
// (no K-weighting filter; documented engineering estimate, not a certified
// meter). Surround channels weight 1.41, LFE excluded.
LoudnessReport analyzeLoudness(const std::vector<std::vector<double>>& planar,
                               ChannelLayout layout, int sampleRate);
double truePeakDb(const std::vector<std::vector<double>>& planar,
                  int oversample = 4);
double samplePeakDb(const std::vector<std::vector<double>>& planar);
// Suggest-only normalization: gain to hit targetLufs without exceeding the
// true-peak ceiling. limitedByCeiling flags when the ceiling binds.
struct NormalizeSuggestion {
    double gainDb = 0;
    double resultingLufs = 0;
    double resultingTruePeakDb = 0;
    bool limitedByCeiling = false;
    std::string reason;
};
NormalizeSuggestion suggestNormalization(double integratedLufs,
                                         double truePeakDbValue,
                                         double targetLufs = -23.0,
                                         double ceilingDbtp = -1.0);
// Common delivery targets (EBU R128, ATSC A/85, streaming, podcast).
struct LoudnessTarget {
    std::string name;
    double lufs = -23;
    double ceilingDbtp = -1;
};
std::vector<LoudnessTarget> loudnessTargets();
std::optional<LoudnessTarget> loudnessTargetByName(const std::string& name);

// ---- lip sync ---------------------------------------------------------------------
struct LipSyncPlan {
    double audioDelayMs = 0;  // delay audio by this to match video
    double videoDelayMs = 0;  // or delay video by this (only one is > 0)
    double residualMs = 0;    // remaining |A-V| offset after compensation
    bool withinTolerance = false;  // |residual| <= toleranceMs
    std::vector<std::string> warnings;
};
// Positive latencies = that path arrives late. maxDelayMs caps compensation.
LipSyncPlan planLipSync(double videoLatencyMs, double audioLatencyMs,
                        double maxDelayMs = 500, double toleranceMs = 20);

// ---- waveform / silence / fades -----------------------------------------------------
struct PeakBucket {
    double minV = 0, maxV = 0, rms = 0;
};
// Min/max/RMS buckets for timeline waveform drawing (buckets clamped
// 1..100000; empty input -> empty result).
std::vector<PeakBucket> waveformPeaks(const std::vector<double>& mono,
                                      int buckets);
struct SilenceRange {
    double beginSec = 0, endSec = 0;
    [[nodiscard]] double durationSec() const { return endSec - beginSec; }
};
// Runs below thresholdDb (peak per 10 ms hop) lasting >= minDurationSec.
std::vector<SilenceRange> detectSilence(const std::vector<double>& mono,
                                        int sampleRate,
                                        double thresholdDb = -50,
                                        double minDurationSec = 0.5);
enum class FadeCurve { Linear, EqualPower, EqualGainSqrt };
std::string toString(FadeCurve c);
// Gains (out, in) at fade position t in [0,1].
std::pair<double, double> crossfadeGains(double t, FadeCurve curve);
// Crossfade two equal-length mono buffers over their full length.
std::vector<double> crossfadeBuffers(const std::vector<double>& outBuf,
                                     const std::vector<double>& inBuf,
                                     FadeCurve curve);
// DC offset + suggested removal (suggest-only value).
double dcOffset(const std::vector<double>& mono);

} // namespace lumen::media7

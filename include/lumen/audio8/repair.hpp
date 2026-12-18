// LUMEN audio8 — preview-only audio repair: DC block, mains-hum detection
// and notch cascade, click detection/repair, declipping, spectral-subtraction
// denoise, de-esser simulation. Everything operates on a copy; nothing is
// ever applied to a live output by this module.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio8 {

std::vector<float> removeDc(std::span<const float> mono);
std::vector<float> dcBlock(std::span<const float> mono, int sampleRate,
                           double cutoffHz = 12.0);

struct HumReport {
    bool valid = false;
    double baseHz = 0.0;                 // 50 or 60; 0 = none detected
    double levelDb = -120.0;             // fundamental vs signal RMS, dB
    std::vector<double> harmonicDb;      // per harmonic (1..5), rel. RMS
    double confidence01 = 0.0;
};

// Goertzel probes at 50/60 Hz and harmonics; picks the stronger family.
HumReport detectHum(std::span<const float> mono, int sampleRate);

// RBJ notch cascade at baseHz harmonics 1..harmonics. Identity if baseHz<=0.
std::vector<float> removeHum(std::span<const float> mono, int sampleRate,
                             double baseHz, double q = 28.0, int harmonics = 5);
std::vector<float> applyNotch(std::span<const float> mono, int sampleRate,
                              double hz, double q);

struct ClickEvent {
    std::size_t sample = 0;
    double timeSec = 0.0;
    double amplitude = 0.0;  // derivative spike size
};

// Derivative-outlier click/pop detection (robust median threshold).
std::vector<ClickEvent> detectClicks(std::span<const float> mono, int sampleRate,
                                     double sensitivity = 1.0);
// Linear interpolation across a short window around each click.
std::vector<float> repairClicks(std::span<const float> mono, int sampleRate,
                                const std::vector<ClickEvent>& clicks,
                                double windowMs = 2.0);

struct DeclipResult {
    std::vector<float> samples;
    std::size_t clippedSamples = 0;
    std::size_t repairedRuns = 0;
    double peakBefore = 0.0;
    double peakAfter = 0.0;
};
// Reconstructs short runs at/above threshold with a raised-cosine arc
// between the shoulders (peak estimate bounded to 1.5x full scale).
DeclipResult declip(std::span<const float> mono, double threshold = 0.999,
                    std::size_t maxRunSamples = 4096);

// Spectral subtraction: per-bin noise profile from the quietest frames,
// gain floor keeps musical-noise artefacts bounded. strength 0..1.
std::vector<float> spectralDenoise(std::span<const float> mono, int sampleRate,
                                   double strength = 0.8, double gainFloor = 0.12);

struct DeEssResult {
    std::vector<float> samples;
    double maxGainReductionDb = 0.0;
    double meanGainReductionDb = 0.0;  // over frames above threshold
};
// HF-band (above splitHz) gain reduction when HF envelope exceeds
// thresholdDb relative to the broadband envelope. Simulation on a copy.
DeEssResult deEss(std::span<const float> mono, int sampleRate,
                  double splitHz = 5000.0, double thresholdDb = -12.0,
                  double maxReductionDb = 10.0);

struct RepairOptions {
    bool dc = true;
    bool hum = true;        // only if detected with confidence
    bool clicks = true;
    bool declipStage = true;
    bool denoise = false;   // opt-in: can smear transients
    double denoiseStrength = 0.8;
};

struct RepairReport {
    std::vector<std::string> stepsApplied;
    double rmsDbBefore = -120.0, rmsDbAfter = -120.0;
    double peakBefore = 0.0, peakAfter = 0.0;
    HumReport hum;
    std::size_t clickCount = 0;
    std::size_t clippedSamples = 0;
};

struct RepairResult {
    std::vector<float> samples;  // repaired preview copy
    RepairReport report;
};

RepairResult repairPreview(std::span<const float> mono, int sampleRate,
                           const RepairOptions& opts = {});
std::string explainRepair(const RepairReport& report);
std::string repairJson(const RepairReport& report);

} // namespace lumen::audio8

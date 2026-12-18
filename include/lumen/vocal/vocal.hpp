// LUMEN vocal — S22.05 vocal/lyric *presence* detection, synthetic only.
//
// Original procedural mixtures generated in-repo: a backing (pad/bass/
// drum-like synthesis) with or without a vocal-LIKE formant line
// (harmonic source shaped by vowel-like formant resonances, vibrato,
// syllabic 3-6 Hz amplitude gating). Negatives include hard confounders
// (lead synth, arpeggio, extra pad / nothing). Features -> logistic
// regression trained on synthetic train seeds, threshold calibrated on
// disjoint validation seeds, metrics on held-out synthetic test seeds.
//
// HONEST SCOPE: this detects the declared synthetic vocal-like line in
// declared synthetic mixtures. It is NOT validated on real voices, real
// music, a real PA or any microphone, and it does NOT do ASR or lyric
// transcription ("lyric presence" here = a sung-line-like source is
// present, nothing about words). No dataset, no recorded audio, no
// output of any kind.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::vocal {

inline constexpr int kSampleRate = 16000;
inline constexpr double kClipSec = 2.0;
inline constexpr std::size_t kFeatureCount = 10;

// Feature order is part of the model/report contract.
inline constexpr std::array<const char*, kFeatureCount> kFeatureNames = {
    "formantBandRatio",  // energy 300-3400 Hz / 80-7000 Hz
    "harmonicity",       // mean normalised autocorr peak (120-500 Hz lags)
    "voicedFraction",    // frames with autocorr peak > 0.45
    "vibratoScore",      // 4-7 Hz energy in detrended log-F0, depth-scaled
    "syllabicMod",       // envelope modulation energy 3-6 Hz / 0.5-12 Hz
    "modulationDepth",   // envelope std/mean (10 ms RMS hops)
    "spectralFlatness",  // geometric/arithmetic mean, 300-3400 Hz
    "formantPeakiness",  // log10 peak/median of smoothed avg spectrum
    "f0Stability",       // exp(-median |d log F0| / 0.02), voiced frames
    "harmonicComb",      // avg-spectrum energy at median-F0 harmonics
};

struct ClipSpec {
    bool vocal = true;       // true: vocal-like line; false: confounder
    double mixDb = 0.0;      // foreground RMS rel. backing RMS, dB
    std::uint64_t seed = 1;  // fully determines the clip
    int sampleRate = kSampleRate;
    double durationSec = kClipSec;
};

// Declared synthesis parameters of one generated clip (provenance).
struct ClipManifest {
    bool vocal = false;
    double mixDb = 0.0;
    std::uint64_t seed = 0;
    std::string foreground;  // vocal-formant | lead-synth | arpeggio |
                             // extra-pad | none
    double f0BaseHz = 0.0;
    double syllableRateHz = 0.0;  // vocal only, 3-6
    double vibratoRateHz = 0.0;
    double formant1Hz = 0.0, formant2Hz = 0.0, formant3Hz = 0.0;  // means
    double tempoBpm = 0.0;
    int rootMidi = 0;
    double rms = 0.0, peak = 0.0;
};

struct GeneratedClip {
    std::vector<float> pcm;  // mono, peak <= 0.98
    ClipManifest manifest;
};

// Deterministic procedural mixture. Same spec -> identical PCM.
GeneratedClip generateClip(const ClipSpec& spec);
std::string synthesisDeclaration();

struct Features {
    bool valid = false;
    std::array<double, kFeatureCount> v{};
    double rms = 0.0;
    double medianF0Hz = 0.0;
};

Features extractFeatures(std::span<const float> mono, int sampleRate);

struct Sample {
    Features features;
    bool vocal = false;
    double mixDb = 0.0;
    std::uint64_t seed = 0;
    std::string foreground;
};

// Balanced synthetic set; seeds are seedBase, seedBase+1, ... so disjoint
// seed bases give provably disjoint train/val/test sets.
std::vector<Sample> makeSet(std::uint64_t seedBase, std::size_t count,
                            double mixDbLo, double mixDbHi);

struct Model {
    bool trained = false;
    std::array<double, kFeatureCount> weight{};
    double bias = 0.0;
    std::array<double, kFeatureCount> mean{};
    std::array<double, kFeatureCount> stddev{};
    double threshold = 0.5;  // calibrated on validation seeds
    double trainAccuracy = 0.0;
    std::size_t trainCount = 0;
};

// Logistic regression (standardised features, L2, full-batch GD).
Model trainModel(const std::vector<Sample>& train);
// Threshold maximising balanced accuracy on the validation set.
double calibrateThreshold(Model& model, const std::vector<Sample>& val);
double predictProb(const Model& model, const Features& f);
bool predictVocal(const Model& model, const Features& f);

struct ConditionRow {
    double mixDb = 0.0;
    std::size_t nPos = 0, nNeg = 0;
    double accuracy = 0.0, far = 0.0, frr = 0.0;  // FAR=FP/neg, FRR=FN/pos
    double meanScorePos = 0.0, meanScoreNeg = 0.0;
};

struct EvalReport {
    bool ran = false;
    bool syntheticOnly = true;
    std::string synthesis;
    std::size_t trainCount = 0, valCount = 0, testCount = 0;
    std::uint64_t trainSeedBase = 0, valSeedBase = 0, testSeedBase = 0;
    double threshold = 0.5, trainAccuracy = 0.0, valBalancedAcc = 0.0;
    double accuracy = 0.0, far = 0.0, frr = 0.0, balancedAcc = 0.0;
    std::vector<ConditionRow> conditions;  // per mix level (SNR)
    // Negative-class breakdown by confounder foreground.
    std::vector<std::pair<std::string, double>> confounderFar;
    std::array<double, kFeatureCount> weight{};
    std::array<double, kFeatureCount> meanPos{}, meanNeg{};
    std::vector<std::string> failures;  // failure analysis, synthetic scope
    std::vector<std::pair<std::string, double>> examples;  // label, score
    double meanExtractMs = 0.0;
    double wallMs = 0.0;
};

// Full pipeline: train (seedBase), calibrate (seedBase+100000), held-out
// test per mix level {+6,0,-6,-12} dB (seedBase+200000).
// perCondition = clips per class per mix level (clamped 4..60).
EvalReport runEval(std::size_t perCondition = 20,
                   std::uint64_t seedBase = 100000);
std::string reportJson(const EvalReport& r);
std::string explainReport(const EvalReport& r);

}  // namespace lumen::vocal

// C ABI for the Python bridge (ctypes). Opaque handle, demo/eval only.
extern "C" {
void* lumen_vocal_create_demo();
void lumen_vocal_destroy(void* h);
int lumen_vocal_run_eval(void* h, int per_condition);
int lumen_vocal_state_json(void* h, char* buf, int cap);
int lumen_vocal_last_error(void* h, char* buf, int cap);
}

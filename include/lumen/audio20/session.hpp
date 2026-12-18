// LUMEN audio20 — session facade: mono PCM -> 512-sample frame features
// (log-energy dB, zero-crossing rate, crest factor) -> attention pooling
// over the frame sequence (where does the ear of the model look), GRU +
// dilated-conv sequence summaries, an autoencoder reconstruction-error
// anomaly score, a Thompson-sampling bandit over four preview lighting
// presets fed by per-segment heuristic rewards, ALS preset recommendation
// for the final segment, and a causal estimate (IPW/AIPW) of the effect
// of a loud frame on the next frame's level change. Ranked preview-only
// Director intents. No capture, no output; analysis capped at 4 seconds.
#pragma once
#include "lumen/audio20/causal20.hpp"
#include "lumen/audio20/reco20.hpp"
#include "lumen/audio20/rl20.hpp"
#include "lumen/audio20/seq20.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio20 {

struct DirectorIntent20 {
    std::string kind;  // hold-safe, bandit-preset, attention-focus, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session20Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;  // after the 4 s cap
    double rms = 0.0;
    double peak = 0.0;
    std::vector<double> frameDb;
    std::vector<double> frameZcr;
    std::vector<double> frameCrest;
    AttentionPool20 attention;       // over standardised frame features
    double gruFinalNorm = 0.0;       // ||h_T|| of the GRU summary
    double convEnergy = 0.0;         // mean |dilated-conv| of the dB series
    Autoencoder20 autoencoder;       // frame-feature reconstruction
    double maxFrameAnomaly = 0.0;    // worst per-frame reconstruction MSE
    int anomalyFrame = -1;
    ThompsonBeta20 presetBandit;     // 4 preview presets
    int recommendedPreset = -1;      // bandit posterior-mean argmax
    std::vector<double> presetPosteriorMeans;
    MatrixFactorization20 presetMf;  // segments x presets ALS
    std::vector<int> mfRecommendations;  // for the final segment
    Effect20 loudEffectNaive;        // loud frame -> next-frame dB change
    Effect20 loudEffectIpw;
    Effect20 loudEffectAipw;
    Propensity20 loudPropensity;
    std::vector<DirectorIntent20> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session20 {
public:
    explicit Session20(int sampleRate) : sampleRate_(sampleRate) {}
    Session20Report analyze(std::span<const float> mono) const;
    std::string explain(const Session20Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio20

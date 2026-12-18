// LUMEN audio21 — session facade: mono PCM -> 512-sample frame features
// (log-energy dB, zero-crossing rate, crest factor) -> VAE latent/recon
// anomaly over standardised frames, VQ codebook tokenisation of frames,
// GP regression over time with a short forecast + EI "inspect next"
// suggestion, a small Bayesian network (loud -> crest/ZCR) queried by exact
// variable elimination, label propagation from the loudest/quietest frames,
// an active-learning query for the most uncertain frame, and a Laplace-DP
// release of the mean level. Ranked preview-only Director intents.
// No capture, no output; analysis capped at the first 4 seconds. All models
// are fit on the analysed frames themselves (untrained elsewhere) and the
// DP figure is mechanism maths on a preview statistic, not a certification.
#pragma once
#include "lumen/audio21/gen21.hpp"
#include "lumen/audio21/gp21.hpp"
#include "lumen/audio21/graph21.hpp"
#include "lumen/audio21/learn21.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio21 {

struct DirectorIntent21 {
    std::string kind;  // hold-safe, vae-anomaly, gp-forecast-rise, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session21Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;  // after the 4 s cap
    double rms = 0.0;
    double peak = 0.0;
    std::vector<double> frameDb;
    std::vector<double> frameZcr;
    std::vector<double> frameCrest;

    Vae21 vae;                       // trained on standardised frame features
    double maxFrameAnomaly = 0.0;    // worst per-frame reconstruction MSE
    int anomalyFrame = -1;
    VqResult21 vq;                   // frame-feature codebook (k=4)
    int dominantToken = -1;

    GpRegression21 levelGp;          // frame index (normalised) -> dB
    std::vector<double> forecastMeanDb;  // next 4 frames
    std::vector<double> forecastVarDb;
    int inspectFrame = -1;           // max-EI frame: where to look next
    double inspectEi = 0.0;

    double posteriorLoud = -1.0;     // P(loud | last-frame crest/ZCR evidence)
    LabelProp21 labelProp;           // loud/quiet pseudo-labels for all frames
    double loudFraction = 0.0;
    int queryFrame = -1;             // most uncertain frame (active learning)
    double dpMeanDb = 0.0;           // Laplace-DP release of mean dB (eps=1)
    double meanDb = 0.0;

    std::vector<DirectorIntent21> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session21 {
public:
    explicit Session21(int sampleRate) : sampleRate_(sampleRate) {}
    Session21Report analyze(std::span<const float> mono) const;
    std::string explain(const Session21Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio21

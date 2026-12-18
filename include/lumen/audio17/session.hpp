// LUMEN audio17 — session facade: mono PCM -> frame log-energy series ->
// Welch dominant frequency + flatness, cepstral f0 on the loudest window,
// spline-resampled level envelope, Savitzky-Golay level trend, mutual
// information between level and level-change, and a simulated PID
// level-riding preview toward a target dB. Ranked preview-only Director
// intents. No capture, no output; analysis capped at the first 4 seconds.
#pragma once
#include "lumen/audio17/control17.hpp"
#include "lumen/audio17/info17.hpp"
#include "lumen/audio17/interp17.hpp"
#include "lumen/audio17/spectral17.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio17 {

struct DirectorIntent17 {
    std::string kind;  // hold-safe, dominant-tone, pitched-content, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session17Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;
    double rms = 0.0;
    double peak = 0.0;
    std::vector<double> frameDb;         // 1024-sample frames
    std::vector<double> envelopeDb;      // spline resample, 32 points
    std::vector<double> smoothedDb;      // Savitzky-Golay frame level
    WelchResult17 spectrum;
    CepstrumResult17 cepstrum;
    MiResult17 levelChangeMi;            // MI(frameDb, delta frameDb)
    StepMetrics17 rideMetrics;           // simulated PID level ride
    std::vector<double> rideGainDb;      // simulated gain trajectory (preview)
    double targetDb = -14.0;
    std::vector<DirectorIntent17> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session17 {
public:
    explicit Session17(int sampleRate) : sampleRate_(sampleRate) {}
    Session17Report analyze(std::span<const float> mono) const;
    std::string explain(const Session17Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio17

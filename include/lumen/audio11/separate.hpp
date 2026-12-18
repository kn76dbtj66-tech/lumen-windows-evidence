// LUMEN audio11 — source separation / spectral restoration previews:
// HPSS, REPET repeating-background, spectral-gating + Wiener denoise,
// late-reverb spectral subtraction. Preview buffers only.
#pragma once
#include <span>
#include <string>
#include <vector>
namespace lumen::audio11 {
struct StftSpec { int fftSize = 2048; int hop = 0; }; // hop 0 = fftSize/4
StftSpec sanitize(StftSpec s);

struct HpssResult {
    bool valid = false;
    std::vector<float> harmonic, percussive;
    double harmonicEnergyRatio01 = 0.0; // harmonic / (harmonic+percussive)
};
// Median-filter HPSS (Fitzgerald): horizontal median = harmonic, vertical = percussive.
HpssResult hpss(std::span<const float> x, int sampleRate, StftSpec spec = {},
                int kernelFrames = 17, int kernelBins = 17);

struct RepetResult {
    bool valid = false;
    std::vector<float> background, foreground;
    double backgroundEnergyRatio01 = 0.0;
};
// REPET: median spectrogram over repetitions of periodSec -> background.
RepetResult repet(std::span<const float> x, int sampleRate, double periodSec, StftSpec spec = {});

// Mean magnitude spectrum of a (noise-only) segment, fftSize/2+1 bins.
std::vector<double> estimateNoiseProfile(std::span<const float> noise, StftSpec spec = {});

struct DenoiseResult {
    bool valid = false;
    std::vector<float> cleaned;
    double gainFloorDb = -20.0;
    double meanGain01 = 1.0; // mean spectral gain applied
};
// Spectral gating: gain = max(1 - overSub*noiseMag/mag, floor).
DenoiseResult spectralGate(std::span<const float> x, int sampleRate,
                           std::span<const double> noiseProfile, StftSpec spec = {},
                           double overSubtraction = 1.0, double floorDb = -20.0);
// Wiener-style: gain = max(1 - noisePower/magPower, floor).
DenoiseResult wienerDenoise(std::span<const float> x, int sampleRate,
                            std::span<const double> noiseProfile, StftSpec spec = {},
                            double floorDb = -20.0);
// Late-reverb suppression: decaying estimate of past spectral energy subtracted.
DenoiseResult dereverbSpectral(std::span<const float> x, int sampleRate, double rt60Sec,
                               double strength01 = 0.7, StftSpec spec = {}, double floorDb = -18.0);
std::string explainSeparation(const HpssResult& r);
} // namespace lumen::audio11

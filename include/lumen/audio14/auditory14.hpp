// LUMEN audio14 — auditory scales, gammatone filterbank, mel/MFCC.
// Dependency-free C++20; own radix-2 FFT. Analysis only: band energies
// and cepstra are features/suggestions, never direct output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio14 {

// ---- Auditory frequency scales (all Hz in/out, clamped >= 0) -----------
double hzToMel(double hz);        // 2595*log10(1+f/700)
double melToHz(double mel);
double hzToBark(double hz);       // Traunmueller
double barkToHz(double bark);     // numeric inverse (bisection)
double erbBandwidthHz(double hz); // Glasberg-Moore: 24.7*(4.37f/1000+1)
double hzToErbRate(double hz);    // 21.4*log10(1+0.00437f)
double erbRateToHz(double rate);

// ---- Gammatone filterbank ----------------------------------------------

struct GammatoneSpec {
    int channels = 32;          // clamped [1,128]
    double fMinHz = 100.0;
    double fMaxHz = 8000.0;     // clamped to sr/2
    int envelopeDecimation = 64;  // envelope samples kept 1-in-N
};

struct GammatoneResult {
    bool valid = false;
    std::vector<double> centerHz;                 // ERB-rate spaced
    std::vector<double> bandRms;                  // envelope RMS per band
    std::vector<double> bandPeak;                 // envelope peak per band
    std::vector<std::vector<float>> envelopes;    // decimated |analytic|
    int dominantChannel = -1;
    double dominantHz = 0.0;
};

// 4th-order gammatone channels g(t)=t^3*exp(-2*pi*b*t), b=1.019*ERB(cf),
// realised as analytic FIRs convolved via FFT and gain-normalised so a
// sine at the centre frequency yields envelope ~= its amplitude.
// Offline/preview analysis; long low-frequency kernels are truncated.
GammatoneResult gammatoneFilterbank(std::span<const float> x, int sampleRate,
                                    const GammatoneSpec& spec = {});

// ---- Mel spectrogram / MFCC --------------------------------------------

struct MfccSpec {
    int frameSize = 1024;    // power of two in [128,8192]
    int hop = 512;
    int melFilters = 26;     // clamped [4,64]
    int coeffs = 13;         // clamped [1, melFilters]
    double fMinHz = 20.0;
    double fMaxHz = 0.0;     // 0 => sr/2
    double preEmphasis = 0.97;
    double lifter = 22.0;    // 0 disables cepstral liftering
};

// Triangular mel filterbank weights [filter][bin] for bins 0..fftSize/2,
// area-normalised (Slaney-style 2/(f[i+2]-f[i])).
std::vector<std::vector<double>> melFilterbank(int sampleRate, int fftSize,
                                               const MfccSpec& spec = {});

struct MfccResult {
    bool valid = false;
    std::vector<std::vector<double>> frames;      // MFCC per frame
    std::vector<std::vector<double>> delta;       // regression deltas
    std::vector<std::vector<double>> deltaDelta;
    std::vector<double> mean;                     // per-coefficient mean
    std::vector<std::vector<double>> logMel;      // log mel energies
};

// MFCCs with log-mel energies, DCT-II, optional lifter, and delta /
// delta-delta regression (window 2, edge-replicated).
MfccResult computeMfcc(std::span<const float> x, int sampleRate,
                       const MfccSpec& spec = {});

// Cepstral mean/variance normalisation in place (per coefficient over
// frames). Constant coefficients become 0, never NaN.
void applyCmvn(std::vector<std::vector<double>>& frames);

// Mean per-frame Euclidean distance over the shared frame count.
// `skipC0` ignores the energy coefficient. Returns -1 if incomparable.
double mfccDistance(const std::vector<std::vector<double>>& a,
                    const std::vector<std::vector<double>>& b,
                    bool skipC0 = true);

std::string gammatoneToJson(const GammatoneResult& r);
std::string mfccToJson(const MfccResult& r);
std::string explainAuditory(const GammatoneResult& g, const MfccResult& m);

}  // namespace lumen::audio14

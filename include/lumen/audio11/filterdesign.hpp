// LUMEN audio11 — FIR filter design / convolution / deconvolution previews.
#pragma once
#include <span>
#include <string>
#include <utility>
#include <vector>
namespace lumen::audio11 {
enum class FirWindow { Hamming, Blackman, Kaiser };
struct FirSpec {
    int taps = 255;              // clamped odd 15..8191
    FirWindow window = FirWindow::Kaiser;
    double kaiserBeta = 8.6;     // ~90 dB stopband
};
FirSpec sanitize(FirSpec s);
std::vector<double> firLowpass(double cutoffHz, int sampleRate, FirSpec spec = {});
std::vector<double> firHighpass(double cutoffHz, int sampleRate, FirSpec spec = {});
std::vector<double> firBandpass(double loHz, double hiHz, int sampleRate, FirSpec spec = {});
double firResponseDb(std::span<const double> fir, double freqHz, int sampleRate);
double firGroupDelaySamples(std::span<const double> fir); // (taps-1)/2 for symmetric
bool firIsSymmetric(std::span<const double> fir, double tol = 1e-9);
// FFT overlap-add convolution (full length out = x+fir-1).
std::vector<float> firConvolve(std::span<const float> x, std::span<const double> fir);
// Regularised frequency-domain deconvolution (inverse filtering preview).
std::vector<float> deconvolve(std::span<const float> y, std::span<const double> fir,
                              double regularization = 1e-4);
// Frequency-sampled EQ FIR from (freqHz, gainDb) points, log-freq interpolation.
std::vector<double> designEqFir(std::span<const std::pair<double,double>> points,
                                int sampleRate, FirSpec spec = {});
// Minimum-phase version via real-cepstrum method; same magnitude, energy earlier.
std::vector<double> minimumPhase(std::span<const double> fir);
double firEnergyFractionBefore(std::span<const double> fir, std::size_t sample);
std::string explainFir(std::span<const double> fir, int sampleRate);
} // namespace lumen::audio11

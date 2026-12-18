#pragma once
// LUMEN media10 — frequency-domain depth: radix-2 FFT / naive DFT,
// windows, spectral descriptors, 2D FFT of virtual frames with
// low/high/band-pass rendering, radial power profile, 8x8 DCT with
// JPEG-style quantization planning and Haar wavelet decomposition.
// Caller-supplied virtual data only; no capture or output device.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace lumen::media10 {

struct Complex {
    double re = 0, im = 0;
    Complex operator+(const Complex& o) const { return {re + o.re, im + o.im}; }
    Complex operator-(const Complex& o) const { return {re - o.re, im - o.im}; }
    Complex operator*(const Complex& o) const {
        return {re * o.re - im * o.im, re * o.im + im * o.re};
    }
    Complex conj() const { return {re, -im}; }
    double magnitude() const;
    double phase() const; // atan2, -pi..pi
    bool operator==(const Complex&) const = default;
};

bool isPowerOfTwo(std::size_t n);
// Radix-2 iterative FFT. Forward is unscaled; inverse scales by 1/n, so
// fft(fft(x),true) == x. nullopt unless size is a power of two >= 1 and
// every sample is finite.
std::optional<std::vector<Complex>> fft(std::vector<Complex> x, bool inverse = false);
// Naive O(n^2) DFT for any size (reference / small signals). Same scaling.
std::optional<std::vector<Complex>> dft(const std::vector<Complex>& x, bool inverse = false);

std::vector<double> magnitudes(const std::vector<Complex>& bins);
std::vector<double> phases(const std::vector<Complex>& bins);
// Index of the largest magnitude bin; optionally skipping the DC bin.
std::optional<std::size_t> dominantBin(const std::vector<double>& mags, bool ignoreDc = true);
// Descriptors over the non-negative half spectrum (bins 0..n/2). Sample
// rate <= 0 or an all-zero spectrum yields 0.
double spectralCentroidHz(const std::vector<double>& mags, double sampleRate);
double spectralRolloffHz(const std::vector<double>& mags, double sampleRate,
                         double fraction = 0.85);
double spectralFlatness(const std::vector<double>& mags); // 0 tonal .. 1 noise-like

enum class WindowKind { Rectangular, Hann, Hamming, Blackman, Bartlett };
std::vector<double> windowCoefficients(WindowKind kind, std::size_t n);
std::vector<double> applyWindow(const std::vector<double>& samples, WindowKind kind);
// Coherent gain (mean coefficient): divide a windowed DFT by this to
// recover true amplitude.
double windowCoherentGain(WindowKind kind, std::size_t n = 1024);

// ---- 2D spectrum of a virtual frame ------------------------------------------
struct Spectrum2D {
    int w = 0, h = 0;
    std::vector<Complex> bins; // row-major, DC at (0,0), unshifted
    bool valid() const {
        return w > 0 && h > 0 && bins.size() == std::size_t(w) * std::size_t(h);
    }
};
// Luma FFT; both dimensions must be powers of two, else invalid spectrum.
Spectrum2D fft2Frame(const ledvideo::Frame& frame);
// Inverse FFT back to a grayscale frame (values clamped 0..255).
ledvideo::Frame spectrumToFrame(const Spectrum2D& spec);

enum class FilterMode { LowPass, HighPass, BandPass };
// Ideal (brick-wall) filter in normalized radius 0..1 (1 = Nyquist corner
// diagonal). BandPass keeps [cutoff, cutoff2]. Invalid input -> invalid out.
Spectrum2D filterSpectrum(const Spectrum2D& spec, FilterMode mode,
                          double cutoff, double cutoff2 = 1.0);
ledvideo::Frame renderFrequencyFilter(const ledvideo::Frame& frame, FilterMode mode,
                                       double cutoff, double cutoff2 = 1.0);
// Mean power per radial bin (centre/DC .. corner), log-friendly raw power.
std::vector<double> radialPowerProfile(const Spectrum2D& spec, int bins = 8);
// Fraction of total (non-DC) power above normalized radius `cutoff`:
// a sharpness/detail-energy indicator, 0..1.
double highFrequencyEnergyRatio(const Spectrum2D& spec, double cutoff = 0.25);

// ---- DCT / quantization planning ----------------------------------------------
using Block8 = std::array<double, 64>; // row-major 8x8
Block8 dct8x8(const Block8& block);
Block8 idct8x8(const Block8& coeffs);
// JPEG-style luminance quantization table scaled by quality 1..100
// (clamped). Planning only — no encoder is run.
std::array<int, 64> quantizationTable(int quality);
std::array<int, 64> quantizeBlock(const Block8& coeffs, int quality);
Block8 dequantizeBlock(const std::array<int, 64>& quantized, int quality);
// Estimated non-zero coefficient count after quantization (rate proxy).
int nonZeroCoefficients(const Block8& coeffs, int quality);

// ---- Haar wavelet ---------------------------------------------------------------
struct HaarCoeffs {
    std::vector<double> approx;                 // coarsest approximation
    std::vector<std::vector<double>> details;   // finest first
    std::size_t originalSize = 0;
    bool valid() const { return originalSize > 0 && !approx.empty(); }
};
// Multi-level Haar decomposition; size must be a power of two.
// levels<=0 means decompose fully (approx size 1).
std::optional<HaarCoeffs> haarDecompose(const std::vector<double>& signal, int levels = 0);
std::optional<std::vector<double>> haarReconstruct(const HaarCoeffs& coeffs);
// Hard-threshold detail coefficients (denoise planning): returns a copy
// with |detail| < threshold zeroed; approximation untouched.
HaarCoeffs haarThreshold(const HaarCoeffs& coeffs, double threshold);

} // namespace lumen::media10

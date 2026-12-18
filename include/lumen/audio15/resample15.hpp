// LUMEN audio15 — sample-rate conversion, fractional delay, dithered and
// noise-shaped quantization previews. Pure DSP on caller buffers: no device,
// network or hardware output of any kind.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio15 {

// Windowed-sinc fractional delay. delaySamples may be fractional and/or
// negative (advance); output length equals input length, edges see zero
// padding. taps is the total kernel width (clamped to [8, 256], even).
std::vector<float> fractionalDelay(std::span<const float> x,
                                   double delaySamples, int taps = 64);

// Lagrange (Farrow-structure) fractional delay, order 1..7 (default cubic).
// Cheaper and lower-latency than sinc, with more HF droop; same length /
// zero-padding convention as fractionalDelay.
std::vector<float> farrowDelay(std::span<const float> x, double delaySamples,
                               int order = 3);

struct ResampleResult {
    bool valid = false;
    int inRate = 0;
    int outRate = 0;
    std::vector<float> samples;
    double rms = 0.0;
    double peak = 0.0;
    // Kernel cutoff actually used, as a fraction of the lower Nyquist.
    double cutoffFraction = 0.0;
    std::string diagnosticsJson;
};

// Rational sample-rate conversion by direct windowed-sinc interpolation
// with anti-alias cutoff min(1, out/in) * 0.92 of input Nyquist and
// per-output kernel renormalisation (exact DC gain). Output length is
// round(n * outRate / inRate).
ResampleResult resampleSinc(std::span<const float> x, int inRate, int outRate,
                            int halfTaps = 24);

enum class DitherMode { None, Tpdf, NoiseShape1, NoiseShape2 };

struct QuantizeResult {
    bool valid = false;
    int bits = 0;
    DitherMode mode = DitherMode::None;
    // Signed codes in [-2^(bits-1), 2^(bits-1)-1]; reconstruction is
    // code / 2^(bits-1) (mid-tread, so silence stays exactly zero).
    std::vector<std::int32_t> codes;
    std::vector<float> samples;  // dequantized preview
    double step = 0.0;
    double snrDb = 0.0;          // signal vs (input - preview), full band
    double maxAbsError = 0.0;
    double rmsError = 0.0;
    std::size_t clipped = 0;     // inputs at/above full scale
    std::string diagnosticsJson;
};

// Quantize to `bits` (2..24). Tpdf adds triangular dither of +-1 LSB
// (decorrelates error, costs ~4.8 dB). NoiseShape1/2 combine TPDF dither
// with error feedback, NTF (1-z^-1) / (1-z^-1)^2, pushing quantization
// noise to HF (silence then idles within a few LSB, not exactly zero);
// full-band SNR then looks worse while in-band SNR improves — measure
// with a lowpass if comparing. Deterministic for a given seed.
QuantizeResult quantize(std::span<const float> x, int bits, DitherMode mode,
                        std::uint32_t seed = 0xA15u);

// Textbook full-scale-sine SNR of an ideal undithered quantizer.
double theoreticalSnrDb(int bits);

std::string explainResample(const ResampleResult& r);
std::string explainQuantize(const QuantizeResult& r);

}  // namespace lumen::audio15

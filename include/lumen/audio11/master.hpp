// LUMEN audio11 — mastering preview: RBJ biquad EQ, Linkwitz-Riley
// crossover, M/S width, true-peak lookahead limiter, RMS normalise,
// TPDF dither/quantisation. Preview buffers only.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace lumen::audio11 {
enum class BiquadKind { Peaking, LowShelf, HighShelf, LowPass, HighPass, Notch, BandPass };
struct BiquadSpec {
    BiquadKind kind = BiquadKind::Peaking;
    double freqHz = 1000.0, gainDb = 0.0, q = 0.7071;
};
BiquadSpec sanitize(BiquadSpec s, int sampleRate);
struct BiquadCoeffs { double b0=1,b1=0,b2=0,a1=0,a2=0; bool valid=false; };
BiquadCoeffs designBiquad(const BiquadSpec& s, int sampleRate);
double biquadResponseDb(const BiquadCoeffs& c, double freqHz, int sampleRate);
std::vector<float> applyBiquad(std::span<const float> x, const BiquadCoeffs& c);
std::vector<float> renderEq(std::span<const float> x, int sampleRate,
                            std::span<const BiquadSpec> bands);

struct CrossoverResult { bool valid=false; std::vector<float> low, high; double freqHz=0; };
// LR4 (two cascaded Butterworth biquads per side); low+high magnitude-flat.
CrossoverResult crossoverLR4(std::span<const float> x, int sampleRate, double freqHz);

struct StereoResult { bool valid=false; std::vector<float> left, right; };
// Mid/side width: 0 = mono, 1 = unchanged, 2 = exaggerated side.
StereoResult stereoWidth(std::span<const float> l, std::span<const float> r, double width01to2);
double stereoCorrelation(std::span<const float> l, std::span<const float> r); // -1..1, 0 if silent

// Inter-sample (true) peak estimate via 4x Catmull-Rom interpolation, linear.
double truePeak(std::span<const float> x);
double truePeakDb(std::span<const float> x);
struct LimiterResult {
    bool valid=false; std::vector<float> out;
    double maxGainReductionDb=0, outTruePeakDb=-120;
};
// Lookahead limiter: ceiling in dBTP (clamped -12..0), 5 ms lookahead default.
LimiterResult limitTruePeak(std::span<const float> x, int sampleRate, double ceilingDbTp = -1.0,
                            double lookaheadMs = 5.0, double releaseMs = 100.0);

std::vector<float> normalizeRms(std::span<const float> x, double targetRmsDbFs);
double rmsDbFs(std::span<const float> x);
double peakDbFs(std::span<const float> x);
// TPDF-dithered quantisation to bits (2..24); deterministic seed.
std::vector<float> ditherQuantize(std::span<const float> x, int bits, std::uint32_t seed = 12345);
double quantizationSnrDb(std::span<const float> orig, std::span<const float> quant);

struct MasterSpec {
    std::vector<BiquadSpec> eq;
    double width = 1.0;
    double ceilingDbTp = -1.0;
    double targetRmsDbFs = -14.0; // <= -60 disables normalise
    int ditherBits = 0;           // 0 = no quantisation
};
struct MasterResult {
    bool valid=false; std::vector<float> left, right;
    double inPeakDb=-120, outPeakDb=-120, outTruePeakDb=-120, outRmsDb=-120;
    double maxGainReductionDb=0, correlation=0;
    std::vector<std::string> stages;
};
MasterResult renderMaster(std::span<const float> l, std::span<const float> r,
                          int sampleRate, const MasterSpec& spec);
std::string masterToJson(const MasterResult& r);
std::string explainMaster(const MasterResult& r);
} // namespace lumen::audio11

// LUMEN audio9 — measurement: test signals, dual-channel transfer function
// (H1 + coherence, PA system tuning), frequency weightings, Leq/dose and
// distortion. Everything is computed on buffers / preview copies; generating
// a test signal returns samples, it never plays them (demo mode).
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio9 {

// ---- test signals ----------------------------------------------------------
enum class TestSignalKind { LogSweep, PinkNoise, WhiteNoise, Mls, Impulse, Tone };
struct TestSignalSpec {
    TestSignalKind kind = TestSignalKind::LogSweep;
    double durationSec = 5.0;
    double amplitude = 0.5;      // peak, clamped to (0,1]
    double startHz = 20.0;       // sweep / tone frequency
    double endHz = 20000.0;      // sweep end
    std::uint32_t seed = 12345;  // noise / MLS determinism
    int mlsOrder = 15;           // MLS length 2^order-1, repeated to duration
};
std::vector<float> generateTestSignal(const TestSignalSpec& spec, int sampleRate);
// Instantaneous frequency of the log sweep at time t (for deconvolution /
// plotting); returns 0 outside [0,duration].
double logSweepHzAt(const TestSignalSpec& spec, double tSec);

// ---- dual-channel transfer function -----------------------------------------
struct TfBin {
    double hz = 0.0;
    double magDb = 0.0;        // 20log10|H1|
    double phaseDeg = 0.0;     // wrapped to (-180,180]
    double coherence01 = 0.0;  // |Sxy|^2/(Sxx*Syy)
};
struct EqSuggestion9 {
    double hz = 0.0;           // octave-band centre
    double gainDb = 0.0;       // bounded correction, cuts favoured
    double coherence01 = 0.0;
    std::string reason;
};
struct TransferReport {
    bool valid = false;
    std::vector<TfBin> bins;
    double delayMs = 0.0;          // meas lagging ref (cross-correlation)
    int polarity = 0;              // +1 normal, -1 inverted, 0 unknown
    double bandGainDb = 0.0;       // coherence-weighted mean 100 Hz-8 kHz
    double meanCoherence01 = 0.0;  // same band
    double rippleDb = 0.0;         // std-dev of magDb in band (flatness)
    std::vector<EqSuggestion9> eq; // preview only, bounded, coherence-gated
    std::string verdict;           // "aligned" | "check-delay" | "inverted" |
                                   // "low-coherence" | "invalid"
};
struct TransferOptions {
    int fftSize = 4096;
    double eqMaxBoostDb = 3.0;
    double eqMaxCutDb = 9.0;
    double eqMinCoherence = 0.7;
};
// Welch-averaged H1 = Sxy/Sxx of meas (y) w.r.t. ref (x). Delay/polarity
// from the broadband cross-correlation peak (parabolic refinement).
TransferReport transferFunction(std::span<const float> ref,
                                std::span<const float> meas, int sampleRate,
                                TransferOptions opt = {});
std::string transferJson(const TransferReport& r);
std::string explainTransfer(const TransferReport& r);

// ---- frequency weighting, Leq, dose -----------------------------------------
enum class Weighting { Z, A, C };
double weightingGainDb(Weighting w, double hz);  // IEC 61672 rational approx
// Spectrally weighted RMS level in dBFS (0 dB = full-scale sine RMS at the
// weighting's 0 dB point, i.e. 1 kHz for A/C).
double weightedLevelDbFs(std::span<const float> mono, int sampleRate, Weighting w);
// Energy-average level of a dB time series sampled every dtSec.
double leqDb(std::span<const double> levelsDb);
// Occupational dose: % of the criterion exposure (default 85 dBA / 8 h,
// 3 dB exchange). allowedMinutes is the time to reach 100% at levelDbA.
double splDosePercent(double levelDbA, double durationMinutes,
                      double criterionDbA = 85.0, double exchangeDb = 3.0);
double splAllowedMinutes(double levelDbA, double criterionDbA = 85.0,
                         double exchangeDb = 3.0);

// ---- distortion --------------------------------------------------------------
struct DistortionReport {
    bool valid = false;
    double fundamentalHz = 0.0;
    double fundamentalDbFs = 0.0;
    std::vector<double> harmonicDbRel;  // H2..Hn rel. fundamental, dB
    double thdPercent = 0.0;
    double thdDb = 0.0;
    std::string verdict;  // "clean" | "audible" | "heavy" | "invalid"
};
// Goertzel at the (given or strongest-peak) fundamental and its harmonics.
DistortionReport measureThd(std::span<const float> mono, int sampleRate,
                            double fundamentalHz = 0.0, int harmonics = 8);

} // namespace lumen::audio9

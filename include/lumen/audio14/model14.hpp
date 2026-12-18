// LUMEN audio14 — sinusoidal modelling + LPC source/filter model.
// Dependency-free C++20; own radix-2 FFT. Analysis/preview only: partial
// tracks, formants and resynthesis buffers are suggestions for a human
// operator / the Director's validated path, never direct output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio14 {

// One interpolated spectral peak. `magnitude` is the approximate sine
// amplitude (Hann coherent-gain corrected); `phaseRad` is the FFT phase
// referenced to the start of the analysis frame it came from.
struct SpectralPeak {
    double freqHz = 0.0;
    double magnitude = 0.0;
    double phaseRad = 0.0;
    double bin = 0.0;  // parabolic-refined bin position
};

// Peaks of the first `fftSize` samples (zero-padded if shorter), Hann
// windowed. Local maxima above `thresholdDb` relative to the strongest
// bin, at least `minSeparationBins` apart, strongest first, capped at
// `maxPeaks`. fftSize is rounded up to a power of two in [64, 32768].
std::vector<SpectralPeak> pickPeaks(std::span<const float> x, int sampleRate,
                                    int fftSize = 2048, int maxPeaks = 32,
                                    double thresholdDb = -60.0,
                                    int minSeparationBins = 3);

struct FramePeaks {
    std::size_t startSample = 0;
    std::vector<SpectralPeak> peaks;
};

// Peak-pick every frame (frameSize window, `hop` advance). The last
// partial frame is zero-padded. Empty for invalid rate / empty input.
std::vector<FramePeaks> analyzeFrames(std::span<const float> x, int sampleRate,
                                      int frameSize = 2048, int hop = 512,
                                      int maxPeaksPerFrame = 24,
                                      double thresholdDb = -60.0);

// A partial linked across consecutive frames (McAulay-Quatieri style
// greedy nearest-frequency assignment within `maxJumpCents`).
struct PartialTrack {
    int id = -1;
    std::vector<int> frameIndex;
    std::vector<std::size_t> startSample;
    std::vector<double> freqHz;
    std::vector<double> magnitude;
    std::vector<double> phaseRad;
    double meanFreqHz = 0.0;
    double freqStdCents = 0.0;  // stability: std of cents rel. to the mean
    double meanMagnitude = 0.0;
    int startFrame() const { return frameIndex.empty() ? -1 : frameIndex.front(); }
    int endFrame() const { return frameIndex.empty() ? -1 : frameIndex.back(); }
    std::size_t length() const { return frameIndex.size(); }
};

// Link frame peaks into tracks; tracks shorter than `minFrames` are
// dropped. Result sorted by mean magnitude, strongest first.
std::vector<PartialTrack> trackPartials(const std::vector<FramePeaks>& frames,
                                        double maxJumpCents = 100.0,
                                        int minFrames = 2);

// Overlap-add resynthesis of the tracked sinusoids: each observation
// renders a Hann-windowed sine at its measured freq/amp/phase over
// `frameSize` samples, normalised by the window sum. Preview buffer
// only; interior of a stationary tone reconstructs closely, edges fade.
std::vector<float> resynthesizePartials(const std::vector<PartialTrack>& tracks,
                                        int sampleRate, std::size_t numSamples,
                                        int frameSize = 2048);

// ---- LPC source/filter model -------------------------------------------

struct LpcModel {
    bool valid = false;
    bool stable = false;                 // all |reflection| < 1
    std::vector<double> coeff;           // predictor a1..ap: xhat = sum ai*x[n-i]
    std::vector<double> reflection;      // PARCOR coefficients k1..kp
    double gain = 0.0;                   // residual RMS (excitation level)
    double predictionGainDb = 0.0;       // 10*log10(var / residual var)
    double preEmphasis = 0.0;            // applied before analysis
    int order() const { return static_cast<int>(coeff.size()); }
};

// Autocorrelation-method LPC via Levinson-Durbin. Order clamped [1,64].
// Silence yields a valid all-zero (stable) model with zero gain.
LpcModel lpcAnalyze(std::span<const float> x, int order = 16,
                    double preEmphasis = 0.0);

// Inverse filter: excitation/residual of `x` under the model (zero
// initial history; pre-emphasis from the model is applied first).
std::vector<float> lpcResidual(std::span<const float> x, const LpcModel& m);

// All-pole synthesis from an excitation buffer (zero initial history,
// de-emphasis applied). lpcSynthesize(lpcResidual(x)) == x up to float
// rounding, because both filters share the zero-history convention.
std::vector<float> lpcSynthesize(std::span<const float> excitation,
                                 const LpcModel& m);

// Magnitude response of the synthesis filter 1/|A(e^jw)| in dB,
// `points` values linearly spaced 0..sr/2 (points clamped [16,8192]).
std::vector<double> lpcSpectrumDb(const LpcModel& m, int sampleRate,
                                  int points = 1024);

struct Formant {
    double freqHz = 0.0;
    double bandwidthHz = 0.0;  // approx -3 dB width of the LPC peak
    double magnitudeDb = 0.0;  // peak height rel. to spectrum median
};

// Strongest LPC-spectrum peaks in [fMinHz, fMaxHz], returned in
// ascending frequency order. Heuristic: not a phonetic measurement.
std::vector<Formant> lpcFormants(const LpcModel& m, int sampleRate,
                                 int maxFormants = 4, double fMinHz = 150.0,
                                 double fMaxHz = 5000.0);

std::string peaksToJson(const std::vector<SpectralPeak>& peaks);
std::string tracksToJson(const std::vector<PartialTrack>& tracks);
std::string lpcToJson(const LpcModel& m, const std::vector<Formant>& formants);
std::string explainModel(const std::vector<PartialTrack>& tracks,
                         const LpcModel& m,
                         const std::vector<Formant>& formants);

}  // namespace lumen::audio14

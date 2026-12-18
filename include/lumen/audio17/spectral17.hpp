// LUMEN audio17 — advanced spectral estimation: Welch PSD, Yule-Walker AR
// spectrum (Levinson-Durbin), magnitude-squared coherence + H1 transfer
// estimate, real cepstrum. Synthetic/preview analysis only: nothing here
// captures audio or drives any output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio17 {

struct WelchResult17 {
    bool valid = false;
    std::vector<double> freqsHz;
    std::vector<double> psd;  // one-sided, units^2/Hz
    double peakFreqHz = 0.0;
    double peakPsd = 0.0;
    double totalPower = 0.0;          // integral of psd df
    double spectralCentroidHz = 0.0;
    double spectralFlatness = 0.0;    // geometric/arithmetic mean, 0..1
    int segments = 0;
};

// Welch averaged periodogram, Hann window, segment rounded down to a power
// of two (>=16). overlap01 in [0,0.95).
WelchResult17 welchPsd17(std::span<const double> x, int sampleRate,
                         int segment = 256, double overlap01 = 0.5);
std::string welchJson17(const WelchResult17& r);
std::string welchExplain17(const WelchResult17& r);

struct ArResult17 {
    bool valid = false;
    std::vector<double> coeffs;      // a1..ap: x_t = sum a_i x_{t-i} + e_t
    std::vector<double> reflection;  // Levinson-Durbin reflection coeffs
    double innovationVar = 0.0;
    double aic = 0.0;
    double bic = 0.0;
    std::vector<double> freqsHz;
    std::vector<double> psd;  // AR spectrum on freqsHz grid
    double peakFreqHz = 0.0;
    bool stable = false;  // all |reflection| < 1
};

// Yule-Walker AR(p) via Levinson-Durbin on biased autocorrelation.
ArResult17 arYuleWalker17(std::span<const double> x, int order, int sampleRate,
                          int nFreq = 256);
std::string arJson17(const ArResult17& r);
std::string arExplain17(const ArResult17& r);

struct CoherenceResult17 {
    bool valid = false;
    std::vector<double> freqsHz;
    std::vector<double> coherence;    // magnitude-squared, 0..1
    std::vector<double> h1Magnitude;  // |Sxy/Sxx|
    std::vector<double> h1PhaseRad;   // arg(Sxy/Sxx)
    double meanCoherence = 0.0;
    double peakCoherence = 0.0;
    double peakCoherenceFreqHz = 0.0;
    int segments = 0;
};

// Welch cross-spectrum coherence and H1 estimator (y = H * x + noise).
CoherenceResult17 coherenceH1_17(std::span<const double> x,
                                 std::span<const double> y, int sampleRate,
                                 int segment = 256, double overlap01 = 0.5);
std::string coherenceJson17(const CoherenceResult17& r);
std::string coherenceExplain17(const CoherenceResult17& r);

struct CepstrumResult17 {
    bool valid = false;
    std::vector<double> quefrencySec;
    std::vector<double> cepstrum;
    double peakQuefrencySec = 0.0;
    double peakValue = 0.0;
    double estimatedF0Hz = 0.0;  // 1/peakQuefrency within [minF0,maxF0]
};

// Real cepstrum c = IFFT(log|X|); peak search restricted to the f0 range.
CepstrumResult17 realCepstrum17(std::span<const double> x, int sampleRate,
                                double minF0Hz = 50.0, double maxF0Hz = 500.0);
std::string cepstrumJson17(const CepstrumResult17& r);
std::string cepstrumExplain17(const CepstrumResult17& r);

}  // namespace lumen::audio17

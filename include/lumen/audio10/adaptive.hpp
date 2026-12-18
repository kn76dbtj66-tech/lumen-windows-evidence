// LUMEN audio10 — adaptive filtering: NLMS / RLS, system identification,
// acoustic echo cancellation preview, adaptive noise cancelling, adaptive
// line enhancer. Simulation on buffers only; nothing is transmitted.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio10 {

// Direct FIR convolution (same length as input; zero initial state).
std::vector<float> convolveFir(std::span<const float> x,
                               std::span<const double> taps);

class NlmsFilter {
public:
    // taps clamped 1..4096, mu clamped 0.001..1.9, leakage 0..0.01.
    NlmsFilter(int taps, double mu = 0.5, double leakage = 0.0);
    // One sample: predict desired from reference history, adapt, return
    // the error (desired - prediction).
    double process(double reference, double desired, bool adapt = true);
    double predict(double reference) const;  // no state change/adaptation
    const std::vector<double>& weights() const { return w_; }
    void reset();
    int taps() const { return int(w_.size()); }
private:
    std::vector<double> w_, hist_;  // hist ring, newest at head_
    std::size_t head_ = 0;
    double mu_, leakage_, power_ = 0.0;
};

class RlsFilter {
public:
    // taps clamped 1..256 (O(N^2)/sample), forgetting 0.9..1.0.
    RlsFilter(int taps, double forgetting = 0.995, double delta = 0.01);
    double process(double reference, double desired, bool adapt = true);
    const std::vector<double>& weights() const { return w_; }
    void reset();
private:
    std::vector<double> w_, hist_, P_;  // P row-major N x N
    std::size_t head_ = 0;
    double lambda_, delta_;
};

// Normalised misalignment ||w-true|| / ||true|| (inf-safe).
double misalignment01(std::span<const double> w, std::span<const double> truth);

struct IdentifyReport {
    bool valid = false;
    std::vector<double> weights;
    std::vector<double> blockErrorDb;  // MSE dB per block (relative to desired)
    double finalErrorDb = 0.0;
    double misalignment = -1.0;        // >=0 only if truth supplied
    bool converged = false;            // final error < -20 dB
};
IdentifyReport identifySystem(std::span<const float> reference,
                              std::span<const float> desired, int taps,
                              double mu = 0.5,
                              std::span<const double> truth = {},
                              bool useRls = false);

struct EchoReport {
    bool valid = false;
    std::vector<float> cleaned;      // mic - estimated echo
    double erleDb = 0.0;             // echo return loss enhancement (overall)
    double frozenFraction01 = 0.0;   // double-talk freeze share
    std::vector<double> echoPath;    // estimated impulse response
};
// NLMS AEC with Geigel-style double-talk freeze: adaptation pauses when
// |mic| exceeds threshold * max|far| over the filter span, so near-end
// speech is not learned as echo.
EchoReport cancelEcho(std::span<const float> farEnd,
                      std::span<const float> mic, int taps,
                      double mu = 0.5, double doubleTalkThreshold = 2.0);

// Primary = signal + correlated noise; reference = noise estimate.
struct NoiseCancelReport {
    bool valid = false;
    std::vector<float> cleaned;
    double improvementDb = 0.0;  // primary RMS -> cleaned RMS (can be <0)
};
NoiseCancelReport cancelNoise(std::span<const float> primary,
                              std::span<const float> reference, int taps,
                              double mu = 0.5);

// Adaptive line enhancer: predict x[n] from x[n-delay...]; periodic part
// passes, broadband noise is rejected. Returns the prediction.
std::vector<float> adaptiveLineEnhancer(std::span<const float> x, int taps,
                                        int delaySamples, double mu = 0.3);

std::string identifyJson(const IdentifyReport& r);
std::string explainIdentify(const IdentifyReport& r);
std::string echoJson(const EchoReport& r);
std::string explainEcho(const EchoReport& r);

} // namespace lumen::audio10

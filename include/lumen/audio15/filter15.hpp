// LUMEN audio15 — Butterworth SOS design (bilinear, prewarped), frequency
// response / group-delay analysis, streaming SOS processing and a TPT
// state-variable filter with swept cutoff. Preview DSP only, no output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio15 {

struct Biquad15 {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;  // numerator
    double a1 = 0.0, a2 = 0.0;            // denominator, a0 = 1
};

struct SosFilter15 {
    bool valid = false;
    std::vector<Biquad15> sections;
    int order = 0;
    double cutoffHz = 0.0;
    double sampleRate = 0.0;
    bool highpass = false;
    double maxPoleRadius = 0.0;  // < 1 iff stable
    std::string diagnosticsJson;
};

// Butterworth lowpass/highpass, order 1..12, via analog prototype poles
// and the bilinear transform with frequency prewarping, so the -3.01 dB
// point lands exactly on cutoffHz. Passband gain normalised to 1.
SosFilter15 butterworth(int order, double cutoffHz, double sampleRate,
                        bool highpass = false);

struct FreqResponse15 {
    double magnitudeDb = 0.0;
    double phaseRad = 0.0;
    double groupDelaySamples = 0.0;
};

// Exact response of the SOS cascade at one frequency; group delay by
// analytic derivative of log H(e^jw) (no finite-difference noise).
FreqResponse15 freqResponse(const SosFilter15& f, double freqHz);

// Streaming transposed-direct-form-II processor; state survives across
// blocks, so block-wise and whole-buffer renders are bit-identical.
class SosProcessor15 {
public:
    explicit SosProcessor15(const SosFilter15& f);
    void reset();
    double processSample(double x);
    std::vector<float> process(std::span<const float> x);

private:
    std::vector<Biquad15> sections_;
    std::vector<double> s1_, s2_;
};

// Trapezoidal-integrator (TPT/Zavalishin) state-variable filter: stable
// for any cutoff/Q, cutoff can sweep per-sample without zipper blow-up.
class StateVariable15 {
public:
    StateVariable15(double sampleRate, double cutoffHz, double q);
    void setCutoff(double cutoffHz);
    void setQ(double q);
    void reset();
    struct Outputs { double low = 0, band = 0, high = 0, notch = 0; };
    Outputs processSample(double x);

private:
    double sr_, cutoff_, q_, g_ = 0, k_ = 0, ic1_ = 0, ic2_ = 0;
    void updateCoeffs();
};

// Render `x` through the SVF lowpass output while the cutoff sweeps
// exponentially from startHz to endHz (classic filter-sweep preview).
std::vector<float> svfSweepLowpass(std::span<const float> x, double sampleRate,
                                   double startHz, double endHz, double q);

// One-pole smoothing coefficient for a -3 dB cutoff (envelope followers,
// parameter smoothing): y += alpha * (x - y).
double onePoleAlpha(double cutoffHz, double sampleRate);

std::string explainSos(const SosFilter15& f);

}  // namespace lumen::audio15

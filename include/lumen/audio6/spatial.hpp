// LUMEN audio6 — stereo/spatial + heuristic stem depth.
// RBJ biquads, mid/side, GCC-PHAT delay, pan laws, centre/side/bass stems.
// Analysis/preview only; stems are estimates, not source separation ML.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio6 {

// ---- RBJ biquad -------------------------------------------------------------
enum class BiquadType { LowPass, HighPass, BandPass, Peaking, LowShelf, HighShelf, Notch };
const char* toString(BiquadType t);

class Biquad {
public:
    Biquad() = default;
    // Invalid parameters (freq outside (0,Nyquist), Q<=0) leave identity.
    Biquad(BiquadType type, double sampleRate, double freqHz, double q = 0.7071,
           double gainDb = 0.0);
    bool valid() const { return valid_; }
    void reset() { x1_ = x2_ = y1_ = y2_ = 0.0; }
    double process(double x);
    std::vector<float> process(std::span<const float> in); // stateful, streaming-safe
    double magnitudeAt(double freqHz, double sampleRate) const; // linear |H(f)|
    double magnitudeDbAt(double freqHz, double sampleRate) const;
private:
    double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
    double x1_ = 0, x2_ = 0, y1_ = 0, y2_ = 0;
    bool valid_ = false;
};

// ---- mid/side + metrics ------------------------------------------------------
struct StereoPair { std::vector<float> left, right; };
struct MidSide { std::vector<float> mid, side; };
MidSide encodeMidSide(std::span<const float> left, std::span<const float> right);
StereoPair decodeMidSide(std::span<const float> mid, std::span<const float> side);

struct StereoMetrics {
    double correlation = 1.0;    // Pearson L/R, [-1,1]; 1 mono, -1 out of phase
    double balance01 = 0.0;      // -1 full left .. +1 full right (energy)
    double width01 = 0.0;        // side energy fraction
    double monoLossDb = 0.0;     // <=0: level lost when summed to mono
    double peakLeft = 0, peakRight = 0, rmsLeft = 0, rmsRight = 0;
    bool phaseRisk = false;      // correlation < 0: mono playback cancels
    bool silent = true;
};
StereoMetrics stereoMetrics(std::span<const float> left, std::span<const float> right);

// ---- delay / direction --------------------------------------------------------
struct DelayEstimate {
    double lagSamples = 0.0;     // >0: right channel arrives later
    double lagSec = 0.0;
    double confidence01 = 0.0;   // GCC-PHAT peak prominence
    bool valid = false;
};
// GCC-PHAT over at most the first 2 s. maxLagSec bounds the search.
DelayEstimate gccPhatDelay(std::span<const float> left, std::span<const float> right,
                           int sampleRate, double maxLagSec = 0.002);
// Far-field azimuth from inter-mic delay; 0 = front, + = right. Clamped.
double azimuthDegrees(double lagSec, double micSpacingM, double speedOfSound = 343.0);
// Shift a channel by fractional samples (linear interp; + delays it).
std::vector<float> delayChannel(std::span<const float> in, double delaySamples);

// ---- pan / downmix -------------------------------------------------------------
enum class PanLaw { Linear, ConstantPower, Minus45Db };
struct PanGains { double left = 1, right = 1; };
PanGains panGains(double pan01, PanLaw law = PanLaw::ConstantPower); // -1..+1
StereoPair applyPan(std::span<const float> mono, double pan01,
                    PanLaw law = PanLaw::ConstantPower);
// ITU-style downmix gains for a channel layout name ("5.1","7.1","stereo","mono").
// Unknown layout => empty. Gains are for [L,R,C,LFE,Ls,Rs,...] order.
std::vector<double> downmixGains(const std::string& layout);

// ---- heuristic stems ------------------------------------------------------------
struct StemSet {
    std::vector<float> center; // band-limited mid (vocal-ish, estimate)
    std::vector<float> sides;  // side signal (wide accompaniment estimate)
    std::vector<float> bass;   // low-passed mono sum (kick/bass estimate)
    std::vector<float> bright; // high-passed mono sum (hats/air estimate)
    double centerEnergy01 = 0, sidesEnergy01 = 0, bassEnergy01 = 0, brightEnergy01 = 0;
};
StemSet extractStems(std::span<const float> left, std::span<const float> right,
                     int sampleRate);

std::string explainSpatial(const StereoMetrics& m, const DelayEstimate& d);

} // namespace lumen::audio6

#pragma once
// LUMEN audio intelligence: dependency-free C++20 analysis.
// Ring buffer -> Hann window -> radix-2 FFT -> spectrum/bands/onsets/BPM/sections.
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio {

// Fixed-capacity power-of-two ring buffer addressed by absolute sample index.
// Old samples are overwritten; reads of overwritten ranges fail cleanly.
class RingBuffer {
public:
    explicit RingBuffer(std::size_t capacityPow2 = 1u << 20);
    void write(std::span<const float> samples);
    // Copy `count` samples starting at absolute index `start`. False if any
    // part has been overwritten or not yet written.
    bool readAbsolute(std::uint64_t start, std::span<float> out) const;
    std::uint64_t totalWritten() const { return total_; }
    std::size_t capacity() const { return buf_.size(); }
    void clear();
private:
    std::vector<float> buf_;
    std::uint64_t total_ = 0;
};

// In-place iterative radix-2 FFT. Size must be a power of two (else no-op
// returning false). Forward transform, unnormalised.
bool fftRadix2(std::vector<std::complex<double>>& x);
std::vector<double> hannWindow(std::size_t n);
bool isPowerOfTwo(std::size_t n);

enum class Section { Intro, Build, Drop, Breakdown, Outro, Unknown };
const char* toString(Section s);

struct BandEnergies {
    double sub = 0, bass = 0, lowMid = 0, mid = 0, highMid = 0, high = 0;
    double total() const { return sub + bass + lowMid + mid + highMid + high; }
    double bassRatio() const { double t = total(); return t > 0 ? (sub + bass) / t : 0; }
};

struct AnalysisFrame {
    double timeSec = 0;              // centre time of the analysis window
    double rms = 0, peak = 0, energy = 0;
    double spectralFlux = 0;
    bool onset = false;
    double onsetStrength = 0;
    bool silence = true;
    double dominantFreqHz = 0;
    BandEnergies bands;
    std::vector<double> spectrum;    // magnitudes, size fftSize/2, ~[0,1] for full-scale sine
    double bpm = 0;                  // 0 until enough onset history
    double bpmConfidence = 0;        // [0,1]
    double beatPhase = 0;            // [0,1), 0 = on the beat
};

struct SectionEstimate {
    Section section = Section::Unknown;
    double confidence = 0;           // [0,1]
    std::string provenance;          // human-readable heuristic trace (honest, rule-based)
};

struct AudioConfig {
    int sampleRate = 44100;
    std::size_t fftSize = 2048;
    std::size_t hopSize = 512;
    double silenceRmsThreshold = 0.005;
    double minBpm = 60.0, maxBpm = 180.0;
};

class AudioIntelligence {
public:
    explicit AudioIntelligence(AudioConfig cfg = {});
    void pushSamples(std::span<const float> samples);
    // Analyse every complete hop now available; returns the new frames.
    std::vector<AnalysisFrame> processAvailable();
    // Convenience: push + process, returning the last frame (or empty frame).
    AnalysisFrame processBlock(std::span<const float> samples);

    double bpm() const { return bpm_; }
    double bpmConfidence() const { return bpmConf_; }
    double beatPhaseAt(double timeSec) const;
    std::uint64_t onsetCount() const { return onsets_; }
    double elapsedSec() const { return lastFrameTime_; }
    SectionEstimate estimateSection() const;
    const AudioConfig& config() const { return cfg_; }
    void reset();

private:
    AnalysisFrame analyseWindow(std::uint64_t startSample);
    void updateBpm();

    AudioConfig cfg_;
    RingBuffer ring_;
    std::vector<double> window_;
    std::uint64_t nextFrameStart_ = 0;
    std::vector<double> prevSpectrum_;
    std::deque<double> fluxHistory_;       // recent flux for adaptive threshold
    std::deque<double> onsetEnvelope_;     // flux per hop, for BPM autocorrelation
    std::size_t framesSinceOnset_ = 1000000;
    std::uint64_t onsets_ = 0;
    double lastOnsetTime_ = -1;
    double lastFrameTime_ = 0;
    double bpm_ = 0, bpmConf_ = 0;
    std::size_t frameIndex_ = 0;
    struct Hist { double t, rms, bassRatio; bool onset; };
    std::deque<Hist> history_;             // ~last 12 s, for section heuristics
    double peakRmsSeen_ = 0;
};

} // namespace lumen::audio

// LUMEN audio11 — time-stretch / pitch-shift preview (phase vocoder + WSOLA).
// Preview buffers only; no DMX/network output.
#pragma once
#include <span>
#include <string>
#include <vector>
namespace lumen::audio11 {
struct StretchSpec {
    double rate = 1.0;      // >1 faster/shorter, <1 slower/longer; clamped 0.25..4
    int fftSize = 2048;     // power of two, clamped 256..8192
    int hop = 0;            // 0 = fftSize/4
};
StretchSpec sanitize(StretchSpec s);
// Phase-vocoder time stretch, pitch preserved. Empty/invalid -> empty.
std::vector<float> timeStretch(std::span<const float> x, int sampleRate, StretchSpec spec = {});
// WSOLA time stretch (better on percussive material, grain artefacts possible).
std::vector<float> wsolaStretch(std::span<const float> x, int sampleRate, double rate);
// Pitch shift by semitones (clamped +-24), duration preserved:
// vocoder stretch by 2^(st/12) then resample back.
std::vector<float> pitchShift(std::span<const float> x, int sampleRate, double semitones,
                              StretchSpec spec = {});
// Naive resample (pitch+duration change together), linear interpolation.
std::vector<float> resampleRate(std::span<const float> x, double factor);
// Dominant frequency (Hz) by windowed FFT peak + parabolic interpolation; 0 if silent.
double dominantFreq(std::span<const float> x, int sampleRate);
std::string stretchToJson(const StretchSpec& s, std::size_t inLen, std::size_t outLen, int sampleRate);
std::string explainStretch(const StretchSpec& s, std::size_t inLen, std::size_t outLen, int sampleRate);
} // namespace lumen::audio11

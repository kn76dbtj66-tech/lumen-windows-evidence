// LUMEN audio9 — synthesis preview: oscillators (polyBLEP), ADSR, note-score
// rendering, FM, Karplus-Strong pluck, harmonic wavetable, metronome.
// Renders into buffers for preview/measurement only; nothing is played out.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audio9 {

enum class Waveform { Sine, Saw, Square, Triangle, Noise };
// One oscillator sample; phase in cycles [0,1), phaseInc = hz/sampleRate
// (needed for polyBLEP anti-aliasing of saw/square). Noise uses rng state.
double oscillatorSample(Waveform w, double phase, double phaseInc,
                        std::uint32_t& rngState);

struct Adsr {
    double attackSec = 0.005;
    double decaySec = 0.08;
    double sustain01 = 0.7;
    double releaseSec = 0.12;
};
// Envelope value; gateSec is the note-on duration (release starts there).
double adsrValue(const Adsr& e, double tSec, double gateSec);
double adsrTotalSec(const Adsr& e, double gateSec);

double midiToHz(double midiNote, double a4Hz = 440.0);

struct NoteEvent9 {
    double midi = 69.0;
    double startSec = 0.0;
    double gateSec = 0.4;
    double velocity01 = 0.8;
};
struct SynthParams {
    Waveform waveform = Waveform::Saw;
    Adsr adsr;
    double detuneCents = 0.0;
    double lowpassHz = 0.0;      // 0 = bypass; one-pole per voice
    double masterGain = 0.8;
    bool softClip = true;        // tanh safety on the mix bus
    std::uint32_t seed = 999;
};
// Renders the score; length = last note end (incl. release) or durationSec
// when > 0. Deterministic for a given seed.
std::vector<float> renderScore(const std::vector<NoteEvent9>& notes,
                               const SynthParams& params, int sampleRate,
                               double durationSec = 0.0);

struct FmParams {
    double carrierHz = 440.0;
    double modRatio = 2.0;       // modulator = carrier * ratio
    double indexStart = 4.0;     // modulation index, decays to indexEnd
    double indexEnd = 0.5;
    double durationSec = 1.0;
    double amplitude = 0.6;
    Adsr adsr{0.003, 0.25, 0.35, 0.2};
};
std::vector<float> renderFm(const FmParams& p, int sampleRate);

// Karplus-Strong plucked string; decay01 ~ feedback gain (0.9 short,
// 0.996 long). Brightness01 blends the loop lowpass.
std::vector<float> renderPluck(double hz, double durationSec, int sampleRate,
                               double decay01 = 0.996, double brightness01 = 0.5,
                               std::uint32_t seed = 4242);

// Single-cycle wavetable from harmonic amplitudes (index 0 = fundamental),
// normalised; renderWavetable loops it with linear interpolation + ADSR.
std::vector<float> buildWavetable(const std::vector<double>& harmonicAmps,
                                  int tableSize = 2048);
std::vector<float> renderWavetable(const std::vector<float>& table, double hz,
                                   double gateSec, const Adsr& adsr,
                                   int sampleRate, double amplitude = 0.6);

// Metronome / click track: accented downbeat, optional subdivisions
// (1 = quarters only, 2 = 8ths, 4 = 16ths). Clicks are short decaying sines.
std::vector<float> renderMetronome(double bpm, int beatsPerBar, int bars,
                                   int sampleRate, int subdivisions = 1,
                                   double accentHz = 2000.0,
                                   double clickHz = 1200.0);
double metronomeDurationSec(double bpm, int beatsPerBar, int bars);

} // namespace lumen::audio9

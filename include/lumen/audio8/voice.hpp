// LUMEN audio8 — voice/speech analysis: VAD, speech segments, HNR,
// LPC formants, sibilance, syllable-rate proxy. Heuristic, synthetic-tested;
// for Director decisions like "someone is talking: hold the look".
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio8 {

struct VadFrame {
    double timeSec = 0.0;
    double rmsDb = -120.0;
    double zeroCrossRate = 0.0;   // crossings per sample, 0..1
    double flatness01 = 0.0;      // spectral flatness proxy, 0 tonal .. 1 noise
    double speechProb01 = 0.0;
    bool voiced = false;          // periodic (autocorrelation) frame
};

struct VadOptions {
    double frameMs = 20.0;
    double silenceDb = -55.0;     // below this: definitely not speech
    double minSegmentSec = 0.12;
    double maxGapSec = 0.35;      // bridge pauses shorter than this
};

std::vector<VadFrame> vadFrames(std::span<const float> mono, int sampleRate,
                                const VadOptions& opts = {});

struct SpeechSegment {
    double startSec = 0.0;
    double endSec = 0.0;
    double meanProb01 = 0.0;
};

std::vector<SpeechSegment> speechSegments(const std::vector<VadFrame>& frames,
                                          const VadOptions& opts = {});

// Harmonics-to-noise ratio from the normalised autocorrelation peak
// (lag range for 60..400 Hz). Returns -10 for silence/invalid.
double estimateHnrDb(std::span<const float> mono, int sampleRate);

// LPC via autocorrelation + Levinson-Durbin. Empty on silence/invalid.
// Coefficients a[1..order] for x[n] ~= -sum a[k] x[n-k].
std::vector<double> lpcCoefficients(std::span<const float> mono, int order = 14);

struct Formant {
    double hz = 0.0;
    double bandwidthHz = 0.0;  // rough, from -3 dB width of LPC spectrum peak
    double levelDb = 0.0;      // relative to strongest formant
};

// Peaks of the LPC spectral envelope in 200..5000 Hz, strongest first.
std::vector<Formant> estimateFormants(std::span<const float> mono, int sampleRate,
                                      int order = 14, std::size_t maxFormants = 4);

// Energy fraction in the sibilance band (5..10 kHz) vs the voice band
// (0.3..10 kHz), Goertzel probes. 0 on silence/invalid.
double sibilanceRatio01(std::span<const float> mono, int sampleRate);

// Syllable-nuclei proxy: envelope peaks inside speech segments, per second
// of speech. 0 when no speech found.
double syllableRateHz(std::span<const float> mono, int sampleRate,
                      const std::vector<SpeechSegment>& segments);

struct VoiceReport {
    bool valid = false;
    double speechFraction01 = 0.0;
    double voicedFraction01 = 0.0;
    std::vector<SpeechSegment> segments;
    double hnrDb = -10.0;
    double sibilance01 = 0.0;
    std::vector<Formant> formants;
    double syllableRate = 0.0;
    // silence | speech | sustained-voice | noise | mixed
    std::string label = "silence";
};

VoiceReport analyzeVoice(std::span<const float> mono, int sampleRate,
                         const VadOptions& opts = {});
std::string explainVoice(const VoiceReport& report);
std::string voiceJson(const VoiceReport& report);

} // namespace lumen::audio8

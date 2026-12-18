// LUMEN audio7 — monophonic pitch depth (above audio6 polyphonic
// transcription): YIN F0, cents/tuning, vibrato, glide, pitch-note
// segmentation. Analysis/preview only; no output anywhere.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio7 {

double hzToMidi(double hz);              // 440 Hz -> 69; <=0 -> -1
double midiToHz(double midi);
double centsBetween(double hz, double refHz); // 0 on invalid

struct PitchEstimate {
    double hz = 0.0;
    double confidence01 = 0.0; // 1 - YIN cumulative-mean-normalised diff
    double rms = 0.0;
    bool voiced = false;
};
struct PitchOptions {
    double minHz = 50.0;
    double maxHz = 1000.0;
    int frameSize = 2048;
    int hopSize = 512;
    double yinThreshold = 0.15;
    double rmsFloor = 1e-3;
    double voicedConfidence = 0.55;
};
// YIN on one frame (uses at most frameSize samples). Never throws.
PitchEstimate estimatePitchYin(std::span<const float> frame, int sampleRate,
                               PitchOptions opt = {});

struct PitchFrame {
    double timeSec = 0.0;
    double hz = 0.0;
    double midiFloat = -1.0;   // -1 when unvoiced
    double cents = 0.0;        // deviation from nearest semitone, [-50,50]
    double confidence01 = 0.0;
    double rms = 0.0;
    bool voiced = false;
};
std::vector<PitchFrame> trackPitch(std::span<const float> mono, int sampleRate,
                                   PitchOptions opt = {});
// Median smoothing of voiced midiFloat + octave-jump correction toward the
// local median. Unvoiced frames are preserved. Pure value transform.
std::vector<PitchFrame> smoothPitchTrack(std::vector<PitchFrame> frames,
                                         int medianWindow = 5);

struct VibratoInfo {
    bool present = false;
    double rateHz = 0.0;       // 3..9 Hz search range
    double extentCents = 0.0;  // peak deviation estimate
    double confidence01 = 0.0;
};
// Autocorrelation of the detrended cents contour of the longest voiced run.
VibratoInfo analyzeVibrato(const std::vector<PitchFrame>& frames);

struct GlideInfo {
    int glideCount = 0;                    // sustained >80-cent sweeps
    double maxSlopeCentsPerSec = 0.0;
    double totalGlideCents = 0.0;
};
GlideInfo analyzeGlides(const std::vector<PitchFrame>& frames,
                        double minSlopeCentsPerSec = 300.0);

// Confidence-weighted circular mean of cents deviation: the ensemble's
// tuning offset from A440 equal temperament, in [-50,50]. 0 if no voiced.
double tuningOffsetCents(const std::vector<PitchFrame>& frames);

struct PitchNote {
    int midi = 60;
    double startSec = 0.0, endSec = 0.0;
    double meanCents = 0.0;
    double meanConfidence01 = 0.0;
    double durationSec() const { return endSec - startSec; }
};
// Segment a (smoothed) track into notes; bridges 1-frame dropouts.
std::vector<PitchNote> segmentPitchNotes(const std::vector<PitchFrame>& frames,
                                         double minDurationSec = 0.07);

struct PitchSummary {
    double voicedFraction01 = 0.0;
    double medianHz = 0.0;
    int minMidi = -1, maxMidi = -1;   // voiced range, -1 when none
    double tuningCents = 0.0;
    VibratoInfo vibrato;
    GlideInfo glides;
    std::vector<PitchNote> notes;
};
PitchSummary summarizePitch(const std::vector<PitchFrame>& frames);
std::string explainPitch(const PitchSummary& s);

} // namespace lumen::audio7

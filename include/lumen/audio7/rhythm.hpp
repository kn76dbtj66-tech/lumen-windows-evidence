// LUMEN audio7 — groove / drum-onset depth (above audio3-4 beat grids):
// band-flux drum classification, swing & microtiming, syncopation,
// 16-step pattern grid, tempo drift, swing preview transform.
// Suggestions are preview-only intents; no output anywhere.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio7 {

enum class DrumClass { Kick, Snare, Hat, Other };
const char* toString(DrumClass c);

struct DrumOnset {
    double timeSec = 0.0;
    double strength01 = 0.0;               // normalised to strongest onset
    double low01 = 0.0, mid01 = 0.0, high01 = 0.0; // band-flux fractions
    DrumClass cls = DrumClass::Other;
};
struct DrumOptions {
    int frameSize = 1024;
    int hopSize = 256;
    double minSeparationSec = 0.08;
    double relativeThreshold = 0.18; // of strongest flux peak
};
// Band-energy flux (Goertzel probes: low 60/100 Hz, mid 500/1500 Hz,
// high 6/9/12 kHz) with adaptive peak picking. Heuristic classification.
std::vector<DrumOnset> detectDrumOnsets(std::span<const float> mono,
                                        int sampleRate, DrumOptions opt = {});

struct GrooveInfo {
    bool valid = false;
    double meanDeviationMs = 0.0;  // signed: + = laid back vs. grid
    double stdDeviationMs = 0.0;   // microtiming spread
    double swingRatio = 0.5;       // 0.5 straight, ~0.667 triplet swing
    double syncopation01 = 0.0;    // strength on weak 16ths
    double densityPerBeat = 0.0;
    std::vector<double> stepDeviationMs; // 16 entries, mean per 16th position
    std::string feel;              // "straight"/"swung"/"laid-back"/...
};
// Deviations of onset times from a 16th grid at bpm anchored at firstBeatSec.
GrooveInfo analyzeGroove(const std::vector<DrumOnset>& onsets, double bpm,
                         double firstBeatSec = 0.0);

struct StepGrid {
    int stepsPerBar = 16;
    int bars = 0;
    std::vector<double> strength;  // bars*stepsPerBar, max onset strength
    std::vector<int> drumClass;    // DrumClass as int, -1 = empty
    int occupiedSteps = 0;
};
StepGrid quantizeToSteps(const std::vector<DrumOnset>& onsets, double bpm,
                         double firstBeatSec = 0.0, int stepsPerBar = 16);

struct TempoDrift {
    bool valid = false;
    double startBpm = 0.0, endBpm = 0.0;
    double driftBpmPerMinute = 0.0;
    double meanBpm = 0.0;
    double intervalStdMs = 0.0; // beat-interval jitter
};
// Linear regression of beat intervals vs. time (rubato / drift readout).
TempoDrift analyzeTempoDrift(const std::vector<double>& beatTimesSec);

// Preview transform: delay onsets sitting on the offbeat 8th (step 2 mod 4)
// toward swingRatio (0.5 = unchanged). Returns new times, input untouched.
std::vector<double> applySwing(const std::vector<double>& timesSec, double bpm,
                               double firstBeatSec, double swingRatio);

std::string explainGroove(const GrooveInfo& g, const std::vector<DrumOnset>& onsets);

} // namespace lumen::audio7

// LUMEN audio8 — multiband analysis: Linkwitz-Riley 4th-order crossover
// split, per-band energy/crest vs a pink-ish target, bounded EQ suggestions,
// and per-band stereo coherence / mono-compatibility. Preview only.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio8 {

struct BandDef {
    std::string name;
    double lowHz = 0.0;
    double highHz = 0.0;
};

// sub / bass / low-mid / mid / high-mid / presence / air
std::vector<BandDef> defaultBands();
std::vector<double> defaultCrossovers();  // 60, 250, 500, 2000, 6000, 10000

// LR4 split: returns crossovers.size()+1 band signals (same length as input).
// Empty on invalid input. Bands sum to an all-pass (flat magnitude).
std::vector<std::vector<float>> splitBands(std::span<const float> mono, int sampleRate,
                                           const std::vector<double>& crossovers);

struct BandStats {
    BandDef def;
    double rmsDb = -120.0;
    double peakDb = -120.0;
    double crestDb = 0.0;
    double energyFraction01 = 0.0;
    double deviationDb = 0.0;   // vs pink-noise target for this bandwidth
};

struct BandEqSuggestion {
    std::string band;
    double centreHz = 0.0;      // geometric centre of the band
    double gainDb = 0.0;        // bounded [-6, +6], preview only
    std::string reason;
};

struct MultibandReport {
    bool valid = false;
    std::vector<BandStats> bands;
    std::vector<BandEqSuggestion> eq;  // only bands deviating > 3 dB
    double balanceScore01 = 0.0;       // 1 = on pink target
    std::string dominantBand;
};

MultibandReport analyzeMultiband(std::span<const float> mono, int sampleRate);

struct BandCoherence {
    BandDef def;
    double correlation = 1.0;    // -1..1 between L and R in this band
    double monoLossDb = 0.0;     // level lost summing to mono (<= 0)
    bool phaseRisk = false;
};

// Per-band stereo coherence; mismatched lengths use the shorter.
std::vector<BandCoherence> bandCoherence(std::span<const float> left,
                                         std::span<const float> right,
                                         int sampleRate);

std::string explainMultiband(const MultibandReport& report);
std::string multibandJson(const MultibandReport& report);

} // namespace lumen::audio8

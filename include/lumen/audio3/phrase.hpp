#pragma once
// Phrase segmentation aligned to bars: per-bar musical features, novelty
// at bar boundaries, dynamic-programming segmentation with a phrase-length
// prior (4/8/16 bars preferred), repetition analysis, rule labelling with
// provenance, phrase countdown queries and Director cue suggestions
// (suggest/explain AI hooks — validated intents only, no DMX output).
#include <span>
#include <string>
#include <vector>

#include "lumen/audio3/beat_grid.hpp"
#include "lumen/audio3/downbeat.hpp"
#include "lumen/audio3/energy_curve.hpp"

namespace lumen::audio3 {

struct BarFeature {
    int barIndex = 0;
    double startSec = 0.0, endSec = 0.0;
    double energyNorm = 0.0;     // mean normalised energy in the bar
    double energyDb = -80.0;
    double onsetDensity = 0.0;   // onset peaks per second
    double bassRatio = 0.0;
    double centroidHz = 0.0;
    double downbeatAccent = 0.0; // accent strength on the bar's downbeat
};

// Per-bar features from PCM (grid must carry downbeat annotation).
std::vector<BarFeature> barFeatures(std::span<const float> mono, int sampleRate,
                                    const BeatGrid& grid, int beatsPerBar);
// From shared analysis products (no second FFT pass).
std::vector<BarFeature> barFeaturesFrom(const EnergyCurve& energy,
                                        const std::vector<OnsetFrame>& frames,
                                        const BeatGrid& grid, int beatsPerBar);

// Novelty at each bar boundary (size = bars+1; [i] = change before bar i).
std::vector<double> barNovelty(const std::vector<BarFeature>& bars);

enum class PhraseLabel { Intro, Verse, Build, Chorus, Drop, Breakdown, Bridge, Outro, Unknown };
const char* toString(PhraseLabel l);

struct Phrase {
    int index = 0;
    int startBar = 0, endBar = 0;        // [startBar, endBar) in bar-feature index
    double startSec = 0.0, endSec = 0.0;
    PhraseLabel label = PhraseLabel::Unknown;
    double confidence = 0.0;
    double meanEnergy = 0.0;             // norm [0,1]
    double energySlopePerBar = 0.0;
    double repetition = 0.0;             // max similarity to another phrase [0,1]
    int repeatsPhrase = -1;
    std::string provenance;
    int barCount() const { return endBar - startBar; }
};

struct PhraseOptions {
    std::vector<int> preferredLengths{4, 8, 16, 32};
    int minBars = 2;
    int maxBars = 32;
    double noveltyWeight = 1.0;
    double boundaryCost = 0.30;  // per-boundary penalty vs over-segmentation
    double lengthPriorWeight = 0.6;
    double varianceWeight = 0.35;   // penalise internally heterogeneous phrases
};
// DP segmentation; phrases tile all bars contiguously. Empty input -> empty.
std::vector<Phrase> segmentPhrases(const std::vector<BarFeature>& bars,
                                   const PhraseOptions& opt = {});
// Full offline chain: PCM -> grid -> downbeat -> bars -> phrases.
struct MusicalStructure {
    BeatGrid grid;
    DownbeatEstimate downbeat;
    std::vector<Bar> bars;
    std::vector<BarFeature> barFeatures;
    EnergyCurve energy;
    std::vector<Phrase> phrases;
    std::string provenance;
};
MusicalStructure analyzeMusicalStructure(std::span<const float> mono, int sampleRate,
                                         const BeatGridOptions& gridOpt = {},
                                         const DownbeatOptions& downOpt = {},
                                         const PhraseOptions& phraseOpt = {});

// ---- Queries / cues ----------------------------------------------------------
struct PhrasePosition {
    int phrase = -1;
    int barInPhrase = -1;
    int barsRemaining = -1;      // including current bar
    double nextBoundarySec = -1.0;
    double phaseInPhrase = 0.0;  // [0,1)
};
PhrasePosition phrasePositionAt(const std::vector<Phrase>& phrases,
                                const std::vector<BarFeature>& bars, double timeSec);

struct PhraseCue {
    double timeSec = 0.0;
    int barIndex = 0;
    std::string kind;        // "phrase-start" | "build-ramp" | "drop-hit" | "breakdown-fade"
    double intensity = 0.0;  // suggested Director intensity [0,1]
    std::string provenance;
};
// Deterministic suggestions for the Director; applying them is the caller's
// validated-intent path, never a direct output.
std::vector<PhraseCue> suggestPhraseCues(const std::vector<Phrase>& phrases);
std::string phrasesToJson(const std::vector<Phrase>& phrases);
std::string explainPhrases(const std::vector<Phrase>& phrases);

}  // namespace lumen::audio3

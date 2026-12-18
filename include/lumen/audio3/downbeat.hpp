#pragma once
// Downbeat / meter estimation on top of a beat grid: per-beat accent
// features (low-band attack, broadband attack, level, spectral change),
// phase scoring for candidate meters (3/4, 4/4, 6/8-as-2, 2/4, 5/4...),
// confidence from the margin over alternative phases, bar construction,
// manual phase rotation / override. Heuristic and honest: alternatives and
// provenance are always reported, never a bare answer.
#include <span>
#include <string>
#include <vector>

#include "lumen/audio3/beat_grid.hpp"

namespace lumen::audio3 {

struct Meter {
    int beatsPerBar = 4;
    int beatUnit = 4;        // denominator (4 = quarter, 8 = eighth)
    int subdivision = 1;     // grid beats per notated beat (6/8: 2 dotted beats
                             // tracked as 6 eighth-note grid beats -> use
                             // beatsPerBar=6, subdivision=3 grouping)
    std::string name() const;  // "4/4", "3/4", "6/8"
};

struct BeatAccent {
    double total = 0.0;           // broadband onset strength at the beat
    double low = 0.0;             // low-band (<200 Hz) attack
    double rmsDb = -80.0;         // level just after the beat
    double spectralChange = 0.0;  // centroid/bass shift across the beat [0,1]
    double combined = 0.0;        // weighted accent score (filled by estimator)
};

// Accent features from PCM + grid (uses the onset envelope internally).
std::vector<BeatAccent> extractBeatAccents(std::span<const float> mono, int sampleRate,
                                           const BeatGrid& grid);
// Same from a precomputed envelope (shared analysis / live).
std::vector<BeatAccent> accentsFromEnvelope(const std::vector<OnsetFrame>& frames,
                                            const BeatGrid& grid);

struct DownbeatAlternative {
    Meter meter;
    int phase = 0;        // index (mod beatsPerBar) of the downbeat beat
    double score = 0.0;
};
struct DownbeatEstimate {
    Meter meter;
    int phase = 0;
    double confidence = 0.0;  // [0,1] from margin over best alternative phase
    std::vector<DownbeatAlternative> alternatives;  // best first
    std::string provenance;
};
struct DownbeatOptions {
    std::vector<Meter> candidateMeters{{4, 4, 1}, {3, 4, 1}, {2, 4, 1}, {6, 8, 3}, {5, 4, 1}};
    int knownBeatsPerBar = 0;   // >0: only estimate the phase
    double lowWeight = 0.60, totalWeight = 0.18, levelWeight = 0.07, changeWeight = 0.15;
};
DownbeatEstimate estimateDownbeat(const BeatGrid& grid,
                                  const std::vector<BeatAccent>& accents,
                                  const DownbeatOptions& opt = {});
DownbeatEstimate estimateDownbeatPcm(std::span<const float> mono, int sampleRate,
                                     const BeatGrid& grid,
                                     const DownbeatOptions& opt = {});

// ---- Bars ------------------------------------------------------------------
struct Bar {
    int index = 0;
    double startSec = 0.0, endSec = 0.0;
    int downbeatBeatIndex = -1;   // index into BeatGrid::beats
    int beatCount = 0;            // may be < beatsPerBar for a pickup/final bar
    bool pickup = false;          // partial bar before the first downbeat
};
// Annotate grid beats with beatInBar/barIndex/downbeat. Beats before the
// first downbeat form bar -1 (pickup) unless phase==0.
void applyDownbeat(BeatGrid& grid, int phase, int beatsPerBar);
std::vector<Bar> barsFromGrid(const BeatGrid& grid, int beatsPerBar,
                              double durationSec = 0.0);
// Rotate the downbeat phase by k beats (manual correction), re-annotates.
void rotateDownbeatPhase(BeatGrid& grid, int beatsPerBar, int deltaBeats);
// Bar/beat position of a time: {barIndex, beatInBar, phaseInBar [0,1)}.
struct BarPosition { int bar = -1, beatInBar = -1; double phaseInBar = 0.0; };
BarPosition barPositionAt(const BeatGrid& grid, int beatsPerBar, double timeSec);
std::string explainDownbeat(const DownbeatEstimate& est);

}  // namespace lumen::audio3

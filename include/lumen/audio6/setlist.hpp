// LUMEN audio6 — timbre/mood heuristics + DJ setlist sequencing depth.
// Feature-based (consumes audio2-5 style features by value); suggestions are
// preview-only intents for the Director, never direct output changes.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio6 {

struct TrackFeatures6 {
    std::string id;
    std::string title;
    double bpm = 120.0;
    int keyRoot = 0;        // pitch class 0=C .. 11=B
    bool keyMinor = false;
    double energy01 = 0.5;
    double brightness01 = 0.5;  // spectral centroid, normalised
    double roughness01 = 0.3;   // spectral flatness / distortion proxy
    double vocal01 = 0.3;       // centre-band dominance proxy
    double bass01 = 0.5;        // low-band energy fraction
    double durationSec = 180.0;
};

// Camelot wheel code, e.g. "8A" (A minor) / "8B" (C major). "" if invalid.
std::string camelotCode(int keyRoot, bool minor);
// 0 = same/relative key, grows with wheel distance (max ~7).
int camelotDistance(int rootA, bool minorA, int rootB, bool minorB);

struct MoodScores {
    double driving = 0, euphoric = 0, dark = 0, chill = 0, funky = 0, tense = 0;
    std::string dominant;   // name of the strongest mood
    double confidence01 = 0;
};
MoodScores classifyMood(const TrackFeatures6& t);
std::string explainMood(const TrackFeatures6& t, const MoodScores& m);

// Normalised timbre embedding (energy/brightness/roughness/vocal/bass/tempo).
std::vector<double> timbreEmbedding(const TrackFeatures6& t);
double cosineSimilarity(std::span<const double> a, std::span<const double> b);
struct Neighbour { std::size_t index = 0; double similarity = 0; };
std::vector<Neighbour> nearestTracks(const std::vector<TrackFeatures6>& tracks,
                                     std::size_t queryIndex, std::size_t k = 5);

// Transition quality 0..1: tempo (half/double-time aware), key, energy step,
// brightness step. Reasons explain the largest penalties.
struct TransitionScore {
    double score01 = 0;
    double bpmPenalty = 0, keyPenalty = 0, energyPenalty = 0;
    bool halfDoubleTime = false;
    std::string explain;
};
TransitionScore transitionScore(const TrackFeatures6& from, const TrackFeatures6& to);

enum class EnergyArc { Flat, Build, PeakMiddle, BuildThenCooldown };
const char* toString(EnergyArc a);
double arcTargetEnergy(EnergyArc arc, double position01); // 0..1 across the set

struct SetlistOptions {
    EnergyArc arc = EnergyArc::BuildThenCooldown;
    double maxBpmJumpRatio = 0.12;  // soft: penalised, not forbidden
    int startIndex = -1;            // -1 = pick best opener for the arc
    bool twoOpt = true;
};
struct SetlistPlan {
    std::vector<std::size_t> order;        // indices into the input tracks
    std::vector<TransitionScore> transitions; // order.size()-1 entries
    double totalScore01 = 0;               // mean transition + arc adherence
    double totalDurationSec = 0;
    std::string explain;
};
// Greedy nearest-neighbour construction + 2-opt improvement. Deterministic.
SetlistPlan sequenceSetlist(const std::vector<TrackFeatures6>& tracks,
                            SetlistOptions opt = {});
std::string setlistToJson(const std::vector<TrackFeatures6>& tracks,
                          const SetlistPlan& plan);

// Rough timbre features straight from mono PCM (band-energy proxies).
// Fills brightness/roughness/bass/energy; bpm/key left to audio3/audio5.
TrackFeatures6 timbreFromPcm(std::span<const float> mono, int sampleRate,
                             const std::string& id = "");

} // namespace lumen::audio6

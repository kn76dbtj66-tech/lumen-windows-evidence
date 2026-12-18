// LUMEN audio22 — session facade: mono PCM -> 512-sample frame features
// (log-energy dB, zero-crossing rate, crest factor) -> exact kd-tree
// neighbours of the last frame, convex-hull / minimum-enclosing-circle
// spread of the (dB,ZCR) cloud, isolation-forest + LOF anomaly frames,
// fuzzy energy inference from level/brightness, Apriori rules over
// discretised frame tokens, a differential-evolution search over a
// two-parameter preview level/smoothing objective, and Reed-Solomon +
// SECDED protection round-trips of the quantised frame levels. Ranked
// preview-only Director intents. No capture, no output; analysis capped
// at the first 4 seconds; every model is fit on the analysed frames.
#pragma once
#include "lumen/audio22/code22.hpp"
#include "lumen/audio22/geom22.hpp"
#include "lumen/audio22/meta22.hpp"
#include "lumen/audio22/rule22.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio22 {

struct DirectorIntent22 {
    std::string kind;  // hold-safe, isolation-anomaly, fuzzy-high-energy, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session22Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;  // after the 4 s cap
    double rms = 0.0;
    double peak = 0.0;
    std::vector<double> frameDb;
    std::vector<double> frameZcr;
    std::vector<double> frameCrest;

    std::vector<Neighbour22> lastNeighbours;  // kd-tree, standardised feats
    double hullArea = 0.0;                    // (dB,ZCR) cloud, standardised
    Circle22 mec;                             // minimum enclosing circle
    Isolation22 isolation;
    int anomalyFrame = -1;                    // max isolation score
    double maxIsolation = 0.0;
    Lof22 lof;
    int lofFrame = -1;
    double maxLof = 0.0;

    FuzzyResult22 fuzzy;       // energy from mean level + mean ZCR
    double fuzzyEnergy01 = 0.0;
    std::vector<AssocRule22> rules;  // over loud/bright/cresty frame tokens
    MetaResult22 meta;         // DE over (level offset dB, smoothing) preview
    bool rsRoundTripOk = false;      // RS encode+decode of quantised levels
    int rsParityBytes = 0;
    bool hammingRoundTripOk = false; // SECDED over per-frame flag nibbles

    std::vector<DirectorIntent22> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session22 {
public:
    explicit Session22(int sampleRate) : sampleRate_(sampleRate) {}
    Session22Report analyze(std::span<const float> mono) const;
    std::string explain(const Session22Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio22

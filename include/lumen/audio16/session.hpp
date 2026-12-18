// LUMEN audio16 — session facade: mono PCM -> frame log-energy series
// -> Kalman/RTS smoothing, CUSUM section changes, robust (Theil-Sen)
// level trend, 3-state Markov dynamics of quiet/mid/loud frames and a
// capped water-filling preview allocation across 8 time segments,
// summarised as ranked preview-only Director intents. No output.
#pragma once
#include "lumen/audio16/graph16.hpp"
#include "lumen/audio16/optimize16.hpp"
#include "lumen/audio16/predict16.hpp"
#include "lumen/audio16/robust16.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio16 {

struct DirectorIntent16 {
    std::string kind;  // hold-safe, level-rising, section-change, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session16Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;
    double rms = 0.0;
    double peak = 0.0;
    std::vector<double> frameDb;     // per-frame level, dBFS-ish (1024 hop)
    std::vector<double> smoothedDb;  // RTS-smoothed frame level
    std::vector<double> changepointSec;
    double trendDbPerSec = 0.0;      // Theil-Sen slope of frame level
    MarkovResult16 dynamics;         // quiet/mid/loud frame Markov chain
    WaterFillingResult16 allocation; // preview budget over 8 segments
    std::vector<DirectorIntent16> intents;  // ranked, hold-safe first
    std::string diagnosticsJson;
};

class Session16 {
public:
    explicit Session16(int sampleRate) : sampleRate_(sampleRate) {}
    // Analyses at most the first 4 seconds.
    Session16Report analyze(std::span<const float> mono) const;
    std::string explain(const Session16Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio16

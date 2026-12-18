// LUMEN audio10 — session facade: stereo PCM (+ optional reference for
// quality, + optional far-end for echo) in, one snapshot with preview-only
// Director intents out. No DMX/network output anywhere.
#pragma once
#include "lumen/audio10/adaptive.hpp"
#include "lumen/audio10/effects.hpp"
#include "lumen/audio10/quality.hpp"
#include "lumen/audio10/spatial10.hpp"
#include <span>
#include <string>
#include <vector>

namespace lumen::audio10 {

struct DirectorIntent10 {
    std::string kind;  // "hold-safe","clipping-risk","echo-residual",
                       // "quality-poor","diffuse-field","narrow-mono",
                       // "effects-preview","reactive-ok"
    double confidence01 = 0.0;
    std::string reason;
    bool previewOnly = true;
};

struct Session10Config {
    ChainSpec chain;            // rendered only if renderEffects
    bool renderEffects = false;
    int echoTaps = 512;
};

struct Session10Snapshot {
    bool silent = true;
    double peakDbFs = -120.0, rmsDbFs = -120.0;
    double stereoWidth01 = 0.0;     // side energy fraction
    DoaReport doa;                  // L/R encoded at +/-30 deg into FOA
    bool qualityComputed = false;
    QualityReport quality;
    bool echoComputed = false;
    EchoReport echo;
    bool chainComputed = false;
    ChainReport chain;
    std::vector<DirectorIntent10> intents;
};

class Session10 {
public:
    explicit Session10(Session10Config cfg = {}) : cfg_(cfg) {}
    // reference: clean version of the mono mix for quality metrics.
    // farEnd: loudspeaker feed; mic is taken as the mono mix.
    Session10Snapshot analyze(std::span<const float> left,
                              std::span<const float> right, int sampleRate,
                              std::span<const float> reference = {},
                              std::span<const float> farEnd = {}) const;
    std::string diagnosticsJson(const Session10Snapshot& snap) const;
    std::string explain(const Session10Snapshot& snap) const;
private:
    Session10Config cfg_;
};

std::vector<DirectorIntent10> suggestIntents10(const Session10Snapshot& snap);

} // namespace lumen::audio10

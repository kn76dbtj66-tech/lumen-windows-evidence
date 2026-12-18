// LUMEN audio7 — session facade: mono PCM (+ optional known bpm) in, one
// snapshot (pitch/vibrato, groove/drums, dynamics, arrangement) with
// preview-only Director intents out. No DMX/network output anywhere.
#pragma once
#include "lumen/audio7/arrangement.hpp"
#include "lumen/audio7/dynamics.hpp"
#include "lumen/audio7/pitch.hpp"
#include "lumen/audio7/rhythm.hpp"
#include <span>
#include <string>
#include <vector>

namespace lumen::audio7 {

struct DirectorIntent7 {
    std::string kind; // "vocal-follow","groove-lock","drop-anticipation",...
    double confidence01 = 0.0;
    std::string reason;
    bool previewOnly = true;
};

struct Session7Snapshot {
    PitchSummary pitch;
    std::vector<DrumOnset> drums;
    GrooveInfo groove;
    StepGrid steps;
    DynamicsCurve dynamics;
    EnvelopeShape envelope;
    GateSuggestion gate;
    CompressorSuggestion compressor;
    std::vector<ActivityWindow> timeline;
    ArrangementInfo arrangement;
    LoopCandidate loop;
    EnergyForecast forecast;
    bool silent = true;
    std::vector<DirectorIntent7> intents;
};

struct Session7Config {
    double bpm = 0.0;         // 0 = unknown: groove/steps stay invalid
    double firstBeatSec = 0.0;
    PitchOptions pitch;
};

class Session7 {
public:
    explicit Session7(Session7Config cfg = {}) : cfg_(cfg) {}
    Session7Snapshot analyze(std::span<const float> mono, int sampleRate) const;
    std::string diagnosticsJson(const Session7Snapshot& snap) const;
    std::string explain(const Session7Snapshot& snap) const;
private:
    Session7Config cfg_;
};

std::vector<DirectorIntent7> suggestIntents7(const Session7Snapshot& snap);

} // namespace lumen::audio7

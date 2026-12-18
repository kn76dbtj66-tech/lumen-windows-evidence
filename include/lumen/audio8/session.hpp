// LUMEN audio8 — session facade: mono PCM in, one snapshot (feedback risk,
// voice/speech, hum/clicks, multiband balance, optional repair preview)
// with preview-only Director intents out. No DMX/network output anywhere.
#pragma once
#include "lumen/audio8/feedback.hpp"
#include "lumen/audio8/multiband.hpp"
#include "lumen/audio8/repair.hpp"
#include "lumen/audio8/voice.hpp"
#include <span>
#include <string>
#include <vector>

namespace lumen::audio8 {

struct DirectorIntent8 {
    std::string kind;  // "feedback-guard","speech-hold","vocal-spotlight",...
    double confidence01 = 0.0;
    std::string reason;
    bool previewOnly = true;
};

struct Session8Snapshot {
    FeedbackReport feedback;
    std::vector<NotchSuggestion> ringOut;
    VoiceReport voice;
    HumReport hum;
    std::size_t clickCount = 0;
    MultibandReport multiband;
    bool repairComputed = false;
    RepairReport repair;
    bool silent = true;
    std::vector<DirectorIntent8> intents;
};

struct Session8Config {
    FeedbackOptions feedback;
    VadOptions vad;
    bool computeRepair = false;  // repair preview is the expensive stage
    RepairOptions repair;
};

class Session8 {
public:
    explicit Session8(Session8Config cfg = {}) : cfg_(cfg) {}
    Session8Snapshot analyze(std::span<const float> mono, int sampleRate) const;
    std::string diagnosticsJson(const Session8Snapshot& snap) const;
    std::string explain(const Session8Snapshot& snap) const;
private:
    Session8Config cfg_;
};

std::vector<DirectorIntent8> suggestIntents8(const Session8Snapshot& snap);

} // namespace lumen::audio8

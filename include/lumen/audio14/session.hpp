// LUMEN audio14 — session facade: mono PCM -> partial/LPC/auditory/NMF
// summary and ranked preview-only Director intents. No output of any kind.
#pragma once
#include "lumen/audio14/auditory14.hpp"
#include "lumen/audio14/model14.hpp"
#include "lumen/audio14/nmf14.hpp"
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio14 {

struct DirectorIntent14 {
    std::string kind;  // hold-safe, tonal-partials, formant-rich, ...
    double confidence01 = 0.0;
    std::string rationale;
    bool previewOnly = true;
};

struct Session14Report {
    bool valid = false;
    int sampleRate = 0;
    std::size_t samples = 0;
    double rms = 0.0;
    double peak = 0.0;
    std::vector<PartialTrack> tracks;
    LpcModel lpc;
    std::vector<Formant> formants;
    GammatoneResult gammatone;
    MfccResult mfcc;
    NmfResult nmf;
    std::vector<DirectorIntent14> intents;  // ranked, hold-safe first on risk
    std::string diagnosticsJson;
};

class Session14 {
public:
    explicit Session14(int sampleRate) : sampleRate_(sampleRate) {}
    Session14Report analyze(std::span<const float> mono) const;
    std::string explain(const Session14Report& r) const;

private:
    int sampleRate_;
};

}  // namespace lumen::audio14

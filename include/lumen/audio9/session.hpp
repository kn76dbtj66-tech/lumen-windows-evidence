// LUMEN audio9 — session facade: mono PCM (+ optional reference recording
// for fingerprint matching and/or reference channel for transfer function)
// in, one snapshot with preview-only Director intents out. No DMX/network
// output anywhere; EQ/dose items are suggestions for a human operator.
#pragma once
#include "lumen/audio9/fingerprint.hpp"
#include "lumen/audio9/measure.hpp"
#include "lumen/audio9/psycho.hpp"
#include <span>
#include <string>
#include <vector>

namespace lumen::audio9 {

struct DirectorIntent9 {
    std::string kind;  // "duplicate-detected","alignment-offset",
                       // "masking-caution","roughness-high","sharpness-high",
                       // "calibration-eq-preview","dose-caution",
                       // "hold-safe","reactive-ok"
    double confidence01 = 0.0;
    std::string reason;
    bool previewOnly = true;
};

struct Session9Snapshot {
    Fingerprint fingerprint;
    bool matchComputed = false;
    MatchResult match;
    bool transferComputed = false;
    TransferReport transfer;
    PsychoReport psycho;
    double levelDbFsZ = -120.0;
    double levelDbFsA = -120.0;
    double levelDbFsC = -120.0;
    bool doseComputed = false;
    double dosePercent = 0.0;      // for the configured exposure
    bool silent = true;
    std::vector<DirectorIntent9> intents;
};

struct Session9Config {
    FingerprintOptions fingerprint;
    TransferOptions transfer;
    double assumedSplDbA = -1.0;   // >=0 enables dose estimate
    double exposureMinutes = 60.0;
};

class Session9 {
public:
    explicit Session9(Session9Config cfg = {}) : cfg_(cfg) {}
    // referenceRecording: another take of (maybe) the same material.
    // referenceChannel: the electrical reference for transferFunction
    // (meas = mono). Either may be empty.
    Session9Snapshot analyze(std::span<const float> mono, int sampleRate,
                             std::span<const float> referenceRecording = {},
                             std::span<const float> referenceChannel = {}) const;
    std::string diagnosticsJson(const Session9Snapshot& snap) const;
    std::string explain(const Session9Snapshot& snap) const;
private:
    Session9Config cfg_;
};

std::vector<DirectorIntent9> suggestIntents9(const Session9Snapshot& snap);

} // namespace lumen::audio9

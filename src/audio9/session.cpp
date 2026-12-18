// LUMEN audio9 — session facade + preview-only Director intents.
#include "lumen/audio9/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio9 {

Session9Snapshot Session9::analyze(std::span<const float> mono, int sampleRate,
                                   std::span<const float> referenceRecording,
                                   std::span<const float> referenceChannel) const {
    Session9Snapshot s;
    double peak = 0.0;
    for (float v : mono) peak = std::max(peak, double(std::abs(v)));
    s.silent = peak < 1e-4;
    s.fingerprint = computeFingerprint(mono, sampleRate, cfg_.fingerprint);
    if (!referenceRecording.empty()) {
        auto refFp = computeFingerprint(referenceRecording, sampleRate,
                                        cfg_.fingerprint);
        s.match = matchFingerprints(refFp, s.fingerprint);
        s.matchComputed = true;
    }
    if (!referenceChannel.empty()) {
        s.transfer = transferFunction(referenceChannel, mono, sampleRate,
                                      cfg_.transfer);
        s.transferComputed = true;
    }
    s.psycho = analyzePsycho(mono, sampleRate);
    s.levelDbFsZ = weightedLevelDbFs(mono, sampleRate, Weighting::Z);
    s.levelDbFsA = weightedLevelDbFs(mono, sampleRate, Weighting::A);
    s.levelDbFsC = weightedLevelDbFs(mono, sampleRate, Weighting::C);
    if (cfg_.assumedSplDbA >= 0) {
        s.doseComputed = true;
        s.dosePercent = splDosePercent(cfg_.assumedSplDbA, cfg_.exposureMinutes);
    }
    s.intents = suggestIntents9(s);
    return s;
}

std::vector<DirectorIntent9> suggestIntents9(const Session9Snapshot& s) {
    std::vector<DirectorIntent9> out;
    auto add = [&](const char* kind, double conf, const std::string& reason) {
        out.push_back({kind, std::clamp(conf, 0.0, 1.0), reason, true});
    };
    if (s.silent) {
        add("hold-safe", 0.95, "input is silent; hold a safe house look");
        return out;
    }
    if (s.matchComputed && s.match.verdict == "same-recording") {
        char buf[160];
        std::snprintf(buf, sizeof buf,
                      "same recording as the reference (score %.2f); do not "
                      "double-trigger cues from both feeds", s.match.score01);
        add("duplicate-detected", 0.9, buf);
        if (std::abs(s.match.offsetSec) > 0.05) {
            std::snprintf(buf, sizeof buf,
                          "feeds are offset by %+.3f s; align cue timing to "
                          "the earlier feed", s.match.offsetSec);
            add("alignment-offset", 0.85, buf);
        }
    }
    if (s.transferComputed && s.transfer.valid) {
        if (s.transfer.polarity < 0)
            add("calibration-eq-preview", 0.9,
                "measurement polarity is inverted vs reference; check wiring "
                "before any EQ (preview only)");
        else if (!s.transfer.eq.empty()) {
            char buf[160];
            std::snprintf(buf, sizeof buf,
                          "%zu coherence-gated EQ suggestion(s), delay %+.2f ms "
                          "(preview for the operator, not applied)",
                          s.transfer.eq.size(), s.transfer.delayMs);
            add("calibration-eq-preview", 0.7, buf);
        }
    }
    if (s.psycho.valid) {
        // Vocal band (300 Hz-3.4 kHz) masked by energy elsewhere?
        double vocalHeadroom = maskingHeadroomDb(s.psycho, 1000.0, -20.0);
        if (s.psycho.peakBandHz < 250.0 && vocalHeadroom < 0.0)
            add("masking-caution", 0.65,
                "low-frequency energy is masking the vocal band; a vocal "
                "spotlight look would fight the mix");
        if (s.psycho.roughness01 > 0.45) {
            char buf[160];
            std::snprintf(buf, sizeof buf,
                          "roughness %.2f around %.0f Hz AM; avoid fast "
                          "strobe-rate looks that compound it",
                          s.psycho.roughness01, s.psycho.roughnessHz);
            add("roughness-high", 0.6, buf);
        }
        if (s.psycho.sharpness > 1.8)
            add("sharpness-high", 0.55,
                "bright/sharp spectrum; favour warmer colour temperatures");
    }
    if (s.doseComputed && s.dosePercent > 50.0) {
        char buf[160];
        std::snprintf(buf, sizeof buf,
                      "assumed exposure is %.0f%% of the 85 dBA/8 h criterion; "
                      "flag for the operator", s.dosePercent);
        add("dose-caution", 0.8, buf);
    }
    if (out.empty())
        add("reactive-ok", 0.6,
            "no duplicate/masking/calibration concern; reactive looks are fine");
    std::sort(out.begin(), out.end(), [](const DirectorIntent9& a,
                                         const DirectorIntent9& b) {
        return a.confidence01 > b.confidence01;
    });
    return out;
}

std::string Session9::diagnosticsJson(const Session9Snapshot& s) const {
    std::string intents = "[";
    for (std::size_t i = 0; i < s.intents.size(); ++i) {
        if (i) intents += ",";
        intents += "\"" + s.intents[i].kind + "\"";
    }
    intents += "]";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "\"levelsDbFs\":{\"z\":%.2f,\"a\":%.2f,\"c\":%.2f},"
                  "\"silent\":%s,\"dosePercent\":%.1f",
                  s.levelDbFsZ, s.levelDbFsA, s.levelDbFsC,
                  s.silent ? "true" : "false", s.dosePercent);
    return "{\"fingerprint\":" + fingerprintJson(s.fingerprint) +
           ",\"match\":" + (s.matchComputed ? matchJson(s.match) : "null") +
           ",\"transfer\":" +
           (s.transferComputed ? transferJson(s.transfer) : "null") +
           ",\"psycho\":" + psychoJson(s.psycho) + "," + buf +
           ",\"intents\":" + intents + "}";
}

std::string Session9::explain(const Session9Snapshot& s) const {
    std::string out = "session9: ";
    out += s.silent ? "silent input" : "signal present";
    char buf[200];
    std::snprintf(buf, sizeof buf, ", levels Z/A/C %.1f/%.1f/%.1f dBFS",
                  s.levelDbFsZ, s.levelDbFsA, s.levelDbFsC);
    out += buf;
    if (s.matchComputed) out += "; " + explainMatch(s.match);
    if (s.transferComputed) out += "; " + explainTransfer(s.transfer);
    out += "; " + explainPsycho(s.psycho);
    if (!s.intents.empty()) out += "; top intent " + s.intents.front().kind +
                                   " (preview only)";
    return out;
}

} // namespace lumen::audio9

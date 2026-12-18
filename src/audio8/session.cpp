// LUMEN audio8 — session facade. See session.hpp.
#include "lumen/audio8/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio8 {

Session8Snapshot Session8::analyze(std::span<const float> mono, int sampleRate) const {
    Session8Snapshot snap;
    double peak = 0.0;
    for (float v : mono) peak = std::max(peak, std::abs(double(v)));
    snap.silent = mono.empty() || sampleRate <= 0 || peak < 1e-4;
    if (mono.empty() || sampleRate <= 0) {
        snap.intents = suggestIntents8(snap);
        return snap;
    }
    snap.feedback = analyzeFeedback(mono, sampleRate, cfg_.feedback);
    snap.ringOut = ringOutPlan(snap.feedback);
    snap.voice = analyzeVoice(mono, sampleRate, cfg_.vad);
    snap.hum = detectHum(mono, sampleRate);
    snap.clickCount = detectClicks(mono, sampleRate).size();
    snap.multiband = analyzeMultiband(mono, sampleRate);
    if (cfg_.computeRepair) {
        snap.repair = repairPreview(mono, sampleRate, cfg_.repair).report;
        snap.repairComputed = true;
    }
    snap.intents = suggestIntents8(snap);
    return snap;
}

std::vector<DirectorIntent8> suggestIntents8(const Session8Snapshot& snap) {
    std::vector<DirectorIntent8> out;
    auto add = [&](std::string kind, double conf, std::string reason) {
        out.push_back({std::move(kind), std::clamp(conf, 0.0, 1.0),
                       std::move(reason), true});
    };
    char buf[256];
    if (snap.silent) {
        add("hold-safe", 0.95, "silence: hold current look, no reactive moves");
        return out;
    }
    if (snap.feedback.valid && snap.feedback.risk01 >= 0.55) {
        std::snprintf(buf, sizeof buf,
                      "feedback %s (risk %.2f): freeze strobe/fast moves, warn "
                      "operator, preview ring-out notches",
                      snap.feedback.verdict.c_str(), snap.feedback.risk01);
        add("feedback-guard", snap.feedback.risk01, buf);
    } else if (snap.feedback.valid && snap.feedback.risk01 >= 0.35) {
        add("feedback-watch", snap.feedback.risk01,
            "persistent narrow peak: watch gain, avoid boosting that band");
    }
    if (!snap.ringOut.empty())
        add("ring-out-preview", 0.7,
            "bounded notch plan ready for operator approval (preview only)");
    if (snap.voice.label == "speech") {
        std::snprintf(buf, sizeof buf,
                      "speech detected (%.0f%%, %.1f syll/s): hold look, dim "
                      "movement, keep faces lit",
                      snap.voice.speechFraction01 * 100.0, snap.voice.syllableRate);
        add("speech-hold", 0.85, buf);
    } else if (snap.voice.label == "sustained-voice") {
        add("vocal-spotlight", 0.8,
            "sustained voiced signal with high HNR: favour vocal spotlight");
    }
    if (snap.voice.sibilance01 > 0.45)
        add("sibilance-tame", snap.voice.sibilance01,
            "HF sibilance high: preview de-esser, avoid harsh white flashes");
    if (snap.hum.baseHz > 0.0 && snap.hum.confidence01 > 0.25) {
        std::snprintf(buf, sizeof buf,
                      "%.0f Hz mains hum at %.1f dB rel RMS: check grounding, "
                      "preview notch cascade",
                      snap.hum.baseHz, snap.hum.levelDb);
        add("hum-caution", snap.hum.confidence01, buf);
    }
    if (snap.clickCount >= 3) {
        std::snprintf(buf, sizeof buf, "%zu clicks detected: preview click "
                                       "repair, check cables/interface clock",
                      snap.clickCount);
        add("click-repair-preview", 0.65, buf);
    }
    if (snap.multiband.valid && snap.multiband.balanceScore01 < 0.45 &&
        !snap.multiband.eq.empty())
        add("band-balance-preview", 0.6,
            "band balance far from pink target: preview bounded EQ suggestions");
    if (out.empty())
        add("reactive-ok", 0.7,
            "input clean: no feedback/voice/repair cautions, reactive looks OK");
    std::sort(out.begin(), out.end(),
              [](const DirectorIntent8& a, const DirectorIntent8& b) {
                  return a.confidence01 > b.confidence01;
              });
    return out;
}

std::string Session8::diagnosticsJson(const Session8Snapshot& snap) const {
    std::string out = "{\"silent\":";
    out += snap.silent ? "true" : "false";
    out += ",\"feedback\":" + feedbackJson(snap.feedback);
    out += ",\"voice\":" + voiceJson(snap.voice);
    out += ",\"multiband\":" + multibandJson(snap.multiband);
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  ",\"humBaseHz\":%.0f,\"humConfidence01\":%.3f,\"clickCount\":%zu,"
                  "\"ringOutNotches\":%zu,\"intents\":[",
                  snap.hum.baseHz, snap.hum.confidence01, snap.clickCount,
                  snap.ringOut.size());
    out += buf;
    for (std::size_t i = 0; i < snap.intents.size(); ++i) {
        std::snprintf(buf, sizeof buf,
                      "%s{\"kind\":\"%s\",\"confidence01\":%.3f,\"previewOnly\":true}",
                      i ? "," : "", snap.intents[i].kind.c_str(),
                      snap.intents[i].confidence01);
        out += buf;
    }
    out += "]}";
    return out;
}

std::string Session8::explain(const Session8Snapshot& snap) const {
    std::string out = explainFeedback(snap.feedback) + "\n" +
                      explainVoice(snap.voice) + "\n" +
                      explainMultiband(snap.multiband);
    if (snap.repairComputed) out += "\n" + explainRepair(snap.repair);
    out += "\nintents:";
    for (const auto& i : snap.intents) out += " " + i.kind;
    return out;
}

} // namespace lumen::audio8

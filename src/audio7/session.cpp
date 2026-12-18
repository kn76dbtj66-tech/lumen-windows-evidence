// LUMEN audio7 — session facade + preview-only Director intents.
#include "lumen/audio7/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio7 {
namespace {
double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
std::string num(double v) { char b[64]; std::snprintf(b, sizeof b, "%.4g", v); return b; }
} // namespace

Session7Snapshot Session7::analyze(std::span<const float> mono, int sampleRate) const {
    Session7Snapshot snap;
    if (sampleRate <= 0 || mono.empty()) {
        snap.intents = suggestIntents7(snap);
        return snap;
    }
    double peak = 0;
    for (float s : mono) peak = std::max(peak, double(std::abs(s)));
    snap.silent = peak < 1e-3;
    auto frames = smoothPitchTrack(trackPitch(mono, sampleRate, cfg_.pitch));
    snap.pitch = summarizePitch(frames);
    snap.drums = detectDrumOnsets(mono, sampleRate);
    if (cfg_.bpm > 0) {
        snap.groove = analyzeGroove(snap.drums, cfg_.bpm, cfg_.firstBeatSec);
        snap.steps = quantizeToSteps(snap.drums, cfg_.bpm, cfg_.firstBeatSec);
    }
    snap.dynamics = analyzeDynamics(mono, sampleRate);
    snap.envelope = analyzeEnvelope(mono, sampleRate);
    snap.gate = suggestGate(snap.dynamics);
    snap.compressor = suggestCompressor(snap.dynamics, snap.envelope);
    snap.timeline = activityTimeline(mono, sampleRate);
    snap.arrangement = analyzeArrangement(snap.timeline);
    snap.loop = findBestLoop(snap.timeline);
    snap.forecast = forecastEnergy(snap.timeline);
    snap.intents = suggestIntents7(snap);
    return snap;
}

std::vector<DirectorIntent7> suggestIntents7(const Session7Snapshot& snap) {
    std::vector<DirectorIntent7> out;
    auto add = [&](const char* kind, double conf, const std::string& reason) {
        out.push_back({kind, clampd(conf, 0, 1), reason, true});
    };
    if (snap.silent) {
        add("hold-safe", 0.95, "Silence: hold the current look, no new cues.");
        return out;
    }
    if (snap.pitch.voicedFraction01 > 0.35 && !snap.pitch.notes.empty())
        add("vocal-follow", 0.5 + 0.5 * snap.pitch.voicedFraction01,
            "Voiced pitch line present: follow melody with a soft key light.");
    if (snap.pitch.vibrato.present)
        add("vibrato-shimmer", snap.pitch.vibrato.confidence01,
            "Vibrato detected: gentle intensity shimmer at the vibrato rate.");
    if (snap.groove.valid && snap.groove.swingRatio > 0.56)
        add("groove-lock", 0.8, "Swung groove: offset chase steps to the swing ratio.");
    else if (snap.drums.size() >= 4)
        add("beat-chase", 0.65, "Regular drum onsets: chase on the step grid.");
    if (snap.arrangement.dropTimeSec >= 0)
        add("drop-anticipation", clampd(snap.arrangement.dropRiseDb / 18.0, 0.3, 0.95),
            "Energy drop detected: pre-arm a full-rig hit at the drop.");
    if (snap.forecast.direction == "building" && snap.forecast.confidence01 > 0.5)
        add("build-ramp", snap.forecast.confidence01,
            "Energy building: ramp intensity with the forecast slope.");
    if (snap.dynamics.crestDb > 16.0 || snap.dynamics.peakDb > -0.5)
        add("dynamics-protect", 0.7,
            "Hot/high-crest signal: suggest limiter ceiling to the operator.");
    if (std::abs(snap.pitch.tuningCents) > 25.0 && snap.pitch.voicedFraction01 > 0.2)
        add("tuning-caution", 0.6,
            "Ensemble tuning offset is large: avoid pitch-mapped colours.");
    std::sort(out.begin(), out.end(),
              [](const DirectorIntent7& a, const DirectorIntent7& b) {
                  return a.confidence01 > b.confidence01;
              });
    return out;
}

std::string Session7::diagnosticsJson(const Session7Snapshot& s) const {
    std::string j = "{\"silent\":";
    j += s.silent ? "true" : "false";
    j += ",\"voicedFraction\":" + num(s.pitch.voicedFraction01);
    j += ",\"medianHz\":" + num(s.pitch.medianHz);
    j += ",\"tuningCents\":" + num(s.pitch.tuningCents);
    j += ",\"pitchNotes\":" + std::to_string(s.pitch.notes.size());
    j += ",\"vibrato\":" + std::string(s.pitch.vibrato.present ? "true" : "false");
    j += ",\"drumOnsets\":" + std::to_string(s.drums.size());
    j += ",\"swingRatio\":" + num(s.groove.swingRatio);
    j += ",\"syncopation\":" + num(s.groove.syncopation01);
    j += ",\"crestDb\":" + num(s.dynamics.crestDb);
    j += ",\"peakDb\":" + num(s.dynamics.peakDb);
    j += ",\"dropTimeSec\":" + num(s.arrangement.dropTimeSec);
    j += ",\"loopScore\":" + num(s.loop.score01);
    j += ",\"forecast\":\"" + s.forecast.direction + "\"";
    j += ",\"intents\":[";
    for (std::size_t i = 0; i < s.intents.size(); ++i) {
        if (i) j += ",";
        j += "{\"kind\":\"" + s.intents[i].kind +
             "\",\"confidence\":" + num(s.intents[i].confidence01) +
             ",\"previewOnly\":true}";
    }
    j += "]}";
    return j;
}

std::string Session7::explain(const Session7Snapshot& s) const {
    std::string out = explainPitch(s.pitch) + " " +
                      explainGroove(s.groove, s.drums) + " " +
                      explainDynamics(s.dynamics, s.envelope) + " " +
                      explainArrangement(s.arrangement, s.loop);
    if (!s.intents.empty())
        out += " Top intent (preview only): " + s.intents.front().kind + ".";
    return out;
}

} // namespace lumen::audio7

// LUMEN audio14 session facade + ranked preview-only intents.
#include "lumen/audio14/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio14 {

Session14Report Session14::analyze(std::span<const float> mono) const {
    Session14Report r;
    r.sampleRate = sampleRate_;
    r.samples = mono.size();
    auto add = [&](std::string kind, double conf, std::string why) {
        r.intents.push_back({std::move(kind), std::clamp(conf, 0.0, 1.0),
                             std::move(why), true});
    };
    if (mono.size() < 512 || sampleRate_ <= 0) {
        add("hold-safe", 0.95, "Need >=512 samples and a valid sample rate.");
        r.diagnosticsJson = "{\"previewOnly\":true,\"valid\":false}";
        return r;
    }
    double ss = 0.0;
    for (float v : mono) {
        ss += double(v) * v;
        r.peak = std::max(r.peak, double(std::abs(v)));
    }
    r.rms = std::sqrt(ss / double(mono.size()));
    const bool silent = r.rms < 1e-6;

    // Bounded analysis window (first 4 s) keeps the facade predictable.
    std::size_t cap = std::min<std::size_t>(mono.size(),
                                            std::size_t(sampleRate_) * 4);
    auto win = mono.first(cap);
    auto frames = analyzeFrames(win, sampleRate_, 2048, 512, 24, -50.0);
    r.tracks = trackPartials(frames, 100.0, 3);
    if (r.tracks.size() > 16) r.tracks.resize(16);
    // LPC on a central 4096-sample slice (stationarity assumption).
    std::size_t lpcLen = std::min<std::size_t>(win.size(), 4096);
    std::size_t lpcStart = (win.size() - lpcLen) / 2;
    r.lpc = lpcAnalyze(win.subspan(lpcStart, lpcLen), 18, 0.97);
    r.formants = lpcFormants(r.lpc, sampleRate_, 4);
    GammatoneSpec gs;
    gs.channels = 24;
    gs.fMinHz = 80;
    gs.fMaxHz = 10000;
    r.gammatone = gammatoneFilterbank(win, sampleRate_, gs);
    r.mfcc = computeMfcc(win, sampleRate_);
    auto spec = stft(win, sampleRate_, 1024, 512);
    r.nmf = nmfDecompose(spec.magnitude, 4, 60);
    r.valid = !silent;

    bool risk = false;
    if (silent) {
        add("hold-safe", 0.95, "Input silent; hold current look.");
        risk = true;
    }
    if (r.peak > 0.999) {
        add("clipping-risk", 0.9,
            "Peak at full scale; check input gain before reacting.");
        risk = true;
    }
    std::size_t stableTracks = 0;
    for (const auto& t : r.tracks)
        if (t.freqStdCents < 20.0 && t.length() >= 20) ++stableTracks;
    if (!silent && stableTracks >= 2) {
        char b[192];
        std::snprintf(b, sizeof b,
                      "%zu stable partial track(s), strongest %.0f Hz; "
                      "tonal-reactive looks are safe to preview.",
                      stableTracks, r.tracks[0].meanFreqHz);
        add("tonal-partials", 0.8, b);
    }
    if (!silent && r.lpc.predictionGainDb > 12.0 &&
        r.formants.size() >= 2) {
        char b[192];
        std::snprintf(b, sizeof b,
                      "LPC prediction gain %.1f dB with %zu formant "
                      "candidate(s) (first %.0f Hz); voice-like source.",
                      r.lpc.predictionGainDb, r.formants.size(),
                      r.formants[0].freqHz);
        add("formant-rich", 0.7, b);
    }
    if (!silent && r.lpc.predictionGainDb < 3.0 && stableTracks == 0) {
        add("broadband-noise", 0.65,
            "Low LPC prediction gain and no stable partials; treat as "
            "noise/percussion bed, avoid pitch-following looks.");
    }
    if (!silent && r.nmf.valid && r.nmf.finalRelativeError < 0.35) {
        char b[192];
        std::snprintf(b, sizeof b,
                      "4-component NMF explains the spectrogram "
                      "(rel. error %.2f); component previews available.",
                      r.nmf.finalRelativeError);
        add("structured-components", 0.6, b);
    }
    if (!risk && !silent)
        add("reactive-ok", 0.75,
            "No clipping/silence risk; reactive preview intents allowed.");
    if (r.intents.empty())
        add("hold-safe", 0.6, "No confident reading; hold current look.");

    char head[256];
    std::snprintf(head, sizeof head,
                  "{\"previewOnly\":true,\"valid\":%s,\"rms\":%.6g,"
                  "\"peak\":%.6g,\"tracks\":%zu,",
                  r.valid ? "true" : "false", r.rms, r.peak,
                  r.tracks.size());
    r.diagnosticsJson = std::string(head) +
        "\"lpc\":" + lpcToJson(r.lpc, r.formants) +
        ",\"gammatone\":" + gammatoneToJson(r.gammatone) +
        ",\"mfcc\":" + mfccToJson(r.mfcc) +
        ",\"nmf\":" + nmfToJson(r.nmf) + "}";
    return r;
}

std::string Session14::explain(const Session14Report& r) const {
    std::string s = "audio14: " + std::to_string(r.samples) +
        " sample(s) @ " + std::to_string(r.sampleRate) + " Hz, RMS " +
        std::to_string(r.rms) + ". " +
        explainModel(r.tracks, r.lpc, r.formants) + " " +
        explainAuditory(r.gammatone, r.mfcc) + " " + explainNmf(r.nmf) +
        " Intents:";
    for (const auto& i : r.intents)
        s += " [" + i.kind + "] " + i.rationale;
    return s;
}

}  // namespace lumen::audio14

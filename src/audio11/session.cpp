#include "lumen/audio11/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
namespace lumen::audio11 {
Session11Snapshot Session11::analyze(std::span<const float> left, std::span<const float> right,
                                     int sampleRate) const {
    Session11Snapshot s;
    std::size_t n = std::min(left.size(), right.size());
    if (n == 0 || sampleRate <= 0) { s.intents = suggestIntents11(s); return s; }
    std::vector<float> mono(n);
    for (std::size_t i = 0; i < n; ++i)
        mono[i] = float(0.5 * ((std::isfinite(left[i]) ? left[i] : 0.0f) +
                               (std::isfinite(right[i]) ? right[i] : 0.0f)));
    s.peakDbFs = std::max(peakDbFs(left.first(n)), peakDbFs(right.first(n)));
    s.rmsDbFs = rmsDbFs(mono);
    s.truePeakDb = std::max(truePeakDb(left.first(n)), truePeakDb(right.first(n)));
    s.correlation = stereoCorrelation(left.first(n), right.first(n));
    s.dominantFreqHz = dominantFreq(mono, sampleRate);
    s.silent = s.peakDbFs < -60.0;
    if (cfg_.analyzeSeparation && !s.silent && n >= 4096) {
        std::size_t cap = std::min(n, std::size_t(sampleRate) * 2);
        auto h = hpss(std::span<const float>(mono.data(), cap), sampleRate);
        if (h.valid) { s.separationComputed = true; s.harmonicEnergyRatio01 = h.harmonicEnergyRatio01; }
    }
    if (cfg_.renderMasterPreview && !s.silent) {
        s.master = renderMaster(left.first(n), right.first(n), sampleRate, cfg_.master);
        s.masterComputed = s.master.valid;
    }
    s.intents = suggestIntents11(s);
    return s;
}
std::vector<DirectorIntent11> suggestIntents11(const Session11Snapshot& s) {
    std::vector<DirectorIntent11> out;
    auto add = [&](const char* kind, double conf, const std::string& reason) {
        out.push_back({kind, std::clamp(conf, 0.0, 1.0), reason, true});
    };
    if (s.silent) {
        add("hold-safe", 0.95, "Silence or near-silence: hold current look.");
        return out;
    }
    if (s.truePeakDb > -0.3)
        add("true-peak-risk", 0.9, "Inter-sample peak near/over 0 dBTP: limiter preview advised.");
    if (s.correlation > 0.95)
        add("narrow-mono", 0.8, "L/R almost identical: mono-compatible, width preview possible.");
    else if (s.correlation < 0.2)
        add("wide-stereo", 0.75, "Low L/R correlation: wide/ambient field, check mono fold-down.");
    if (s.separationComputed) {
        if (s.harmonicEnergyRatio01 < 0.35)
            add("percussive-dominant", 0.8, "Percussive energy dominates: beat-reactive accents fit.");
        else if (s.harmonicEnergyRatio01 > 0.75)
            add("harmonic-dominant", 0.8, "Harmonic energy dominates: slow colour washes fit.");
    }
    if (s.masterComputed)
        add("master-preview", 0.7, explainMaster(s.master));
    if (out.empty())
        add("reactive-ok", 0.7, "Levels, width and balance look reactive-safe.");
    std::sort(out.begin(), out.end(),
              [](const DirectorIntent11& a, const DirectorIntent11& b) { return a.confidence01 > b.confidence01; });
    return out;
}
std::string Session11::diagnosticsJson(const Session11Snapshot& s) const {
    std::string intents = "[";
    for (std::size_t i = 0; i < s.intents.size(); ++i) {
        char b[160];
        std::snprintf(b, sizeof b, "%s{\"kind\":\"%s\",\"confidence\":%.3f,\"previewOnly\":true}",
                      i ? "," : "", s.intents[i].kind.c_str(), s.intents[i].confidence01);
        intents += b;
    }
    intents += "]";
    char buf[512];
    std::snprintf(buf, sizeof buf,
        "{\"silent\":%s,\"peakDbFs\":%.2f,\"rmsDbFs\":%.2f,\"truePeakDb\":%.2f,"
        "\"correlation\":%.3f,\"dominantFreqHz\":%.1f,\"harmonicRatio\":%.3f,"
        "\"separationComputed\":%s,\"masterComputed\":%s,\"intents\":%s}",
        s.silent ? "true" : "false", s.peakDbFs, s.rmsDbFs, s.truePeakDb, s.correlation,
        s.dominantFreqHz, s.harmonicEnergyRatio01,
        s.separationComputed ? "true" : "false", s.masterComputed ? "true" : "false",
        intents.c_str());
    return buf;
}
std::string Session11::explain(const Session11Snapshot& s) const {
    if (s.silent) return "Silent input: hold-safe.";
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "Peak %.1f dBFS (true %.1f dBTP), RMS %.1f dBFS, correlation %.2f, dominant %.0f Hz%s. Top intent: %s.",
        s.peakDbFs, s.truePeakDb, s.rmsDbFs, s.correlation, s.dominantFreqHz,
        s.separationComputed ? "" : " (separation skipped)",
        s.intents.empty() ? "none" : s.intents.front().kind.c_str());
    return buf;
}
} // namespace lumen::audio11

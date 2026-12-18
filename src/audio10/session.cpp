// LUMEN audio10 session facade. See session.hpp.
#include "lumen/audio10/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio10 {
namespace {
double dbOf(double lin) { return lin > 1e-12 ? 20 * std::log10(lin) : -120.0; }
} // namespace

Session10Snapshot Session10::analyze(std::span<const float> left,
                                     std::span<const float> right, int sr,
                                     std::span<const float> reference,
                                     std::span<const float> farEnd) const {
    Session10Snapshot snap;
    if (left.empty() || sr <= 0) {
        snap.intents = suggestIntents10(snap);
        return snap;
    }
    std::size_t n = std::max(left.size(), right.size());
    std::vector<float> mono(n, 0.0f);
    double peak = 0, power = 0, midP = 0, sideP = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double l = i < left.size() && std::isfinite(left[i]) ? left[i] : 0.0;
        double r = i < right.size() && std::isfinite(right[i]) ? right[i] : 0.0;
        mono[i] = float(0.5 * (l + r));
        peak = std::max({peak, std::abs(l), std::abs(r)});
        power += mono[i] * double(mono[i]);
        double mid = 0.5 * (l + r), side = 0.5 * (l - r);
        midP += mid * mid; sideP += side * side;
    }
    snap.peakDbFs = dbOf(peak);
    snap.rmsDbFs = dbOf(std::sqrt(power / double(n)));
    snap.silent = snap.rmsDbFs < -70.0;
    snap.stereoWidth01 = (midP + sideP) > 0 ? sideP / (midP + sideP) : 0.0;
    // FOA field from the stereo pair at +/-30 deg -> DOA/diffuseness.
    FoaBuffer field = foaEncode(left, 30.0, 0.0);
    foaAdd(field, right, -30.0, 0.0);
    snap.doa = foaDirectionOfArrival(field);
    if (!reference.empty()) {
        snap.quality = compareSignals(reference, mono, sr);
        snap.qualityComputed = snap.quality.valid;
    }
    if (!farEnd.empty()) {
        snap.echo = cancelEcho(farEnd, mono, cfg_.echoTaps);
        snap.echoComputed = snap.echo.valid;
    }
    if (cfg_.renderEffects) {
        snap.chain = renderChain(left, right, sr, cfg_.chain);
        snap.chainComputed = snap.chain.valid;
    }
    snap.intents = suggestIntents10(snap);
    return snap;
}

std::vector<DirectorIntent10> suggestIntents10(const Session10Snapshot& s) {
    std::vector<DirectorIntent10> out;
    auto add = [&](const char* kind, double conf, std::string reason) {
        out.push_back({kind, std::min(1.0, std::max(0.0, conf)),
                       std::move(reason), true});
    };
    if (s.silent) {
        add("hold-safe", 0.95, "input silent: hold a safe house look");
        return out;
    }
    if (s.peakDbFs > -0.5)
        add("clipping-risk", 0.9, "peak near full scale; check gain staging");
    if (s.echoComputed && s.echo.erleDb < 10.0)
        add("echo-residual", 0.75,
            "echo canceller ERLE below 10 dB; residual echo may colour "
            "reactive analysis");
    if (s.qualityComputed && (s.quality.verdict == "poor" ||
                              s.quality.verdict == "bad"))
        add("quality-poor", 0.8,
            "test signal diverges from reference (SI-SDR low)");
    if (s.doa.valid && s.doa.diffuseness01 > 0.7)
        add("diffuse-field", 0.65,
            "sound field is diffuse; wide washes suit better than "
            "localised beams");
    if (s.stereoWidth01 < 0.02)
        add("narrow-mono", 0.6,
            "near-mono image; stereo-reactive looks will barely move");
    if (s.chainComputed && !s.chain.stages.empty())
        add("effects-preview", 0.55,
            "effects chain preview rendered for operator audition");
    if (out.empty())
        add("reactive-ok", 0.6, "signal healthy for reactive lighting");
    std::sort(out.begin(), out.end(),
              [](const DirectorIntent10& a, const DirectorIntent10& b) {
                  return a.confidence01 > b.confidence01;
              });
    return out;
}

std::string Session10::diagnosticsJson(const Session10Snapshot& s) const {
    char buf[640];
    std::snprintf(buf, sizeof buf,
        "{\"silent\":%s,\"peakDbFs\":%.2f,\"rmsDbFs\":%.2f,"
        "\"stereoWidth01\":%.3f,\"doa\":%s,\"qualityComputed\":%s,"
        "\"echoComputed\":%s,\"chainComputed\":%s,\"intents\":[",
        s.silent ? "true" : "false", s.peakDbFs, s.rmsDbFs,
        s.stereoWidth01, doaJson(s.doa).c_str(),
        s.qualityComputed ? "true" : "false",
        s.echoComputed ? "true" : "false",
        s.chainComputed ? "true" : "false");
    std::string out = buf;
    for (std::size_t i = 0; i < s.intents.size(); ++i) {
        char ib[192];
        std::snprintf(ib, sizeof ib,
            "%s{\"kind\":\"%s\",\"confidence01\":%.2f,\"previewOnly\":true}",
            i ? "," : "", s.intents[i].kind.c_str(),
            s.intents[i].confidence01);
        out += ib;
    }
    out += "]}";
    return out;
}
std::string Session10::explain(const Session10Snapshot& s) const {
    char buf[384];
    std::snprintf(buf, sizeof buf,
        "session10: %s, peak %.1f dBFS, RMS %.1f dBFS, width %.2f, %s; "
        "%zu intent(s)%s",
        s.silent ? "silent" : "signal present", s.peakDbFs, s.rmsDbFs,
        s.stereoWidth01, explainDoa(s.doa).c_str(), s.intents.size(),
        s.intents.empty() ? "" : (", top: " + s.intents[0].kind).c_str());
    return buf;
}

} // namespace lumen::audio10

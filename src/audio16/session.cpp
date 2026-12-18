// LUMEN audio16 — session facade.
#include "lumen/audio16/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio16 {

Session16Report Session16::analyze(std::span<const float> mono) const {
    Session16Report r;
    r.sampleRate = sampleRate_;
    if (sampleRate_ <= 0 || mono.empty()) {
        r.diagnosticsJson = "{\"valid\":false}";
        r.intents.push_back({"hold-safe", 1.0,
                             "no usable audio input; hold current look", true});
        return r;
    }
    const std::size_t cap = std::size_t(sampleRate_) * 4;
    const std::span<const float> x = mono.first(std::min(mono.size(), cap));
    r.samples = x.size();
    double e = 0.0;
    for (float v : x) {
        e += double(v) * v;
        r.peak = std::max(r.peak, double(std::abs(v)));
    }
    r.rms = std::sqrt(e / double(x.size()));
    const bool silent = r.rms < 1e-5;
    const bool clipping = r.peak >= 0.999;
    const bool tooShort = x.size() < std::size_t(sampleRate_) / 10;

    constexpr std::size_t kFrame = 1024;
    for (std::size_t off = 0; off + kFrame <= x.size(); off += kFrame) {
        double fe = 0.0;
        for (std::size_t i = off; i < off + kFrame; ++i)
            fe += double(x[i]) * x[i];
        const double frms = std::sqrt(fe / double(kFrame));
        r.frameDb.push_back(20.0 * std::log10(frms + 1e-9));
    }
    const double frameSec = double(kFrame) / sampleRate_;
    if (r.frameDb.size() >= 4) {
        const RtsResult smooth = rtsSmoother(r.frameDb, 0.25, 1.0,
                                             r.frameDb.front(), 4.0);
        if (smooth.valid) r.smoothedDb = smooth.smoothed;
        const CusumResult cusum = cusumDetect(r.frameDb, 2.0, 8);
        if (cusum.valid)
            for (std::size_t cp : cusum.changepoints)
                r.changepointSec.push_back(double(cp) * frameSec);
        std::vector<double> times(r.frameDb.size());
        for (std::size_t i = 0; i < times.size(); ++i)
            times[i] = double(i) * frameSec;
        const RobustLine16 trend = theilSen(times, r.frameDb);
        if (trend.valid) r.trendDbPerSec = trend.slope;
        // Quiet/mid/loud Markov chain, thresholds +-6 dB around median.
        const double med = median16(r.frameDb);
        std::vector<int> labels;
        labels.reserve(r.frameDb.size());
        for (double db : r.frameDb)
            labels.push_back(db < med - 6.0 ? 0 : db > med + 6.0 ? 2 : 1);
        r.dynamics = markovFromSequence(labels, 3, 0.5);
    }
    {  // Preview allocation: budget 8 over 8 segments, cap 2 each,
       // gain = segment RMS (louder segments earn more, with diminishing
       // log returns so quiet segments are not starved entirely).
        constexpr int kSegments = 8;
        std::vector<double> gains(kSegments, 0.0), caps(kSegments, 2.0);
        for (int s = 0; s < kSegments; ++s) {
            const std::size_t lo = x.size() * std::size_t(s) / kSegments;
            const std::size_t hi = x.size() * std::size_t(s + 1) / kSegments;
            double se = 0.0;
            for (std::size_t i = lo; i < hi; ++i) se += double(x[i]) * x[i];
            gains[std::size_t(s)] =
                hi > lo ? std::sqrt(se / double(hi - lo)) : 0.0;
        }
        r.allocation = waterFilling(gains, 8.0, caps);
    }

    auto add = [&](const char* kind, double conf, const std::string& why) {
        r.intents.push_back({kind, std::clamp(conf, 0.0, 1.0), why, true});
    };
    if (silent || tooShort)
        add("hold-safe", 1.0,
            silent ? "input is silent; hold current look"
                   : "input too short to judge; hold current look");
    if (clipping)
        add("clipping-risk", 0.95,
            "peak at full scale; suggest gain reduction before reacting");
    if (!silent && r.trendDbPerSec > 1.5)
        add("level-rising", std::min(0.9, 0.45 + 0.08 * r.trendDbPerSec),
            "robust level trend is rising; plan a build");
    else if (!silent && r.trendDbPerSec < -1.5)
        add("level-falling",
            std::min(0.9, 0.45 - 0.08 * r.trendDbPerSec),
            "robust level trend is falling; plan a release");
    if (!r.changepointSec.empty())
        add("section-change",
            std::min(0.9, 0.55 + 0.1 * double(r.changepointSec.size())),
            "CUSUM found level change-point(s); candidate section "
            "boundaries for look changes");
    if (!silent && r.dynamics.valid) {
        if (r.dynamics.entropyRateBits < 0.6)
            add("predictable-dynamics", 0.75,
                "quiet/mid/loud sequence is predictable; pre-programmed "
                "looks will track well");
        else if (r.dynamics.entropyRateBits > 1.2)
            add("unpredictable-dynamics", 0.7,
                "level state changes are near-random; prefer reactive, "
                "smoothed looks over fixed cues");
    }
    if (!silent && !clipping && !tooShort)
        add("reactive-ok", 0.75,
            "clean level and usable length; audio-reactive looks are safe");
    std::stable_sort(r.intents.begin(), r.intents.end(),
                     [](const DirectorIntent16& a, const DirectorIntent16& b) {
                         const bool aHold = a.kind == "hold-safe";
                         const bool bHold = b.kind == "hold-safe";
                         if (aHold != bHold) return aHold;
                         return a.confidence01 > b.confidence01;
                     });

    r.valid = true;
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"sampleRate\":%d,\"samples\":%zu,"
                  "\"rms\":%.6f,\"peak\":%.6f,\"frames\":%zu,"
                  "\"changepoints\":%zu,\"trendDbPerSec\":%.4f,"
                  "\"entropyRateBits\":%.4f,\"allocationUsed\":%.4f,"
                  "\"intents\":%zu}",
                  sampleRate_, r.samples, r.rms, r.peak, r.frameDb.size(),
                  r.changepointSec.size(), r.trendDbPerSec,
                  r.dynamics.entropyRateBits, r.allocation.used,
                  r.intents.size());
    r.diagnosticsJson = buf;
    return r;
}

std::string Session16::explain(const Session16Report& r) const {
    if (!r.valid) return "session16: no usable audio; hold-safe";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "session16: %.2f s rms %.4f peak %.3f, trend %+.2f "
                  "dB/s, %zu change-point(s), dynamics entropy %.2f "
                  "bits/frame; top intent %s (preview)",
                  double(r.samples) / std::max(1, r.sampleRate), r.rms,
                  r.peak, r.trendDbPerSec, r.changepointSec.size(),
                  r.dynamics.entropyRateBits,
                  r.intents.empty() ? "none" : r.intents[0].kind.c_str());
    return buf;
}

}  // namespace lumen::audio16

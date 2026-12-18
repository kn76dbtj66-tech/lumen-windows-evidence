// LUMEN audio17 — session facade implementation.
#include "lumen/audio17/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio17 {
namespace {
void addIntent(Session17Report& r, const char* kind, double conf,
               std::string why) {
    DirectorIntent17 i;
    i.kind = kind;
    i.confidence01 = std::clamp(conf, 0.0, 1.0);
    i.rationale = std::move(why);
    i.previewOnly = true;
    r.intents.push_back(std::move(i));
}
}  // namespace

Session17Report Session17::analyze(std::span<const float> mono) const {
    Session17Report r;
    r.sampleRate = sampleRate_;
    if (sampleRate_ <= 0 || mono.size() < 2048) {
        addIntent(r, "hold-safe", 1.0, "Too little audio to analyse.");
        r.diagnosticsJson = "{\"valid\":false,\"reason\":\"short-input\"}";
        return r;
    }
    const std::size_t cap = std::min<std::size_t>(
        mono.size(), std::size_t(sampleRate_) * 4);
    r.samples = cap;
    std::vector<double> x(cap);
    double sumSq = 0.0;
    for (std::size_t i = 0; i < cap; ++i) {
        x[i] = mono[i];
        sumSq += x[i] * x[i];
        r.peak = std::max(r.peak, std::abs(x[i]));
    }
    r.rms = std::sqrt(sumSq / double(cap));

    const std::size_t frame = 1024;
    for (std::size_t s = 0; s + frame <= cap; s += frame) {
        double ss = 0.0;
        for (std::size_t i = s; i < s + frame; ++i) ss += x[i] * x[i];
        double frms = std::sqrt(ss / double(frame));
        r.frameDb.push_back(20.0 * std::log10(std::max(frms, 1e-9)));
    }
    if (r.frameDb.size() < 4) {
        addIntent(r, "hold-safe", 1.0, "Too few frames.");
        r.diagnosticsJson = "{\"valid\":false,\"reason\":\"few-frames\"}";
        return r;
    }
    r.valid = true;

    r.spectrum = welchPsd17(x, sampleRate_, 1024, 0.5);

    // Cepstrum on the loudest 4096-sample window (or whole signal).
    std::size_t win = std::min<std::size_t>(cap, 4096);
    std::size_t bestStart = 0;
    double bestEnergy = -1.0;
    for (std::size_t s = 0; s + win <= cap; s += 1024) {
        double e = 0.0;
        for (std::size_t i = s; i < s + win; ++i) e += x[i] * x[i];
        if (e > bestEnergy) { bestEnergy = e; bestStart = s; }
    }
    r.cepstrum = realCepstrum17(
        std::span<const double>(x.data() + bestStart, win), sampleRate_);

    // Spline envelope (32 points) + Savitzky-Golay smoothed level.
    std::vector<double> frameT(r.frameDb.size());
    for (std::size_t i = 0; i < frameT.size(); ++i) frameT[i] = double(i);
    r.envelopeDb = splineResample17(frameT, r.frameDb, 32);
    auto sg = savitzkyGolay17(r.frameDb, 7, 3, 0);
    if (sg.valid) r.smoothedDb = sg.values;

    // MI between level and its change.
    std::vector<double> level(r.frameDb.begin() + 1, r.frameDb.end());
    std::vector<double> delta;
    for (std::size_t i = 1; i < r.frameDb.size(); ++i)
        delta.push_back(r.frameDb[i] - r.frameDb[i - 1]);
    r.levelChangeMi = mutualInformation17(level, delta, 8);

    // Simulated PID level ride: first-order plant, gain applied to the
    // measured frame level, target -14 dB. Preview trajectory only.
    {
        PidSpec17 spec;
        spec.kp = 0.6; spec.ki = 1.2; spec.kd = 0.02;
        spec.dt = double(frame) / sampleRate_;
        spec.outMin = -12.0; spec.outMax = 12.0;
        PidController17 pid(spec);
        double gain = 0.0;
        std::vector<double> t, corrected;
        for (std::size_t i = 0; i < r.frameDb.size(); ++i) {
            double meas = r.frameDb[i] + gain;
            double cmd = pid.step(r.targetDb, meas);
            gain += 0.5 * (cmd - gain);  // actuator lag
            r.rideGainDb.push_back(gain);
            t.push_back(double(i) * spec.dt);
            corrected.push_back(r.frameDb[i] + gain);
        }
        // Metrics against a synthetic step from first corrected level.
        r.rideMetrics = stepMetrics17(t, corrected, r.targetDb);
    }

    const bool silent = r.rms < 1e-4;
    if (silent) {
        addIntent(r, "hold-safe", 0.95, "Near-silence; hold current look.");
    } else {
        if (r.peak > 0.98)
            addIntent(r, "clipping-risk", 0.9,
                      "Peak near full scale; suggest gain reduction.");
        if (r.spectrum.valid && r.spectrum.spectralFlatness < 0.05)
            addIntent(r, "dominant-tone", 0.85,
                      "Narrowband spectrum; colour-lock to dominant tone.");
        if (r.spectrum.valid && r.spectrum.spectralFlatness > 0.4)
            addIntent(r, "broadband", 0.7,
                      "Flat spectrum; noise-like content, widen reactive band.");
        if (r.cepstrum.valid && r.cepstrum.peakValue > 0.04)
            addIntent(r, "pitched-content", 0.75,
                      "Cepstral periodicity suggests pitched content.");
        double meanDb = 0.0;
        for (double v : r.frameDb) meanDb += v;
        meanDb /= double(r.frameDb.size());
        if (std::abs(meanDb - r.targetDb) > 6.0)
            addIntent(r, "level-ride-preview", 0.65,
                      "Mean level far from target; PID ride preview ready.");
        if (r.intents.empty())
            addIntent(r, "reactive-ok", 0.6,
                      "Level and spectrum nominal for reactive mapping.");
    }
    std::stable_sort(r.intents.begin(), r.intents.end(),
                     [](const DirectorIntent17& a, const DirectorIntent17& b) {
                         if (a.kind == "hold-safe") return true;
                         if (b.kind == "hold-safe") return false;
                         return a.confidence01 > b.confidence01;
                     });

    char buf[1024];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"sampleRate\":%d,\"samples\":%zu,"
                  "\"rms\":%.6f,\"peak\":%.4f,\"frames\":%zu,"
                  "\"spectrum\":%s,\"cepstrum\":%s,\"levelChangeMi\":%s,"
                  "\"intents\":%zu}",
                  r.sampleRate, r.samples, r.rms, r.peak, r.frameDb.size(),
                  welchJson17(r.spectrum).c_str(),
                  cepstrumJson17(r.cepstrum).c_str(),
                  miJson17(r.levelChangeMi).c_str(), r.intents.size());
    r.diagnosticsJson = buf;
    return r;
}

std::string Session17::explain(const Session17Report& r) const {
    if (!r.valid) return "Session17: insufficient audio, holding safe.";
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "Session17: RMS %.4f peak %.3f, Welch peak %.1f Hz "
                  "(flatness %.3f), cepstral f0 %.1f Hz, %zu preview "
                  "intent(s), top: %s.",
                  r.rms, r.peak, r.spectrum.peakFreqHz,
                  r.spectrum.spectralFlatness, r.cepstrum.estimatedF0Hz,
                  r.intents.size(),
                  r.intents.empty() ? "none" : r.intents.front().kind.c_str());
    return buf;
}

}  // namespace lumen::audio17

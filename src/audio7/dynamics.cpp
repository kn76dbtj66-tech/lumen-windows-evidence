// LUMEN audio7 — envelope/ADSR, dynamics curve, gate/comp suggestions,
// ducking + limiter simulation (preview copies only).
#include "lumen/audio7/dynamics.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio7 {
namespace {
double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
double toDb(double lin) { return lin > 1e-6 ? 20.0 * std::log10(lin) : -120.0; }
double percentile(std::vector<double> v, double p) {
    if (v.empty()) return -120.0;
    std::sort(v.begin(), v.end());
    const double idx = clampd(p, 0, 1) * double(v.size() - 1);
    const std::size_t lo = std::size_t(std::floor(idx));
    const std::size_t hi = std::min(v.size() - 1, lo + 1);
    return v[lo] + (v[hi] - v[lo]) * (idx - double(lo));
}
} // namespace

std::vector<float> envelopeFollow(std::span<const float> mono, int sampleRate,
                                  double attackMs, double releaseMs) {
    std::vector<float> env(mono.size(), 0.0f);
    if (sampleRate <= 0) return env;
    auto coeff = [&](double ms) {
        return ms <= 0 ? 0.0 : std::exp(-1.0 / (ms * 0.001 * sampleRate));
    };
    const double aC = coeff(attackMs), rC = coeff(releaseMs);
    double cur = 0.0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        const double x = std::abs(double(mono[i]));
        const double c = x > cur ? aC : rC;
        cur = c * cur + (1.0 - c) * x;
        env[i] = float(cur);
    }
    return env;
}

EnvelopeShape analyzeEnvelope(std::span<const float> mono, int sampleRate) {
    EnvelopeShape out;
    if (sampleRate <= 0 || mono.size() < 16) return out;
    auto env = envelopeFollow(mono, sampleRate, 1.0, 30.0);
    std::size_t peakIdx = 0;
    for (std::size_t i = 0; i < env.size(); ++i)
        if (env[i] > env[peakIdx]) peakIdx = i;
    out.peak = env[peakIdx];
    if (out.peak < 1e-4) return out;
    out.valid = true;
    out.peakTimeSec = double(peakIdx) / sampleRate;
    const double tenth = out.peak * 0.1;
    std::size_t attackStart = peakIdx;
    while (attackStart > 0 && env[attackStart] > tenth) --attackStart;
    out.attackSec = double(peakIdx - attackStart) / sampleRate;
    // Sustain: median envelope of the middle third.
    std::vector<double> mid;
    for (std::size_t i = env.size() / 3; i < 2 * env.size() / 3; ++i) mid.push_back(env[i]);
    const double sustain = percentile(mid, 0.5);
    out.sustain01 = clampd(sustain / out.peak, 0, 1);
    out.percussive = out.sustain01 < 0.15;
    const double decayTarget = out.percussive ? tenth : std::max(tenth, sustain * 1.1);
    std::size_t decayEnd = peakIdx;
    while (decayEnd + 1 < env.size() && env[decayEnd] > decayTarget) ++decayEnd;
    out.decaySec = double(decayEnd - peakIdx) / sampleRate;
    std::size_t releaseStart = env.size() - 1;
    while (releaseStart > 0 && env[releaseStart] <= tenth) --releaseStart;
    std::size_t releaseFrom = releaseStart;
    const double releaseRef = out.percussive ? out.peak : std::max(sustain, tenth);
    while (releaseFrom > 0 && env[releaseFrom] < releaseRef * 0.9 &&
           env[releaseFrom] > tenth) --releaseFrom;
    out.releaseSec = double(releaseStart - releaseFrom) / sampleRate;
    return out;
}

DynamicsCurve analyzeDynamics(std::span<const float> mono, int sampleRate, double windowSec) {
    DynamicsCurve out;
    out.windowSec = windowSec > 0 ? windowSec : 0.1;
    if (sampleRate <= 0 || mono.empty()) return out;
    const std::size_t win = std::max<std::size_t>(1, std::size_t(out.windowSec * sampleRate));
    double peak = 0, totalSq = 0;
    for (float s : mono) { peak = std::max(peak, double(std::abs(s))); totalSq += double(s) * s; }
    out.peakDb = toDb(peak);
    out.rmsDb = toDb(std::sqrt(totalSq / double(mono.size())));
    out.crestDb = std::max(0.0, out.peakDb - out.rmsDb);
    int silent = 0;
    for (std::size_t start = 0; start < mono.size(); start += win) {
        const std::size_t len = std::min(win, mono.size() - start);
        double sq = 0;
        for (std::size_t i = start; i < start + len; ++i) sq += double(mono[i]) * mono[i];
        const double db = toDb(std::sqrt(sq / double(len)));
        out.windowRmsDb.push_back(db);
        if (db < -60.0) ++silent;
    }
    out.silenceFraction01 = out.windowRmsDb.empty() ? 1.0
        : double(silent) / double(out.windowRmsDb.size());
    std::vector<double> active;
    for (double db : out.windowRmsDb) if (db > -60.0) active.push_back(db);
    out.noiseFloorDb = percentile(out.windowRmsDb, 0.10);
    if (active.size() >= 2)
        out.dynamicRangeDb = std::max(0.0, percentile(active, 0.95) - percentile(active, 0.10));
    return out;
}

GateSuggestion suggestGate(const DynamicsCurve& d) {
    GateSuggestion g;
    g.thresholdDb = clampd(d.noiseFloorDb + 6.0, -70.0, -20.0);
    if (d.silenceFraction01 > 0.3) { g.holdMs = 80; g.releaseMs = 180; }
    char buf[192];
    std::snprintf(buf, sizeof buf,
        "Noise floor %.0f dBFS + 6 dB margin; %.0f%% silent windows (preview only).",
        d.noiseFloorDb, d.silenceFraction01 * 100);
    g.reason = buf;
    return g;
}

CompressorSuggestion suggestCompressor(const DynamicsCurve& d, const EnvelopeShape& env) {
    CompressorSuggestion c;
    // Threshold near the loud end of active material; ratio grows with crest.
    c.thresholdDb = clampd(percentile(d.windowRmsDb, 0.75), -36.0, -6.0);
    c.ratio = clampd(1.5 + (d.crestDb - 8.0) * 0.25, 1.5, 8.0);
    c.attackMs = env.valid && env.attackSec < 0.01 ? 15.0 : 5.0; // keep transients
    c.releaseMs = clampd(80.0 + d.dynamicRangeDb * 6.0, 80.0, 400.0);
    c.makeupDb = clampd((d.crestDb - 10.0) * 0.3, 0.0, 6.0);
    char buf[224];
    std::snprintf(buf, sizeof buf,
        "Crest %.0f dB, dynamic range %.0f dB: %.1f:1 above %.0f dBFS, "
        "attack %.0f ms to preserve transients (preview only).",
        d.crestDb, d.dynamicRangeDb, c.ratio, c.thresholdDb, c.attackMs);
    c.reason = buf;
    return c;
}

std::vector<double> simulateDuckingDb(const std::vector<double>& triggerTimesSec,
                                      const std::vector<double>& triggerStrength01,
                                      double durationSec, double depthDb,
                                      double releaseMs, double controlRateHz) {
    if (durationSec <= 0 || controlRateHz <= 0) return {};
    const std::size_t n = std::size_t(std::ceil(durationSec * controlRateHz)) + 1;
    std::vector<double> curve(n, 0.0);
    const double tau = std::max(0.01, releaseMs * 0.001);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = double(i) / controlRateHz;
        double env = 0.0;
        for (std::size_t k = 0; k < triggerTimesSec.size(); ++k) {
            const double dt = t - triggerTimesSec[k];
            if (dt < 0) continue;
            const double strength = k < triggerStrength01.size()
                ? clampd(triggerStrength01[k], 0, 1) : 1.0;
            env = std::max(env, strength * std::exp(-dt / tau));
        }
        curve[i] = -std::abs(depthDb) * env;
    }
    return curve;
}

LimiterResult simulateLimiter(std::span<const float> mono, int sampleRate,
                              double ceilingDb, double lookaheadMs, double releaseMs) {
    LimiterResult out;
    out.output.assign(mono.begin(), mono.end());
    if (sampleRate <= 0 || mono.empty()) return out;
    const double ceiling = std::pow(10.0, ceilingDb / 20.0);
    const std::size_t look = std::max<std::size_t>(1,
        std::size_t(lookaheadMs * 0.001 * sampleRate));
    const double releaseCoeff = releaseMs > 0
        ? std::exp(-1.0 / (releaseMs * 0.001 * sampleRate)) : 0.0;
    // Required gain from the future peak window (sliding max, O(n) deque-free
    // two-pass approximation via block maxima is avoided: lookahead is small).
    std::vector<double> required(mono.size(), 1.0);
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double peak = 0;
        const std::size_t end = std::min(mono.size(), i + look);
        for (std::size_t j = i; j < end; ++j) peak = std::max(peak, double(std::abs(mono[j])));
        required[i] = peak > ceiling ? ceiling / peak : 1.0;
    }
    double gain = 1.0, grSum = 0.0, peakOut = 0.0;
    std::size_t limited = 0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        // Release smoothing may only raise gain toward required, never above.
        gain = std::min(required[i],
                        releaseCoeff * gain + (1.0 - releaseCoeff) * required[i] +
                        (required[i] < gain ? (gain - required[i]) : 0.0));
        if (required[i] < gain) gain = required[i]; // attack is instant (lookahead)
        const double grDb = gain < 1.0 ? -20.0 * std::log10(gain) : 0.0;
        out.maxGainReductionDb = std::max(out.maxGainReductionDb, grDb);
        grSum += grDb;
        if (grDb > 0.1) ++limited;
        out.output[i] = float(mono[i] * gain);
        peakOut = std::max(peakOut, double(std::abs(out.output[i])));
    }
    out.meanGainReductionDb = grSum / double(mono.size());
    out.outputPeakDb = toDb(peakOut);
    out.fractionLimited01 = double(limited) / double(mono.size());
    return out;
}

std::string explainDynamics(const DynamicsCurve& d, const EnvelopeShape& e) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "Peak %.1f dBFS, RMS %.1f dBFS, crest %.0f dB, dynamic range %.0f dB, "
        "noise floor %.0f dBFS%s.",
        d.peakDb, d.rmsDb, d.crestDb, d.dynamicRangeDb, d.noiseFloorDb,
        e.valid && e.percussive ? ", percussive envelope" : "");
    return buf;
}

} // namespace lumen::audio7

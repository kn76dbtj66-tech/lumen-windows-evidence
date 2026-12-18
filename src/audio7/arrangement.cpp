// LUMEN audio7 — activity timeline, build/drop/cues, loop search,
// crossfade/transition planning, energy forecast (preview only).
#include "lumen/audio7/arrangement.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio7 {
namespace {
double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
const double PI = 3.141592653589793;
double goertzelPower(std::span<const float> x, std::size_t start, std::size_t len,
                     double freq, int sr) {
    if (freq >= sr / 2.0 || len < 16) return 0.0;
    const double coeff = 2.0 * std::cos(2.0 * PI * freq / sr);
    double s1 = 0, s2 = 0;
    for (std::size_t i = 0; i < len; ++i) {
        const double hann = 0.5 - 0.5 * std::cos(2.0 * PI * double(i) / double(len - 1));
        const double s = x[start + i] * hann + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    return std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2) /
           (double(len) * double(len) / 4.0);
}
} // namespace

std::vector<ActivityWindow> activityTimeline(std::span<const float> mono,
                                             int sampleRate, double windowSec) {
    std::vector<ActivityWindow> out;
    if (sampleRate <= 0 || mono.empty() || windowSec <= 0) return out;
    const std::size_t win = std::max<std::size_t>(64, std::size_t(windowSec * sampleRate));
    double prevBand[3] = {0, 0, 0};
    std::vector<double> rawFlux;
    for (std::size_t start = 0; start < mono.size(); start += win) {
        const std::size_t len = std::min(win, mono.size() - start);
        if (len < win / 4 && !out.empty()) break;
        ActivityWindow w;
        w.timeSec = double(start) / sampleRate;
        double sq = 0;
        for (std::size_t i = start; i < start + len; ++i) sq += double(mono[i]) * mono[i];
        const double rms = std::sqrt(sq / double(len));
        w.rmsDb = rms > 1e-6 ? 20.0 * std::log10(rms) : -120.0;
        const double low = goertzelPower(mono, start, len, 60, sampleRate) +
                           goertzelPower(mono, start, len, 120, sampleRate);
        const double mid = goertzelPower(mono, start, len, 500, sampleRate) +
                           goertzelPower(mono, start, len, 1500, sampleRate);
        const double high = goertzelPower(mono, start, len, 6000, sampleRate) +
                            goertzelPower(mono, start, len, 9000, sampleRate);
        const double sum = low + mid + high;
        if (sum > 1e-18) { w.low01 = low / sum; w.mid01 = mid / sum; w.high01 = high / sum; }
        const double band[3] = {low, mid, high};
        double flux = 0;
        for (int b = 0; b < 3; ++b) flux += std::max(0.0, std::sqrt(band[b]) - std::sqrt(prevBand[b]));
        rawFlux.push_back(flux);
        prevBand[0] = low; prevBand[1] = mid; prevBand[2] = high;
        out.push_back(w);
        if (len < win) break;
    }
    const double maxFlux = rawFlux.empty() ? 0
        : *std::max_element(rawFlux.begin(), rawFlux.end());
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i].flux01 = maxFlux > 1e-12 ? clampd(rawFlux[i] / maxFlux, 0, 1) : 0.0;
    return out;
}

ArrangementInfo analyzeArrangement(const std::vector<ActivityWindow>& timeline) {
    ArrangementInfo a;
    if (timeline.size() < 4) return a;
    const double dt = timeline[1].timeSec - timeline[0].timeSec;
    if (dt <= 0) return a;
    a.valid = true;
    a.durationSec = timeline.back().timeSec + dt;
    double maxDb = -120, sumDb = 0;
    int active = 0;
    for (const auto& w : timeline) {
        if (w.rmsDb > maxDb) { maxDb = w.rmsDb; a.peakTimeSec = w.timeSec; }
        if (w.rmsDb > -60) { sumDb += w.rmsDb; ++active; }
    }
    a.meanRmsDb = active ? sumDb / active : -120.0;
    const double fullDb = maxDb - 12.0;
    a.introEndSec = a.durationSec; a.outroStartSec = 0.0;
    for (std::size_t i = 0; i + 1 < timeline.size(); ++i)
        if (timeline[i].rmsDb >= fullDb && timeline[i + 1].rmsDb >= fullDb) {
            a.introEndSec = timeline[i].timeSec; break;
        }
    for (std::size_t i = timeline.size() - 1; i >= 1; --i)
        if (timeline[i].rmsDb >= fullDb && timeline[i - 1].rmsDb >= fullDb) {
            a.outroStartSec = timeline[i].timeSec; break;
        }
    // Largest smoothed rise/fall over a ~1 s lag.
    const std::size_t lag = std::max<std::size_t>(1, std::size_t(std::round(1.0 / dt)));
    auto smoothed = [&](std::size_t i) {
        double s = 0; int c = 0;
        for (long k = -1; k <= 1; ++k) {
            const long idx = long(i) + k;
            if (idx >= 0 && idx < long(timeline.size())) {
                s += std::max(-60.0, timeline[std::size_t(idx)].rmsDb); ++c;
            }
        }
        return s / c;
    };
    for (std::size_t i = lag; i < timeline.size(); ++i) {
        const double diff = smoothed(i) - smoothed(i - lag);
        if (diff > a.dropRiseDb) { a.dropRiseDb = diff; a.dropTimeSec = timeline[i].timeSec; }
        if (-diff > a.breakdownFallDb) {
            a.breakdownFallDb = -diff; a.breakdownTimeSec = timeline[i].timeSec;
        }
    }
    if (a.dropRiseDb < 6.0) a.dropTimeSec = -1.0;
    if (a.breakdownFallDb < 6.0) a.breakdownTimeSec = -1.0;
    if (a.dropTimeSec >= 0) {
        const std::size_t dropIdx = std::size_t(a.dropTimeSec / dt);
        const std::size_t from = dropIdx > std::size_t(4.0 / dt)
            ? dropIdx - std::size_t(4.0 / dt) : 0;
        if (dropIdx > from)
            a.buildSlopeDbPerSec = (smoothed(dropIdx - lag > from ? dropIdx - lag : from) -
                                    smoothed(from)) / ((dropIdx - from) * dt);
    }
    return a;
}

LoopCandidate findBestLoop(const std::vector<ActivityWindow>& timeline, double windowSec) {
    LoopCandidate best;
    if (timeline.size() < 8 || windowSec <= 0) return best;
    const std::size_t n = std::min<std::size_t>(timeline.size(), 480); // cap O(n^2 L)
    const std::size_t minLen = std::max<std::size_t>(2, std::size_t(1.0 / windowSec));
    const std::size_t maxLen = std::max(minLen, std::size_t(8.0 / windowSec));
    auto feature = [](const ActivityWindow& w, int k) {
        switch (k) {
            case 0: return clampd((w.rmsDb + 60.0) / 60.0, 0, 1);
            case 1: return w.low01;
            case 2: return w.mid01;
            default: return w.high01;
        }
    };
    double bestDiff = 1e18;
    for (std::size_t len = minLen; len <= maxLen; ++len) {
        for (std::size_t start = 0; start + 2 * len <= n; ++start) {
            double energy = 0, diff = 0;
            for (std::size_t i = 0; i < len; ++i) {
                energy += feature(timeline[start + i], 0);
                for (int k = 0; k < 4; ++k) {
                    const double d = feature(timeline[start + i], k) -
                                     feature(timeline[start + len + i], k);
                    diff += d * d;
                }
            }
            if (energy / double(len) < 0.25) continue; // don't loop silence
            diff /= double(len);
            // Slight preference for longer loops at equal similarity.
            const double adjusted = diff / (1.0 + 0.02 * double(len));
            if (adjusted < bestDiff) {
                bestDiff = adjusted;
                best.valid = true;
                best.startSec = timeline[start].timeSec;
                best.lengthSec = double(len) * windowSec;
                best.score01 = clampd(1.0 / (1.0 + diff * 8.0), 0, 1);
            }
        }
    }
    return best;
}

const char* toString(CrossfadeCurve c) {
    switch (c) {
        case CrossfadeCurve::Linear: return "linear";
        case CrossfadeCurve::EqualPower: return "equal-power";
        default: return "equal-gain-dip";
    }
}

std::vector<CrossfadePoint> crossfadeCurve(CrossfadeCurve curve, int points) {
    std::vector<CrossfadePoint> out;
    points = std::max(2, points);
    for (int i = 0; i < points; ++i) {
        const double p = double(i) / double(points - 1);
        CrossfadePoint pt; pt.position01 = p;
        switch (curve) {
            case CrossfadeCurve::Linear:
                pt.gainOut = 1.0 - p; pt.gainIn = p; break;
            case CrossfadeCurve::EqualPower:
                pt.gainOut = std::cos(p * PI / 2); pt.gainIn = std::sin(p * PI / 2); break;
            case CrossfadeCurve::EqualGainDip: // -3 dB centre dip for correlated material
                pt.gainOut = (1.0 - p) * (1.0 - 0.3 * std::sin(p * PI));
                pt.gainIn = p * (1.0 - 0.3 * std::sin(p * PI)); break;
        }
        out.push_back(pt);
    }
    return out;
}

TransitionPlan planTransition(const ArrangementInfo& outgoing, double bpm,
                              double incomingEnergy01, double outgoingEnergy01) {
    TransitionPlan plan;
    const double energyStep = std::abs(incomingEnergy01 - outgoingEnergy01);
    plan.durationBars = energyStep > 0.4 ? 16.0 : (energyStep > 0.2 ? 8.0 : 4.0);
    if (bpm > 0) plan.durationSec = plan.durationBars * 4.0 * 60.0 / bpm;
    plan.curve = energyStep > 0.3 ? CrossfadeCurve::EqualPower : CrossfadeCurve::Linear;
    plan.bassSwap = outgoingEnergy01 > 0.5 && incomingEnergy01 > 0.5;
    plan.startAtSec = outgoing.valid
        ? std::max(outgoing.introEndSec, outgoing.outroStartSec - plan.durationSec)
        : 0.0;
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "%.0f-bar %s crossfade (%.1f s) starting %.1f s%s; energy step %.2f (preview only).",
        plan.durationBars, toString(plan.curve), plan.durationSec, plan.startAtSec,
        plan.bassSwap ? " with bass swap" : "", energyStep);
    plan.explain = buf;
    return plan;
}

EnergyForecast forecastEnergy(const std::vector<ActivityWindow>& timeline,
                              double horizonSec, double lookbackSec) {
    EnergyForecast f;
    if (timeline.size() < 3) { f.direction = "steady"; return f; }
    const double dt = timeline[1].timeSec - timeline[0].timeSec;
    if (dt <= 0) { f.direction = "steady"; return f; }
    const std::size_t count = std::min(timeline.size(),
        std::max<std::size_t>(3, std::size_t(lookbackSec / dt)));
    const std::size_t from = timeline.size() - count;
    double mt = 0, my = 0;
    for (std::size_t i = from; i < timeline.size(); ++i) {
        mt += timeline[i].timeSec; my += std::max(-60.0, timeline[i].rmsDb);
    }
    mt /= double(count); my /= double(count);
    double num = 0, den = 0, ssTot = 0;
    for (std::size_t i = from; i < timeline.size(); ++i) {
        const double y = std::max(-60.0, timeline[i].rmsDb);
        num += (timeline[i].timeSec - mt) * (y - my);
        den += (timeline[i].timeSec - mt) * (timeline[i].timeSec - mt);
        ssTot += (y - my) * (y - my);
    }
    f.slopeDbPerSec = den > 0 ? num / den : 0.0;
    double ssRes = 0;
    for (std::size_t i = from; i < timeline.size(); ++i) {
        const double y = std::max(-60.0, timeline[i].rmsDb);
        const double pred = my + f.slopeDbPerSec * (timeline[i].timeSec - mt);
        ssRes += (y - pred) * (y - pred);
    }
    f.confidence01 = ssTot > 1e-9 ? clampd(1.0 - ssRes / ssTot, 0, 1) : 0.0;
    f.predictedRmsDb = clampd(my + f.slopeDbPerSec *
        (timeline.back().timeSec + horizonSec - mt), -60.0, 0.0);
    f.direction = f.slopeDbPerSec > 1.0 ? "building"
                : (f.slopeDbPerSec < -1.0 ? "falling" : "steady");
    return f;
}

std::string explainArrangement(const ArrangementInfo& a, const LoopCandidate& loop) {
    char buf[384];
    if (!a.valid) return "Arrangement needs a longer activity timeline.";
    std::snprintf(buf, sizeof buf,
        "Intro ends %.1f s, outro starts %.1f s, peak %.1f s%s%s%s.",
        a.introEndSec, a.outroStartSec, a.peakTimeSec,
        a.dropTimeSec >= 0 ? ", drop detected" : "",
        a.breakdownTimeSec >= 0 ? ", breakdown detected" : "",
        loop.valid ? ", loop candidate found" : "");
    return buf;
}

} // namespace lumen::audio7

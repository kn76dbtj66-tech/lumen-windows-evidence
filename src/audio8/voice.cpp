// LUMEN audio8 — voice/speech analysis. See voice.hpp.
#include "lumen/audio8/voice.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio8 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double rmsDbOf(std::span<const float> x) {
    if (x.empty()) return -120.0;
    double s = 0.0;
    for (float v : x) s += double(v) * v;
    double rms = std::sqrt(s / double(x.size()));
    return rms > 1e-9 ? 20.0 * std::log10(rms) : -120.0;
}
// Goertzel power at hz (no window; callers use long enough spans).
double goertzelPower(std::span<const float> x, int sr, double hz) {
    if (x.empty() || sr <= 0 || hz <= 0.0 || hz >= sr / 2.0) return 0.0;
    double w = 2.0 * kPi * hz / sr;
    double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (float v : x) {
        double s0 = double(v) + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return std::max(0.0, power) / (double(x.size()) * double(x.size()));
}
// Normalised autocorrelation peak in the 60..400 Hz lag range; -1 invalid.
double autocorrPeak(std::span<const float> x, int sr) {
    if (sr <= 0 || x.size() < std::size_t(sr / 20)) return -1.0;
    double mean = 0.0;
    for (float v : x) mean += v;
    mean /= double(x.size());
    double e0 = 0.0;
    for (float v : x) { double d = v - mean; e0 += d * d; }
    if (e0 < 1e-12) return -1.0;
    int minLag = std::max(2, sr / 400);
    int maxLag = std::min(int(x.size()) / 2, sr / 60);
    double best = -1.0;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        double s = 0.0;
        for (std::size_t i = 0; i + std::size_t(lag) < x.size(); ++i)
            s += (double(x[i]) - mean) * (double(x[i + std::size_t(lag)]) - mean);
        best = std::max(best, s / e0);
    }
    return best;
}
} // namespace

std::vector<VadFrame> vadFrames(std::span<const float> mono, int sampleRate,
                                const VadOptions& opts) {
    std::vector<VadFrame> out;
    if (sampleRate <= 0 || mono.empty() || opts.frameMs <= 0.0) return out;
    std::size_t frameLen = std::max<std::size_t>(
        64, std::size_t(opts.frameMs * sampleRate / 1000.0));
    // Adaptive noise floor: 10th percentile of frame RMS.
    std::vector<double> allDb;
    for (std::size_t s = 0; s < mono.size(); s += frameLen)
        allDb.push_back(rmsDbOf(mono.subspan(s, std::min(frameLen, mono.size() - s))));
    std::vector<double> sorted = allDb;
    std::sort(sorted.begin(), sorted.end());
    double floorDb = sorted[std::size_t(0.10 * double(sorted.size() - 1))];
    double threshDb = std::max(opts.silenceDb, floorDb + 10.0);

    const double probes[] = {200, 400, 800, 1600, 3200, 6400};
    for (std::size_t s = 0, idx = 0; s < mono.size(); s += frameLen, ++idx) {
        auto seg = mono.subspan(s, std::min(frameLen, mono.size() - s));
        VadFrame f;
        f.timeSec = double(s) / sampleRate;
        f.rmsDb = allDb[idx];
        int crossings = 0;
        for (std::size_t i = 1; i < seg.size(); ++i)
            if ((seg[i - 1] < 0.0f) != (seg[i] < 0.0f)) ++crossings;
        f.zeroCrossRate = seg.size() > 1 ? double(crossings) / double(seg.size() - 1) : 0.0;
        // Spectral flatness proxy from log-spaced Goertzel probes.
        double geo = 0.0, arith = 0.0;
        int np = 0;
        for (double hz : probes) {
            if (hz >= sampleRate / 2.0) continue;
            double p = goertzelPower(seg, sampleRate, hz) + 1e-15;
            geo += std::log(p); arith += p; ++np;
        }
        if (np > 0 && arith > 0.0)
            f.flatness01 = clamp01(std::exp(geo / np) / (arith / np));
        double energyScore = clamp01((f.rmsDb - threshDb) / 18.0 + 0.5);
        if (f.rmsDb < opts.silenceDb) energyScore = 0.0;
        // Speech: moderate ZCR, not spectrally flat like noise.
        double zcrScore = 1.0 - clamp01(std::abs(f.zeroCrossRate - 0.10) / 0.25);
        double flatScore = 1.0 - clamp01((f.flatness01 - 0.25) / 0.6);
        f.speechProb01 = clamp01(energyScore * (0.45 + 0.30 * zcrScore + 0.25 * flatScore));
        if (f.rmsDb >= threshDb && seg.size() >= std::size_t(sampleRate / 25))
            f.voiced = autocorrPeak(seg, sampleRate) > 0.55;
        out.push_back(f);
    }
    return out;
}

std::vector<SpeechSegment> speechSegments(const std::vector<VadFrame>& frames,
                                          const VadOptions& opts) {
    std::vector<SpeechSegment> segs;
    if (frames.empty()) return segs;
    double frameSec = frames.size() > 1 ? frames[1].timeSec - frames[0].timeSec : 0.02;
    if (frameSec <= 0.0) frameSec = 0.02;
    std::size_t i = 0;
    while (i < frames.size()) {
        if (frames[i].speechProb01 < 0.5) { ++i; continue; }
        std::size_t start = i, last = i;
        double sum = 0.0;
        int count = 0;
        std::size_t gap = 0;
        std::size_t maxGap = std::size_t(opts.maxGapSec / frameSec);
        for (std::size_t j = i; j < frames.size(); ++j) {
            if (frames[j].speechProb01 >= 0.5) {
                last = j; gap = 0;
                sum += frames[j].speechProb01; ++count;
            } else if (++gap > maxGap) {
                break;
            }
        }
        SpeechSegment seg;
        seg.startSec = frames[start].timeSec;
        seg.endSec = frames[last].timeSec + frameSec;
        seg.meanProb01 = count ? sum / count : 0.0;
        if (seg.endSec - seg.startSec >= opts.minSegmentSec) segs.push_back(seg);
        i = last + 1;
    }
    return segs;
}

double estimateHnrDb(std::span<const float> mono, int sampleRate) {
    // Use the loudest 0.25 s window so pauses don't dominate.
    if (sampleRate <= 0 || mono.empty()) return -10.0;
    std::size_t win = std::min(mono.size(), std::size_t(sampleRate / 4));
    std::size_t bestStart = 0;
    double bestE = -1.0;
    for (std::size_t s = 0; s + win <= mono.size(); s += win / 2 + 1) {
        double e = 0.0;
        for (std::size_t i = s; i < s + win; ++i) e += double(mono[i]) * mono[i];
        if (e > bestE) { bestE = e; bestStart = s; }
    }
    if (bestE < 1e-9) return -10.0;
    double r = autocorrPeak(mono.subspan(bestStart, win), sampleRate);
    if (r < 0.0) return -10.0;
    r = std::clamp(r, 0.01, 0.999);
    return std::clamp(10.0 * std::log10(r / (1.0 - r)), -10.0, 40.0);
}

std::vector<double> lpcCoefficients(std::span<const float> mono, int order) {
    if (order < 2 || mono.size() < std::size_t(order * 4)) return {};
    // Pre-emphasis + Hann, then autocorrelation.
    std::vector<double> x(mono.size());
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double prev = i ? double(mono[i - 1]) : 0.0;
        double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(mono.size() - 1));
        x[i] = (double(mono[i]) - 0.97 * prev) * w;
    }
    std::vector<double> r(std::size_t(order + 1), 0.0);
    for (int k = 0; k <= order; ++k) {
        double s = 0.0;
        for (std::size_t i = 0; i + std::size_t(k) < x.size(); ++i)
            s += x[i] * x[i + std::size_t(k)];
        r[std::size_t(k)] = s;
    }
    if (r[0] < 1e-12) return {};
    // Levinson-Durbin.
    std::vector<double> a(std::size_t(order + 1), 0.0), prev(std::size_t(order + 1), 0.0);
    double e = r[0];
    for (int i = 1; i <= order; ++i) {
        double acc = r[std::size_t(i)];
        for (int j = 1; j < i; ++j) acc += a[std::size_t(j)] * r[std::size_t(i - j)];
        double k = -acc / e;
        if (std::abs(k) >= 1.0) k = std::copysign(0.999, k);
        prev = a;
        a[std::size_t(i)] = k;
        for (int j = 1; j < i; ++j)
            a[std::size_t(j)] = prev[std::size_t(j)] + k * prev[std::size_t(i - j)];
        e *= (1.0 - k * k);
        if (e <= 0.0) break;
    }
    return std::vector<double>(a.begin() + 1, a.end());
}

std::vector<Formant> estimateFormants(std::span<const float> mono, int sampleRate,
                                      int order, std::size_t maxFormants) {
    std::vector<Formant> out;
    if (sampleRate <= 0) return out;
    // Loudest 0.2 s window.
    std::size_t win = std::min(mono.size(), std::size_t(sampleRate / 5));
    if (win < 512) return out;
    std::size_t bestStart = 0;
    double bestE = -1.0;
    for (std::size_t s = 0; s + win <= mono.size(); s += win / 2 + 1) {
        double e = 0.0;
        for (std::size_t i = s; i < s + win; ++i) e += double(mono[i]) * mono[i];
        if (e > bestE) { bestE = e; bestStart = s; }
    }
    // LPC order must scale with sample rate (~1 pole pair per kHz of
    // bandwidth); order 14 is a 16 kHz figure and under-models at 44.1 kHz.
    int effOrder = std::clamp(std::max(order, sampleRate / 1200), 8, 48);
    auto a = lpcCoefficients(mono.subspan(bestStart, win), effOrder);
    if (a.empty()) return out;
    // LPC envelope |1/A(e^jw)| on a 10 Hz grid, 150..5500 Hz.
    struct Pt { double hz, db; };
    std::vector<Pt> curve;
    double hi = std::min(5500.0, sampleRate / 2.0 - 100.0);
    for (double hz = 150.0; hz <= hi; hz += 10.0) {
        double w = 2.0 * kPi * hz / sampleRate;
        double re = 1.0, im = 0.0;
        for (std::size_t k = 0; k < a.size(); ++k) {
            re += a[k] * std::cos(w * double(k + 1));
            im -= a[k] * std::sin(w * double(k + 1));
        }
        double mag = 1.0 / std::max(1e-9, std::hypot(re, im));
        curve.push_back({hz, 20.0 * std::log10(mag)});
    }
    if (curve.size() < 5) return out;
    double maxDb = -1e9;
    for (auto& p : curve) maxDb = std::max(maxDb, p.db);
    std::vector<Formant> peaks;
    for (std::size_t i = 2; i + 2 < curve.size(); ++i) {
        if (curve[i].db < curve[i - 1].db || curve[i].db < curve[i + 1].db) continue;
        if (curve[i].db < maxDb - 35.0) continue;
        // Prominence vs +-150 Hz neighbourhood minimum.
        double localMin = curve[i].db;
        for (std::size_t j = (i > 15 ? i - 15 : 0);
             j < std::min(curve.size(), i + 16); ++j)
            localMin = std::min(localMin, curve[j].db);
        if (curve[i].db - localMin < 4.0) continue;
        Formant f;
        f.hz = curve[i].hz;
        f.levelDb = curve[i].db - maxDb;
        std::size_t l = i, rr = i;
        while (l > 0 && curve[l].db > curve[i].db - 3.0) --l;
        while (rr + 1 < curve.size() && curve[rr].db > curve[i].db - 3.0) ++rr;
        f.bandwidthHz = std::max(20.0, curve[rr].hz - curve[l].hz);
        peaks.push_back(f);
    }
    std::sort(peaks.begin(), peaks.end(),
              [](const Formant& x, const Formant& y) { return x.levelDb > y.levelDb; });
    // Enforce >= 200 Hz separation, strongest first.
    for (auto& p : peaks) {
        bool close = false;
        for (auto& q : out) if (std::abs(q.hz - p.hz) < 200.0) close = true;
        if (!close) out.push_back(p);
        if (out.size() >= maxFormants) break;
    }
    return out;
}

double sibilanceRatio01(std::span<const float> mono, int sampleRate) {
    if (mono.empty() || sampleRate <= 0) return 0.0;
    auto band = [&](double lo, double hi) {
        double sum = 0.0;
        int n = 0;
        for (double hz = lo; hz <= hi; hz *= 1.1892) {  // ~1/3 octave steps
            sum += goertzelPower(mono, sampleRate, hz);
            ++n;
        }
        return n ? sum / n : 0.0;
    };
    double sib = band(5000.0, std::min(10000.0, sampleRate / 2.0 - 100.0));
    double voice = band(300.0, 4000.0);
    if (sib + voice < 1e-15) return 0.0;
    return clamp01(sib / (sib + voice));
}

double syllableRateHz(std::span<const float> mono, int sampleRate,
                      const std::vector<SpeechSegment>& segments) {
    if (mono.empty() || sampleRate <= 0 || segments.empty()) return 0.0;
    // Envelope: rectify + 30 ms moving average, sampled every 5 ms.
    std::size_t hop = std::max<std::size_t>(1, std::size_t(sampleRate / 200));
    std::size_t smooth = std::max<std::size_t>(1, std::size_t(sampleRate * 0.03));
    std::vector<double> env;
    double acc = 0.0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        acc += std::abs(double(mono[i]));
        if (i >= smooth) acc -= std::abs(double(mono[i - smooth]));
        if (i % hop == 0) env.push_back(acc / double(std::min(i + 1, smooth)));
    }
    double envRate = double(sampleRate) / double(hop);
    int nuclei = 0;
    double speechSec = 0.0;
    for (const auto& seg : segments) {
        speechSec += seg.endSec - seg.startSec;
        std::size_t a = std::size_t(seg.startSec * envRate);
        std::size_t b = std::min(env.size(), std::size_t(seg.endSec * envRate));
        if (b <= a + 2) continue;
        double segMax = 0.0;
        for (std::size_t i = a; i < b; ++i) segMax = std::max(segMax, env[i]);
        std::size_t minDist = std::size_t(0.12 * envRate);
        std::size_t lastPeak = 0;
        bool havePeak = false;
        for (std::size_t i = a + 1; i + 1 < b; ++i) {
            if (env[i] < env[i - 1] || env[i] < env[i + 1]) continue;
            if (env[i] < 0.35 * segMax) continue;
            if (havePeak && i - lastPeak < minDist) continue;
            // Prominence: dip of >= 25% on at least one side within 150 ms.
            double dip = env[i];
            std::size_t w = std::size_t(0.15 * envRate);
            for (std::size_t j = (i > w ? i - w : a); j < std::min(b, i + w); ++j)
                dip = std::min(dip, env[j]);
            if (dip > 0.75 * env[i] && havePeak) continue;
            ++nuclei;
            lastPeak = i;
            havePeak = true;
        }
    }
    return speechSec > 0.1 ? nuclei / speechSec : 0.0;
}

VoiceReport analyzeVoice(std::span<const float> mono, int sampleRate,
                         const VadOptions& opts) {
    VoiceReport rep;
    if (sampleRate <= 0 || mono.empty()) return rep;
    rep.valid = true;
    auto frames = vadFrames(mono, sampleRate, opts);
    rep.segments = speechSegments(frames, opts);
    double durSec = double(mono.size()) / sampleRate;
    double speechSec = 0.0;
    for (auto& s : rep.segments) speechSec += s.endSec - s.startSec;
    rep.speechFraction01 = durSec > 0 ? clamp01(speechSec / durSec) : 0.0;
    int voiced = 0, active = 0;
    for (auto& f : frames) {
        if (f.rmsDb > opts.silenceDb) { ++active; if (f.voiced) ++voiced; }
    }
    rep.voicedFraction01 = active ? double(voiced) / active : 0.0;
    rep.hnrDb = estimateHnrDb(mono, sampleRate);
    rep.sibilance01 = sibilanceRatio01(mono, sampleRate);
    rep.formants = estimateFormants(mono, sampleRate);
    rep.syllableRate = syllableRateHz(mono, sampleRate, rep.segments);
    if (active == 0) rep.label = "silence";
    else if (rep.speechFraction01 > 0.25 && rep.syllableRate >= 1.5 &&
             rep.syllableRate <= 9.0)
        rep.label = "speech";
    else if (rep.voicedFraction01 > 0.6 && rep.hnrDb > 12.0)
        rep.label = "sustained-voice";
    else if (rep.voicedFraction01 < 0.25 && rep.hnrDb < 5.0)
        rep.label = "noise";
    else
        rep.label = "mixed";
    return rep;
}

std::string explainVoice(const VoiceReport& r) {
    if (!r.valid) return "voice: no usable signal";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "voice: %s; speech %.0f%% in %zu segment(s), voiced %.0f%%, "
                  "HNR %.1f dB, sibilance %.2f, syllable rate %.1f/s, %zu formant(s)",
                  r.label.c_str(), r.speechFraction01 * 100.0, r.segments.size(),
                  r.voicedFraction01 * 100.0, r.hnrDb, r.sibilance01,
                  r.syllableRate, r.formants.size());
    return buf;
}

std::string voiceJson(const VoiceReport& r) {
    char buf[1024];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"label\":\"%s\",\"speechFraction01\":%.3f,"
                  "\"voicedFraction01\":%.3f,\"segments\":%zu,\"hnrDb\":%.1f,"
                  "\"sibilance01\":%.3f,\"syllableRate\":%.2f,\"formantsHz\":[",
                  r.valid ? "true" : "false", r.label.c_str(), r.speechFraction01,
                  r.voicedFraction01, r.segments.size(), r.hnrDb, r.sibilance01,
                  r.syllableRate);
    std::string out = buf;
    for (std::size_t i = 0; i < r.formants.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s%.0f", i ? "," : "", r.formants[i].hz);
        out += buf;
    }
    out += "]}";
    return out;
}

} // namespace lumen::audio8

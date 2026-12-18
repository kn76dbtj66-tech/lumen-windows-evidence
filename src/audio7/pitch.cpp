// LUMEN audio7 — YIN pitch, vibrato/glide/tuning, pitch-note segmentation.
#include "lumen/audio7/pitch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::audio7 {
namespace {
double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
double medianOf(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
} // namespace

double hzToMidi(double hz) { return hz > 0 ? 69.0 + 12.0 * std::log2(hz / 440.0) : -1.0; }
double midiToHz(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }
double centsBetween(double hz, double refHz) {
    return (hz > 0 && refHz > 0) ? 1200.0 * std::log2(hz / refHz) : 0.0;
}

PitchEstimate estimatePitchYin(std::span<const float> frame, int sampleRate, PitchOptions opt) {
    PitchEstimate out;
    if (sampleRate <= 0 || frame.size() < 64 || opt.minHz <= 0 || opt.maxHz <= opt.minHz)
        return out;
    const std::size_t n = std::min<std::size_t>(frame.size(),
        opt.frameSize > 0 ? std::size_t(opt.frameSize) : frame.size());
    double mean = 0.0;
    for (std::size_t i = 0; i < n; ++i) mean += frame[i];
    mean /= double(n);
    std::vector<double> x(n);
    double sq = 0.0;
    for (std::size_t i = 0; i < n; ++i) { x[i] = frame[i] - mean; sq += x[i] * x[i]; }
    out.rms = std::sqrt(sq / double(n));
    if (out.rms < opt.rmsFloor) return out;

    const int tauMin = std::max(2, int(std::floor(sampleRate / opt.maxHz)));
    const int tauMax = std::min(int(n / 2), int(std::ceil(sampleRate / opt.minHz)));
    if (tauMax <= tauMin + 1) return out;
    const int W = int(n) - tauMax; // integration window
    // Difference function + cumulative mean normalisation (YIN steps 2-3).
    std::vector<double> cmnd(tauMax + 1, 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau) {
        double d = 0.0;
        for (int j = 0; j < W; ++j) { const double diff = x[j] - x[j + tau]; d += diff * diff; }
        running += d;
        cmnd[tau] = running > 0 ? d * tau / running : 1.0;
    }
    // Absolute-threshold search, then descend to the local minimum.
    int tau = -1;
    for (int t = tauMin; t <= tauMax; ++t) {
        if (cmnd[t] < opt.yinThreshold) {
            while (t + 1 <= tauMax && cmnd[t + 1] < cmnd[t]) ++t;
            tau = t; break;
        }
    }
    if (tau < 0) { // fall back to global minimum (low confidence likely)
        tau = tauMin;
        for (int t = tauMin + 1; t <= tauMax; ++t) if (cmnd[t] < cmnd[tau]) tau = t;
    }
    // Parabolic interpolation for sub-sample period.
    double shift = 0.0;
    if (tau > 1 && tau < tauMax) {
        const double a = cmnd[tau - 1], b = cmnd[tau], c = cmnd[tau + 1];
        const double denom = a - 2.0 * b + c;
        if (std::abs(denom) > 1e-12) shift = clampd(0.5 * (a - c) / denom, -1.0, 1.0);
    }
    out.hz = sampleRate / (tau + shift);
    out.confidence01 = clampd(1.0 - cmnd[tau], 0.0, 1.0);
    out.voiced = out.confidence01 >= opt.voicedConfidence &&
                 out.hz >= opt.minHz * 0.9 && out.hz <= opt.maxHz * 1.1;
    if (!out.voiced) out.hz = 0.0;
    return out;
}

std::vector<PitchFrame> trackPitch(std::span<const float> mono, int sampleRate, PitchOptions opt) {
    std::vector<PitchFrame> frames;
    if (sampleRate <= 0 || mono.empty() || opt.frameSize < 64 || opt.hopSize <= 0) return frames;
    const std::size_t frame = std::size_t(opt.frameSize), hop = std::size_t(opt.hopSize);
    for (std::size_t start = 0; start < mono.size(); start += hop) {
        const std::size_t len = std::min(frame, mono.size() - start);
        if (len < frame / 2 && !frames.empty()) break; // drop ragged tail
        auto est = estimatePitchYin(mono.subspan(start, len), sampleRate, opt);
        PitchFrame f;
        f.timeSec = double(start + len / 2) / sampleRate;
        f.hz = est.hz; f.confidence01 = est.confidence01; f.rms = est.rms; f.voiced = est.voiced;
        if (est.voiced) {
            f.midiFloat = hzToMidi(est.hz);
            f.cents = (f.midiFloat - std::round(f.midiFloat)) * 100.0;
        }
        frames.push_back(f);
        if (len < frame) break;
    }
    return frames;
}

std::vector<PitchFrame> smoothPitchTrack(std::vector<PitchFrame> frames, int medianWindow) {
    if (medianWindow < 3) medianWindow = 3;
    if (medianWindow % 2 == 0) ++medianWindow;
    const int half = medianWindow / 2;
    std::vector<double> orig(frames.size(), -1.0);
    for (std::size_t i = 0; i < frames.size(); ++i)
        if (frames[i].voiced) orig[i] = frames[i].midiFloat;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (!frames[i].voiced) continue;
        std::vector<double> win;
        for (int k = -half; k <= half; ++k) {
            const long idx = long(i) + k;
            if (idx >= 0 && idx < long(frames.size()) && orig[std::size_t(idx)] >= 0)
                win.push_back(orig[std::size_t(idx)]);
        }
        if (win.size() < 3) continue;
        const double med = medianOf(win);
        double v = orig[i];
        // Octave correction: pull +-12 jumps back toward the local median.
        while (v - med > 9.0) v -= 12.0;
        while (med - v > 9.0) v += 12.0;
        // Blend toward median only for outliers, keep vibrato contour intact.
        if (std::abs(v - med) > 1.5) v = med;
        frames[i].midiFloat = v;
        frames[i].hz = midiToHz(v);
        frames[i].cents = (v - std::round(v)) * 100.0;
    }
    return frames;
}

VibratoInfo analyzeVibrato(const std::vector<PitchFrame>& frames) {
    VibratoInfo out;
    // Longest voiced run (allow 1-frame gaps).
    std::size_t bestStart = 0, bestLen = 0, runStart = 0, gap = 0;
    for (std::size_t i = 0; i <= frames.size(); ++i) {
        const bool voiced = i < frames.size() && frames[i].voiced;
        if (voiced) { gap = 0; }
        else if (++gap > 1 || i == frames.size()) {
            const std::size_t len = i - runStart;
            if (len > bestLen) { bestLen = len; bestStart = runStart; }
            runStart = i + 1; gap = 0;
        }
    }
    if (bestLen < 24) return out;
    std::vector<double> cents, times;
    for (std::size_t i = bestStart; i < bestStart + bestLen && i < frames.size(); ++i)
        if (frames[i].voiced) { cents.push_back(frames[i].midiFloat * 100.0); times.push_back(frames[i].timeSec); }
    if (cents.size() < 24) return out;
    const double dt = (times.back() - times.front()) / double(cents.size() - 1);
    if (dt <= 0) return out;
    // Linear detrend.
    const double n = double(cents.size());
    double mt = 0, mc = 0;
    for (std::size_t i = 0; i < cents.size(); ++i) { mt += double(i); mc += cents[i]; }
    mt /= n; mc /= n;
    double num = 0, den = 0;
    for (std::size_t i = 0; i < cents.size(); ++i) {
        num += (double(i) - mt) * (cents[i] - mc); den += (double(i) - mt) * (double(i) - mt);
    }
    const double slope = den > 0 ? num / den : 0.0;
    std::vector<double> y(cents.size());
    double var = 0;
    for (std::size_t i = 0; i < cents.size(); ++i) {
        y[i] = cents[i] - mc - slope * (double(i) - mt); var += y[i] * y[i];
    }
    var /= n;
    if (var < 25.0) return out; // <5 cents RMS: no vibrato
    out.extentCents = std::sqrt(2.0 * var);
    const int lagMin = std::max(2, int(std::floor(1.0 / (9.0 * dt))));
    const int lagMax = std::min(int(cents.size() / 2), int(std::ceil(1.0 / (3.0 * dt))));
    double best = -1; int bestLag = 0;
    for (int lag = lagMin; lag <= lagMax; ++lag) {
        double s = 0;
        for (std::size_t i = 0; i + std::size_t(lag) < y.size(); ++i) s += y[i] * y[i + lag];
        const double r = s / (var * double(y.size() - lag));
        if (r > best) { best = r; bestLag = lag; }
    }
    if (bestLag == 0 || best < 0.35) return out;
    out.rateHz = 1.0 / (bestLag * dt);
    out.confidence01 = clampd(best, 0.0, 1.0);
    out.present = out.extentCents >= 12.0;
    return out;
}

GlideInfo analyzeGlides(const std::vector<PitchFrame>& frames, double minSlope) {
    GlideInfo out;
    double runCents = 0.0; int runSign = 0;
    auto flush = [&] {
        if (std::abs(runCents) >= 80.0) { ++out.glideCount; out.totalGlideCents += std::abs(runCents); }
        runCents = 0.0; runSign = 0;
    };
    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (!frames[i].voiced || !frames[i - 1].voiced) { flush(); continue; }
        const double dt = frames[i].timeSec - frames[i - 1].timeSec;
        if (dt <= 0) continue;
        const double dc = (frames[i].midiFloat - frames[i - 1].midiFloat) * 100.0;
        const double slope = dc / dt;
        out.maxSlopeCentsPerSec = std::max(out.maxSlopeCentsPerSec, std::abs(slope));
        const int sign = slope > minSlope ? 1 : (slope < -minSlope ? -1 : 0);
        if (sign == 0) { flush(); continue; }
        if (runSign != 0 && sign != runSign) flush();
        runSign = sign; runCents += dc;
    }
    flush();
    return out;
}

double tuningOffsetCents(const std::vector<PitchFrame>& frames) {
    double sx = 0, sy = 0;
    for (const auto& f : frames) {
        if (!f.voiced) continue;
        const double ang = f.cents / 100.0 * 2.0 * 3.141592653589793;
        sx += f.confidence01 * std::cos(ang); sy += f.confidence01 * std::sin(ang);
    }
    if (sx == 0 && sy == 0) return 0.0;
    return std::atan2(sy, sx) / (2.0 * 3.141592653589793) * 100.0;
}

std::vector<PitchNote> segmentPitchNotes(const std::vector<PitchFrame>& frames,
                                         double minDurationSec) {
    std::vector<PitchNote> notes;
    if (frames.size() < 2) return notes;
    const double dt = std::max(1e-4, frames[1].timeSec - frames[0].timeSec);
    std::size_t i = 0;
    while (i < frames.size()) {
        if (!frames[i].voiced) { ++i; continue; }
        const int midi = int(std::round(frames[i].midiFloat));
        std::size_t j = i; int gap = 0;
        double centsSum = 0, confSum = 0; int count = 0;
        while (j < frames.size()) {
            if (frames[j].voiced && int(std::round(frames[j].midiFloat)) == midi) {
                gap = 0; centsSum += frames[j].cents; confSum += frames[j].confidence01; ++count; ++j;
            } else if (!frames[j].voiced && gap < 1) { ++gap; ++j; }
            else break;
        }
        const std::size_t lastVoiced = j - std::size_t(gap) - 1;
        PitchNote note;
        note.midi = midi;
        note.startSec = frames[i].timeSec - dt / 2;
        note.endSec = frames[lastVoiced].timeSec + dt / 2;
        if (count > 0) { note.meanCents = centsSum / count; note.meanConfidence01 = confSum / count; }
        if (note.durationSec() >= minDurationSec) notes.push_back(note);
        i = j;
    }
    return notes;
}

PitchSummary summarizePitch(const std::vector<PitchFrame>& frames) {
    PitchSummary s;
    if (frames.empty()) return s;
    std::vector<double> hz;
    int voiced = 0;
    for (const auto& f : frames) {
        if (!f.voiced) continue;
        ++voiced; hz.push_back(f.hz);
        const int m = int(std::round(f.midiFloat));
        if (s.minMidi < 0 || m < s.minMidi) s.minMidi = m;
        if (m > s.maxMidi) s.maxMidi = m;
    }
    s.voicedFraction01 = double(voiced) / double(frames.size());
    s.medianHz = medianOf(hz);
    s.tuningCents = tuningOffsetCents(frames);
    s.vibrato = analyzeVibrato(frames);
    s.glides = analyzeGlides(frames);
    s.notes = segmentPitchNotes(frames);
    return s;
}

std::string explainPitch(const PitchSummary& s) {
    char buf[384];
    if (s.voicedFraction01 <= 0) return "No voiced pitch detected (silence or noise).";
    std::snprintf(buf, sizeof buf,
        "Voiced %.0f%%, median %.1f Hz, range MIDI %d-%d, tuning %+.0f cents, "
        "%zu notes%s%s.",
        s.voicedFraction01 * 100, s.medianHz, s.minMidi, s.maxMidi, s.tuningCents,
        s.notes.size(),
        s.vibrato.present ? ", vibrato present" : "",
        s.glides.glideCount ? ", glides present" : "");
    return buf;
}

} // namespace lumen::audio7

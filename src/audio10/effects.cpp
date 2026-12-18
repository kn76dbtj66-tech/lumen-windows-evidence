// LUMEN audio10 effects preview renders. See effects.hpp.
#include "lumen/audio10/effects.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio10 {
namespace {
const double PI = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
double dbOf(double lin) { return lin > 1e-12 ? 20.0 * std::log10(lin) : -120.0; }
double peakOf(std::span<const float> x) {
    double p = 0;
    for (float v : x) if (std::isfinite(v)) p = std::max(p, double(std::abs(v)));
    return p;
}
double rmsOf(std::span<const float> x) {
    if (x.empty()) return 0;
    double s = 0;
    for (float v : x) if (std::isfinite(v)) s += double(v) * v;
    return std::sqrt(s / double(x.size()));
}
float clean(float v) { return std::isfinite(v) ? v : 0.0f; }

// Fractional read from a circular buffer (delay in samples, >= 1).
struct CircBuf {
    std::vector<float> b;
    std::size_t w = 0;
    explicit CircBuf(std::size_t n) : b(std::max<std::size_t>(n, 2), 0.0f) {}
    void push(float v) { b[w] = v; w = (w + 1) % b.size(); }
    float read(double delay) const {
        double pos = double(w) - delay;
        double n = double(b.size());
        pos = std::fmod(std::fmod(pos, n) + n, n);
        std::size_t i0 = std::size_t(pos) % b.size();
        std::size_t i1 = (i0 + 1) % b.size();
        double frac = pos - std::floor(pos);
        return float(b[i0] * (1.0 - frac) + b[i1] * frac);
    }
};
} // namespace

DelaySpec sanitize(DelaySpec s) {
    s.delayMs = clampd(s.delayMs, 1.0, 4000.0);
    s.feedback01 = clampd(s.feedback01, 0.0, 0.95);
    s.wet01 = clampd(s.wet01, 0.0, 1.0);
    s.damp01 = clampd(s.damp01, 0.0, 1.0);
    return s;
}
ReverbSpec sanitize(ReverbSpec s) {
    s.roomSize01 = clampd(s.roomSize01, 0.0, 1.0);
    s.damping01 = clampd(s.damping01, 0.0, 1.0);
    s.wet01 = clampd(s.wet01, 0.0, 1.0);
    s.predelayMs = clampd(s.predelayMs, 0.0, 250.0);
    s.width01 = clampd(s.width01, 0.0, 1.0);
    return s;
}
ModSpec sanitize(ModSpec s) {
    s.rateHz = clampd(s.rateHz, 0.01, 10.0);
    s.depth01 = clampd(s.depth01, 0.0, 1.0);
    s.feedback01 = clampd(s.feedback01, 0.0, 0.9);
    s.wet01 = clampd(s.wet01, 0.0, 1.0);
    s.stages = std::min(8, std::max(2, s.stages));
    return s;
}
DriveSpec sanitize(DriveSpec s) {
    s.driveDb = clampd(s.driveDb, 0.0, 48.0);
    s.wet01 = clampd(s.wet01, 0.0, 1.0);
    s.bits = std::min(16, std::max(1, s.bits));
    s.downsample = std::min(64, std::max(1, s.downsample));
    return s;
}
TremoloSpec sanitize(TremoloSpec s) {
    s.rateHz = clampd(s.rateHz, 0.05, 20.0);
    s.depth01 = clampd(s.depth01, 0.0, 1.0);
    return s;
}

std::vector<float> renderDelay(std::span<const float> mono, int sr,
                               DelaySpec spec) {
    if (mono.empty() || sr <= 0) return {};
    spec = sanitize(spec);
    auto st = renderStereoDelay(mono, mono, sr, spec);
    return st.valid ? st.left : std::vector<float>{};
}

StereoBuffer renderStereoDelay(std::span<const float> left,
                               std::span<const float> right, int sr,
                               DelaySpec spec, double tailSec) {
    StereoBuffer out;
    if (left.empty() || sr <= 0) return out;
    spec = sanitize(spec);
    const std::size_t nIn = std::max(left.size(), right.size());
    const double delaySamp = spec.delayMs * 0.001 * sr;
    double tail = tailSec;
    if (tail < 0) {
        // Echoes to about -60 dB: repeats = log(1e-3)/log(feedback).
        double repeats = spec.feedback01 > 0.01
            ? std::log(1e-3) / std::log(spec.feedback01) : 1.0;
        tail = std::min(10.0, spec.delayMs * 0.001 * (repeats + 1.0));
    }
    const std::size_t nOut = nIn + std::size_t(tail * sr);
    out.left.assign(nOut, 0.0f);
    out.right.assign(nOut, 0.0f);
    CircBuf bl(std::size_t(delaySamp) + 4), br(std::size_t(delaySamp) + 4);
    double lpL = 0, lpR = 0;
    const double dampCoef = 1.0 - 0.9 * spec.damp01;  // 1 = bright
    for (std::size_t i = 0; i < nOut; ++i) {
        double inL = i < left.size() ? clean(left[i]) : 0.0;
        double inR = i < right.size() ? clean(right[i]) : 0.0;
        double echoL = bl.read(delaySamp), echoR = br.read(delaySamp);
        lpL += dampCoef * (echoL - lpL);
        lpR += dampCoef * (echoR - lpR);
        double feedL = spec.pingPong ? lpR : lpL;
        double feedR = spec.pingPong ? lpL : lpR;
        // Ping-pong seeds from the summed input so a mono source bounces.
        double seedL = spec.pingPong ? 0.5 * (inL + inR) : inL;
        double seedR = spec.pingPong ? 0.0 : inR;
        bl.push(float(seedL + spec.feedback01 * feedL));
        br.push(float(seedR + spec.feedback01 * feedR));
        out.left[i] = float((1.0 - spec.wet01) * inL + spec.wet01 * echoL);
        out.right[i] = float((1.0 - spec.wet01) * inR + spec.wet01 * echoR);
    }
    out.valid = true;
    return out;
}

namespace {
struct Comb {
    std::vector<float> b; std::size_t idx = 0;
    double feedback = 0.7, damp = 0.3, lp = 0;
    double process(double in) {
        double out = b[idx];
        lp += (1.0 - damp) * (out - lp);
        b[idx] = float(in + lp * feedback);
        idx = (idx + 1) % b.size();
        return out;
    }
};
struct Allpass {
    std::vector<float> b; std::size_t idx = 0; double g = 0.5;
    double process(double in) {
        double buf = b[idx];
        double out = -in + buf;
        b[idx] = float(in + buf * g);
        idx = (idx + 1) % b.size();
        return out;
    }
};
} // namespace

StereoBuffer renderReverb(std::span<const float> left,
                          std::span<const float> right, int sr,
                          ReverbSpec spec, double tailSec) {
    StereoBuffer out;
    if (left.empty() || sr <= 0) return out;
    spec = sanitize(spec);
    const double scale = sr / 44100.0;
    // Freeverb-ish tunings at 44.1 kHz, room size scales feedback+lengths.
    const int combBase[4] = {1116, 1188, 1277, 1356};
    const int apBase[2] = {556, 441};
    const double lenScale = 0.6 + 0.9 * spec.roomSize01;
    const double feedback = 0.55 + 0.42 * spec.roomSize01;  // <= 0.97
    const double damp = 0.05 + 0.85 * spec.damping01;
    Comb combs[2][4];
    Allpass aps[2][2];
    for (int ch = 0; ch < 2; ++ch) {
        for (int i = 0; i < 4; ++i) {
            int len = int(combBase[i] * scale * lenScale) + (ch ? 23 : 0);
            combs[ch][i].b.assign(std::max(8, len), 0.0f);
            combs[ch][i].feedback = feedback;
            combs[ch][i].damp = damp;
        }
        for (int i = 0; i < 2; ++i) {
            int len = int(apBase[i] * scale) + (ch ? 23 : 0);
            aps[ch][i].b.assign(std::max(8, len), 0.0f);
            aps[ch][i].g = 0.5;
        }
    }
    const std::size_t nIn = std::max(left.size(), right.size());
    double tail = tailSec >= 0 ? tailSec
                               : std::min(8.0, 0.5 + 4.5 * spec.roomSize01);
    const std::size_t pre = std::size_t(spec.predelayMs * 0.001 * sr);
    const std::size_t nOut = nIn + std::size_t(tail * sr);
    out.left.assign(nOut, 0.0f);
    out.right.assign(nOut, 0.0f);
    CircBuf preL(pre + 2), preR(pre + 2);
    for (std::size_t i = 0; i < nOut; ++i) {
        double inL = i < left.size() ? clean(left[i]) : 0.0;
        double inR = i < right.size() ? clean(right[i]) : 0.0;
        preL.push(float(inL)); preR.push(float(inR));
        double wetIn[2] = {pre > 0 ? preL.read(double(pre)) : inL,
                           pre > 0 ? preR.read(double(pre)) : inR};
        double wet[2];
        for (int ch = 0; ch < 2; ++ch) {
            double sum = 0;
            for (int c = 0; c < 4; ++c) sum += combs[ch][c].process(wetIn[ch] * 0.25);
            double v = sum * 0.25;
            for (int a = 0; a < 2; ++a) v = aps[ch][a].process(v);
            wet[ch] = v;
        }
        double wL = wet[0] * (0.5 + 0.5 * spec.width01) +
                    wet[1] * (0.5 - 0.5 * spec.width01);
        double wR = wet[1] * (0.5 + 0.5 * spec.width01) +
                    wet[0] * (0.5 - 0.5 * spec.width01);
        out.left[i] = float((1.0 - spec.wet01) * inL + spec.wet01 * wL * 2.0);
        out.right[i] = float((1.0 - spec.wet01) * inR + spec.wet01 * wR * 2.0);
    }
    out.valid = true;
    return out;
}

double estimateReverbRt60Sec(ReverbSpec spec, int sr) {
    if (sr <= 0) return 0.0;
    spec = sanitize(spec);
    spec.wet01 = 1.0; spec.predelayMs = 0.0;
    std::vector<float> imp(std::size_t(0.05 * sr), 0.0f);
    imp[0] = 0.9f;
    auto r = renderReverb(imp, imp, sr, spec, 8.0);
    if (!r.valid) return 0.0;
    // Schroeder EDC on the left channel; fit -5..-35 dB slope (T30 x2).
    const std::size_t n = r.left.size();
    std::vector<double> edc(n);
    double acc = 0;
    for (std::size_t i = n; i-- > 0;) {
        acc += double(r.left[i]) * r.left[i];
        edc[i] = acc;
    }
    if (edc[0] <= 0) return 0.0;
    auto timeAtDb = [&](double db) {
        double target = edc[0] * std::pow(10.0, db / 10.0);
        for (std::size_t i = 0; i < n; ++i)
            if (edc[i] <= target) return double(i) / sr;
        return double(n) / sr;
    };
    double t5 = timeAtDb(-5.0), t35 = timeAtDb(-35.0);
    if (t35 <= t5) return 0.0;
    return 2.0 * (t35 - t5);
}

StereoBuffer renderModulation(std::span<const float> left,
                              std::span<const float> right, int sr,
                              ModSpec spec) {
    StereoBuffer out;
    if (left.empty() || sr <= 0) return out;
    spec = sanitize(spec);
    const std::size_t n = std::max(left.size(), right.size());
    out.left.assign(n, 0.0f);
    out.right.assign(n, 0.0f);

    if (spec.kind == ModKind::Phaser) {
        // Cascade of modulated first-order allpasses; notches sweep.
        struct Stage { double x1 = 0, y1 = 0; };
        Stage st[2][8];
        double fb[2] = {0, 0};
        for (std::size_t i = 0; i < n; ++i) {
            double in[2] = {i < left.size() ? clean(left[i]) : 0.0,
                            i < right.size() ? clean(right[i]) : 0.0};
            for (int ch = 0; ch < 2; ++ch) {
                double phase = 2 * PI * spec.rateHz * double(i) / sr +
                               (ch ? PI / 2 : 0.0);
                double lfo = 0.5 + 0.5 * std::sin(phase);
                double fc = 200.0 * std::pow(20.0, spec.depth01 * lfo);
                double tanv = std::tan(PI * std::min(fc, sr * 0.45) / sr);
                double a = (tanv - 1.0) / (tanv + 1.0);
                double v = in[ch] + spec.feedback01 * fb[ch];
                for (int s = 0; s < spec.stages; ++s) {
                    double y = a * v + st[ch][s].x1 - a * st[ch][s].y1;
                    st[ch][s].x1 = v; st[ch][s].y1 = y; v = y;
                }
                fb[ch] = v;
                double o = (1.0 - spec.wet01) * in[ch] + spec.wet01 * v;
                (ch ? out.right : out.left)[i] = float(o);
            }
        }
        out.valid = true;
        return out;
    }
    // Chorus: 7..25 ms modulated delay. Flanger: 0.5..5 ms + feedback.
    const bool flanger = spec.kind == ModKind::Flanger;
    const double baseMs = flanger ? 2.5 : 15.0;
    const double depthMs = (flanger ? 2.0 : 9.0) * spec.depth01;
    const std::size_t bufN = std::size_t((baseMs + depthMs + 2.0) * 0.001 * sr) + 4;
    CircBuf bl(bufN), br(bufN);
    double fbL = 0, fbR = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double inL = i < left.size() ? clean(left[i]) : 0.0;
        double inR = i < right.size() ? clean(right[i]) : 0.0;
        double ph = 2 * PI * spec.rateHz * double(i) / sr;
        double dL = std::max(1.0, (baseMs + depthMs * std::sin(ph)) * 0.001 * sr);
        double dR = std::max(1.0, (baseMs + depthMs * std::sin(ph + PI / 2)) * 0.001 * sr);
        double wetL = bl.read(dL), wetR = br.read(dR);
        bl.push(float(inL + spec.feedback01 * wetL));
        br.push(float(inR + spec.feedback01 * wetR));
        fbL = wetL; fbR = wetR; (void)fbL; (void)fbR;
        out.left[i] = float((1.0 - spec.wet01) * inL + spec.wet01 * wetL);
        out.right[i] = float((1.0 - spec.wet01) * inR + spec.wet01 * wetR);
    }
    out.valid = true;
    return out;
}

std::vector<float> renderDrive(std::span<const float> mono, DriveSpec spec) {
    if (mono.empty()) return {};
    spec = sanitize(spec);
    std::vector<float> out(mono.size());
    const double gain = std::pow(10.0, spec.driveDb / 20.0);
    const double levels = std::pow(2.0, spec.bits - 1);
    float held = 0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double x = clean(mono[i]);
        double y = x;
        switch (spec.kind) {
            case DriveKind::SoftClip: y = std::tanh(gain * x) / std::tanh(std::min(gain, 4.0)) * 0.9; break;
            case DriveKind::HardClip: y = clampd(gain * x, -0.95, 0.95); break;
            case DriveKind::Foldback: {
                double v = gain * x;
                // Triangle fold into [-1,1].
                double t = std::fmod(v + 1.0, 4.0);
                if (t < 0) t += 4.0;
                y = (t < 2.0 ? t - 1.0 : 3.0 - t) * 0.95;
                break;
            }
            case DriveKind::BitCrush:
                if (int(i % std::size_t(spec.downsample)) == 0)
                    held = float(clampd(std::round(x * levels) / levels, -1.0, 1.0));
                y = held;
                break;
        }
        out[i] = float((1.0 - spec.wet01) * x + spec.wet01 * y);
    }
    return out;
}

double driveHarmonicRatio(DriveSpec spec, int sr) {
    if (sr <= 0) return 0.0;
    spec = sanitize(spec);
    spec.wet01 = 1.0;
    const int n = sr / 2;
    std::vector<float> x; x.resize(std::size_t(n));
    for (int i = 0; i < n; ++i)
        x[std::size_t(i)] = float(0.5 * std::sin(2 * PI * 440.0 * i / sr));
    auto y = renderDrive(x, spec);
    // Goertzel power at fundamental vs harmonics 2..10.
    auto powerAt = [&](double hz) {
        double re = 0, im = 0;
        for (int i = 0; i < n; ++i) {
            double ph = 2 * PI * hz * i / sr;
            re += y[std::size_t(i)] * std::cos(ph);
            im -= y[std::size_t(i)] * std::sin(ph);
        }
        return re * re + im * im;
    };
    double fund = powerAt(440.0), harm = 0;
    for (int h = 2; h <= 10; ++h) harm += powerAt(440.0 * h);
    return fund > 0 ? std::sqrt(harm / fund) : 0.0;
}

StereoBuffer renderTremolo(std::span<const float> left,
                           std::span<const float> right, int sr,
                           TremoloSpec spec) {
    StereoBuffer out;
    if (left.empty() || sr <= 0) return out;
    spec = sanitize(spec);
    const std::size_t n = std::max(left.size(), right.size());
    out.left.assign(n, 0.0f);
    out.right.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
        double ph = 2 * PI * spec.rateHz * double(i) / sr;
        double gL, gR;
        if (spec.autoPan) {
            double pan = spec.depth01 * std::sin(ph);  // -1..1
            gL = std::sqrt(0.5 * (1.0 - pan));
            gR = std::sqrt(0.5 * (1.0 + pan));
            // Normalise so centre = unity on both.
            gL *= std::sqrt(2.0); gR *= std::sqrt(2.0);
        } else {
            double g = 1.0 - spec.depth01 * (0.5 + 0.5 * std::sin(ph));
            gL = gR = g;
        }
        out.left[i] = float(gL * (i < left.size() ? clean(left[i]) : 0.0));
        out.right[i] = float(gR * (i < right.size() ? clean(right[i]) : 0.0));
    }
    out.valid = true;
    return out;
}

ChainReport renderChain(std::span<const float> left,
                        std::span<const float> right, int sr, ChainSpec spec) {
    ChainReport r;
    if (left.empty() || sr <= 0) return r;
    spec.ceilingDbFs = clampd(spec.ceilingDbFs, -24.0, 0.0);
    r.inputPeakDbFs = dbOf(std::max(peakOf(left), peakOf(right)));
    StereoBuffer cur;
    cur.left.assign(left.begin(), left.end());
    cur.right.assign(right.empty() ? left.begin() : right.begin(),
                     right.empty() ? left.end() : right.end());
    if (cur.right.size() < cur.left.size()) cur.right.resize(cur.left.size(), 0.0f);
    cur.valid = true;
    auto apply = [&](StereoBuffer next, const char* name) {
        if (next.valid) { cur = std::move(next); r.stages.emplace_back(name); }
    };
    if (spec.useDrive) {
        StereoBuffer b;
        b.left = renderDrive(cur.left, spec.drive);
        b.right = renderDrive(cur.right, spec.drive);
        b.valid = !b.left.empty();
        apply(std::move(b), "drive");
    }
    if (spec.useMod) apply(renderModulation(cur.left, cur.right, sr, spec.mod), "modulation");
    if (spec.useDelay) apply(renderStereoDelay(cur.left, cur.right, sr, spec.delay), "delay");
    if (spec.useReverb) apply(renderReverb(cur.left, cur.right, sr, spec.reverb), "reverb");
    if (spec.useTremolo) apply(renderTremolo(cur.left, cur.right, sr, spec.tremolo), "tremolo");

    double peak = std::max(peakOf(cur.left), peakOf(cur.right));
    double ceiling = std::pow(10.0, spec.ceilingDbFs / 20.0);
    double gain = 1.0;
    if (peak > ceiling && peak > 0) { gain = ceiling / peak; r.limited = true; }
    else if (spec.normalizeToCeiling && peak > 1e-9) gain = ceiling / peak;
    if (gain != 1.0) {
        for (float& v : cur.left) v = float(v * gain);
        for (float& v : cur.right) v = float(v * gain);
    }
    r.gainAppliedDb = dbOf(gain) == -120.0 && gain == 1.0 ? 0.0 : 20.0 * std::log10(gain);
    r.audio = std::move(cur);
    r.outputPeakDbFs = dbOf(std::max(peakOf(r.audio.left), peakOf(r.audio.right)));
    r.outputRmsDbFs = dbOf(0.5 * (rmsOf(r.audio.left) + rmsOf(r.audio.right)));
    r.valid = r.audio.valid;
    return r;
}

std::string chainJson(const ChainReport& r) {
    char buf[512];
    std::string stages = "[";
    for (std::size_t i = 0; i < r.stages.size(); ++i) {
        if (i) stages += ",";
        stages += "\"" + r.stages[i] + "\"";
    }
    stages += "]";
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"stages\":%s,\"inputPeakDbFs\":%.2f,"
        "\"outputPeakDbFs\":%.2f,\"outputRmsDbFs\":%.2f,"
        "\"gainAppliedDb\":%.2f,\"limited\":%s}",
        r.valid ? "true" : "false", stages.c_str(), r.inputPeakDbFs,
        r.outputPeakDbFs, r.outputRmsDbFs, r.gainAppliedDb,
        r.limited ? "true" : "false");
    return buf;
}
std::string explainChain(const ChainReport& r) {
    if (!r.valid) return "chain: invalid input";
    char buf[320];
    std::string stages;
    for (std::size_t i = 0; i < r.stages.size(); ++i) {
        if (i) stages += " -> ";
        stages += r.stages[i];
    }
    if (stages.empty()) stages = "(dry)";
    std::snprintf(buf, sizeof buf,
        "chain: %s; peak %.1f -> %.1f dBFS, RMS %.1f dBFS%s",
        stages.c_str(), r.inputPeakDbFs, r.outputPeakDbFs, r.outputRmsDbFs,
        r.limited ? ", ceiling limiter applied" : "");
    return buf;
}

} // namespace lumen::audio10

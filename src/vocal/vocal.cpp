// S22.05 vocal-presence detection over declared synthetic mixtures.
// See include/lumen/vocal/vocal.hpp for the honest scope. Std library only.
#include "lumen/vocal/vocal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <numeric>

namespace lumen::vocal {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Rng {  // splitmix64, deterministic across platforms
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed) {}
    std::uint64_t next() {
        s += 0x9E3779B97F4A7C15ull;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    double uni() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    double range(double lo, double hi) { return lo + (hi - lo) * uni(); }
    int irange(int lo, int hi) {
        return lo + int(uni() * double(hi - lo + 1)) % (hi - lo + 1);
    }
    // Flat-spectrum uniform noise (hat/snare/breath colouring only);
    // variance matched to unit gaussian, far cheaper per sample.
    double gauss() { return (uni() * 2.0 - 1.0) * 1.7320508; }
};

double midiHz(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }
double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
double smoothstep(double x) {
    x = clamp01(x);
    return x * x * (3 - 2 * x);
}

// Sum_k amp[k] * sin((k+1)*phase) via Chebyshev recurrence (no per-
// harmonic sin()): sin((k+1)p) = 2cos(p)sin(kp) - sin((k-1)p).
double harmonicSumCS(double c, double s0, const std::vector<double>& amp) {
    double prev = 0.0, cur = s0, sum = 0.0;
    for (std::size_t k = 0; k < amp.size(); ++k) {
        if (amp[k] != 0.0) sum += amp[k] * cur;
        double nxt = 2 * c * cur - prev;
        prev = cur;
        cur = nxt;
    }
    return sum;
}
double harmonicSum(double phase, const std::vector<double>& amp) {
    return harmonicSumCS(std::cos(phase), std::sin(phase), amp);
}
// Fixed-frequency oscillator state (rotation recurrence, no trig/sample).
struct Osc {
    double re = 1, im = 0, cr = 1, ci = 0;
    void setFreq(double hz, int sr) {
        double a = 2 * kPi * hz / sr;
        cr = std::cos(a); ci = std::sin(a);
    }
    void step() {
        double r = re * cr - im * ci;
        im = re * ci + im * cr;
        re = r;
    }
    void renormalize() {
        double m = std::sqrt(re * re + im * im);
        if (m > 1e-12) { re /= m; im /= m; }
    }
};

void normalizeRms(std::vector<double>& x, double target) {
    double e = 0;
    for (double v : x) e += v * v;
    double rms = x.empty() ? 0 : std::sqrt(e / double(x.size()));
    if (rms > 1e-12) {
        double g = target / rms;
        for (double& v : x) v *= g;
    }
}

// ---------------- synthesis ----------------

struct BackingInfo {
    double tempo = 120;
    int rootMidi = 45;
    bool minor = false;
};

std::vector<double> makeBacking(Rng& rng, int sr, std::size_t n,
                                BackingInfo& info) {
    info.tempo = rng.range(88, 142);
    info.rootMidi = rng.irange(41, 50);
    info.minor = rng.uni() < 0.5;
    const double beat = 60.0 / info.tempo;
    std::vector<double> out(n, 0.0);
    // Pad: root / third / fifth (+octave sometimes), slow tremolo.
    const int third = info.minor ? 3 : 4;
    std::vector<int> padNotes = {info.rootMidi + 12, info.rootMidi + 12 + third,
                                 info.rootMidi + 19};
    if (rng.uni() < 0.4) padNotes.push_back(info.rootMidi + 24);
    std::vector<std::vector<double>> padAmp;
    std::vector<Osc> padOsc(padNotes.size());
    for (std::size_t i = 0; i < padNotes.size(); ++i) {
        std::vector<double> a(8);
        for (int k = 0; k < 8; ++k) a[k] = 1.0 / std::pow(k + 1.0, 1.6);
        padAmp.push_back(a);
        double detune = rng.range(-4, 4);  // cents
        padOsc[i].setFreq(midiHz(padNotes[i]) *
                              std::pow(2.0, detune / 1200.0),
                          sr);
    }
    const double tremHz = rng.range(0.08, 0.3);
    // Bass pattern: root mostly, fifth/octave steps on eighths.
    std::vector<double> bassAmp = {1.0, 0.45, 0.18, 0.06};
    Osc bassOsc;
    int bassStepCur = -1;
    const int bassSteps[8] = {0, 0, 12, 0, 7, 0, 12, 10};
    double lpNoise = 0;  // one-pole state for hat/snare colouring
    for (std::size_t i = 0; i < n; ++i) {
        double t = double(i) / sr;
        double env = smoothstep(t / 0.25) *
                     smoothstep((double(n) / sr - t) / 0.25);
        double v = 0;
        double trem = 1.0 - 0.15 + 0.15 * std::sin(2 * kPi * tremHz * t);
        for (std::size_t p = 0; p < padNotes.size(); ++p) {
            padOsc[p].step();
            if ((i & 1023) == 0) padOsc[p].renormalize();
            v += 0.16 * trem *
                 harmonicSumCS(padOsc[p].re, padOsc[p].im, padAmp[p]);
        }
        // Bass eighth notes with short gate.
        double eighth = beat / 2;
        int step = int(t / eighth) % 8;
        double stepPhase = std::fmod(t, eighth) / eighth;
        if (step != bassStepCur) {
            bassStepCur = step;
            bassOsc.setFreq(midiHz(info.rootMidi + bassSteps[step]), sr);
        }
        bassOsc.step();
        if ((i & 1023) == 0) bassOsc.renormalize();
        double gate = smoothstep(stepPhase / 0.08) *
                      (1.0 - 0.55 * smoothstep((stepPhase - 0.55) / 0.4));
        v += 0.30 * gate * harmonicSumCS(bassOsc.re, bassOsc.im, bassAmp);
        // Drums: kick on beats, snare on 2&4, hat offbeats.
        double beatPhase = std::fmod(t, beat);
        int beatIdx = int(t / beat) % 4;
        if (beatPhase < 0.22) {
            double f = 55 + 75 * std::exp(-beatPhase * 28);
            v += 0.55 * std::exp(-beatPhase * 16) *
                 std::sin(2 * kPi * f * beatPhase);
        }
        double noise = rng.gauss();
        lpNoise += 0.35 * (noise - lpNoise);
        double hp = noise - lpNoise;
        if ((beatIdx == 1 || beatIdx == 3) && beatPhase < 0.16)
            v += 0.20 * std::exp(-beatPhase * 30) * (0.6 * hp + 0.4 * lpNoise);
        double off = std::fmod(t + beat / 2, beat);
        if (off < 0.05) v += 0.10 * std::exp(-off * 90) * hp;
        out[i] = env * v;
    }
    normalizeRms(out, 0.20);
    return out;
}

struct ForegroundInfo {
    std::string kind;
    double f0Base = 0, syllRate = 0, vibRate = 0;
    double f1 = 0, f2 = 0, f3 = 0;
};

// Vocal-LIKE line: harmonic source, vowel-like formant gains per syllable,
// syllabic gating 3-6 Hz, vibrato 4.5-6.5 Hz ramping in per syllable,
// stepwise melody with glides, breath noise. Declared synthesis, not a
// recording and not a model of any real singer.
std::vector<double> makeVocalLine(Rng& rng, int sr, std::size_t n,
                                  ForegroundInfo& info) {
    info.kind = "vocal-formant";
    info.f0Base = rng.range(165, 360);
    info.syllRate = rng.range(3.0, 6.0);
    info.vibRate = rng.range(4.5, 6.5);
    const double vibDepth = rng.range(0.004, 0.013);  // fraction of f0
    const double duty = rng.range(0.62, 0.85);
    const double dur = double(n) / sr;
    const int syllables = int(std::ceil(dur * info.syllRate)) + 1;
    struct Syll { double semis, f1, f2, f3; };
    std::vector<Syll> syll(syllables);
    const double scaleSteps[8] = {-4, -2, 0, 0, 2, 3, 5, 7};
    double curSemi = 0;
    for (int s = 0; s < syllables; ++s) {
        if (rng.uni() < 0.75)
            curSemi = scaleSteps[rng.irange(0, 7)] + rng.range(-0.15, 0.15);
        double f1 = rng.range(260, 850);
        double f2 = std::max(f1 + 350, rng.range(850, 2600));
        syll[s] = {curSemi, f1, f2, rng.range(2400, 3400)};
        info.f1 += f1; info.f2 += f2; info.f3 += syll[s].f3;
    }
    info.f1 /= syllables; info.f2 /= syllables; info.f3 /= syllables;
    const int harmonics = 28;
    std::vector<double> amp(harmonics, 0.0);
    int curSyll = -1;
    double phase = 0, logF0 = std::log(info.f0Base), vibPhase = 0;
    const double glideCoeff = 1.0 - std::exp(-1.0 / (0.055 * sr));
    double lpNoise = 0;
    std::vector<double> out(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        double t = double(i) / sr;
        int s = std::min(syllables - 1, int(t * info.syllRate));
        double frac = std::fmod(t * info.syllRate, 1.0);
        if (s != curSyll) {  // new vowel: rebuild formant harmonic gains
            curSyll = s;
            double f0 = info.f0Base * std::pow(2.0, syll[s].semis / 12.0);
            const double formants[3] = {syll[s].f1, syll[s].f2, syll[s].f3};
            const double bw[3] = {110, 160, 220};
            const double fgain[3] = {1.0, 0.75, 0.45};
            for (int k = 0; k < harmonics; ++k) {
                double f = (k + 1) * f0;
                double g = 0.06;  // floor between formants
                for (int j = 0; j < 3; ++j) {
                    double d = std::log(f / formants[j]) /
                               (bw[j] / formants[j]);
                    g += fgain[j] * std::exp(-0.5 * d * d);
                }
                amp[k] = g / std::pow(k + 1.0, 0.75);
                if (f > 7500) amp[k] = 0;
            }
        }
        double targetLogF0 = std::log(info.f0Base) +
                             syll[s].semis * std::log(2.0) / 12.0;
        logF0 += (targetLogF0 - logF0) * glideCoeff;
        double syllT = frac / info.syllRate;  // seconds into syllable
        double vibRamp = smoothstep((syllT - 0.07) / 0.09);
        vibPhase += 2 * kPi * info.vibRate / sr;
        double f0 = std::exp(logF0) *
                    (1.0 + vibDepth * vibRamp * std::sin(vibPhase));
        phase += 2 * kPi * f0 / sr;
        double env = smoothstep(frac / 0.14) *
                     (1.0 - smoothstep((frac - duty) / (1.0 - duty + 1e-9)));
        double noise = rng.gauss();
        lpNoise += 0.22 * (noise - lpNoise);
        double breath = 0.035 * lpNoise;
        double edge = smoothstep(t / 0.06) * smoothstep((dur - t) / 0.08);
        out[i] = edge * env * (harmonicSum(phase, amp) + breath);
    }
    return out;
}

// Confounders: plausible non-vocal foregrounds at the same mix level.
std::vector<double> makeConfounder(Rng& rng, int sr, std::size_t n,
                                   ForegroundInfo& info) {
    double pick = rng.uni();
    std::vector<double> out(n, 0.0);
    const double dur = double(n) / sr;
    if (pick < 0.25) {  // nothing / extra pad only: backing carries on
        info.kind = (pick < 0.12) ? "none" : "extra-pad";
        if (info.kind == "none") return out;
        double root = rng.range(220, 330);
        info.f0Base = root;
        std::vector<double> amp(6);
        for (int k = 0; k < 6; ++k) amp[k] = 1.0 / std::pow(k + 1.0, 1.8);
        double ph[3] = {0, 0, 0};
        const double ratios[3] = {1.0, 1.26, 1.5};
        for (std::size_t i = 0; i < n; ++i) {
            double t = double(i) / sr, v = 0;
            for (int p = 0; p < 3; ++p) {
                ph[p] += 2 * kPi * root * ratios[p] / sr;
                v += harmonicSum(ph[p], amp);
            }
            out[i] = 0.5 * smoothstep(t / 0.4) *
                     smoothstep((dur - t) / 0.4) * v;
        }
        return out;
    }
    if (pick < 0.75) {  // lead synth: sustained notes, saw/square, no
                        // formants, vibrato only sometimes, legato env
        info.kind = "lead-synth";
        info.f0Base = rng.range(180, 420);
        bool square = rng.uni() < 0.4;
        bool vibrato = rng.uni() < 0.35;
        info.vibRate = vibrato ? rng.range(4.0, 6.0) : 0.0;
        double vibDepth = vibrato ? rng.range(0.002, 0.007) : 0.0;
        double lpCut = rng.range(1800, 5200);  // static lowpass-ish rolloff
        std::vector<double> amp(28, 0.0);
        auto rebuild = [&](double f0) {
            for (int k = 0; k < 28; ++k) {
                double f = (k + 1) * f0;
                double a = square ? ((k % 2 == 0) ? 1.0 / (k + 1) : 0.0)
                                  : 1.0 / (k + 1.0);
                amp[k] = a / (1.0 + (f / lpCut) * (f / lpCut));
                if (f > 7500) amp[k] = 0;
            }
        };
        double phase = 0, vibPhase = 0, tNext = 0, semis = 0;
        double logF0 = std::log(info.f0Base);
        const double glideCoeff = 1.0 - std::exp(-1.0 / (0.03 * sr));
        for (std::size_t i = 0; i < n; ++i) {
            double t = double(i) / sr;
            if (t >= tNext) {
                semis = double(rng.irange(-4, 9));
                tNext = t + rng.range(0.35, 0.95);
                rebuild(info.f0Base * std::pow(2.0, semis / 12.0));
            }
            double target = std::log(info.f0Base) +
                            semis * std::log(2.0) / 12.0;
            logF0 += (target - logF0) * glideCoeff;
            vibPhase += 2 * kPi * info.vibRate / sr;
            double f0 = std::exp(logF0) *
                        (1.0 + vibDepth * std::sin(vibPhase));
            phase += 2 * kPi * f0 / sr;
            double env = smoothstep(t / 0.05) * smoothstep((dur - t) / 0.08);
            out[i] = env * harmonicSum(phase, amp);
        }
        return out;
    }
    // Arpeggio: fast plucked notes, big jumps, no vibrato/formants.
    info.kind = "arpeggio";
    info.f0Base = rng.range(220, 440);
    info.syllRate = rng.range(3.5, 8.0);  // note rate (modulation bait)
    std::vector<double> amp(16);
    for (int k = 0; k < 16; ++k) amp[k] = 1.0 / std::pow(k + 1.0, 1.25);
    double phase = 0;
    const double steps[6] = {0, 4, 7, 12, 7, 16};
    for (std::size_t i = 0; i < n; ++i) {
        double t = double(i) / sr;
        int idx = int(t * info.syllRate);
        double frac = std::fmod(t * info.syllRate, 1.0);
        double f0 = info.f0Base *
                    std::pow(2.0, steps[idx % 6] / 12.0) *
                    (idx % 12 >= 6 ? 0.5 : 1.0);
        phase += 2 * kPi * f0 / sr;
        double env = std::exp(-frac * 3.2) * smoothstep(frac / 0.03);
        out[i] = env * harmonicSum(phase, amp) *
                 smoothstep((dur - t) / 0.05);
    }
    return out;
}

void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * kPi / double(len) * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& x : a) x /= double(n);
}

// DFT power of a real series at one frequency (series are short).
double dftPower(const std::vector<double>& x, double hz, double fs) {
    double re = 0, im = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double ph = 2 * kPi * hz * double(i) / fs;
        re += x[i] * std::cos(ph);
        im -= x[i] * std::sin(ph);
    }
    return re * re + im * im;
}

double medianOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

}  // namespace

std::string synthesisDeclaration() {
    return "procedural synthetic mixtures only: pad/bass/drum-like backing "
           "synthesis at 16 kHz, 2 s clips; positive = vocal-like formant "
           "line (harmonic source, vowel-like F1/F2/F3 gains per syllable, "
           "vibrato 4.5-6.5 Hz, syllabic gating 3-6 Hz, breath noise); "
           "negative = lead synth / arpeggio / extra pad / none at the "
           "same mix level; no recorded audio, no dataset, no real voice "
           "or music; presence only, no ASR/lyrics";
}

GeneratedClip generateClip(const ClipSpec& spec) {
    GeneratedClip clip;
    int sr = spec.sampleRate > 0 ? spec.sampleRate : kSampleRate;
    std::size_t n = std::size_t(std::max(0.1, spec.durationSec) * sr);
    Rng backingRng(spec.seed ^ 0xBACCu);
    Rng foreRng(spec.seed ^ 0xF00Du);
    BackingInfo binfo;
    auto backing = makeBacking(backingRng, sr, n, binfo);
    ForegroundInfo finfo;
    auto fore = spec.vocal ? makeVocalLine(foreRng, sr, n, finfo)
                           : makeConfounder(foreRng, sr, n, finfo);
    // Foreground RMS set relative to backing RMS (0.20) by mixDb.
    normalizeRms(fore, 0.20 * std::pow(10.0, spec.mixDb / 20.0));
    clip.pcm.resize(n);
    double peak = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double v = backing[i] + fore[i];
        peak = std::max(peak, std::abs(v));
        clip.pcm[i] = float(v);
    }
    if (peak > 0.98) {
        float g = float(0.98 / peak);
        for (auto& v : clip.pcm) v *= g;
        peak = 0.98;
    }
    double e = 0;
    for (float v : clip.pcm) e += double(v) * v;
    clip.manifest = {spec.vocal, spec.mixDb, spec.seed, finfo.kind,
                     finfo.f0Base, finfo.syllRate, finfo.vibRate,
                     finfo.f1, finfo.f2, finfo.f3, binfo.tempo,
                     binfo.rootMidi,
                     n ? std::sqrt(e / double(n)) : 0.0, peak};
    return clip;
}

// ---------------- features ----------------

Features extractFeatures(std::span<const float> mono, int sampleRate) {
    Features out;
    const int sr = sampleRate;
    if (sr <= 0 || mono.size() < std::size_t(sr / 4)) return out;
    double e = 0;
    for (float v : mono) e += double(v) * v;
    out.rms = std::sqrt(e / double(mono.size()));
    if (out.rms < 1e-6) return out;
    out.valid = true;

    const std::size_t frame = 1024, hop = 256;
    const std::size_t frames =
        mono.size() >= frame ? (mono.size() - frame) / hop + 1 : 0;
    std::vector<double> avgMag(frame / 2, 0.0);
    double bandFormant = 0, bandTotal = 0, flatSum = 0;
    std::size_t flatCount = 0;
    std::vector<double> frameRms, harmPeak, f0Series;
    std::vector<char> voiced;
    const int lagMin = std::max(8, sr / 500), lagMax = sr / 120;
    std::vector<std::complex<double>> buf(frame);
    std::vector<double> window(frame);
    for (std::size_t i = 0; i < frame; ++i)
        window[i] = 0.5 - 0.5 * std::cos(2 * kPi * double(i) /
                                         double(frame - 1));
    for (std::size_t fr = 0; fr < frames; ++fr) {
        double fe = 0;
        for (std::size_t i = 0; i < frame; ++i) {
            double v = mono[fr * hop + i];
            fe += v * v;
            buf[i] = v * window[i];
        }
        frameRms.push_back(std::sqrt(fe / double(frame)));
        fft(buf, false);
        double logSum = 0, magSum = 0;
        int flatBins = 0;
        for (std::size_t bin = 1; bin < frame / 2; ++bin) {
            double hz = double(bin) * sr / double(frame);
            double mag = std::abs(buf[bin]);
            double power = mag * mag;
            avgMag[bin] += mag;
            if (hz >= 80 && hz <= 7000) bandTotal += power;
            if (hz >= 300 && hz <= 3400) {
                bandFormant += power;
                logSum += std::log(mag + 1e-9);
                magSum += mag;
                ++flatBins;
            }
        }
        if (flatBins > 0 && magSum > 0) {
            flatSum += std::exp(logSum / flatBins) / (magSum / flatBins);
            ++flatCount;
        }
        // Autocorrelation via inverse FFT of the power spectrum.
        for (std::size_t bin = 0; bin < frame; ++bin)
            buf[bin] = std::norm(buf[bin]);
        fft(buf, true);
        double r0 = buf[0].real();
        double best = -1;
        int bestLag = lagMin;
        if (r0 > 1e-12) {
            for (int lag = lagMin; lag <= lagMax && lag < int(frame); ++lag) {
                double r = buf[std::size_t(lag)].real() / r0;
                if (r > best) { best = r; bestLag = lag; }
            }
        }
        // Parabolic interpolation of the autocorr peak for F0.
        double lagF = bestLag;
        if (bestLag > lagMin && bestLag < lagMax && r0 > 1e-12) {
            double a = buf[std::size_t(bestLag - 1)].real() / r0;
            double b = best;
            double c = buf[std::size_t(bestLag + 1)].real() / r0;
            double den = a - 2 * b + c;
            if (std::abs(den) > 1e-12) lagF += 0.5 * (a - c) / den;
        }
        harmPeak.push_back(std::max(0.0, best));
        f0Series.push_back(lagF > 0 ? sr / lagF : 0.0);
        voiced.push_back(best > 0.45 ? 1 : 0);
    }
    if (frames == 0) { out.valid = false; return out; }
    for (double& m : avgMag) m /= double(frames);

    double maxRms = *std::max_element(frameRms.begin(), frameRms.end());
    double harmSum = 0;
    std::size_t harmCount = 0, voicedCount = 0;
    std::vector<double> voicedF0;
    for (std::size_t i = 0; i < frames; ++i) {
        if (frameRms[i] > 0.35 * maxRms) {
            harmSum += harmPeak[i];
            ++harmCount;
        }
        if (voiced[i] && frameRms[i] > 0.25 * maxRms) {
            ++voicedCount;
            voicedF0.push_back(f0Series[i]);
        } else {
            voiced[i] = 0;
        }
    }
    out.medianF0Hz = medianOf(voicedF0);

    // Vibrato: longest contiguous voiced run, detrended log-F0 spectrum.
    double vibrato = 0;
    {
        std::size_t bestStart = 0, bestLen = 0, runStart = 0;
        for (std::size_t i = 0; i <= frames; ++i) {
            if (i == frames || !voiced[i]) {
                if (i - runStart > bestLen) {
                    bestLen = i - runStart;
                    bestStart = runStart;
                }
                runStart = i + 1;
            }
        }
        if (bestLen >= 20) {
            std::vector<double> x(bestLen);
            for (std::size_t i = 0; i < bestLen; ++i)
                x[i] = std::log(std::max(1.0, f0Series[bestStart + i]));
            // Linear detrend.
            double mx = (bestLen - 1) / 2.0;
            double my = std::accumulate(x.begin(), x.end(), 0.0) / bestLen;
            double num = 0, den = 0;
            for (std::size_t i = 0; i < bestLen; ++i) {
                num += (double(i) - mx) * (x[i] - my);
                den += (double(i) - mx) * (double(i) - mx);
            }
            double slope = den > 0 ? num / den : 0;
            double var = 0;
            for (std::size_t i = 0; i < bestLen; ++i) {
                x[i] -= my + slope * (double(i) - mx);
                var += x[i] * x[i];
            }
            double rmsDetr = std::sqrt(var / bestLen);
            double fs = double(sr) / double(hop);  // F0 series rate, Hz
            double band = 0, total = 0;
            for (double hz = 1.0; hz <= 10.01; hz += 0.25) {
                double p = dftPower(x, hz, fs);
                total += p;
                if (hz >= 4.0 && hz <= 7.0) band += p;
            }
            double ratio = total > 0 ? band / total : 0;
            // Depth gate: ~0.7% RMS log-F0 wobble counts as full vibrato.
            vibrato = ratio * clamp01(rmsDetr / 0.007);
        }
    }

    // Syllabic modulation from the 10 ms RMS envelope.
    double syllabic = 0, modDepth = 0;
    {
        const std::size_t eHop = std::size_t(sr / 100), eWin = eHop * 2;
        std::vector<double> env;
        for (std::size_t i = 0; i + eWin <= mono.size(); i += eHop) {
            double s = 0;
            for (std::size_t j = 0; j < eWin; ++j)
                s += double(mono[i + j]) * mono[i + j];
            env.push_back(std::sqrt(s / double(eWin)));
        }
        if (env.size() >= 50) {
            double mean = std::accumulate(env.begin(), env.end(), 0.0) /
                          env.size();
            double var = 0;
            for (double& v : env) { v -= mean; var += v * v; }
            modDepth = mean > 0 ? std::sqrt(var / env.size()) / mean : 0;
            double band = 0, total = 0;
            for (double hz = 0.5; hz <= 12.01; hz += 0.25) {
                double p = dftPower(env, hz, 100.0);
                total += p;
                if (hz >= 3.0 && hz <= 6.0) band += p;
            }
            syllabic = total > 0 ? band / total : 0;
        }
    }

    // Formant peakiness + harmonic comb on the average spectrum.
    double peakiness = 0, comb = 0;
    {
        std::vector<double> band;
        double peak = 0;
        for (std::size_t bin = 1; bin < frame / 2; ++bin) {
            double hz = double(bin) * sr / double(frame);
            if (hz < 250 || hz > 3500) continue;
            double smooth = 0;
            int cnt = 0;
            for (int d = -2; d <= 2; ++d) {
                long b = long(bin) + d;
                if (b >= 1 && b < long(frame / 2)) {
                    smooth += avgMag[std::size_t(b)];
                    ++cnt;
                }
            }
            smooth /= cnt;
            band.push_back(smooth);
            peak = std::max(peak, smooth);
        }
        double med = medianOf(band);
        if (med > 1e-12) peakiness = std::log10(peak / med);
        if (out.medianF0Hz > 0) {
            double combE = 0, bandE = 0;
            for (std::size_t bin = 1; bin < frame / 2; ++bin) {
                double hz = double(bin) * sr / double(frame);
                if (hz < 250 || hz > 3500) continue;
                double p = avgMag[bin] * avgMag[bin];
                bandE += p;
                double k = std::round(hz / out.medianF0Hz);
                if (k >= 1 && std::abs(hz - k * out.medianF0Hz) <=
                                  double(sr) / double(frame))
                    combE += p;
            }
            comb = bandE > 0 ? combE / bandE : 0;
        }
    }

    // F0 stability across consecutive voiced frames.
    double stability = 0;
    {
        std::vector<double> steps;
        for (std::size_t i = 1; i < frames; ++i)
            if (voiced[i] && voiced[i - 1] && f0Series[i] > 0 &&
                f0Series[i - 1] > 0)
                steps.push_back(std::abs(std::log(f0Series[i] /
                                                  f0Series[i - 1])));
        if (!steps.empty())
            stability = std::exp(-medianOf(steps) / 0.02);
    }

    out.v = {bandTotal > 0 ? bandFormant / bandTotal : 0.0,
             harmCount ? harmSum / double(harmCount) : 0.0,
             double(voicedCount) / double(frames),
             clamp01(vibrato),
             clamp01(syllabic),
             std::min(2.0, modDepth),
             flatCount ? clamp01(flatSum / double(flatCount)) : 0.0,
             std::clamp(peakiness, 0.0, 2.0),
             clamp01(stability),
             clamp01(comb)};
    return out;
}

// ---------------- dataset / model / eval ----------------

std::vector<Sample> makeSet(std::uint64_t seedBase, std::size_t count,
                            double mixDbLo, double mixDbHi) {
    std::vector<Sample> out;
    out.reserve(count);
    Rng mixRng(seedBase ^ 0x1117u);
    for (std::size_t i = 0; i < count; ++i) {
        bool vocal = (i % 2 == 0);
        double mixDb = mixRng.range(mixDbLo, mixDbHi);
        ClipSpec spec{vocal, mixDb, seedBase + i, kSampleRate, kClipSec};
        auto clip = generateClip(spec);
        Sample s;
        s.features = extractFeatures(clip.pcm, kSampleRate);
        s.vocal = vocal;
        s.mixDb = mixDb;
        s.seed = spec.seed;
        s.foreground = clip.manifest.foreground;
        out.push_back(std::move(s));
    }
    return out;
}

double predictProb(const Model& model, const Features& f) {
    if (!model.trained || !f.valid) return 0.0;
    double z = model.bias;
    for (std::size_t k = 0; k < kFeatureCount; ++k)
        z += model.weight[k] * (f.v[k] - model.mean[k]) / model.stddev[k];
    return 1.0 / (1.0 + std::exp(-std::clamp(z, -30.0, 30.0)));
}

bool predictVocal(const Model& model, const Features& f) {
    return predictProb(model, f) >= model.threshold;
}

Model trainModel(const std::vector<Sample>& train) {
    Model m;
    if (train.size() < 8) return m;
    m.trainCount = train.size();
    for (auto& s : train)
        for (std::size_t k = 0; k < kFeatureCount; ++k)
            m.mean[k] += s.features.v[k] / double(train.size());
    for (auto& s : train)
        for (std::size_t k = 0; k < kFeatureCount; ++k) {
            double d = s.features.v[k] - m.mean[k];
            m.stddev[k] += d * d / double(train.size());
        }
    for (std::size_t k = 0; k < kFeatureCount; ++k)
        m.stddev[k] = std::max(1e-6, std::sqrt(m.stddev[k]));
    // Full-batch gradient descent, L2 1e-3, class-balanced by design.
    std::array<double, kFeatureCount> w{};
    double bias = 0;
    const double lr = 0.35, l2 = 1e-3;
    for (int iter = 0; iter < 900; ++iter) {
        std::array<double, kFeatureCount> grad{};
        double gBias = 0;
        for (auto& s : train) {
            double z = bias;
            std::array<double, kFeatureCount> x;
            for (std::size_t k = 0; k < kFeatureCount; ++k) {
                x[k] = (s.features.v[k] - m.mean[k]) / m.stddev[k];
                z += w[k] * x[k];
            }
            double p = 1.0 / (1.0 + std::exp(-std::clamp(z, -30.0, 30.0)));
            double err = p - (s.vocal ? 1.0 : 0.0);
            for (std::size_t k = 0; k < kFeatureCount; ++k)
                grad[k] += err * x[k] / double(train.size());
            gBias += err / double(train.size());
        }
        for (std::size_t k = 0; k < kFeatureCount; ++k)
            w[k] -= lr * (grad[k] + l2 * w[k]);
        bias -= lr * gBias;
    }
    m.weight = w;
    m.bias = bias;
    m.trained = true;
    std::size_t correct = 0;
    for (auto& s : train)
        if (predictVocal(m, s.features) == s.vocal) ++correct;
    m.trainAccuracy = double(correct) / double(train.size());
    return m;
}

double calibrateThreshold(Model& model, const std::vector<Sample>& val) {
    if (!model.trained || val.empty()) return model.threshold;
    double bestBal = -1, bestThr = 0.5;
    for (double thr = 0.05; thr <= 0.951; thr += 0.01) {
        std::size_t tp = 0, fn = 0, tn = 0, fp = 0;
        for (auto& s : val) {
            bool pred = predictProb(model, s.features) >= thr;
            if (s.vocal) (pred ? tp : fn)++; else (pred ? fp : tn)++;
        }
        double tpr = tp + fn ? double(tp) / double(tp + fn) : 0;
        double tnr = tn + fp ? double(tn) / double(tn + fp) : 0;
        double bal = 0.5 * (tpr + tnr);
        if (bal > bestBal + 1e-9 ||
            (bal > bestBal - 1e-9 &&
             std::abs(thr - 0.5) < std::abs(bestThr - 0.5))) {
            bestBal = bal;
            bestThr = thr;
        }
    }
    model.threshold = bestThr;
    return bestThr;
}

namespace {

struct Confusion { std::size_t tp = 0, fn = 0, tn = 0, fp = 0; };

void addSample(Confusion& c, bool vocal, bool pred) {
    if (vocal) (pred ? c.tp : c.fn)++; else (pred ? c.fp : c.tn)++;
}


}  // namespace

EvalReport runEval(std::size_t perCondition, std::uint64_t seedBase) {
    auto t0 = std::chrono::steady_clock::now();
    perCondition = std::clamp<std::size_t>(perCondition, 4, 60);
    EvalReport r;
    r.synthesis = synthesisDeclaration();
    r.trainSeedBase = seedBase;
    r.valSeedBase = seedBase + 100000;
    r.testSeedBase = seedBase + 200000;
    std::size_t trainN = std::clamp<std::size_t>(perCondition * 8, 80, 160);
    auto train = makeSet(r.trainSeedBase, trainN, -12.0, 6.0);
    auto val = makeSet(r.valSeedBase, trainN / 2, -12.0, 6.0);
    Model model = trainModel(train);
    calibrateThreshold(model, val);
    r.trainCount = train.size();
    r.valCount = val.size();
    r.threshold = model.threshold;
    r.trainAccuracy = model.trainAccuracy;
    r.weight = model.weight;
    {
        Confusion c;
        for (auto& s : val)
            addSample(c, s.vocal, predictVocal(model, s.features));
        double tpr = c.tp + c.fn ? double(c.tp) / (c.tp + c.fn) : 0;
        double tnr = c.tn + c.fp ? double(c.tn) / (c.tn + c.fp) : 0;
        r.valBalancedAcc = 0.5 * (tpr + tnr);
    }
    // Held-out test, per mix level, seeds disjoint from train/val.
    const double levels[4] = {6.0, 0.0, -6.0, -12.0};
    Confusion all;
    std::vector<std::pair<std::string, Confusion>> byConfounder;
    std::vector<std::pair<double, std::string>> mistakes;  // |score-thr|
    double extractMs = 0;
    std::size_t testN = 0, posN = 0, negN = 0;
    std::uint64_t seed = r.testSeedBase;
    for (double level : levels) {
        ConditionRow row;
        row.mixDb = level;
        Confusion c;
        double scorePos = 0, scoreNeg = 0;
        for (int cls = 0; cls < 2; ++cls) {
            for (std::size_t i = 0; i < perCondition; ++i) {
                bool vocal = cls == 0;
                ClipSpec spec{vocal, level, seed++, kSampleRate, kClipSec};
                auto clip = generateClip(spec);
                auto e0 = std::chrono::steady_clock::now();
                auto feats = extractFeatures(clip.pcm, kSampleRate);
                extractMs += std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - e0)
                                 .count();
                double score = predictProb(model, feats);
                bool pred = score >= model.threshold;
                addSample(c, vocal, pred);
                addSample(all, vocal, pred);
                if (vocal) {
                    scorePos += score; ++row.nPos; ++posN;
                    for (std::size_t k = 0; k < kFeatureCount; ++k)
                        r.meanPos[k] += feats.v[k];
                } else {
                    scoreNeg += score; ++row.nNeg; ++negN;
                    for (std::size_t k = 0; k < kFeatureCount; ++k)
                        r.meanNeg[k] += feats.v[k];
                    auto it = std::find_if(
                        byConfounder.begin(), byConfounder.end(),
                        [&](auto& p) { return p.first == clip.manifest.foreground; });
                    if (it == byConfounder.end()) {
                        byConfounder.push_back({clip.manifest.foreground, {}});
                        it = byConfounder.end() - 1;
                    }
                    addSample(it->second, false, pred);
                }
                if (pred != vocal) {
                    char buf[192];
                    std::snprintf(
                        buf, sizeof buf,
                        "%s seed %llu mix %+.0f dB foreground %s score %.3f",
                        vocal ? "false-negative" : "false-positive",
                        (unsigned long long)spec.seed, level,
                        clip.manifest.foreground.c_str(), score);
                    mistakes.push_back({std::abs(score - model.threshold),
                                        buf});
                }
                ++testN;
            }
        }
        row.accuracy = double(c.tp + c.tn) / double(row.nPos + row.nNeg);
        row.far = row.nNeg ? double(c.fp) / double(row.nNeg) : 0;
        row.frr = row.nPos ? double(c.fn) / double(row.nPos) : 0;
        row.meanScorePos = row.nPos ? scorePos / double(row.nPos) : 0;
        row.meanScoreNeg = row.nNeg ? scoreNeg / double(row.nNeg) : 0;
        r.conditions.push_back(row);
    }
    r.testCount = testN;
    r.meanExtractMs = testN ? extractMs / double(testN) : 0;
    r.accuracy = testN ? double(all.tp + all.tn) / double(testN) : 0;
    r.far = all.fp + all.tn ? double(all.fp) / double(all.fp + all.tn) : 0;
    r.frr = all.fn + all.tp ? double(all.fn) / double(all.fn + all.tp) : 0;
    r.balancedAcc = 1.0 - 0.5 * (r.far + r.frr);
    if (posN) for (double& v : r.meanPos) v /= double(posN);
    if (negN) for (double& v : r.meanNeg) v /= double(negN);
    for (auto& [name, c] : byConfounder) {
        double far = c.fp + c.tn ? double(c.fp) / double(c.fp + c.tn) : 0;
        r.confounderFar.push_back({name, far});
    }
    std::sort(r.confounderFar.begin(), r.confounderFar.end(),
              [](auto& a, auto& b) { return a.second > b.second; });
    // Failure analysis (all statements are about the synthetic set).
    if (!r.conditions.empty()) {
        auto worst = *std::min_element(
            r.conditions.begin(), r.conditions.end(),
            [](auto& a, auto& b) { return a.accuracy < b.accuracy; });
        char buf[256];
        std::snprintf(buf, sizeof buf,
                      "worst mix level %+.0f dB: accuracy %.3f FAR %.3f "
                      "FRR %.3f (vocal line buried under backing)",
                      worst.mixDb, worst.accuracy, worst.far, worst.frr);
        r.failures.push_back(buf);
        std::snprintf(buf, sizeof buf,
                      "level trend: acc %+.0f dB %.3f -> %+.0f dB %.3f; "
                      "errors concentrate at low vocal-to-backing ratio",
                      r.conditions.front().mixDb,
                      r.conditions.front().accuracy,
                      r.conditions.back().mixDb,
                      r.conditions.back().accuracy);
        r.failures.push_back(buf);
    }
    if (!r.confounderFar.empty()) {
        char buf[256];
        std::snprintf(buf, sizeof buf,
                      "hardest confounder %s: FAR %.3f (synthetic lead/"
                      "arp lines share harmonicity/modulation cues)",
                      r.confounderFar.front().first.c_str(),
                      r.confounderFar.front().second);
        r.failures.push_back(buf);
    }
    std::sort(mistakes.begin(), mistakes.end(),
              [](auto& a, auto& b) { return a.first > b.first; });
    for (std::size_t i = 0; i < std::min<std::size_t>(3, mistakes.size()); ++i)
        r.failures.push_back("most confident error: " + mistakes[i].second);
    if (mistakes.empty())
        r.failures.push_back(
            "no held-out errors at this size: synthetic classes are "
            "separable by construction, this says nothing about real "
            "voices/music");
    r.failures.push_back(
        "scope: synthetic vocal-like line only; real singing, speech, "
        "reverb, dense mixes and lyric content are untested (no ASR)");
    // Example scores on fresh seeds outside every split.
    const struct { const char* label; bool vocal; double mix; } ex[4] = {
        {"vocal-like +6 dB", true, 6.0}, {"vocal-like -12 dB", true, -12.0},
        {"confounder 0 dB", false, 0.0}, {"confounder +6 dB", false, 6.0}};
    for (int i = 0; i < 4; ++i) {
        ClipSpec spec{ex[i].vocal, ex[i].mix,
                      seedBase + 400000 + std::uint64_t(i), kSampleRate,
                      kClipSec};
        auto clip = generateClip(spec);
        double score = predictProb(
            model, extractFeatures(clip.pcm, kSampleRate));
        r.examples.push_back(
            {std::string(ex[i].label) + " (" + clip.manifest.foreground +
                 ")",
             score});
    }
    r.ran = model.trained;
    r.wallMs = std::chrono::duration<double, std::milli>(
                   std::chrono::steady_clock::now() - t0)
                   .count();
    return r;
}

std::string explainReport(const EvalReport& r) {
    if (!r.ran) return "vocal eval not run (synthetic only)";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "synthetic vocal-like presence: held-out accuracy %.3f "
                  "FAR %.3f FRR %.3f (threshold %.2f calibrated on val "
                  "seeds, test seeds disjoint); per-level rows in report; "
                  "NOT real voice/music, no ASR/lyrics",
                  r.accuracy, r.far, r.frr, r.threshold);
    return buf;
}

std::string reportJson(const EvalReport& r) {
    std::string s = "{";
    char buf[1024];
    auto add = [&](const std::string& part) {
        if (s.size() > 1) s += ",";
        s += part;
    };
    std::snprintf(buf, sizeof buf,
                  "\"syntheticOnly\":true,\"ran\":%s,\"threshold\":%.4f,"
                  "\"trainAccuracy\":%.4f,\"valBalancedAcc\":%.4f,"
                  "\"accuracy\":%.4f,\"far\":%.4f,\"frr\":%.4f,"
                  "\"balancedAcc\":%.4f,\"trainCount\":%zu,\"valCount\":%zu,"
                  "\"testCount\":%zu,\"trainSeedBase\":%llu,"
                  "\"valSeedBase\":%llu,\"testSeedBase\":%llu,"
                  "\"meanExtractMs\":%.3f,\"wallMs\":%.1f",
                  r.ran ? "true" : "false", r.threshold, r.trainAccuracy,
                  r.valBalancedAcc, r.accuracy, r.far, r.frr,
                  r.balancedAcc, r.trainCount, r.valCount, r.testCount,
                  (unsigned long long)r.trainSeedBase,
                  (unsigned long long)r.valSeedBase,
                  (unsigned long long)r.testSeedBase, r.meanExtractMs,
                  r.wallMs);
    add(buf);
    add("\"synthesis\":\"" + r.synthesis + "\"");
    std::string cond = "\"conditions\":[";
    for (std::size_t i = 0; i < r.conditions.size(); ++i) {
        auto& c = r.conditions[i];
        std::snprintf(buf, sizeof buf,
                      "%s{\"mixDb\":%.1f,\"label\":\"%s%.0f dB\",\"nPos\":%zu,"
                      "\"nNeg\":%zu,\"accuracy\":%.4f,\"far\":%.4f,"
                      "\"frr\":%.4f,\"meanScorePos\":%.4f,"
                      "\"meanScoreNeg\":%.4f}",
                      i ? "," : "", c.mixDb, c.mixDb > 0 ? "+" : "", c.mixDb,
                      c.nPos, c.nNeg,
                      c.accuracy, c.far, c.frr, c.meanScorePos,
                      c.meanScoreNeg);
        cond += buf;
    }
    add(cond + "]");
    std::string conf = "\"confounderFar\":[";
    for (std::size_t i = 0; i < r.confounderFar.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s{\"name\":\"%s\",\"far\":%.4f}",
                      i ? "," : "", r.confounderFar[i].first.c_str(),
                      r.confounderFar[i].second);
        conf += buf;
    }
    add(conf + "]");
    std::string feats = "\"features\":[";
    for (std::size_t k = 0; k < kFeatureCount; ++k) {
        std::snprintf(buf, sizeof buf,
                      "%s{\"name\":\"%s\",\"weight\":%.4f,\"meanPos\":%.4f,"
                      "\"meanNeg\":%.4f}",
                      k ? "," : "", kFeatureNames[k], r.weight[k],
                      r.meanPos[k], r.meanNeg[k]);
        feats += buf;
    }
    add(feats + "]");
    std::string ex = "\"examples\":[";
    for (std::size_t i = 0; i < r.examples.size(); ++i) {
        std::snprintf(buf, sizeof buf, "%s{\"label\":\"%s\",\"score\":%.4f}",
                      i ? "," : "", r.examples[i].first.c_str(),
                      r.examples[i].second);
        ex += buf;
    }
    add(ex + "]");
    std::string fail = "\"failures\":[";
    for (std::size_t i = 0; i < r.failures.size(); ++i) {
        if (i) fail += ",";
        fail += "\"" + r.failures[i] + "\"";
    }
    add(fail + "]");
    s += "}";
    return s;
}

}  // namespace lumen::vocal

// ---------------- C ABI ----------------
namespace {
struct VocalHandle {
    lumen::vocal::EvalReport report;
    std::string error;
    bool hasReport = false;
};
int copyOut(const std::string& text, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    std::size_t n = std::min<std::size_t>(text.size(),
                                          std::size_t(cap - 1));
    std::memcpy(buf, text.data(), n);
    buf[n] = '\0';
    return int(n);
}
}  // namespace

extern "C" {

void* lumen_vocal_create_demo() { return new VocalHandle(); }

void lumen_vocal_destroy(void* h) {
    delete static_cast<VocalHandle*>(h);
}

int lumen_vocal_run_eval(void* h, int per_condition) {
    auto* handle = static_cast<VocalHandle*>(h);
    if (!handle) return 0;
    try {
        handle->report =
            lumen::vocal::runEval(std::size_t(std::max(1, per_condition)));
        handle->hasReport = handle->report.ran;
        handle->error = handle->hasReport ? "" : "eval did not run";
        return handle->hasReport ? 1 : 0;
    } catch (const std::exception& e) {
        handle->error = e.what();
        return 0;
    }
}

int lumen_vocal_state_json(void* h, char* buf, int cap) {
    auto* handle = static_cast<VocalHandle*>(h);
    if (!handle) return copyOut("{\"syntheticOnly\":true,\"ran\":false}",
                               buf, cap);
    if (!handle->hasReport) {
        lumen::vocal::EvalReport empty;
        empty.synthesis = lumen::vocal::synthesisDeclaration();
        return copyOut(lumen::vocal::reportJson(empty), buf, cap);
    }
    return copyOut(lumen::vocal::reportJson(handle->report), buf, cap);
}

int lumen_vocal_last_error(void* h, char* buf, int cap) {
    auto* handle = static_cast<VocalHandle*>(h);
    return copyOut(handle ? handle->error : "null handle", buf, cap);
}

}  // extern "C"

#include "lumen/track/track.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>
#include <sstream>
#include <unordered_map>

namespace lumen::track {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

bool fft(std::vector<std::complex<double>>& x) {
    const std::size_t n = x.size();
    if (n == 0 || (n & (n - 1))) return false;
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2 * kPi / static_cast<double>(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = x[i + j];
                auto v = x[i + j + len / 2] * w;
                x[i + j] = u + v; x[i + j + len / 2] = u - v; w *= wlen;
            }
        }
    }
    return true;
}

std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string hex64(std::uint64_t v) {
    std::ostringstream o; o << std::hex << v; return o.str();
}
// Deterministic PRNG (splitmix64) — synthetic data must be reproducible.
struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    std::uint64_t next() {
        s += 0x9e3779b97f4a7c15ull;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double unit() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    int pick(int n) { return static_cast<int>(next() % static_cast<std::uint64_t>(n)); }
};
}  // namespace

const char* toString(SectionKind k) {
    switch (k) {
        case SectionKind::Intro: return "intro";
        case SectionKind::Build: return "build";
        case SectionKind::Drop: return "drop";
        case SectionKind::Breakdown: return "breakdown";
        case SectionKind::Outro: return "outro";
        case SectionKind::Verse: return "verse";
        case SectionKind::Chorus: return "chorus";
        default: return "unknown";
    }
}
SectionKind sectionKindFromString(const std::string& s) {
    for (auto k : {SectionKind::Intro, SectionKind::Build, SectionKind::Drop,
                   SectionKind::Breakdown, SectionKind::Outro, SectionKind::Verse,
                   SectionKind::Chorus})
        if (s == toString(k)) return k;
    return SectionKind::Unknown;
}

// ---------------------------------------------------------------- synthetic
SyntheticTrack generateSyntheticTrack(const SyntheticSpec& spec) {
    SyntheticTrack out;
    out.sampleRate = spec.sampleRate;
    out.title = spec.title;
    const double spb = 60.0 / spec.bpm;              // sec per beat
    const double barSec = 4 * spb;
    struct Part { SectionKind kind; int bars; double energy; };
    std::vector<Part> parts = {
        {SectionKind::Intro, spec.introBars, 0.25}, {SectionKind::Build, spec.buildBars, 0.55},
        {SectionKind::Drop, spec.dropBars, 1.0},    {SectionKind::Breakdown, spec.breakdownBars, 0.35},
        {SectionKind::Outro, spec.outroBars, 0.2}};
    int totalBars = 0;
    for (auto& p : parts) totalBars += std::max(0, p.bars);
    const double duration = totalBars * barSec;
    out.samples.assign(static_cast<std::size_t>(duration * spec.sampleRate), 0.0f);
    out.truth.bpm = spec.bpm;
    for (int b = 0; b < totalBars * 4; ++b) out.truth.beatTimesSec.push_back(b * spb);
    for (int b = 0; b <= totalBars; ++b) out.truth.barTimesSec.push_back(b * barSec);

    Rng rng(spec.seed);
    // Chord loop in semitones from root (minor-ish), melody scale degrees.
    const int chords[4][3] = {{0, 3, 7}, {-4, 0, 3}, {-2, 2, 5}, {-5, -2, 2}};
    const int scale[7] = {0, 3, 5, 7, 10, 12, 15};
    int melodyPattern[16];
    for (int& m : melodyPattern) m = scale[rng.pick(7)];
    auto addTone = [&](double start, double dur, double freq, double amp, double decay) {
        std::size_t s0 = static_cast<std::size_t>(start * spec.sampleRate);
        std::size_t n = static_cast<std::size_t>(dur * spec.sampleRate);
        for (std::size_t i = 0; i < n && s0 + i < out.samples.size(); ++i) {
            double t = static_cast<double>(i) / spec.sampleRate;
            double env = std::exp(-decay * t) * std::min(1.0, t * 200.0);
            out.samples[s0 + i] += static_cast<float>(
                amp * env * (std::sin(2 * kPi * freq * t) +
                             0.35 * std::sin(4 * kPi * freq * t)));
        }
    };
    auto addKick = [&](double start, double amp) {
        std::size_t s0 = static_cast<std::size_t>(start * spec.sampleRate);
        std::size_t n = static_cast<std::size_t>(0.18 * spec.sampleRate);
        double phase = 0;
        for (std::size_t i = 0; i < n && s0 + i < out.samples.size(); ++i) {
            double t = static_cast<double>(i) / spec.sampleRate;
            double f = 55 + 90 * std::exp(-t * 35);
            phase += 2 * kPi * f / spec.sampleRate;
            out.samples[s0 + i] += static_cast<float>(amp * std::exp(-t * 14) * std::sin(phase));
        }
    };
    auto addHat = [&](double start, double amp) {
        std::size_t s0 = static_cast<std::size_t>(start * spec.sampleRate);
        std::size_t n = static_cast<std::size_t>(0.05 * spec.sampleRate);
        Rng hr(rng.next());
        double prev = 0;
        for (std::size_t i = 0; i < n && s0 + i < out.samples.size(); ++i) {
            double t = static_cast<double>(i) / spec.sampleRate;
            double noise = hr.unit() * 2 - 1;
            double hp = noise - prev; prev = noise;
            out.samples[s0 + i] += static_cast<float>(amp * std::exp(-t * 90) * hp);
        }
    };

    double cursor = 0;
    int barIndex = 0;
    for (auto& part : parts) {
        SectionSegment seg;
        seg.kind = part.kind; seg.startSec = cursor;
        seg.endSec = cursor + part.bars * barSec;
        seg.confidence = 1.0; seg.meanEnergy = part.energy;
        seg.provenance = "synthetic ground truth";
        if (part.bars > 0) out.truth.sections.push_back(seg);
        for (int bar = 0; bar < part.bars; ++bar, ++barIndex) {
            double barStart = cursor + bar * barSec;
            const auto& chord = chords[barIndex % 4];
            double ramp = part.kind == SectionKind::Build
                              ? 0.6 + 0.4 * (bar + 1.0) / std::max(1, part.bars)
                              : 1.0;
            double e = part.energy * ramp;
            // Pad chord (whole bar) — present even in intro, quiet.
            for (int semi : chord)
                addTone(barStart, barSec, spec.rootHz * 2 * std::pow(2.0, semi / 12.0),
                        0.05 + 0.05 * e, 0.4);
            for (int beat = 0; beat < 4; ++beat) {
                double t = barStart + beat * spb;
                if (part.kind != SectionKind::Intro && part.kind != SectionKind::Outro)
                    addKick(t, 0.55 * e);
                if (part.kind == SectionKind::Drop || part.kind == SectionKind::Build)
                    addTone(t, spb * 0.9,
                            spec.rootHz * std::pow(2.0, chord[0] / 12.0), 0.34 * e, 3.0);
                if (e > 0.3) addHat(t + spb / 2, 0.10 * e);
                // Melody: 8th notes in drop/build, sparse elsewhere.
                for (int eighth = 0; eighth < 2; ++eighth) {
                    int step = (barIndex * 8 + beat * 2 + eighth) % 16;
                    bool play = part.kind == SectionKind::Drop ||
                                (part.kind == SectionKind::Build && eighth == 0) ||
                                (part.kind == SectionKind::Breakdown && beat % 2 == 0 && eighth == 0);
                    if (play)
                        addTone(t + eighth * spb / 2, spb * 0.45,
                                spec.rootHz * 4 * std::pow(2.0, melodyPattern[step] / 12.0),
                                0.16 * e + 0.03, 4.0);
                }
            }
        }
        cursor = seg.endSec;
    }
    // Normalise to 0.89 peak.
    float peak = 0;
    for (float v : out.samples) peak = std::max(peak, std::abs(v));
    if (peak > 0) for (float& v : out.samples) v *= 0.89f / peak;
    return out;
}

// ---------------------------------------------------------------- analysis
const SectionSegment* TrackAnalysis::sectionAt(double t) const {
    for (auto& s : sections) if (t >= s.startSec && t < s.endSec) return &s;
    return sections.empty() ? nullptr : &sections.back();
}

TrackAnalysis analyzeTrack(const std::string& trackId, std::span<const float> samples,
                           int sampleRate, const AnalysisConfig& cfg) {
    TrackAnalysis a;
    a.trackId = trackId; a.sampleRate = sampleRate;
    a.provenance = "rule-based DSP: STFT flux onsets, autocorr BPM, bar-energy structure, chroma key";
    if (samples.empty() || sampleRate <= 0) {
        a.warnings.push_back("empty input or invalid sample rate");
        return a;
    }
    a.durationSec = static_cast<double>(samples.size()) / sampleRate;
    double sumSq = 0; float peak = 0;
    for (float v : samples) { sumSq += double(v) * v; peak = std::max(peak, std::abs(v)); }
    a.rms = std::sqrt(sumSq / samples.size());
    a.peak = peak;
    a.crestFactorDb = a.rms > 0 ? 20 * std::log10(a.peak / a.rms) : 0;
    a.loudnessApproxDbfs = a.rms > 0 ? 20 * std::log10(a.rms) : -120;
    if (a.durationSec < 2.0) a.warnings.push_back("track shorter than 2 s: BPM/structure unreliable");
    if (peak >= 0.999f) a.warnings.push_back("peak at full scale: possible clipping");

    // Waveform peaks.
    a.waveformPeaks.assign(cfg.waveformBuckets, 0.0f);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        std::size_t b = std::min(cfg.waveformBuckets - 1,
                                 i * cfg.waveformBuckets / samples.size());
        a.waveformPeaks[b] = std::max(a.waveformPeaks[b], std::abs(samples[i]));
    }

    // STFT frames.
    const std::size_t fftSize = 2048, hop = 512;
    const double hopSec = static_cast<double>(hop) / sampleRate;
    std::vector<double> frameRms, flux, bassRatio, centroid;
    std::vector<double> chroma(12, 0.0);
    std::vector<double> prevMag;
    std::size_t silent = 0;
    if (samples.size() >= fftSize) {
        std::vector<std::complex<double>> buf(fftSize);
        for (std::size_t start = 0; start + fftSize <= samples.size(); start += hop) {
            double e = 0;
            for (std::size_t i = 0; i < fftSize; ++i) {
                double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (fftSize - 1));
                double v = samples[start + i];
                e += v * v;
                buf[i] = v * w;
            }
            double rms = std::sqrt(e / fftSize);
            frameRms.push_back(rms);
            if (rms < cfg.silenceRms) ++silent;
            fft(buf);
            std::vector<double> mag(fftSize / 2);
            double tot = 0, bass = 0, centNum = 0;
            for (std::size_t k = 1; k < fftSize / 2; ++k) {
                mag[k] = std::abs(buf[k]);
                double f = static_cast<double>(k) * sampleRate / fftSize;
                tot += mag[k]; centNum += f * mag[k];
                if (f < 180) bass += mag[k];
                if (f >= 55 && f <= 2000) {
                    int pc = static_cast<int>(std::llround(12 * std::log2(f / 440.0))) % 12;
                    if (pc < 0) pc += 12;
                    chroma[pc] += mag[k] * rms;  // weight loud frames
                }
            }
            bassRatio.push_back(tot > 0 ? bass / tot : 0);
            centroid.push_back(tot > 0 ? centNum / tot : 0);
            double fl = 0;
            if (!prevMag.empty())
                for (std::size_t k = 1; k < fftSize / 2; ++k)
                    fl += std::max(0.0, mag[k] - prevMag[k]);
            flux.push_back(fl);
            prevMag = std::move(mag);
        }
    }
    if (frameRms.empty()) { a.warnings.push_back("too short for STFT analysis"); return a; }
    a.silenceRatio = static_cast<double>(silent) / frameRms.size();
    if (a.silenceRatio > 0.9) a.warnings.push_back("mostly silent");
    a.spectralCentroidHz = std::accumulate(centroid.begin(), centroid.end(), 0.0) / centroid.size();
    {
        auto sorted = frameRms;
        std::sort(sorted.begin(), sorted.end());
        auto pct = [&](double p) { return sorted[std::min(sorted.size() - 1,
                                       static_cast<std::size_t>(p * sorted.size()))]; };
        double lo = pct(0.10), hi = pct(0.95);
        a.dynamicRangeDb = (lo > 1e-6 && hi > lo) ? 20 * std::log10(hi / lo) : 0;
    }

    // Onsets: flux peaks above adaptive (median-ish) threshold.
    {
        auto sorted = flux; std::sort(sorted.begin(), sorted.end());
        double med = sorted[sorted.size() / 2];
        double p90 = sorted[static_cast<std::size_t>(0.9 * (sorted.size() - 1))];
        double thr = med + 0.35 * (p90 - med);
        std::size_t lastOnset = 0;
        for (std::size_t i = 1; i + 1 < flux.size(); ++i) {
            if (flux[i] > thr && flux[i] >= flux[i - 1] && flux[i] >= flux[i + 1] &&
                (a.onsetTimesSec.empty() || i - lastOnset >= 4)) {
                a.onsetTimesSec.push_back(i * hopSec);
                lastOnset = i;
            }
        }
    }

    // BPM by autocorrelation of flux envelope (with octave preference for
    // the fundamental: penalise lags that are exact multiples handled by
    // searching the full range and preferring shorter lag on near-ties).
    {
        double mean = std::accumulate(flux.begin(), flux.end(), 0.0) / flux.size();
        std::vector<double> env(flux.size());
        for (std::size_t i = 0; i < flux.size(); ++i) env[i] = flux[i] - mean;
        int minLag = std::max(2, static_cast<int>(60.0 / cfg.maxBpm / hopSec));
        int maxLag = static_cast<int>(60.0 / cfg.minBpm / hopSec);
        double best = -1e18; int bestLag = 0;
        std::vector<double> corr(maxLag + 2, 0);
        for (int lag = minLag; lag <= maxLag && lag < static_cast<int>(env.size()); ++lag) {
            double c = 0;
            for (std::size_t i = 0; i + lag < env.size(); ++i) c += env[i] * env[i + lag];
            corr[lag] = c / (env.size() - lag);
        }
        for (int lag = minLag; lag <= maxLag && lag < static_cast<int>(env.size()); ++lag) {
            // Slight bias to shorter lags counters double-period lock.
            double score = corr[lag] * (1.0 - 0.08 * (lag - minLag) / std::max(1, maxLag - minLag));
            if (score > best) { best = score; bestLag = lag; }
        }
        if (bestLag > 0 && best > 0) {
            double lag = bestLag;
            if (bestLag > minLag && bestLag < maxLag) {  // parabolic refine
                double y0 = corr[bestLag - 1], y1 = corr[bestLag], y2 = corr[bestLag + 1];
                double d = y0 - 2 * y1 + y2;
                if (std::abs(d) > 1e-12) lag += 0.5 * (y0 - y2) / d;
            }
            a.grid.bpm = 60.0 / (lag * hopSec);
            double energy = 0;
            for (double v : env) energy += v * v;
            energy /= env.size();
            a.grid.confidence = clamp01(energy > 0 ? corr[bestLag] / energy : 0);
            // Beat phase: offset maximising flux sampled on the grid.
            double spb = 60.0 / a.grid.bpm;
            double bestPhase = 0, bestScore = -1;
            for (int s = 0; s < 64; ++s) {
                double phase = spb * s / 64, score = 0;
                for (double t = phase; t < a.durationSec; t += spb) {
                    std::size_t idx = static_cast<std::size_t>(t / hopSec);
                    if (idx < flux.size()) score += flux[idx];
                }
                if (score > bestScore) { bestScore = score; bestPhase = phase; }
            }
            a.grid.firstDownbeatSec = bestPhase;
            for (double t = bestPhase; t <= a.durationSec; t += spb)
                a.grid.beatTimesSec.push_back(t);
            for (std::size_t i = 0; i < a.grid.beatTimesSec.size(); i += 4)
                a.grid.barTimesSec.push_back(a.grid.beatTimesSec[i]);
            if (a.grid.confidence < 0.25)
                a.warnings.push_back("low BPM confidence: verify grid manually");
        } else {
            a.warnings.push_back("no periodic onset structure: BPM unknown");
        }
    }

    // Key from chroma vs Krumhansl profiles.
    {
        static const double majorP[12] = {6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
        static const double minorP[12] = {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
        static const char* names[12] = {"A","A#","B","C","C#","D","D#","E","F","F#","G","G#"};
        double total = std::accumulate(chroma.begin(), chroma.end(), 0.0);
        if (total > 0) {
            double bestScore = -1e18, second = -1e18; int bestRoot = 0; bool bestMinor = true;
            for (int root = 0; root < 12; ++root)
                for (int mode = 0; mode < 2; ++mode) {
                    double s = 0;
                    for (int i = 0; i < 12; ++i)
                        s += chroma[(root + i) % 12] / total * (mode ? minorP[i] : majorP[i]);
                    if (s > bestScore) { second = bestScore; bestScore = s; bestRoot = root; bestMinor = mode; }
                    else second = std::max(second, s);
                }
            a.estimatedKey = std::string(names[bestRoot]) + (bestMinor ? " minor" : " major");
            a.keyConfidence = clamp01((bestScore - second) * 4.0);
        }
    }

    // Structure: per-bar energy/bass, labelled by level + position + trend.
    {
        std::vector<double> barE, barB;
        std::vector<double> bounds;
        if (a.grid.barTimesSec.size() >= 2) {
            bounds = a.grid.barTimesSec;
            if (bounds.front() > 0.5) bounds.insert(bounds.begin(), 0.0);
            if (bounds.back() < a.durationSec - 0.5) bounds.push_back(a.durationSec);
        } else {
            for (int i = 0; i <= 8; ++i) bounds.push_back(a.durationSec * i / 8);
        }
        for (std::size_t b = 0; b + 1 < bounds.size(); ++b) {
            std::size_t i0 = static_cast<std::size_t>(bounds[b] / hopSec);
            std::size_t i1 = std::min(frameRms.size(),
                                      static_cast<std::size_t>(bounds[b + 1] / hopSec));
            double e = 0, br = 0; std::size_t n = 0;
            for (std::size_t i = i0; i < i1; ++i) { e += frameRms[i]; br += bassRatio[i]; ++n; }
            barE.push_back(n ? e / n : 0);
            barB.push_back(n ? br / n : 0);
        }
        double maxE = *std::max_element(barE.begin(), barE.end());
        // Change-point segmentation (penalised DP) over per-bar
        // [log-energy, bass-ratio] features, min segment 2 bars; then
        // segments are labelled by level + position. This finds real
        // boundaries instead of threshold flicker.
        const std::size_t nb = barE.size();
        std::vector<std::pair<double,double>> feat(nb);
        for (std::size_t i = 0; i < nb; ++i)
            feat[i] = {std::log(std::max(1e-6, barE[i])), 2.0 * barB[i]};
        auto segCost = [&](std::size_t lo, std::size_t hi) {
            double m0 = 0, m1 = 0;
            for (std::size_t i = lo; i < hi; ++i) { m0 += feat[i].first; m1 += feat[i].second; }
            m0 /= (hi - lo); m1 /= (hi - lo);
            double c = 0;
            for (std::size_t i = lo; i < hi; ++i) {
                double d0 = feat[i].first - m0, d1 = feat[i].second - m1;
                c += d0 * d0 + d1 * d1;
            }
            return c;
        };
        const double penalty = 0.22;
        std::vector<double> dp(nb + 1, 1e18);
        std::vector<std::size_t> back(nb + 1, 0);
        dp[0] = -penalty;
        for (std::size_t hi = 1; hi <= nb; ++hi)
            for (std::size_t lo = 0; lo < hi; ++lo) {
                if (hi - lo < 2 && !(lo == 0 && hi == nb) && hi != nb) continue;
                if (dp[lo] >= 1e17) continue;
                double c = dp[lo] + segCost(lo, hi) + penalty;
                if (c < dp[hi]) { dp[hi] = c; back[hi] = lo; }
            }
        std::vector<std::pair<std::size_t,std::size_t>> segs;
        for (std::size_t hi = nb; hi > 0;) {
            std::size_t lo = back[hi];
            segs.emplace_back(lo, hi);
            hi = lo;
        }
        std::reverse(segs.begin(), segs.end());
        std::vector<double> segE(segs.size(), 0);
        for (std::size_t k = 0; k < segs.size(); ++k) {
            for (std::size_t i = segs[k].first; i < segs[k].second; ++i) segE[k] += barE[i];
            segE[k] /= (segs[k].second - segs[k].first);
        }
        double peakSegE = segE.empty() ? 0 : *std::max_element(segE.begin(), segE.end());
        std::vector<SectionKind> labels(nb, SectionKind::Unknown);
        bool seenDrop = false;
        for (std::size_t k = 0; k < segs.size(); ++k) {
            double rel = peakSegE > 0 ? segE[k] / peakSegE : 0;
            SectionKind kind;
            if (rel >= 0.72) { kind = SectionKind::Drop; seenDrop = true; }
            else if (!seenDrop && k == 0) kind = SectionKind::Intro;
            else if (!seenDrop) kind = SectionKind::Build;
            else if (k + 1 == segs.size()) kind = SectionKind::Outro;
            else kind = SectionKind::Breakdown;
            for (std::size_t i = segs[k].first; i < segs[k].second; ++i) labels[i] = kind;
        }
        (void)maxE;
        for (std::size_t i = 0; i < labels.size();) {
            std::size_t j = i;
            double e = 0, br = 0;
            while (j < labels.size() && labels[j] == labels[i]) { e += barE[j]; br += barB[j]; ++j; }
            SectionSegment seg;
            seg.kind = labels[i];
            seg.startSec = bounds[i];
            seg.endSec = bounds[std::min(j, bounds.size() - 1)];
            seg.meanEnergy = e / (j - i);
            seg.bassRatio = br / (j - i);
            seg.confidence = clamp01(0.45 + 0.5 * a.grid.confidence);
            seg.provenance = "change-point DP over bar log-energy+bass, labelled by level+position";
            a.sections.push_back(seg);
            i = j;
        }
    }
    return a;
}

// ---------------------------------------------------------------- fingerprint
namespace {
std::vector<Landmark> extractLandmarks(std::span<const float> samples, int sampleRate) {
    std::vector<Landmark> out;
    if (sampleRate <= 0 || samples.size() < 4096) return out;
    // Gain normalisation.
    double sumSq = 0;
    for (float v : samples) sumSq += double(v) * v;
    double rms = std::sqrt(sumSq / samples.size());
    if (rms < 1e-6) return out;
    double gain = 0.25 / rms;
    const std::size_t fftSize = 2048, hop = 512;
    struct Peak { std::size_t frame; int semitone; double mag; };
    std::vector<Peak> peaks;
    std::vector<std::complex<double>> buf(fftSize);
    std::size_t frame = 0;
    for (std::size_t start = 0; start + fftSize <= samples.size(); start += hop, ++frame) {
        for (std::size_t i = 0; i < fftSize; ++i) {
            double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (fftSize - 1));
            buf[i] = samples[start + i] * gain * w;
        }
        fft(buf);
        std::vector<std::pair<double, int>> cand;  // (mag, bin)
        for (std::size_t k = 2; k + 1 < fftSize / 2; ++k) {
            double f = static_cast<double>(k) * sampleRate / fftSize;
            if (f < 70 || f > 5200) continue;
            double m = std::abs(buf[k]);
            if (m > std::abs(buf[k - 1]) && m >= std::abs(buf[k + 1]) && m > 1.2)
                cand.emplace_back(m, static_cast<int>(k));
        }
        std::sort(cand.begin(), cand.end(), [](auto& x, auto& y) { return x.first > y.first; });
        for (std::size_t i = 0; i < std::min<std::size_t>(cand.size(), 4); ++i) {
            double f = static_cast<double>(cand[i].second) * sampleRate / fftSize;
            int semi = static_cast<int>(std::llround(12 * std::log2(f / 55.0)));
            peaks.push_back({frame, std::clamp(semi, 0, 127), cand[i].first});
        }
    }
    // Anchor/target pairs: dt 2..48 frames (~0.05..1.1 s at hop 512/22k).
    for (std::size_t i = 0; i < peaks.size(); ++i) {
        int paired = 0;
        for (std::size_t j = i + 1; j < peaks.size() && paired < 6; ++j) {
            long dt = static_cast<long>(peaks[j].frame) - static_cast<long>(peaks[i].frame);
            if (dt < 2) continue;
            if (dt > 48) break;
            std::uint64_t h = (static_cast<std::uint64_t>(peaks[i].semitone) << 24) |
                              (static_cast<std::uint64_t>(peaks[j].semitone) << 16) |
                              static_cast<std::uint64_t>(dt / 2);
            out.push_back({h, static_cast<double>(peaks[i].frame) * hop / sampleRate});
            ++paired;
        }
    }
    return out;
}
}  // namespace

Fingerprint enrollFingerprint(const std::string& trackId, std::span<const float> samples,
                              int sampleRate) {
    Fingerprint fp;
    fp.trackId = trackId;
    fp.durationSec = sampleRate > 0 ? static_cast<double>(samples.size()) / sampleRate : 0;
    fp.landmarks = extractLandmarks(samples, sampleRate);
    std::string acc;
    for (auto& l : fp.landmarks) acc += std::to_string(l.hash) + "@" +
                                         std::to_string(static_cast<long long>(l.timeSec * 100)) + ";";
    fp.contentDigest = hex64(fnv1a(acc));
    return fp;
}
std::string serializeFingerprint(const Fingerprint& fp) {
    std::ostringstream o;
    o << "LUMENFP1\n" << fp.trackId << "\n" << fp.durationSec << "\n" << fp.contentDigest << "\n";
    for (auto& l : fp.landmarks) o << l.hash << " " << l.timeSec << "\n";
    return o.str();
}
bool deserializeFingerprint(const std::string& text, Fingerprint& out, std::string& error) {
    std::istringstream in(text);
    std::string magic;
    if (!std::getline(in, magic) || magic != "LUMENFP1") { error = "bad magic"; return false; }
    if (!std::getline(in, out.trackId)) { error = "missing track id"; return false; }
    if (!(in >> out.durationSec)) { error = "missing duration"; return false; }
    if (!(in >> out.contentDigest)) { error = "missing digest"; return false; }
    out.landmarks.clear();
    Landmark l;
    while (in >> l.hash >> l.timeSec) out.landmarks.push_back(l);
    if (out.landmarks.empty()) { error = "no landmarks"; return false; }
    return true;
}

void FingerprintIndex::add(Fingerprint fp) {
    remove(fp.trackId);
    entries_.push_back(std::move(fp));
}
bool FingerprintIndex::remove(const std::string& id) {
    auto it = std::remove_if(entries_.begin(), entries_.end(),
                             [&](const Fingerprint& f) { return f.trackId == id; });
    bool removed = it != entries_.end();
    entries_.erase(it, entries_.end());
    return removed;
}
void FingerprintIndex::clear() { entries_.clear(); }
bool FingerprintIndex::contains(const std::string& id) const {
    return std::any_of(entries_.begin(), entries_.end(),
                       [&](const Fingerprint& f) { return f.trackId == id; });
}
std::size_t FingerprintIndex::landmarkCount() const {
    std::size_t n = 0;
    for (auto& e : entries_) n += e.landmarks.size();
    return n;
}
RecognitionResult FingerprintIndex::query(std::span<const float> samples, int sampleRate) const {
    return queryLandmarks(extractLandmarks(samples, sampleRate));
}
RecognitionResult FingerprintIndex::queryLandmarks(const std::vector<Landmark>& query) const {
    RecognitionResult r;
    r.queryLandmarks = query.size();
    r.provenance = "landmark offset voting, open-set rejection (votes+score+margin)";
    if (query.empty() || entries_.empty()) return r;
    // Index: hash -> (entry, time)
    std::unordered_map<std::uint64_t, std::vector<std::pair<std::size_t, double>>> index;
    for (std::size_t e = 0; e < entries_.size(); ++e)
        for (auto& l : entries_[e].landmarks) index[l.hash].emplace_back(e, l.timeSec);
    // Vote in 0.25 s offset buckets per entry.
    struct Bucket { std::size_t votes = 0; double offsetSum = 0; };
    std::unordered_map<long long, Bucket> buckets;  // key: entry<<32 | bucketIdx+offset
    for (auto& q : query) {
        auto it = index.find(q.hash);
        if (it == index.end() || it->second.size() > 64) continue;  // too common
        for (auto& [e, t] : it->second) {
            double offset = t - q.timeSec;
            long long b = static_cast<long long>(std::llround(offset / 0.25));
            long long key = (static_cast<long long>(e) << 32) ^ (b & 0xffffffffll);
            auto& bk = buckets[key];
            ++bk.votes; bk.offsetSum += offset;
        }
    }
    std::unordered_map<std::size_t, RecognitionCandidate> best;
    for (auto& [key, bk] : buckets) {
        std::size_t e = static_cast<std::size_t>(key >> 32);
        auto& cand = best[e];
        if (bk.votes > cand.votes) {
            cand.trackId = entries_[e].trackId;
            cand.votes = bk.votes;
            cand.positionSec = bk.offsetSum / bk.votes;
        }
    }
    for (auto& [e, cand] : best) {
        cand.score = static_cast<double>(cand.votes) / query.size();
        r.candidates.push_back(cand);
    }
    std::sort(r.candidates.begin(), r.candidates.end(),
              [](const RecognitionCandidate& x, const RecognitionCandidate& y) {
                  return x.votes > y.votes;
              });
    if (r.candidates.size() > 5) r.candidates.resize(5);
    if (!r.candidates.empty()) {
        auto& top = r.candidates[0];
        double margin = r.candidates.size() > 1
                            ? static_cast<double>(top.votes) /
                                  std::max<std::size_t>(1, r.candidates[1].votes)
                            : 99.0;
        if (top.votes >= 12 && top.score >= 0.08 && margin >= 1.6)
            r.state = RecognitionState::Recognized;
        else if (top.votes >= 6 && top.score >= 0.03)
            r.state = RecognitionState::Uncertain;
    }
    return r;
}

// ---------------------------------------------------------------- proposal
ShowProposal proposeShow(const TrackAnalysis& a, const ProposalOptions& opt) {
    ShowProposal p;
    p.trackId = a.trackId;
    p.provenance = "section-driven heuristic proposal; preview/apply/undo, no live output";
    double strobeCap = std::clamp(opt.maxStrobeHz, 0.0, 3.0);  // hard photosafety cap
    if (opt.maxStrobeHz > 3.0) p.warnings.push_back("strobe request above 3 Hz clamped for photosafety");
    double cap = clamp01(opt.intensityCap);
    static const char* palette[4] = {"#6366f1", "#22d3ee", "#818cf8", "#0ea5e9"};
    int n = 0;
    auto addCue = [&](double t, SectionKind kind, double intensity, const std::string& move,
                      const std::string& fx, double strobe, double conf, const std::string& why) {
        CueProposal c;
        c.id = "cue-" + std::to_string(++n);
        c.timeSec = t; c.section = kind;
        c.intensity = std::min(cap, clamp01(intensity));
        c.colorHex = palette[(n - 1) % 4];
        c.movement = move; c.effect = fx;
        c.strobeHz = opt.allowStrobe ? std::min(strobe, strobeCap) : 0.0;
        c.confidence = clamp01(conf);
        c.rationale = why;
        p.cues.push_back(c);
    };
    for (auto& s : a.sections) {
        switch (s.kind) {
            case SectionKind::Intro:
                addCue(s.startSec, s.kind, 0.25, "slow-pan", "wash", 0, s.confidence,
                       "intro: low energy, establish look");
                break;
            case SectionKind::Build:
                addCue(s.startSec, s.kind, 0.55, "rising-sweep", "chase", 0, s.confidence,
                       "build: rising energy, increasing motion");
                if (s.durationSec() > 4)
                    addCue(s.endSec - 2.0, s.kind, 0.8, "narrow-focus", "pulse", 0, s.confidence,
                           "pre-drop tension cue");
                break;
            case SectionKind::Drop: {
                addCue(s.startSec, s.kind, 1.0, "beat-snap", "pulse", 2.0, s.confidence,
                       "drop: peak energy, full intensity (strobe capped)");
                // Phrase cues every ~8 bars inside a long drop.
                double phrase = a.grid.bpm > 0 ? 32 * 60.0 / a.grid.bpm : 16.0;
                for (double t = s.startSec + phrase; t < s.endSec - 1; t += phrase)
                    addCue(t, s.kind, 0.9, "beat-snap", "chase", 0, s.confidence * 0.9,
                           "drop phrase variation");
                break;
            }
            case SectionKind::Breakdown:
                addCue(s.startSec, s.kind, 0.35, "slow-pan", "wash", 0, s.confidence,
                       "breakdown: pull back, breathing room");
                break;
            case SectionKind::Outro:
                addCue(s.startSec, s.kind, 0.2, "static", "wash", 0, s.confidence,
                       "outro: settle for mix-out");
                break;
            default:
                addCue(s.startSec, s.kind, 0.4, "slow-pan", "wash", 0, s.confidence * 0.7,
                       "unclassified section: conservative default");
                break;
        }
    }
    if (p.cues.empty()) p.warnings.push_back("no sections analysed: no cues proposed");
    std::sort(p.cues.begin(), p.cues.end(),
              [](const CueProposal& x, const CueProposal& y) { return x.timeSec < y.timeSec; });
    return p;
}
std::string explainProposal(const ShowProposal& p) {
    std::ostringstream o;
    o << "Proposal for " << p.trackId << ": " << p.cues.size() << " cues. " << p.provenance << "\n";
    for (auto& c : p.cues)
        o << "  t=" << c.timeSec << "s " << toString(c.section) << " intensity=" << c.intensity
          << " " << c.effect << "/" << c.movement << " strobe=" << c.strobeHz
          << "Hz conf=" << c.confidence << " — " << c.rationale << "\n";
    for (auto& w : p.warnings) o << "  warning: " << w << "\n";
    return o.str();
}

void ProposalSession::pushUndo() {
    undoStack_.push_back(applied_);
    redoStack_.clear();
}
bool ProposalSession::applyAll() {
    if (applied_.size() == proposal_.cues.size() && !proposal_.cues.empty()) return false;
    pushUndo();
    applied_ = proposal_.cues;
    teachLog_.push_back("apply-all");
    return true;
}
bool ProposalSession::applyCue(const std::string& cueId) {
    for (auto& c : proposal_.cues) {
        if (c.id != cueId) continue;
        if (std::any_of(applied_.begin(), applied_.end(),
                        [&](const CueProposal& x) { return x.id == cueId; })) return false;
        pushUndo();
        applied_.push_back(c);
        std::sort(applied_.begin(), applied_.end(),
                  [](const CueProposal& x, const CueProposal& y) { return x.timeSec < y.timeSec; });
        teachLog_.push_back("apply:" + cueId);
        return true;
    }
    return false;
}
bool ProposalSession::rejectCue(const std::string& cueId) {
    for (auto& c : proposal_.cues) {
        if (c.id != cueId) continue;
        pushUndo();
        rejected_.push_back(c);
        applied_.erase(std::remove_if(applied_.begin(), applied_.end(),
                                       [&](const CueProposal& x) { return x.id == cueId; }),
                       applied_.end());
        teachLog_.push_back("reject:" + cueId);
        return true;
    }
    return false;
}
bool ProposalSession::undo() {
    if (undoStack_.empty()) return false;
    redoStack_.push_back(applied_);
    applied_ = undoStack_.back(); undoStack_.pop_back();
    teachLog_.push_back("undo");
    return true;
}
bool ProposalSession::redo() {
    if (redoStack_.empty()) return false;
    undoStack_.push_back(applied_);
    applied_ = redoStack_.back(); redoStack_.pop_back();
    teachLog_.push_back("redo");
    return true;
}

}  // namespace lumen::track

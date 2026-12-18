// LUMEN fprob — S22.01 synthetic fingerprint robustness evaluation.
// Original procedural corpus only (see header). Analysis only, no output.
#include "lumen/fprob/fprob.hpp"
#include "lumen/audio9/fingerprint.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <atomic>
#include <thread>
#include <unordered_map>

namespace lumen::fprob {
namespace {
constexpr double PI = 3.14159265358979323846;

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ULL) {}
    std::uint64_t next() {
        s += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    double uni() { return double(next() >> 11) / 9007199254740992.0; }
    int range(int lo, int hi) { return lo + int(next() % std::uint64_t(hi - lo + 1)); }
    double gauss() {  // Box-Muller
        double u = std::max(1e-12, uni()), v = uni();
        return std::sqrt(-2.0 * std::log(u)) * std::cos(2.0 * PI * v);
    }
};
double midiHz(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }
double rms(const std::vector<float>& x) {
    double a = 0; for (float v : x) a += double(v) * v;
    return x.empty() ? 0.0 : std::sqrt(a / double(x.size()));
}
void addTone(std::vector<float>& buf, int sr, double start, double dur,
             double hz, double amp, double decay, int partials) {
    // Phasor recurrence per partial (renormalised periodically): same
    // harmonic recipe as direct sin(), far cheaper for corpus synthesis.
    int s0 = int(start * sr), n = int(dur * sr);
    double re[8] = {1,1,1,1,1,1,1,1}, im[8] = {};
    double cr[8], ci[8];
    for (int p = 0; p < partials && p < 8; ++p) {
        double a = 2.0 * PI * hz * (p + 1) / sr;
        cr[p] = std::cos(a); ci[p] = std::sin(a);
    }
    for (int i = 0; i < n && s0 + i < int(buf.size()); ++i) {
        double t = double(i) / sr;
        double env = std::min(1.0, t / 0.008) * std::exp(-decay * t);
        double v = 0;
        for (int p = 0; p < partials && p < 8; ++p) {
            v += im[p] / double((p + 1) * (p + 1));
            double nr = re[p] * cr[p] - im[p] * ci[p];
            im[p] = re[p] * ci[p] + im[p] * cr[p];
            re[p] = nr;
        }
        if ((i & 1023) == 1023)
            for (int p = 0; p < partials && p < 8; ++p) {
                double m = std::sqrt(re[p]*re[p] + im[p]*im[p]);
                if (m > 0) { re[p] /= m; im[p] /= m; }
            }
        buf[std::size_t(s0 + i)] += float(amp * env * v);
    }
}
void addNoiseBurst(std::vector<float>& buf, int sr, double start, double dur,
                   double amp, double decay, Rng& rng, bool bright) {
    int s0 = int(start * sr), n = int(dur * sr);
    double lp = 0;
    for (int i = 0; i < n && s0 + i < int(buf.size()); ++i) {
        double t = double(i) / sr;
        double w = rng.gauss() * 0.5;
        lp += 0.25 * (w - lp);
        double v = bright ? (w - lp) : lp;
        buf[std::size_t(s0 + i)] +=
            float(amp * std::exp(-decay * t) * v);
    }
}
std::string num(double v, const char* f = "%.4f") {
    char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
}  // namespace


RefIndex buildRefIndex(const std::vector<std::pair<std::uint32_t, int>>& lm) {
    RefIndex r; r.sorted = lm; r.landmarks = lm.size(); r.valid = !lm.empty();
    std::sort(r.sorted.begin(), r.sorted.end());
    return r;
}
double matchIndexed(const std::vector<std::pair<std::uint32_t, int>>& query,
                    const RefIndex& ref) {
    if (query.empty() || !ref.valid) return 0.0;
    std::unordered_map<int, std::size_t> votes;
    std::size_t pairs = 0, best = 0;
    for (auto& [hash, frame] : query) {
        auto lo = std::lower_bound(ref.sorted.begin(), ref.sorted.end(),
            std::make_pair(hash, -1000000000));
        for (auto it = lo; it != ref.sorted.end() && it->first == hash; ++it) {
            if (++pairs > 8000000) break;
            best = std::max(best, ++votes[it->second - frame]);
        }
        if (pairs > 8000000) break;
    }
    std::size_t denom = std::min(query.size(), ref.landmarks);
    return denom ? std::min(1.0, double(best) / double(denom)) : 0.0;
}

std::vector<float> generateTrack(int index, const CorpusConfig& cfg) {
    const int sr = cfg.sampleRate;
    std::vector<float> buf(std::size_t(cfg.seconds * sr), 0.0f);
    Rng rng(cfg.seed ^ (std::uint64_t(std::uint32_t(index + 1)) *
                        0x2545F4914F6CDD1DULL));
    const int root = rng.range(43, 55);            // G2..G3 area
    const bool minor = rng.uni() < 0.5;
    const int scale[7] = {0, 2, minor ? 3 : 4, 5, 7, minor ? 8 : 9,
                          minor ? 10 : 11};
    const double bpm = rng.range(92, 132);
    const double beat = 60.0 / bpm, bar = 4.0 * beat;
    // Original progression: random walk over scale degrees, one chord/bar.
    int degree = 0;
    std::vector<int> prog;
    for (double t = 0; t < cfg.seconds; t += bar) {
        prog.push_back(degree);
        degree = std::clamp(degree + rng.range(-2, 2), 0, 6);
        if (rng.uni() < 0.25) degree = rng.range(0, 6);
    }
    const double timbre = 0.6 + 0.8 * rng.uni();   // per-track decay colour
    int barIdx = 0;
    for (double t0 = 0; t0 < cfg.seconds; t0 += bar, ++barIdx) {
        int d = prog[std::size_t(barIdx % int(prog.size()))];
        // Chord pad (triad, sustained, soft) + bass on beats 1/3.
        for (int k = 0; k < 3; ++k) {
            int deg = d + 2 * k;
            int note = root + 12 + scale[deg % 7] + 12 * (deg / 7);
            addTone(buf, sr, t0, bar * 1.02, midiHz(note), 0.10,
                    0.55 * timbre, 4);
        }
        for (int b = 0; b < 4; b += 2)
            addTone(buf, sr, t0 + b * beat, beat * 0.95,
                    midiHz(root + scale[d % 7]), 0.30, 2.2 * timbre, 3);
        // Drums: kick each beat (pitch-drop sine), snare 2/4, hats 8ths.
        for (int b = 0; b < 4; ++b) {
            int s0 = int((t0 + b * beat) * sr);
            for (int i = 0; i < sr / 8 && s0 + i < int(buf.size()); ++i) {
                double t = double(i) / sr;
                double hz = 55.0 + 90.0 * std::exp(-28.0 * t);
                buf[std::size_t(s0 + i)] +=
                    float(0.55 * std::exp(-11.0 * t) *
                          std::sin(2.0 * PI * hz * t));
            }
            if (b % 2 == 1)
                addNoiseBurst(buf, sr, t0 + b * beat, 0.16, 0.30, 16.0, rng,
                              false);
        }
        for (int e = 0; e < 8; ++e)
            addNoiseBurst(buf, sr, t0 + e * beat / 2.0, 0.05,
                          e % 2 ? 0.13 : 0.07, 55.0, rng, true);
    }
    // Melody: 8th-note random walk on the scale, per-track gate pattern.
    int melDeg = rng.range(4, 10);
    const double eighth = beat / 2.0;
    for (double t = 0; t + eighth < cfg.seconds; t += eighth) {
        melDeg = std::clamp(melDeg + rng.range(-3, 3), 0, 14);
        if (rng.uni() < 0.18) continue;  // rest
        int note = root + 24 + scale[melDeg % 7] + 12 * (melDeg / 7);
        addTone(buf, sr, t, eighth * (rng.uni() < 0.2 ? 1.9 : 0.95),
                midiHz(note), 0.34, 3.4 * timbre, 5);
    }
    double peak = 0;
    for (float v : buf) peak = std::max(peak, double(std::abs(v)));
    if (peak > 0)
        for (float& v : buf) v = float(v * 0.82 / peak);
    return buf;
}

std::vector<Condition> conditions() {
    auto c = [](const char* id, const char* label, const char* fam,
                bool op) { return Condition{id, label, fam, op}; };
    return {
        c("clean", "Clean (identity)", "clean", true),
        c("gain_m20", "Gain -20 dB", "gain", true),
        c("gain_m12", "Gain -12 dB", "gain", true),
        c("gain_p6", "Gain +6 dB (no clip stage)", "gain", true),
        c("snr_20", "White noise SNR 20 dB", "noise", true),
        c("snr_10", "White noise SNR 10 dB", "noise", true),
        c("snr_5", "White noise SNR 5 dB", "noise", false),
        c("snr_0", "White noise SNR 0 dB", "noise", false),
        c("snr_m5", "White noise SNR -5 dB", "noise", false),
        c("pink_10", "Pink-ish noise SNR 10 dB", "noise", true),
        c("pink_0", "Pink-ish noise SNR 0 dB", "noise", false),
        c("eq_tilt_up", "EQ tilt +6 dB/oct approx", "eq", true),
        c("eq_tilt_dn", "EQ tilt -6 dB/oct approx", "eq", true),
        c("echo_room", "Echo/reverb-ish multitap", "echo", true),
        c("echo_wet", "Echo wet (strong taps)", "echo", false),
        c("stretch_098", "Resample stretch x0.98", "stretch", false),
        c("stretch_102", "Resample stretch x1.02", "stretch", false),
        c("stretch_095", "Resample stretch x0.95", "stretch", false),
        c("stretch_105", "Resample stretch x1.05", "stretch", false),
        c("pitch_p50c", "Pitch +50 cents (resample)", "pitch", false),
        c("pitch_m50c", "Pitch -50 cents (resample)", "pitch", false),
        c("pitch_p1st", "Pitch +1 semitone (resample)", "pitch", false),
        c("pitch_m1st", "Pitch -1 semitone (resample)", "pitch", false),
        c("clip_03", "Hard clip at 0.30 FS", "clip", true),
        c("clip_01", "Hard clip at 0.10 FS", "clip", false),
        c("quant_8", "Quantize 8-bit", "quantize", true),
        c("quant_6", "Quantize 6-bit", "quantize", true),
        c("quant_4", "Quantize 4-bit", "quantize", false),
        c("lowpass_3k", "Lowpass ~3 kHz", "lowpass", true),
        c("excerpt_4s", "Partial excerpt 4 s @2 s", "excerpt", true),
        c("excerpt_2s", "Partial excerpt 2 s @3 s", "excerpt", false),
        c("overlap_25", "Overlap mix 25% other track", "overlap", false),
        c("overlap_50", "Overlap mix 50% other track", "overlap", false),
        c("codec_like", "Codec-like LP+6bit+SNR20", "codec", true),
    };
}

namespace {
std::vector<float> resample(const std::vector<float>& in, double factor) {
    // factor>1: longer/slower (pitch down). Linear interp, declared naive.
    std::size_t n = std::size_t(double(in.size()) * factor);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        double pos = double(i) / factor;
        std::size_t j = std::min(in.size() - 2, std::size_t(pos));
        double f = pos - double(j);
        out[i] = float(in[j] * (1.0 - f) + in[j + 1] * f);
    }
    return out;
}
std::vector<float> lowpass(const std::vector<float>& in, int sr, double hz) {
    double a = 1.0 - std::exp(-2.0 * PI * hz / sr);
    std::vector<float> out(in.size());
    double y = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        y += a * (in[i] - y);
        out[i] = float(y);
    }
    return out;
}
std::vector<float> addNoise(const std::vector<float>& in, double snrDb,
                            std::uint64_t seed, bool pinkish) {
    Rng rng(seed);
    std::vector<float> noise(in.size());
    double lp = 0;
    for (auto& v : noise) {
        double w = rng.gauss();
        lp += 0.08 * (w - lp);
        v = float(pinkish ? lp * 3.2 : w);
    }
    double scale = rms(in) / std::max(1e-9, rms(noise)) *
                   std::pow(10.0, -snrDb / 20.0);
    std::vector<float> out(in.size());
    for (std::size_t i = 0; i < in.size(); ++i)
        out[i] = float(in[i] + noise[i] * scale);
    return out;
}
}  // namespace

std::vector<float> applyCondition(const std::vector<float>& in,
                                  const std::vector<float>& other,
                                  const std::string& id, int sr,
                                  std::uint64_t seed) {
    if (in.empty()) return in;
    auto scaled = [&](double g) {
        std::vector<float> o = in;
        for (auto& v : o) v = float(v * g);
        return o;
    };
    if (id == "clean") return in;
    if (id == "gain_m20") return scaled(std::pow(10.0, -20.0 / 20.0));
    if (id == "gain_m12") return scaled(std::pow(10.0, -12.0 / 20.0));
    if (id == "gain_p6") return scaled(std::pow(10.0, 6.0 / 20.0));
    if (id.rfind("snr_", 0) == 0)
        return addNoise(in, id == "snr_m5" ? -5.0 : std::stod(id.substr(4)),
                        seed, false);
    if (id.rfind("pink_", 0) == 0)
        return addNoise(in, std::stod(id.substr(5)), seed, true);
    if (id == "eq_tilt_up" || id == "eq_tilt_dn") {
        auto lp = lowpass(in, sr, 900.0);
        std::vector<float> o(in.size());
        double g = id == "eq_tilt_up" ? 0.9 : -0.55;  // HF emphasis / cut
        for (std::size_t i = 0; i < in.size(); ++i)
            o[i] = float(in[i] + g * (in[i] - lp[i]));
        return o;
    }
    if (id == "echo_room" || id == "echo_wet") {
        bool wet = id == "echo_wet";
        const double taps[3] = {0.09, 0.17, 0.29};
        const double gains[3] = {wet ? 0.55 : 0.32, wet ? 0.42 : 0.22,
                                 wet ? 0.30 : 0.14};
        std::vector<float> o = in;
        for (int k = 0; k < 3; ++k) {
            std::size_t d = std::size_t(taps[k] * sr);
            for (std::size_t i = d; i < o.size(); ++i)
                o[i] += float(gains[k] * in[i - d]);
        }
        return o;
    }
    if (id.rfind("stretch_", 0) == 0)
        return resample(in, std::stod(id.substr(8)) / 100.0);
    if (id.rfind("pitch_", 0) == 0) {
        double cents = id.find("50c") != std::string::npos
                           ? 50.0 : 100.0;
        if (id[6] == 'm') cents = -cents;
        // Resample pitch shift: duration changes inversely (declared).
        return resample(in, std::pow(2.0, -cents / 1200.0));
    }
    if (id.rfind("clip_", 0) == 0) {
        double lim = id == "clip_03" ? 0.30 : 0.10;
        std::vector<float> o = in;
        for (auto& v : o) v = float(std::clamp(double(v), -lim, lim));
        return o;
    }
    if (id.rfind("quant_", 0) == 0) {
        int bits = std::stoi(id.substr(6));
        double step = 2.0 / double(1 << bits);
        std::vector<float> o = in;
        for (auto& v : o) v = float(std::round(v / step) * step);
        return o;
    }
    if (id == "lowpass_3k") return lowpass(in, sr, 3000.0);
    if (id.rfind("excerpt_", 0) == 0) {
        double len = id == "excerpt_4s" ? 4.0 : 2.0;
        double at = id == "excerpt_4s" ? 2.0 : 3.0;
        std::size_t s0 = std::min(in.size() - 1, std::size_t(at * sr));
        std::size_t n = std::min(in.size() - s0, std::size_t(len * sr));
        return std::vector<float>(in.begin() + long(s0),
                                  in.begin() + long(s0 + n));
    }
    if (id.rfind("overlap_", 0) == 0 && !other.empty()) {
        double w = id == "overlap_25" ? 0.25 : 0.50;
        std::vector<float> o(in.size());
        for (std::size_t i = 0; i < in.size(); ++i)
            o[i] = float((1.0 - w) * in[i] +
                         w * other[i % other.size()]);
        return o;
    }
    if (id == "codec_like") {
        auto o = lowpass(in, sr, 3400.0);
        double step = 2.0 / 64.0;
        for (auto& v : o) v = float(std::round(v / step) * step);
        return addNoise(o, 20.0, seed, false);
    }
    return in;
}

EvalReport runEval(const CorpusConfig& cfg) {
    EvalReport rep;
    rep.tracks = cfg.tracks; rep.queryTracks = cfg.queryTracks;
    rep.impostorTracks = cfg.impostorTracks;
    rep.sampleRate = cfg.sampleRate; rep.seconds = cfg.seconds;
    if (cfg.tracks < 2 || cfg.queryTracks < 1) return rep;
    using Clock = std::chrono::steady_clock;
    auto toPairs = [](const audio9::Fingerprint& fp) {
        std::vector<std::pair<std::uint32_t, int>> v;
        v.reserve(fp.landmarks.size());
        for (auto& lm : fp.landmarks) v.emplace_back(lm.hash, lm.frame);
        return v;
    };
    std::vector<std::vector<float>> tracks;
    std::vector<RefIndex> refs;
    for (int i = 0; i < cfg.tracks; ++i) {
        tracks.push_back(generateTrack(i, cfg));
        refs.push_back(buildRefIndex(toPairs(
            audio9::computeFingerprint(tracks.back(), cfg.sampleRate))));
    }
    std::vector<int> qidx;
    for (int q = 0; q < cfg.queryTracks; ++q)
        qidx.push_back(q * cfg.tracks / cfg.queryTracks);
    struct Raw { double trueScore = -1, bestWrong = -1; int argmax = -1; };
    auto conds = conditions();
    std::vector<std::vector<Raw>> raw(
        conds.size(), std::vector<Raw>(std::size_t(cfg.queryTracks)));
    std::vector<double> impostorBest(
        std::size_t(std::max(0, cfg.impostorTracks)) * 2, -1.0);
    auto searchAudio = [&](const std::vector<float>& audio, int trueIdx) {
        auto q = toPairs(audio9::computeFingerprint(audio, cfg.sampleRate));
        Raw r; double best = -1;
        for (int i = 0; i < cfg.tracks; ++i) {
            double sc = matchIndexed(q, refs[std::size_t(i)]);
            if (sc > best) { best = sc; r.argmax = i; }
            if (i == trueIdx) r.trueScore = sc;
            else r.bestWrong = std::max(r.bestWrong, sc);
        }
        return r;
    };
    // Parallel over (condition x query) + impostor tasks; results are
    // written to disjoint slots, so the report is deterministic.
    const std::size_t nCondTasks = conds.size() * std::size_t(cfg.queryTracks);
    const std::size_t nTasks = nCondTasks + impostorBest.size();
    std::atomic<std::size_t> next{0};
    auto worker = [&]() {
        for (std::size_t t = next.fetch_add(1); t < nTasks;
             t = next.fetch_add(1)) {
            if (t < nCondTasks) {
                std::size_t ci = t / std::size_t(cfg.queryTracks);
                int qi = qidx[t % std::size_t(cfg.queryTracks)];
                auto audio = applyCondition(
                    tracks[std::size_t(qi)],
                    tracks[std::size_t((qi + 7) % cfg.tracks)],
                    conds[ci].id, cfg.sampleRate,
                    cfg.seed ^ std::uint64_t(qi * 131 + int(conds[ci].id.size())));
                raw[ci][t % std::size_t(cfg.queryTracks)] =
                    searchAudio(audio, qi);
            } else {
                std::size_t k = t - nCondTasks;
                auto tr = generateTrack(100000 + int(k / 2), cfg);
                if (k % 2 == 1)
                    tr = addNoise(tr, 10.0, cfg.seed ^ std::uint64_t(k / 2),
                                  false);
                impostorBest[k] = searchAudio(tr, -1).bestWrong;
            }
        }
    };
    unsigned nThreads = std::clamp(std::thread::hardware_concurrency(), 1u, 4u);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < nThreads; ++i) pool.emplace_back(worker);
    worker();
    for (auto& th : pool) th.join();
    // Latency: single-threaded serial sample (8 clean queries), declared.
    double extractMs = 0, searchMs = 0;
    int latN = std::min(8, cfg.queryTracks);
    for (int q = 0; q < latN; ++q) {
        auto t0 = Clock::now();
        auto fp = audio9::computeFingerprint(
            tracks[std::size_t(qidx[std::size_t(q)])], cfg.sampleRate);
        auto t1 = Clock::now();
        auto pairs = toPairs(fp);
        double sink = 0;
        for (auto& ref : refs) sink += matchIndexed(pairs, ref);
        auto t2 = Clock::now();
        if (sink < -1) std::printf("unreachable\n");
        extractMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
        searchMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
    }
    rep.meanExtractMs = latN ? extractMs / latN : 0;
    rep.meanSearchMs = latN ? searchMs / latN : 0;
    rep.impostorQueries = int(impostorBest.size());
    if (!impostorBest.empty()) {
        rep.impostorMeanBest =
            std::accumulate(impostorBest.begin(), impostorBest.end(), 0.0) /
            double(impostorBest.size());
        rep.impostorMaxBest =
            *std::max_element(impostorBest.begin(), impostorBest.end());
    }
    std::vector<double> genuine, negatives = impostorBest;
    for (std::size_t ci = 0; ci < conds.size(); ++ci) {
        if (!conds[ci].operational) continue;
        for (auto& r : raw[ci]) {
            genuine.push_back(r.trueScore);
            negatives.push_back(r.bestWrong);
        }
    }
    auto rates = [&](double thr, double& far, double& frr) {
        long long fa = 0, fr = 0;
        for (double v : negatives) if (v >= thr) ++fa;
        for (double v : genuine) if (v < thr) ++fr;
        far = negatives.empty() ? 0 : double(fa) / double(negatives.size());
        frr = genuine.empty() ? 0 : double(fr) / double(genuine.size());
    };
    double bestJ = -2, bestThr = 0.12;
    for (double thr = 0.01; thr <= 0.801; thr += 0.01) {
        double far, frr; rates(thr, far, frr);
        double j = (1.0 - frr) - far;
        if (j >= bestJ) { bestJ = j; bestThr = thr; }
    }
    rep.calibratedThreshold = bestThr;
    rates(bestThr, rep.farAtCalibrated, rep.frrAtCalibrated);
    rates(0.12, rep.farAt012, rep.frrAt012);
    rates(0.35, rep.farAt035, rep.frrAt035);
    for (std::size_t ci = 0; ci < conds.size(); ++ci) {
        ConditionResult cr;
        cr.id = conds[ci].id; cr.label = conds[ci].label;
        cr.family = conds[ci].family;
        cr.queries = int(raw[ci].size());
        int hits = 0, accepted = 0;
        double ts = 0, bw = 0;
        for (std::size_t q = 0; q < raw[ci].size(); ++q) {
            auto& r = raw[ci][q];
            bool hit = r.argmax == qidx[q];
            hits += hit ? 1 : 0;
            accepted += (hit && r.trueScore >= bestThr) ? 1 : 0;
            if (!hit && r.bestWrong >= bestThr) ++cr.falseAccepts;
            ts += r.trueScore; bw += r.bestWrong;
            cr.maxBestWrongScore = std::max(cr.maxBestWrongScore, r.bestWrong);
        }
        cr.recallAt1 = double(hits) / cr.queries;
        cr.acceptedRecall = double(accepted) / cr.queries;
        cr.meanTrueScore = ts / cr.queries;
        cr.meanBestWrongScore = bw / cr.queries;
        rep.matrix.push_back(cr);
        if (cr.recallAt1 < 0.90) {
            char b[256];
            std::snprintf(b, sizeof b,
                          "%s: recall@1 %.3f, mean true score %.3f vs best-"
                          "wrong %.3f (%d/%d queries)",
                          cr.label.c_str(), cr.recallAt1, cr.meanTrueScore,
                          cr.meanBestWrongScore, hits, cr.queries);
            rep.failures.push_back(b);
        }
    }
    if (rep.failures.empty())
        rep.failures.push_back(
            "no condition below recall@1 0.90 on this synthetic corpus");
    rep.valid = true;
    return rep;
}

std::string EvalReport::json() const {
    std::string s = "{\"valid\":" + std::string(valid ? "true" : "false") +
        ",\"syntheticOnly\":true,\"corpus\":\"original procedural synthesis"
        " (chords/melody/bass/drums), no real music, no dataset\""
        ",\"tracks\":" + std::to_string(tracks) +
        ",\"queryTracks\":" + std::to_string(queryTracks) +
        ",\"impostorTracks\":" + std::to_string(impostorTracks) +
        ",\"sampleRate\":" + std::to_string(sampleRate) +
        ",\"seconds\":" + num(seconds, "%.1f") +
        ",\"calibratedThreshold\":" + num(calibratedThreshold) +
        ",\"farAtCalibrated\":" + num(farAtCalibrated) +
        ",\"frrAtCalibrated\":" + num(frrAtCalibrated) +
        ",\"farAt012\":" + num(farAt012) + ",\"frrAt012\":" + num(frrAt012) +
        ",\"farAt035\":" + num(farAt035) + ",\"frrAt035\":" + num(frrAt035) +
        ",\"impostorQueries\":" + std::to_string(impostorQueries) +
        ",\"impostorMeanBest\":" + num(impostorMeanBest) +
        ",\"impostorMaxBest\":" + num(impostorMaxBest) +
        ",\"meanExtractMs\":" + num(meanExtractMs, "%.3f") +
        ",\"meanSearchMs\":" + num(meanSearchMs, "%.3f") +
        ",\"latencyNote\":\"single-thread serial sample, 8 clean queries; matrix evaluated in parallel (<=4 threads)\"" + ",\"matrix\":[";
    bool first = true;
    for (auto& c : matrix) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + c.id + "\",\"label\":\"" + c.label +
             "\",\"family\":\"" + c.family +
             "\",\"queries\":" + std::to_string(c.queries) +
             ",\"recallAt1\":" + num(c.recallAt1) +
             ",\"acceptedRecall\":" + num(c.acceptedRecall) +
             ",\"meanTrueScore\":" + num(c.meanTrueScore) +
             ",\"meanBestWrongScore\":" + num(c.meanBestWrongScore) +
             ",\"maxBestWrongScore\":" + num(c.maxBestWrongScore) +
             ",\"falseAccepts\":" + std::to_string(c.falseAccepts) + "}";
    }
    s += "],\"failures\":[";
    first = true;
    for (auto& f : failures) {
        if (!first) s += ",";
        first = false;
        s += "\"" + f + "\"";
    }
    return s + "]}";
}

std::string explainReport(const EvalReport& r) {
    char b[512];
    std::snprintf(b, sizeof b,
                  "fprob synthetic-only: N=%d procedural tracks, %zu "
                  "conditions x %d queries, calibrated thr %.2f "
                  "(FAR %.4f FRR %.4f operational pool), impostor max best "
                  "%.3f over %d queries, extract %.2f ms + search %.2f ms. "
                  "No real-music claim.",
                  r.tracks, r.matrix.size(), r.queryTracks,
                  r.calibratedThreshold, r.farAtCalibrated, r.frrAtCalibrated,
                  r.impostorMaxBest, r.impostorQueries, r.meanExtractMs,
                  r.meanSearchMs);
    return b;
}
}  // namespace lumen::fprob

namespace {
struct Handle {
    lumen::fprob::EvalReport report;
    bool ran = false;
    std::string error;
};
int copyOut(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    std::size_t n = std::min(s.size(), std::size_t(cap - 1));
    std::memcpy(buf, s.data(), n);
    buf[n] = 0;
    return int(n);
}
}  // namespace

extern "C" {
void* lumen_fprob_create_demo() { return new Handle(); }
void lumen_fprob_destroy(void* h) { delete static_cast<Handle*>(h); }
int lumen_fprob_run_eval(void* h, int tracks, int queryTracks) {
    auto* hd = static_cast<Handle*>(h);
    if (!hd) return 0;
    lumen::fprob::CorpusConfig cfg;
    cfg.tracks = std::clamp(tracks, 4, 128);
    cfg.queryTracks = std::clamp(queryTracks, 2, cfg.tracks);
    cfg.impostorTracks = std::max(4, cfg.queryTracks);  // bounded UI run
    hd->report = lumen::fprob::runEval(cfg);
    hd->ran = hd->report.valid;
    hd->error = hd->ran ? "" : "eval failed (bad config)";
    return hd->ran ? 1 : 0;
}
int lumen_fprob_state_json(void* h, char* buf, int cap) {
    auto* hd = static_cast<Handle*>(h);
    if (!hd) return 0;
    if (!hd->ran)
        return copyOut("{\"valid\":false,\"ran\":false,\"syntheticOnly\":true,"
                       "\"note\":\"eval not run yet; original procedural "
                       "corpus only, no real music\"}", buf, cap);
    std::string s = hd->report.json();
    s.insert(1, "\"ran\":true,");
    return copyOut(s, buf, cap);
}
int lumen_fprob_last_error(void* h, char* buf, int cap) {
    auto* hd = static_cast<Handle*>(h);
    return copyOut(hd ? hd->error : "null handle", buf, cap);
}
}

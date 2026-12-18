// LUMEN audio9 — fingerprint / alignment / chroma-DTW similarity.
#include "lumen/audio9/fingerprint.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <unordered_map>

namespace lumen::audio9 {
namespace {
constexpr double PI = 3.14159265358979323846;

void fft(std::vector<std::complex<double>>& a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * PI / double(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k];
                auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}
bool isPow2(int n) { return n >= 64 && (n & (n - 1)) == 0; }

// Magnitude spectrogram frames (fftSize/2+1 bins), Hann, no centre padding.
std::vector<std::vector<double>> spectrogram(std::span<const float> x, int fftSize,
                                             int hop) {
    std::vector<std::vector<double>> out;
    if (!isPow2(fftSize) || hop <= 0 || x.size() < std::size_t(fftSize)) return out;
    std::vector<double> win; win.resize(std::size_t(fftSize));
    for (int i = 0; i < fftSize; ++i)
        win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * PI * i / fftSize);
    std::vector<std::complex<double>> buf; buf.resize(std::size_t(fftSize));
    for (std::size_t start = 0; start + std::size_t(fftSize) <= x.size();
         start += std::size_t(hop)) {
        for (int i = 0; i < fftSize; ++i)
            buf[std::size_t(i)] = double(x[start + std::size_t(i)]) * win[std::size_t(i)];
        fft(buf);
        std::vector<double> mag; mag.resize(std::size_t(fftSize / 2 + 1));
        for (int k = 0; k <= fftSize / 2; ++k)
            mag[std::size_t(k)] = std::abs(buf[std::size_t(k)]);
        out.push_back(std::move(mag));
    }
    return out;
}
std::string num(double v, const char* fmt = "%.4f") {
    char b[64];
    std::snprintf(b, sizeof b, fmt, v);
    return b;
}
} // namespace

Fingerprint computeFingerprint(std::span<const float> mono, int sampleRate,
                               FingerprintOptions opt) {
    Fingerprint fp;
    if (sampleRate <= 0 || !isPow2(opt.fftSize) || opt.hop <= 0 ||
        mono.size() < std::size_t(opt.fftSize))
        return fp;
    auto spec = spectrogram(mono, opt.fftSize, opt.hop);
    if (spec.empty()) return fp;
    const double binHz = double(sampleRate) / opt.fftSize;
    const int kMin = std::max(1, int(opt.minHz / binHz));
    const int kMax = std::min(opt.fftSize / 2 - 1, int(opt.maxHz / binHz));
    double globalMax = 0.0;
    for (auto& f : spec)
        for (int k = kMin; k <= kMax; ++k)
            globalMax = std::max(globalMax, f[std::size_t(k)]);
    fp.valid = true;
    fp.sampleRate = sampleRate;
    fp.durationSec = double(mono.size()) / sampleRate;
    fp.frameRate = double(sampleRate) / opt.hop;
    if (globalMax <= 0.0) return fp;  // silence: valid, no landmarks
    const double floorMag = globalMax * std::pow(10.0, opt.peakFloorDb / 20.0);

    // Peaks per frame: local maxima above floor, strongest first, with a
    // minimum bin separation so one partial yields one peak.
    struct Peak { int frame, bin; double mag; };
    std::vector<std::vector<Peak>> perFrame(spec.size());
    for (std::size_t t = 0; t < spec.size(); ++t) {
        std::vector<Peak> cand;
        for (int k = kMin; k <= kMax; ++k) {
            double m = spec[t][std::size_t(k)];
            if (m < floorMag) continue;
            if (m >= spec[t][std::size_t(k - 1)] && m >= spec[t][std::size_t(k + 1)])
                cand.push_back({int(t), k, m});
        }
        std::sort(cand.begin(), cand.end(),
                  [](const Peak& a, const Peak& b) { return a.mag > b.mag; });
        for (auto& c : cand) {
            if (int(perFrame[t].size()) >= std::max(1, opt.peaksPerFrame)) break;
            bool nearBin = false;
            for (auto& p : perFrame[t])
                if (std::abs(p.bin - c.bin) < 3) nearBin = true;
            if (!nearBin) perFrame[t].push_back(c);
        }
        fp.peakCount += perFrame[t].size();
    }
    // Landmarks: anchor peak paired with the strongest peak at several
    // target distances (short/medium/long). Spreading dt is essential:
    // purely local pairs inside a sustained note are identical in a
    // reversed/reordered recording, long pairs capture note transitions.
    // Bins are quantised by /2 (half-bin tolerance) into a 32-bit hash.
    const int maxDt = std::max(1, opt.maxDeltaFrames);
    std::vector<int> targetDts;
    for (int d : {2, 8, 24}) targetDts.push_back(std::min(d, maxDt));
    std::sort(targetDts.begin(), targetDts.end());
    targetDts.erase(std::unique(targetDts.begin(), targetDts.end()),
                    targetDts.end());
    if (int(targetDts.size()) > std::max(1, opt.fanOut))
        targetDts.resize(std::size_t(std::max(1, opt.fanOut)));
    for (std::size_t t = 0; t < perFrame.size(); ++t) {
        for (auto& anchor : perFrame[t]) {
            for (int wantDt : targetDts) {
                // First frame at/after wantDt that has peaks (bounded search).
                for (int dt = wantDt; dt <= std::min(maxDt, wantDt + 4); ++dt) {
                    if (t + std::size_t(dt) >= perFrame.size()) break;
                    auto& targets = perFrame[t + std::size_t(dt)];
                    if (targets.empty()) continue;
                    auto& target = *std::max_element(
                        targets.begin(), targets.end(),
                        [](const Peak& a, const Peak& b) { return a.mag < b.mag; });
                    std::uint32_t h =
                        (std::uint32_t(anchor.bin / 2) & 0x3FFu) << 22 |
                        (std::uint32_t(target.bin / 2) & 0x3FFu) << 12 |
                        (std::uint32_t(dt) & 0xFFFu);
                    fp.landmarks.push_back({h, int(t)});
                    break;
                }
            }
        }
    }
    std::sort(fp.landmarks.begin(), fp.landmarks.end(),
              [](const Landmark& a, const Landmark& b) {
                  return a.frame != b.frame ? a.frame < b.frame : a.hash < b.hash;
              });
    fp.landmarks.erase(std::unique(fp.landmarks.begin(), fp.landmarks.end(),
                                   [](const Landmark& a, const Landmark& b) {
                                       return a.frame == b.frame && a.hash == b.hash;
                                   }),
                       fp.landmarks.end());
    return fp;
}

MatchResult matchFingerprints(const Fingerprint& a, const Fingerprint& b) {
    MatchResult r;
    r.verdict = "different";
    if (!a.valid || !b.valid || a.landmarks.empty() || b.landmarks.empty()) {
        r.reason = "empty or invalid fingerprint";
        return r;
    }
    std::unordered_map<std::uint32_t, std::vector<int>> byHash;
    byHash.reserve(b.landmarks.size() * 2);
    for (auto& lm : b.landmarks) byHash[lm.hash].push_back(lm.frame);
    std::unordered_map<int, std::size_t> votes;
    std::size_t pairs = 0;
    for (auto& lm : a.landmarks) {
        auto it = byHash.find(lm.hash);
        if (it == byHash.end()) continue;
        // All occurrences vote (a repeated hash in sustained material must
        // still find its true-offset partner); a global pair budget bounds
        // pathological quadratic blow-up on near-constant signals.
        for (int bf : it->second) {
            if (++pairs > 8000000) break;
            votes[bf - lm.frame]++;
        }
        if (pairs > 8000000) break;
    }
    int bestOffset = 0;
    std::size_t bestVotes = 0;
    for (auto& [off, v] : votes)
        if (v > bestVotes) { bestVotes = v; bestOffset = off; }
    r.valid = true;
    r.matchedLandmarks = bestVotes;
    r.offsetFrames = bestOffset;
    double fr = a.frameRate > 0 ? a.frameRate : b.frameRate;
    r.offsetSec = fr > 0 ? bestOffset / fr : 0.0;
    std::size_t denom = std::min(a.landmarks.size(), b.landmarks.size());
    r.score01 = denom ? std::min(1.0, double(bestVotes) / double(denom)) : 0.0;
    if (r.score01 >= 0.35 && bestVotes >= 12) {
        r.verdict = "same-recording";
        r.reason = "landmark alignment is dense and consistent";
    } else if (r.score01 >= 0.12 && bestVotes >= 6) {
        r.verdict = "likely-same";
        r.reason = "partial landmark alignment; verify by ear / chroma DTW";
    } else {
        r.reason = "no consistent landmark alignment";
    }
    return r;
}

ChromaSequence chromaSequence(std::span<const float> mono, int sampleRate,
                              int fftSize, int hop) {
    ChromaSequence cs;
    if (sampleRate <= 0 || !isPow2(fftSize) || hop <= 0) return cs;
    auto spec = spectrogram(mono, fftSize, hop);
    if (spec.empty()) return cs;
    const double binHz = double(sampleRate) / fftSize;
    cs.valid = true;
    cs.frameRate = double(sampleRate) / hop;
    for (auto& mag : spec) {
        std::vector<double> chroma(12, 0.0);
        for (int k = 1; k < int(mag.size()); ++k) {
            double hz = k * binHz;
            if (hz < 50.0 || hz > 5000.0) continue;
            double midi = 69.0 + 12.0 * std::log2(hz / 440.0);
            int pc = int(std::llround(midi)) % 12;
            if (pc < 0) pc += 12;
            chroma[std::size_t(pc)] += mag[std::size_t(k)];
        }
        double sum = 0.0;
        for (double v : chroma) sum += v;
        if (sum > 0)
            for (double& v : chroma) v /= sum;
        cs.frames.push_back(std::move(chroma));
    }
    return cs;
}

namespace {
double dtwDistance(const ChromaSequence& a, const ChromaSequence& b, int transpose) {
    const std::size_t n = a.frames.size(), m = b.frames.size();
    const double INF = std::numeric_limits<double>::infinity();
    std::vector<double> prev(m + 1, INF), cur(m + 1, INF);
    prev[0] = 0.0;
    auto cost = [&](std::size_t i, std::size_t j) {
        double c = 0.0;
        for (int pc = 0; pc < 12; ++pc) {
            double bv = b.frames[j][std::size_t((pc + transpose) % 12)];
            c += std::abs(a.frames[i][std::size_t(pc)] - bv);
        }
        return c;  // L1 in [0,2]
    };
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = INF;
        for (std::size_t j = 1; j <= m; ++j)
            cur[j] = cost(i - 1, j - 1) +
                     std::min({prev[j], cur[j - 1], prev[j - 1]});
        std::swap(prev, cur);
    }
    return prev[m] / double(std::max(n, m));
}
} // namespace

SimilarityResult chromaSimilarity(const ChromaSequence& a, const ChromaSequence& b,
                                  bool allowTransposition) {
    SimilarityResult r;
    r.verdict = "different";
    if (!a.valid || !b.valid || a.frames.empty() || b.frames.empty()) return r;
    // Cap DTW size deterministically (stride-sample long sequences).
    auto capped = [](const ChromaSequence& s) {
        if (s.frames.size() <= 600) return s;
        ChromaSequence out;
        out.valid = true;
        out.frameRate = s.frameRate;
        double stride = double(s.frames.size()) / 600.0;
        for (int i = 0; i < 600; ++i)
            out.frames.push_back(s.frames[std::size_t(i * stride)]);
        return out;
    };
    ChromaSequence ca = capped(a), cb = capped(b);
    double best = std::numeric_limits<double>::infinity();
    int bestT = 0;
    int tries = allowTransposition ? 12 : 1;
    for (int t = 0; t < tries; ++t) {
        double d = dtwDistance(ca, cb, t);
        if (d < best) { best = d; bestT = t; }
    }
    r.valid = true;
    r.distance = best;
    r.bestTransposition = bestT;
    r.similarity01 = std::exp(-2.5 * best);
    r.verdict = best < 0.25 ? "near-identical" : (best < 0.7 ? "similar" : "different");
    return r;
}

std::string fingerprintJson(const Fingerprint& fp) {
    return "{\"valid\":" + std::string(fp.valid ? "true" : "false") +
           ",\"durationSec\":" + num(fp.durationSec, "%.3f") +
           ",\"peaks\":" + std::to_string(fp.peakCount) +
           ",\"landmarks\":" + std::to_string(fp.landmarks.size()) + "}";
}
std::string matchJson(const MatchResult& m) {
    return "{\"valid\":" + std::string(m.valid ? "true" : "false") +
           ",\"score01\":" + num(m.score01) +
           ",\"matched\":" + std::to_string(m.matchedLandmarks) +
           ",\"offsetSec\":" + num(m.offsetSec, "%.3f") +
           ",\"verdict\":\"" + m.verdict + "\"}";
}
std::string explainMatch(const MatchResult& m) {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "fingerprint: %s (score %.2f, %zu landmarks, offset %+.3f s) - %s",
                  m.verdict.c_str(), m.score01, m.matchedLandmarks, m.offsetSec,
                  m.reason.c_str());
    return buf;
}

} // namespace lumen::audio9

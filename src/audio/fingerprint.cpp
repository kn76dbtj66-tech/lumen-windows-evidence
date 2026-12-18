#include "lumen/audio/fingerprint.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <set>
#include <utility>

namespace lumen::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;

// In-place iterative radix-2 FFT (float; magnitudes only need ~1e-3 accuracy
// and this runs over every hop of enrolment and query audio).
bool fftFloat(std::vector<std::complex<float>>& x) {
    const std::size_t n = x.size();
    if (n == 0 || (n & (n - 1)) != 0) return false;
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2 * kPi / static_cast<double>(len);
        std::complex<float> wlen(float(std::cos(ang)), float(std::sin(ang)));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = x[i + j];
                auto v = x[i + j + len / 2] * w;
                x[i + j] = u + v;
                x[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    return true;
}

std::uint32_t freqQuantised(double freqHz) {
    double q = std::round(12.0 * std::log2(std::max(freqHz, 1.0) / 55.0));
    return std::uint32_t(std::clamp(q, 0.0, 127.0));
}

struct Peak {
    std::uint32_t frame;
    std::uint32_t freqQ;
    float mag;
};

} // namespace

std::uint64_t packLandmarkHash(std::uint32_t f1q, std::uint32_t f2q, std::uint32_t dtBucket) {
    return (std::uint64_t(f1q & 0x7Fu) << 13) | (std::uint64_t(f2q & 0x7Fu) << 6) |
           std::uint64_t(dtBucket & 0x3Fu);
}
std::uint64_t packLandmarkHash(std::uint32_t f1q, std::uint32_t f2q, std::uint32_t dt1Bucket,
                               std::uint32_t f3q, std::uint32_t dt2Bucket) {
    return (std::uint64_t(f1q & 0x7Fu) << 26) | (std::uint64_t(f2q & 0x7Fu) << 19) |
           (std::uint64_t(f3q & 0x7Fu) << 12) | (std::uint64_t(dt1Bucket & 0x3Fu) << 6) |
           std::uint64_t(dt2Bucket & 0x3Fu);
}

std::vector<Landmark> FingerprintExtractor::extract(std::span<const float> samples) const {
    std::vector<Landmark> out;
    if (samples.size() < cfg_.fftSize || cfg_.hopSize == 0) return out;

    // --- Gain normalisation -------------------------------------------------
    // Scale to a fixed RMS (DC removed). Every threshold below is then
    // relative to signal level: a 0.4x (or 2.5x) copy extracts identically,
    // up to clipping/quantisation. The clamp only guards pathological
    // near-silence, which must not be amplified into fake landmarks.
    double mean = 0;
    for (float v : samples) mean += v;
    mean /= double(samples.size());
    double sumSq = 0;
    for (float v : samples) { double d = v - mean; sumSq += d * d; }
    double rms = std::sqrt(sumSq / double(samples.size()));
    if (rms < 1e-6) return out;  // silence: no landmarks, query stays Unknown
    double gain = std::clamp(cfg_.targetRms / rms, 0.05, 40.0);

    // --- Band-limited STFT magnitudes ---------------------------------------
    const std::size_t nFft = cfg_.fftSize;
    const double binHz = double(cfg_.sampleRate) / double(nFft);
    const std::size_t binLo = std::max<std::size_t>(2, std::size_t(cfg_.minFreqHz / binHz));
    const std::size_t binHi = std::min(nFft / 2 - 2, std::size_t(cfg_.maxFreqHz / binHz) + 1);
    if (binHi <= binLo + 4) return out;
    const std::size_t bins = binHi - binLo;
    const std::size_t frames = 1 + (samples.size() - nFft) / cfg_.hopSize;

    std::vector<float> window(nFft);
    for (std::size_t i = 0; i < nFft; ++i)
        window[i] = float(0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(nFft - 1)));

    // mags[frame * bins + (bin - binLo)], normalised so a full-scale sine
    // peaks near its amplitude (Hann coherent gain 0.5 -> divide by nFft/4).
    std::vector<float> mags(frames * bins);
    std::vector<std::complex<float>> x(nFft);
    const float scale = float(gain / (double(nFft) / 4.0));
    for (std::size_t t = 0; t < frames; ++t) {
        const std::size_t start = t * cfg_.hopSize;
        for (std::size_t i = 0; i < nFft; ++i)
            x[i] = float(samples[start + i] - mean) * window[i];
        fftFloat(x);
        float* row = &mags[t * bins];
        for (std::size_t b = 0; b < bins; ++b)
            row[b] = std::abs(x[binLo + b]) * scale;
    }

    // --- Per-bin noise-floor subtraction ------------------------------------
    // Stationary noise has a stable per-bin magnitude distribution, and a
    // sustained tone occupies its bin most of the time; a tonal onset rises
    // well above both. Subtracting a temporal percentile of each bin
    // therefore suppresses noise/sustain while keeping onsets. This is the
    // step the old all-bin spectral-flux gate lacked: broadband noise made
    // its median flux unreachable and zero landmarks survived at 15 dB SNR,
    // even though per-bin tonal peaks tower over per-bin noise.
    {
        std::vector<float> column(frames);
        const std::size_t rank = std::min(frames - 1,
            std::size_t(std::clamp(cfg_.noiseFloorPercentile, 0.0, 0.9) * double(frames)));
        for (std::size_t b = 0; b < bins; ++b) {
            for (std::size_t t = 0; t < frames; ++t) column[t] = mags[t * bins + b];
            std::nth_element(column.begin(), column.begin() + rank, column.end());
            const float floorMag = float(cfg_.noiseFloorAlpha) * column[rank];
            if (floorMag <= 0) continue;
            for (std::size_t t = 0; t < frames; ++t) {
                float& m = mags[t * bins + b];
                m = std::max(m - floorMag, 0.05f * m);
            }
        }
    }
    auto mag = [&](std::size_t t, std::size_t b) -> float { return mags[t * bins + b]; };

    // --- Constellation peak picking -----------------------------------------
    // Local maxima in frequency (+-2 bins) and time (+-2 frames) with a
    // prominence requirement against the quieter side 4 frames away (rejects
    // noise wiggles on a decay tail / plateau, keeps onsets) and against the
    // local frequency background (rejects broadband bursts). Candidates are
    // then accepted strongest-first under a suppression zone and density caps,
    // so the constellation is sparse but redundant: losing individual peaks
    // to noise only loses their landmarks, not whole events.
    std::vector<Peak> cand;
    for (std::size_t t = 2; t + 2 < frames; ++t) {
        for (std::size_t b = 2; b + 2 < bins; ++b) {
            const float m = mag(t, b);
            if (m < cfg_.peakFloor) continue;
            if (m < mag(t, b - 1) || m < mag(t, b + 1) ||
                m <= mag(t, b - 2) || m <= mag(t, b + 2)) continue;
            if (m < mag(t - 1, b) || m < mag(t + 1, b) ||
                m < mag(t - 2, b) || m < mag(t + 2, b)) continue;
            const float side = std::min(mag(t >= 4 ? t - 4 : 0, b),
                                        mag(std::min(t + 4, frames - 1), b));
            if (m < 1.35f * side) continue;
            // Local frequency background: median of bins 4..8 away on both sides.
            float bg[10];
            int nb = 0;
            for (int d = -8; d <= 8; ++d) {
                if (std::abs(d) < 4) continue;
                long bb = long(b) + d;
                if (bb >= 0 && bb < long(bins)) bg[nb++] = mag(t, std::size_t(bb));
            }
            std::nth_element(bg, bg + nb / 2, bg + nb);
            if (m < 2.5f * bg[nb / 2] + 0.5f * float(cfg_.peakFloor)) continue;
            // Anchor the peak time to its onset rise, not the plateau
            // maximum: for sustained tones the maximum wanders by several
            // frames under noise, while the 60%-of-peak crossing on the
            // rising edge is stable. This keeps dt buckets and vote offsets
            // consistent between enrolment and degraded queries.
            std::size_t onset = t;
            while (onset > 0 && t - onset < 8 && mag(onset - 1, b) > 0.6f * m) --onset;
            cand.push_back({std::uint32_t(onset),
                            freqQuantised(double(binLo + b) * binHz), m});
        }
    }
    std::sort(cand.begin(), cand.end(),
              [](const Peak& a, const Peak& b) { return a.mag > b.mag; });
    const double durationSec = double(samples.size()) / cfg_.sampleRate;
    const std::size_t maxPeaks = std::max<std::size_t>(16,
        std::size_t(cfg_.maxPeaksPerSecond * durationSec));
    std::vector<Peak> peaks;
    std::vector<std::size_t> perFrame(frames, 0);
    for (const Peak& p : cand) {
        if (peaks.size() >= maxPeaks) break;
        if (perFrame[p.frame] >= cfg_.maxPeaksPerFrame) continue;
        bool suppressed = false;
        for (const Peak& q : peaks) {
            long dt = long(p.frame) - long(q.frame);
            if (dt < -3 || dt > 3) continue;
            long dq = long(p.freqQ) - long(q.freqQ);
            if (dq >= -1 && dq <= 1) { suppressed = true; break; }
        }
        if (suppressed) continue;
        peaks.push_back(p);
        ++perFrame[p.frame];
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) {
        return a.frame != b.frame ? a.frame < b.frame : a.freqQ < b.freqQ;
    });

    // --- Anchor/target pair landmarks ---------------------------------------
    // Each anchor pairs with the next fanOut peaks in the target zone.
    // Frequencies are semitone-quantised and dt is bucketed by
    // dtBucketFrames (4 frames ~46 ms by default), so small peak-time
    // jitter and +-1 bin frequency jitter
    // usually still produce the identical hash. Duplicate (hash, anchor
    // frame) pairs are emitted once so vote counts stay comparable.
    std::set<std::pair<std::uint64_t, std::uint32_t>> seen;
    const std::uint32_t bucket = std::max<std::uint32_t>(1, cfg_.dtBucketFrames);
    for (std::size_t i = 0; i < peaks.size(); ++i) {
        // Collect this anchor's target zone (next fanOut peaks).
        std::size_t targets[16];
        std::size_t nT = 0;
        for (std::size_t j = i + 1; j < peaks.size() && nT < std::min<std::size_t>(cfg_.fanOut, 16); ++j) {
            std::uint32_t dt = peaks[j].frame - peaks[i].frame;
            if (dt < cfg_.minTargetDtFrames) continue;
            if (dt > cfg_.maxTargetDtFrames) break;
            targets[nT++] = j;
        }
        auto emit = [&](std::uint64_t h) {
            if (seen.insert({h, peaks[i].frame}).second)
                out.push_back({h, peaks[i].frame});
        };
        if (cfg_.landmarkTargets >= 2) {
            // All target pairs: if one peak is lost to noise, the remaining
            // combinations still match (redundancy), while requiring three
            // quantised frequencies + two dts makes coincidental matches on
            // never-enrolled tracks far rarer than for pairs.
            for (std::size_t a = 0; a < nT; ++a)
                for (std::size_t b = a + 1; b < nT; ++b) {
                    const Peak& p2 = peaks[targets[a]];
                    const Peak& p3 = peaks[targets[b]];
                    emit(packLandmarkHash(peaks[i].freqQ, p2.freqQ,
                                          (p2.frame - peaks[i].frame + bucket / 2) / bucket,
                                          p3.freqQ,
                                          (p3.frame - peaks[i].frame + bucket / 2) / bucket));
                }
        } else {
            for (std::size_t a = 0; a < nT; ++a) {
                const Peak& p2 = peaks[targets[a]];
                emit(packLandmarkHash(peaks[i].freqQ, p2.freqQ,
                                      (p2.frame - peaks[i].frame + bucket / 2) / bucket));
            }
        }
    }
    return out;
}

void TrackDatabase::addTrack(const std::string& id, std::span<const float> samples) {
    addTrackLandmarks(id, extractor_.extract(samples));
}
void TrackDatabase::addTrackLandmarks(const std::string& id, const std::vector<Landmark>& lm) {
    for (auto& t : tracks_) if (t.id == id) { t.landmarks = lm; rebuildIndex(); return; }
    tracks_.push_back({id, lm});
    rebuildIndex();
}
void TrackDatabase::rebuildIndex() {
    index_.clear(); indexSize_ = 0;
    for (std::size_t i = 0; i < tracks_.size(); ++i)
        for (auto& lm : tracks_[i].landmarks) {
            index_[lm.hash].emplace_back(i, lm.timeFrame);
            ++indexSize_;
        }
}

MatchResult TrackDatabase::query(std::span<const float> samples) const {
    return queryLandmarks(extractor_.extract(samples));
}

MatchResult TrackDatabase::queryLandmarks(const std::vector<Landmark>& query) const {
    MatchResult res;
    res.queryLandmarks = query.size();
    if (query.size() < 40 || tracks_.empty()) {
        res.provenance = "open-set: too few query landmarks (" +
            std::to_string(query.size()) + ") or empty database";
        return res;
    }
    // Vote for (track, offset = dbTime - queryTime); a true match piles many
    // votes onto one offset, coincidences scatter. Anchor peak times jitter
    // by a frame or two under degradation, so each track's score is the best
    // +-2-frame offset cluster, and position is its vote-weighted centroid
    // (sub-frame, which also absorbs excerpt start misalignment).
    std::map<std::pair<std::size_t, long long>, std::size_t> votes;
    for (auto& q : query) {
        auto it = index_.find(q.hash);
        if (it == index_.end()) continue;
        for (auto& [track, dbTime] : it->second)
            votes[{track, (long long)dbTime - (long long)q.timeFrame}]++;
    }
    std::map<std::size_t, std::map<long long, std::size_t>> perTrack;
    for (auto& [key, v] : votes) perTrack[key.first][key.second] = v;
    for (auto& [track, offsets] : perTrack) {
        std::size_t bestVotes = 0;
        double bestCentroid = 0;
        for (auto& [off, v] : offsets) {
            std::size_t cluster = 0;
            double weighted = 0;
            for (long long d = -2; d <= 2; ++d) {
                auto it = offsets.find(off + d);
                if (it == offsets.end()) continue;
                cluster += it->second;
                weighted += double(off + d) * double(it->second);
            }
            if (cluster > bestVotes) {
                bestVotes = cluster;
                bestCentroid = weighted / double(cluster);
            }
        }
        Candidate c;
        c.trackId = tracks_[track].id;
        c.votes = bestVotes;
        c.score = double(bestVotes) / double(query.size());
        c.positionSec = bestCentroid * double(cfg_.hopSize) / cfg_.sampleRate;
        res.candidates.push_back(c);
    }
    std::sort(res.candidates.begin(), res.candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.votes > b.votes; });

    // Open-set decision, calibrated on the synthetic eval distributions
    // (ai/fingerprint_eval.cpp): a true match keeps a large fraction of its
    // landmarks offset-consistent even at 15 dB SNR, while never-enrolled
    // tracks only accumulate scattered coincidences, so the runner-up track
    // is an empirical null for the best track's vote count. Recognition
    // therefore requires all of: enough absolute votes, at least 15% of
    // query landmarks agreeing on one offset (true matches sit well above
    // this even at 5 dB SNR on the synthetic eval; structured unknowns sit
    // well below), and a clear margin over the runner-up.
    // Thresholds are deliberately not tuned to the unknown set alone; the
    // margin/score requirements are what reject structured unknowns whose
    // raw vote count can be non-trivial.
    const std::size_t best = res.candidates.empty() ? 0 : res.candidates[0].votes;
    const std::size_t runner = res.candidates.size() > 1 ? res.candidates[1].votes : 0;
    const double bestScore = res.candidates.empty() ? 0 : res.candidates[0].score;
    const std::size_t minVotes = std::max<std::size_t>(24, query.size() / 10);
    if (res.candidates.empty() || best < minVotes || bestScore < 0.15) {
        res.state = MatchState::Unknown;
        res.provenance = "open-set rejection: best votes " + std::to_string(best) +
            "/" + std::to_string(query.size()) + " below threshold " +
            std::to_string(minVotes) + " votes / 0.15 score";
    } else if (runner > 0.55 * double(best)) {
        res.state = MatchState::Uncertain;
        res.provenance = "ambiguous: runner-up votes " + std::to_string(runner) +
            " within 55% of best " + std::to_string(best);
    } else {
        res.state = MatchState::Recognized;
        res.provenance = "offset-consistent landmark votes " +
            std::to_string(best) + "/" + std::to_string(query.size()) +
            ", runner-up " + std::to_string(runner);
    }
    return res;
}

} // namespace lumen::audio

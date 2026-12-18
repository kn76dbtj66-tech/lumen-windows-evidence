#include "lumen/audio3/downbeat.hpp"

#include <algorithm>
#include <cmath>

#include "internal.hpp"

namespace lumen::audio3 {
using namespace detail;

std::string Meter::name() const {
    return std::to_string(beatsPerBar) + "/" + std::to_string(beatUnit);
}

std::vector<BeatAccent> accentsFromEnvelope(const std::vector<OnsetFrame>& frames,
                                            const BeatGrid& grid) {
    std::vector<BeatAccent> out;
    for (auto& b : grid.beats) {
        BeatAccent a;
        double bestFlux = 0, bestLow = 0;
        // Attack: strongest frame in [-40ms, +90ms] around the beat (flux
        // peaks slightly after the true onset due to window centring).
        for (auto& f : frames) {
            if (f.timeSec < b.timeSec - 0.04) continue;
            if (f.timeSec > b.timeSec + 0.09) break;
            bestFlux = std::max(bestFlux, f.flux);
            bestLow = std::max(bestLow, f.lowFlux);
        }
        a.total = bestFlux;
        a.low = bestLow;
        // Level + spectral change: mean frame stats before vs after.
        double rmsAfter = -80, centBefore = 0, centAfter = 0, bassBefore = 0, bassAfter = 0;
        int nB = 0, nA = 0;
        for (auto& f : frames) {
            if (f.timeSec >= b.timeSec - 0.25 && f.timeSec < b.timeSec - 0.02) {
                centBefore += f.centroidHz; bassBefore += f.bassRatio; ++nB;
            }
            if (f.timeSec >= b.timeSec + 0.02 && f.timeSec <= b.timeSec + 0.25) {
                rmsAfter = std::max(rmsAfter, f.rmsDb);
                centAfter += f.centroidHz; bassAfter += f.bassRatio; ++nA;
            }
        }
        a.rmsDb = rmsAfter;
        if (nB && nA) {
            const double dc = std::abs(centAfter / nA - centBefore / nB) / 4000.0;
            const double db = std::abs(bassAfter / nA - bassBefore / nB);
            a.spectralChange = clamp01(0.6 * dc + 0.8 * db);
        }
        out.push_back(a);
    }
    return out;
}

std::vector<BeatAccent> extractBeatAccents(std::span<const float> mono, int sampleRate,
                                           const BeatGrid& grid) {
    return accentsFromEnvelope(extractOnsetEnvelope(mono, sampleRate), grid);
}

static std::vector<double> zscore(const std::vector<double>& v) {
    const double m = mean(v), sd = stddev(v);
    std::vector<double> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) out[i] = sd > 1e-9 ? (v[i] - m) / sd : 0.0;
    return out;
}

DownbeatEstimate estimateDownbeat(const BeatGrid& grid,
                                  const std::vector<BeatAccent>& accentsIn,
                                  const DownbeatOptions& opt) {
    DownbeatEstimate est;
    const std::size_t n = std::min(grid.beats.size(), accentsIn.size());
    if (n < 8) {
        est.provenance = "too few beats for downbeat estimation";
        return est;
    }
    std::vector<double> low, total, level, change;
    for (std::size_t i = 0; i < n; ++i) {
        low.push_back(accentsIn[i].low);
        total.push_back(accentsIn[i].total);
        level.push_back(accentsIn[i].rmsDb);
        change.push_back(accentsIn[i].spectralChange);
    }
    const auto zl = zscore(low), zt = zscore(total), zv = zscore(level), zc = zscore(change);
    std::vector<double> accent(n);
    for (std::size_t i = 0; i < n; ++i)
        accent[i] = opt.lowWeight * zl[i] + opt.totalWeight * zt[i] +
                    opt.levelWeight * zv[i] + opt.changeWeight * zc[i];

    std::vector<Meter> meters = opt.candidateMeters;
    if (opt.knownBeatsPerBar > 0) meters = {{opt.knownBeatsPerBar, 4, 1}};
    struct Scored { Meter meter; int phase; double score; };
    std::vector<Scored> all;
    for (auto meter : meters) {
        const int bpb = meter.beatsPerBar;
        if (bpb < 2 || int(n) < 2 * bpb) continue;
        // Meter prior: 4/4 dominant in club/pop, then 3/4, 6/8, 2/4, 5/4.
        double prior = 0.0;
        if (bpb == 4) prior = 0.18;
        else if (bpb == 3) prior = 0.05;
        else if (bpb == 6) prior = 0.02;
        else if (bpb == 2) prior = -0.05;
        else if (bpb == 5) prior = -0.12;
        for (int phase = 0; phase < bpb; ++phase) {
            double downSum = 0, otherSum = 0;
            int downCnt = 0, otherCnt = 0;
            // Secondary accent expectation: beat 3 of 4 (half-bar) is mildly
            // accented; penalise phases where it beats the downbeat.
            double halfSum = 0;
            int halfCnt = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const int pos = int((i + bpb - phase) % std::size_t(bpb));
                if (pos == 0) { downSum += accent[i]; ++downCnt; }
                else {
                    otherSum += accent[i]; ++otherCnt;
                    if (bpb == 4 && pos == 2) { halfSum += accent[i]; ++halfCnt; }
                }
            }
            double score = (downCnt ? downSum / downCnt : 0) -
                           (otherCnt ? otherSum / otherCnt : 0) + prior;
            if (halfCnt && downCnt)
                score += 0.15 * std::min(0.0, downSum / downCnt - halfSum / halfCnt + 0.5);
            all.push_back({meter, phase, score});
        }
    }
    if (all.empty()) { est.provenance = "no candidate meter fits"; return est; }
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.score > b.score; });
    est.meter = all[0].meter;
    est.phase = all[0].phase;
    for (auto& s : all) {
        est.alternatives.push_back({s.meter, s.phase, s.score});
        if (est.alternatives.size() >= 6) break;
    }
    // Confidence: margin over the best *different-phase* alternative in the
    // same meter, plus absolute accent contrast.
    double rival = -1e9;
    for (auto& s : all)
        if (s.meter.beatsPerBar == est.meter.beatsPerBar && s.phase != est.phase)
            rival = std::max(rival, s.score);
    const double margin = rival > -1e8 ? all[0].score - rival : all[0].score;
    est.confidence = clamp01(0.25 + 0.55 * clamp01(margin) + 0.20 * clamp01(all[0].score));
    est.provenance = "accent phase scoring (low " + fmt(opt.lowWeight, 2) + ", total " +
                     fmt(opt.totalWeight, 2) + ", change " + fmt(opt.changeWeight, 2) +
                     "); best " + est.meter.name() + " phase " + std::to_string(est.phase) +
                     " score " + fmt(all[0].score, 2) + ", rival margin " + fmt(margin, 2);
    return est;
}

DownbeatEstimate estimateDownbeatPcm(std::span<const float> mono, int sampleRate,
                                     const BeatGrid& grid, const DownbeatOptions& opt) {
    return estimateDownbeat(grid, extractBeatAccents(mono, sampleRate, grid), opt);
}

void applyDownbeat(BeatGrid& grid, int phase, int beatsPerBar) {
    if (beatsPerBar < 1) return;
    phase = ((phase % beatsPerBar) + beatsPerBar) % beatsPerBar;
    for (std::size_t i = 0; i < grid.beats.size(); ++i) {
        const int rel = int(i) - phase;
        if (rel < 0) {
            grid.beats[i].barIndex = -1;
            grid.beats[i].beatInBar = beatsPerBar + rel;  // pickup beats
            grid.beats[i].downbeat = false;
        } else {
            grid.beats[i].barIndex = rel / beatsPerBar;
            grid.beats[i].beatInBar = rel % beatsPerBar;
            grid.beats[i].downbeat = grid.beats[i].beatInBar == 0;
        }
    }
}

std::vector<Bar> barsFromGrid(const BeatGrid& grid, int beatsPerBar, double durationSec) {
    std::vector<Bar> bars;
    if (grid.beats.empty() || beatsPerBar < 1) return bars;
    const double dur = durationSec > 0 ? durationSec : grid.durationSec;
    const double period = grid.periodSec() > 0 ? grid.periodSec() : grid.ibiMeanSec();
    std::size_t i = 0;
    // Pickup bar (beats before first downbeat).
    if (!grid.beats[0].downbeat && grid.beats[0].barIndex == -1) {
        Bar b;
        b.index = -1;
        b.pickup = true;
        b.startSec = grid.beats[0].timeSec;
        b.downbeatBeatIndex = -1;
        while (i < grid.beats.size() && grid.beats[i].barIndex == -1) { ++b.beatCount; ++i; }
        b.endSec = i < grid.beats.size() ? grid.beats[i].timeSec
                                         : b.startSec + b.beatCount * period;
        bars.push_back(b);
    }
    while (i < grid.beats.size()) {
        Bar b;
        b.index = grid.beats[i].barIndex;
        b.startSec = grid.beats[i].timeSec;
        b.downbeatBeatIndex = int(i);
        const int barIdx = b.index;
        while (i < grid.beats.size() && grid.beats[i].barIndex == barIdx) { ++b.beatCount; ++i; }
        b.endSec = i < grid.beats.size() ? grid.beats[i].timeSec
                                         : std::min(dur > 0 ? dur : b.startSec + beatsPerBar * period,
                                                    b.startSec + beatsPerBar * period);
        if (b.endSec <= b.startSec) b.endSec = b.startSec + beatsPerBar * period;
        bars.push_back(b);
    }
    return bars;
}

void rotateDownbeatPhase(BeatGrid& grid, int beatsPerBar, int deltaBeats) {
    int phase = 0;
    for (std::size_t i = 0; i < grid.beats.size(); ++i)
        if (grid.beats[i].downbeat) { phase = int(i) % beatsPerBar; break; }
    applyDownbeat(grid, phase + deltaBeats, beatsPerBar);
}

BarPosition barPositionAt(const BeatGrid& grid, int beatsPerBar, double t) {
    BarPosition pos;
    if (grid.beats.empty() || beatsPerBar < 1) return pos;
    const int i = grid.nearestBeatIndex(t);
    // Find the beat at or before t (extrapolating phase from phaseAt).
    int idx = -1;
    for (std::size_t k = 0; k < grid.beats.size(); ++k)
        if (grid.beats[k].timeSec <= t) idx = int(k);
    if (idx < 0) idx = 0;
    (void)i;
    pos.bar = grid.beats[std::size_t(idx)].barIndex;
    pos.beatInBar = grid.beats[std::size_t(idx)].beatInBar;
    pos.phaseInBar = beatsPerBar > 0
                         ? clamp01((std::max(0, pos.beatInBar) + grid.phaseAt(t)) / beatsPerBar)
                         : 0.0;
    return pos;
}

std::string explainDownbeat(const DownbeatEstimate& e) {
    if (e.alternatives.empty()) return "Downbeat unknown: " + e.provenance;
    std::string o = "Meter " + e.meter.name() + ", downbeat phase " + std::to_string(e.phase) +
                    ", confidence " + fmt(e.confidence, 2) + " (" + e.provenance + ")";
    if (e.alternatives.size() > 1)
        o += "; alternative " + e.alternatives[1].meter.name() + " phase " +
             std::to_string(e.alternatives[1].phase);
    return o + ".";
}

}  // namespace lumen::audio3

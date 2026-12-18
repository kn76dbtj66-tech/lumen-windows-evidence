#include "lumen/audio3/beat_grid.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <numeric>
#include <sstream>

#include "internal.hpp"

namespace lumen::audio3 {
using namespace detail;

// ---- Onset envelope --------------------------------------------------------
std::vector<OnsetFrame> extractOnsetEnvelope(std::span<const float> mono, int sampleRate,
                                             OnsetOptions opt) {
    std::vector<OnsetFrame> out;
    if (sampleRate <= 0 || mono.size() < std::size_t(opt.fftSize)) return out;
    const int fft = opt.fftSize, hop = std::max(64, opt.hopSize);
    const auto window = hann(std::size_t(fft));
    std::vector<double> prevMag;
    std::vector<std::complex<double>> buf; buf.resize(std::size_t(fft));
    for (std::size_t start = 0; start + std::size_t(fft) <= mono.size(); start += std::size_t(hop)) {
        double sumSq = 0;
        for (int i = 0; i < fft; ++i) {
            const double s = mono[start + std::size_t(i)];
            sumSq += s * s;
            buf[std::size_t(i)] = {s * window[std::size_t(i)], 0.0};
        }
        fftRadix2(buf);
        const int bins = fft / 2;
        std::vector<double> mag; mag.resize(std::size_t(bins));
        double totalE = 0, bassE = 0, centNum = 0;
        for (int k = 0; k < bins; ++k) {
            const double m = std::abs(buf[std::size_t(k)]) / (fft / 4.0);  // ~1 for FS sine
            mag[std::size_t(k)] = m;
            const double e = m * m;
            const double freq = double(k) * sampleRate / fft;
            totalE += e;
            if (freq < 200.0) bassE += e;
            centNum += freq * e;
        }
        OnsetFrame f;
        f.timeSec = (double(start) + fft / 2.0) / sampleRate;
        const double rms = std::sqrt(sumSq / fft);
        f.rmsDb = rms > 1e-9 ? 20.0 * std::log10(rms) : -80.0;
        f.bassRatio = totalE > 0 ? bassE / totalE : 0.0;
        f.centroidHz = totalE > 0 ? centNum / totalE : 0.0;
        if (!prevMag.empty()) {
            double flux = 0, low = 0, high = 0;
            for (int k = 1; k < bins; ++k) {
                // Log-magnitude difference: sensitive to quiet attacks too.
                const double d = std::log1p(20.0 * mag[std::size_t(k)]) -
                                 std::log1p(20.0 * prevMag[std::size_t(k)]);
                if (d <= 0) continue;
                const double freq = double(k) * sampleRate / fft;
                flux += d;
                if (freq < 200.0) low += d;
                if (freq > 4000.0) high += d;
            }
            f.flux = flux / bins;
            f.lowFlux = low / std::max(1.0, 200.0 * fft / sampleRate);
            f.highFlux = high / bins;
        }
        prevMag = std::move(mag);
        out.push_back(f);
    }
    return out;
}

double onsetHopSec(const std::vector<OnsetFrame>& frames) {
    if (frames.size() < 2) return 0.0;
    std::vector<double> dts;
    for (std::size_t i = 1; i < frames.size(); ++i)
        dts.push_back(frames[i].timeSec - frames[i - 1].timeSec);
    return median(dts);
}

// Normalised onset strength: percentile-scaled, median floor removed.
static std::vector<double> onsetStrength(const std::vector<OnsetFrame>& frames) {
    std::vector<double> raw;
    raw.reserve(frames.size());
    for (auto& f : frames) raw.push_back(f.flux + 0.7 * f.lowFlux);
    const double med = median(raw);
    const double p95 = percentile(raw, 95.0);
    const double scale = std::max(1e-9, p95 - med);
    std::vector<double> s(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i)
        s[i] = std::clamp((raw[i] - med) / scale, 0.0, 1.5);
    return s;
}

// ---- Tempo -------------------------------------------------------------------
TempoEstimate estimateTempo(const std::vector<OnsetFrame>& frames, double minBpm, double maxBpm) {
    TempoEstimate est;
    const double dt = onsetHopSec(frames);
    if (dt <= 0 || frames.size() < 64) { est.provenance = "too short for tempo estimation"; return est; }
    auto s = onsetStrength(frames);
    const double m = mean(s);
    double energy = 0;
    for (double& v : s) { v -= m; energy += v * v; }
    if (energy < 1e-6) { est.provenance = "no onset energy (silence?)"; return est; }

    const int minLag = std::max(2, int(std::floor(60.0 / maxBpm / dt)));
    const int maxLag = std::min(int(frames.size()) / 2, int(std::ceil(60.0 / minBpm / dt)));
    if (maxLag <= minLag) { est.provenance = "lag range empty"; return est; }
    auto acf = [&](int lag) {
        if (lag <= 0 || lag >= int(s.size())) return 0.0;
        double sum = 0;
        for (std::size_t i = 0; i + std::size_t(lag) < s.size(); ++i) sum += s[i] * s[i + lag];
        return sum / energy;
    };
    struct Scored { int lag; double score; };
    std::vector<Scored> scored;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        const double bpm = 60.0 / (lag * dt);
        // Harmonic comb: true period correlates at 2x,3x,4x too.
        double comb = acf(lag) + 0.6 * acf(2 * lag) + 0.4 * acf(3 * lag) + 0.25 * acf(4 * lag);
        // Sub-harmonic penalty: if half the lag correlates almost as well,
        // this lag is likely the double-period octave error.
        if (lag / 2 >= minLag) comb -= 0.35 * std::max(0.0, acf(lag / 2));
        // Log-normal prior centred at 120 BPM, sigma ~0.85 octave.
        const double oct = std::log2(bpm / 120.0);
        const double prior = std::exp(-0.5 * (oct / 0.85) * (oct / 0.85));
        scored.push_back({lag, comb * (0.35 + 0.65 * prior)});
    }
    // Peak-pick candidates (local maxima), best first, min separation 4% lag.
    std::vector<Scored> peaks;
    for (std::size_t i = 0; i < scored.size(); ++i) {
        const double v = scored[i].score;
        const double l = i > 0 ? scored[i - 1].score : -1e9;
        const double r = i + 1 < scored.size() ? scored[i + 1].score : -1e9;
        if (v >= l && v >= r && v > 0) peaks.push_back(scored[i]);
    }
    std::sort(peaks.begin(), peaks.end(), [](auto& a, auto& b) { return a.score > b.score; });
    std::vector<Scored> chosen;
    for (auto& p : peaks) {
        bool close = false;
        for (auto& c : chosen)
            if (std::abs(p.lag - c.lag) < std::max(2.0, 0.04 * c.lag)) close = true;
        if (!close) chosen.push_back(p);
        if (chosen.size() >= 5) break;
    }
    if (chosen.empty()) { est.provenance = "no periodic onset structure found"; return est; }
    // Parabolic interpolation around the best lag for sub-frame BPM.
    auto refine = [&](int lag) {
        auto scoreAt = [&](int l) {
            for (auto& sc : scored) if (sc.lag == l) return sc.score;
            return 0.0;
        };
        const double a = scoreAt(lag - 1), b = scoreAt(lag), c = scoreAt(lag + 1);
        const double denom = a - 2 * b + c;
        const double shift = std::abs(denom) > 1e-12 ? 0.5 * (a - c) / denom : 0.0;
        return 60.0 / ((lag + std::clamp(shift, -1.0, 1.0)) * dt);
    };
    for (auto& c : chosen)
        est.candidates.push_back({refine(c.lag), clamp01(c.score)});
    est.bpm = est.candidates.front().bpm;
    const double best = chosen[0].score;
    const double second = chosen.size() > 1 ? chosen[1].score : 0.0;
    const double margin = best > 0 ? (best - second) / best : 0.0;
    est.confidence = clamp01(0.55 * clamp01(best) + 0.45 * clamp01(margin * 2.0));
    est.provenance = "autocorrelation comb + 120 BPM prior; best " + fmt(est.bpm, 1) +
                     " BPM, runner-up " +
                     (est.candidates.size() > 1 ? fmt(est.candidates[1].bpm, 1) : std::string("none"));
    return est;
}

TempoEstimate estimateTempoPcm(std::span<const float> mono, int sampleRate,
                               double minBpm, double maxBpm) {
    return estimateTempo(extractOnsetEnvelope(mono, sampleRate), minBpm, maxBpm);
}

// ---- DP beat tracking ---------------------------------------------------------
BeatGrid trackBeats(const std::vector<OnsetFrame>& frames, const BeatGridOptions& opt) {
    BeatGrid grid;
    if (frames.size() < 32) return grid;
    grid.durationSec = frames.back().timeSec;
    const double dt = onsetHopSec(frames);
    if (dt <= 0) return grid;
    double bpm = opt.knownBpm;
    double tempoConf = opt.knownBpm > 0 ? 0.9 : 0.0;
    if (bpm <= 0) {
        auto est = estimateTempo(frames, opt.minBpm, opt.maxBpm);
        bpm = est.bpm;
        tempoConf = est.confidence;
    }
    if (bpm <= 0) return grid;
    const auto s = onsetStrength(frames);
    if (percentile(s, 95.0) < 0.05) return grid;  // silence: no beats, honestly
    const double period = 60.0 / bpm / dt;        // in frames
    const int n = int(frames.size());
    const int minI = std::max(2, int(std::floor(period * 0.62)));
    const int maxI = std::max(minI + 1, int(std::ceil(period * 1.5)));
    std::vector<double> score(std::size_t(n), -1e18);
    std::vector<int> back(std::size_t(n), -1);
    for (int i = 0; i < n; ++i) {
        double best = 0.0;  // starting a new chain here
        int bestJ = -1;
        for (int j = std::max(0, i - maxI); j <= i - minI; ++j) {
            if (score[std::size_t(j)] <= -1e17) continue;
            const double ratio = double(i - j) / period;
            const double penalty = opt.tightness * 0.025 * std::pow(std::log(ratio), 2.0);
            const double cand = score[std::size_t(j)] - penalty;
            if (cand > best) { best = cand; bestJ = j; }
        }
        score[std::size_t(i)] = s[std::size_t(i)] + best;
        back[std::size_t(i)] = bestJ;
    }
    // End at the best score within the last period (avoid trailing silence).
    int end = n - 1;
    double bestScore = -1e18;
    for (int i = std::max(0, n - int(period) - 1); i < n; ++i)
        if (score[std::size_t(i)] > bestScore) { bestScore = score[std::size_t(i)]; end = i; }
    std::vector<int> idx;
    for (int i = end; i >= 0; i = back[std::size_t(i)]) idx.push_back(i);
    std::reverse(idx.begin(), idx.end());
    // Trim weak beats at both ends (count-in noise / silent tail: extending
    // the DP chain into silence costs ~nothing, so prune by strength).
    while (idx.size() > 4 && s[std::size_t(idx.front())] < 0.12) idx.erase(idx.begin());
    while (idx.size() > 4 && s[std::size_t(idx.back())] < 0.12) idx.pop_back();
    if (idx.size() < 2) return grid;
    std::vector<double> ibis;
    for (std::size_t i = 0; i < idx.size(); ++i) {
        Beat b;
        b.timeSec = frames[std::size_t(idx[i])].timeSec;
        b.index = int(i);
        b.strength = clamp01(s[std::size_t(idx[i])]);
        grid.beats.push_back(b);
        if (i > 0) ibis.push_back(b.timeSec - grid.beats[i - 1].timeSec);
    }
    const double medIbi = median(ibis);
    grid.bpm = medIbi > 0 ? 60.0 / medIbi : bpm;
    const double ibiCv = medIbi > 0 ? stddev(ibis) / medIbi : 1.0;
    double meanStrength = 0;
    for (auto& b : grid.beats) meanStrength += b.strength;
    meanStrength /= double(grid.beats.size());
    for (std::size_t i = 0; i < grid.beats.size(); ++i) {
        double local = 1.0;
        if (i > 0) local = 1.0 - std::min(1.0, std::abs(ibis[i - 1] - medIbi) / medIbi * 3.0);
        grid.beats[i].confidence = clamp01(0.5 * grid.beats[i].strength + 0.5 * local);
    }
    grid.confidence = clamp01(0.45 * tempoConf + 0.35 * meanStrength +
                              0.20 * (1.0 - std::min(1.0, ibiCv * 4.0)));
    return grid;
}

BeatGrid analyzeBeatGrid(std::span<const float> mono, int sampleRate, const BeatGridOptions& opt) {
    auto frames = extractOnsetEnvelope(mono, sampleRate, opt.onset);
    auto grid = trackBeats(frames, opt);
    if (sampleRate > 0) grid.durationSec = double(mono.size()) / sampleRate;
    return grid;
}

// ---- Grid queries -------------------------------------------------------------
double BeatGrid::phaseAt(double t) const {
    if (beats.empty()) return 0.0;
    if (beats.size() == 1) {
        const double p = periodSec();
        if (p <= 0) return 0.0;
        double ph = std::fmod(t - beats[0].timeSec, p) / p;
        return ph < 0 ? ph + 1.0 : ph;
    }
    if (t <= beats.front().timeSec) {
        const double p = beats[1].timeSec - beats[0].timeSec;
        double ph = std::fmod(t - beats[0].timeSec, p) / p;
        return ph < 0 ? ph + 1.0 : ph;
    }
    if (t >= beats.back().timeSec) {
        const double p = beats.back().timeSec - beats[beats.size() - 2].timeSec;
        double ph = std::fmod(t - beats.back().timeSec, p) / p;
        return ph < 0 ? ph + 1.0 : ph;
    }
    const int i = int(std::upper_bound(beats.begin(), beats.end(), t,
                        [](double v, const Beat& b) { return v < b.timeSec; }) - beats.begin()) - 1;
    const double span = beats[std::size_t(i) + 1].timeSec - beats[std::size_t(i)].timeSec;
    return span > 0 ? (t - beats[std::size_t(i)].timeSec) / span : 0.0;
}
int BeatGrid::nearestBeatIndex(double t) const {
    if (beats.empty()) return -1;
    int best = 0;
    double bd = std::abs(beats[0].timeSec - t);
    for (std::size_t i = 1; i < beats.size(); ++i) {
        const double d = std::abs(beats[i].timeSec - t);
        if (d < bd) { bd = d; best = int(i); }
    }
    return best;
}
std::optional<double> BeatGrid::nextBeatTime(double t) const {
    for (auto& b : beats) if (b.timeSec > t + 1e-9) return b.timeSec;
    if (beats.size() >= 2) {  // extrapolate past the end
        const double p = beats.back().timeSec - beats[beats.size() - 2].timeSec;
        if (p > 0) {
            const double k = std::floor((t - beats.back().timeSec) / p) + 1.0;
            return beats.back().timeSec + k * p;
        }
    }
    return std::nullopt;
}
std::optional<double> BeatGrid::prevBeatTime(double t) const {
    std::optional<double> r;
    for (auto& b : beats) if (b.timeSec < t - 1e-9) r = b.timeSec;
    return r;
}
double BeatGrid::snap(double t, double maxDistanceSec) const {
    const int i = nearestBeatIndex(t);
    if (i < 0) return t;
    const double bt = beats[std::size_t(i)].timeSec;
    if (maxDistanceSec > 0 && std::abs(bt - t) > maxDistanceSec) return t;
    return bt;
}
std::vector<double> BeatGrid::subdivisions(int perBeat, double startSec, double endSec) const {
    std::vector<double> out;
    if (perBeat < 1 || beats.size() < 2) return out;
    for (std::size_t i = 0; i + 1 < beats.size(); ++i) {
        const double a = beats[i].timeSec, b = beats[i + 1].timeSec;
        for (int k = 0; k < perBeat; ++k) {
            const double t = a + (b - a) * k / perBeat;
            if (t >= startSec && t <= endSec) out.push_back(t);
        }
    }
    if (beats.back().timeSec >= startSec && beats.back().timeSec <= endSec)
        out.push_back(beats.back().timeSec);
    return out;
}
double BeatGrid::ibiMeanSec() const {
    if (beats.size() < 2) return 0.0;
    return (beats.back().timeSec - beats.front().timeSec) / double(beats.size() - 1);
}
double BeatGrid::ibiStdSec() const {
    if (beats.size() < 3) return 0.0;
    std::vector<double> ibis;
    for (std::size_t i = 1; i < beats.size(); ++i)
        ibis.push_back(beats[i].timeSec - beats[i - 1].timeSec);
    return stddev(ibis);
}

// ---- Evaluation -----------------------------------------------------------------
GridEvaluation evaluateBeatGrid(const BeatGrid& grid, const std::vector<double>& ref,
                                double toleranceSec) {
    GridEvaluation ev;
    ev.estimated = int(grid.beats.size());
    ev.reference = int(ref.size());
    std::vector<bool> used(ref.size(), false);
    double errSum = 0;
    for (auto& b : grid.beats) {
        int best = -1;
        double bd = toleranceSec;
        for (std::size_t i = 0; i < ref.size(); ++i) {
            if (used[i]) continue;
            const double d = std::abs(ref[i] - b.timeSec);
            if (d <= bd) { bd = d; best = int(i); }
        }
        if (best >= 0) { used[std::size_t(best)] = true; ++ev.matched; errSum += bd; }
    }
    ev.precision = ev.estimated ? double(ev.matched) / ev.estimated : 0.0;
    ev.recall = ev.reference ? double(ev.matched) / ev.reference : 0.0;
    ev.f1 = (ev.precision + ev.recall) > 0
                ? 2 * ev.precision * ev.recall / (ev.precision + ev.recall) : 0.0;
    ev.meanAbsErrorSec = ev.matched ? errSum / ev.matched : 0.0;
    return ev;
}

// ---- Editor -----------------------------------------------------------------------
void GridEditor::pushUndo() {
    undo_.push_back(grid_);
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
void GridEditor::reindex() {
    std::sort(grid_.beats.begin(), grid_.beats.end(),
              [](const Beat& a, const Beat& b) { return a.timeSec < b.timeSec; });
    for (std::size_t i = 0; i < grid_.beats.size(); ++i) grid_.beats[i].index = int(i);
    if (grid_.beats.size() >= 2) {
        std::vector<double> ibis;
        for (std::size_t i = 1; i < grid_.beats.size(); ++i)
            ibis.push_back(grid_.beats[i].timeSec - grid_.beats[i - 1].timeSec);
        const double m = median(ibis);
        if (m > 0) grid_.bpm = 60.0 / m;
    }
}
void GridEditor::shiftAll(double deltaSec) {
    pushUndo();
    for (auto& b : grid_.beats) b.timeSec += deltaSec;
}
bool GridEditor::nudgeBeat(int index, double deltaSec) {
    if (index < 0 || index >= int(grid_.beats.size())) return false;
    const double t = grid_.beats[std::size_t(index)].timeSec + deltaSec;
    if (index > 0 && t - grid_.beats[std::size_t(index) - 1].timeSec < 0.05) return false;
    if (index + 1 < int(grid_.beats.size()) &&
        grid_.beats[std::size_t(index) + 1].timeSec - t < 0.05) return false;
    pushUndo();
    grid_.beats[std::size_t(index)].timeSec = t;
    reindex();
    return true;
}
bool GridEditor::insertBeat(double timeSec) {
    for (auto& b : grid_.beats) if (std::abs(b.timeSec - timeSec) < 0.05) return false;
    pushUndo();
    Beat b;
    b.timeSec = timeSec;
    b.confidence = 1.0;  // human/AI-placed
    grid_.beats.push_back(b);
    reindex();
    return true;
}
bool GridEditor::deleteBeat(int index) {
    if (index < 0 || index >= int(grid_.beats.size())) return false;
    pushUndo();
    grid_.beats.erase(grid_.beats.begin() + index);
    reindex();
    return true;
}
bool GridEditor::setTempo(double newBpm, int anchorIndex) {
    if (newBpm <= 0 || grid_.bpm <= 0 || anchorIndex < 0 ||
        anchorIndex >= int(grid_.beats.size())) return false;
    pushUndo();
    const double anchor = grid_.beats[std::size_t(anchorIndex)].timeSec;
    const double ratio = grid_.bpm / newBpm;
    for (auto& b : grid_.beats) b.timeSec = anchor + (b.timeSec - anchor) * ratio;
    grid_.bpm = newBpm;
    reindex();
    return true;
}
bool GridEditor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(grid_);
    grid_ = undo_.back();
    undo_.pop_back();
    return true;
}
bool GridEditor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(grid_);
    grid_ = redo_.back();
    redo_.pop_back();
    return true;
}

// ---- Tap tempo ---------------------------------------------------------------------
double TapTempo::tap(double t) {
    if (!taps_.empty() && t - taps_.back() > 2.5) taps_.clear();
    taps_.push_back(t);
    while (taps_.size() > 12) taps_.pop_front();
    if (taps_.size() >= 3) {
        std::vector<double> ibis;
        for (std::size_t i = 1; i < taps_.size(); ++i) ibis.push_back(taps_[i] - taps_[i - 1]);
        const double m = median(ibis);
        bpm_ = m > 0 ? 60.0 / m : 0.0;
    }
    return bpm_;
}
double TapTempo::confidence() const {
    if (taps_.size() < 3) return 0.0;
    std::vector<double> ibis;
    for (std::size_t i = 1; i < taps_.size(); ++i) ibis.push_back(taps_[i] - taps_[i - 1]);
    const double m = mean(ibis);
    return m > 0 ? clamp01(1.0 - stddev(ibis) / m * 3.0) : 0.0;
}
void TapTempo::reset() { taps_.clear(); bpm_ = 0.0; }

// ---- Streaming tracker ---------------------------------------------------------------
void StreamingBeatTracker::reset() {
    pending_.clear(); samples_ = 0; prevMag_.clear(); envelope_.clear(); fluxHist_.clear();
    lastOnsetSec_ = -10; onsetCount_ = 0; bpm_ = confidence_ = 0; knownBpm_ = 0;
    lastBeatSec_ = nextPredictedSec_ = -1; lastTempoEstSec_ = -10;
    beatCount_ = 0; events_.clear(); havePrev_ = false; prevFlux_ = prevPrevFlux_ = 0;
}
void StreamingBeatTracker::setKnownBpm(double bpm) {
    knownBpm_ = bpm;
    if (bpm > 0) { bpm_ = bpm; confidence_ = std::max(confidence_, 0.8); }
}
void StreamingBeatTracker::pushSamples(std::span<const float> mono) {
    pending_.insert(pending_.end(), mono.begin(), mono.end());
    samples_ += mono.size();
    const int fft = 2048, hop = 512;
    const auto window = hann(fft);
    std::vector<std::complex<double>> buf(fft);
    std::size_t consumed = 0;
    const double baseTime = double(samples_ - pending_.size()) / opt_.sampleRate;
    while (consumed + std::size_t(fft) <= pending_.size()) {
        double sumSq = 0;
        for (int i = 0; i < fft; ++i) {
            const double s = pending_[consumed + std::size_t(i)];
            sumSq += s * s;
            buf[std::size_t(i)] = {s * window[std::size_t(i)], 0.0};
        }
        fftRadix2(buf);
        const int bins = fft / 2;
        std::vector<double> mag; mag.resize(std::size_t(bins));
        double totalE = 0, bassE = 0, centNum = 0;
        for (int k = 0; k < bins; ++k) {
            const double m = std::abs(buf[std::size_t(k)]) / (fft / 4.0);
            mag[std::size_t(k)] = m;
            const double e = m * m, freq = double(k) * opt_.sampleRate / fft;
            totalE += e;
            if (freq < 200) bassE += e;
            centNum += freq * e;
        }
        OnsetFrame f;
        f.timeSec = baseTime + (double(consumed) + fft / 2.0) / opt_.sampleRate;
        const double rms = std::sqrt(sumSq / fft);
        f.rmsDb = rms > 1e-9 ? 20.0 * std::log10(rms) : -80.0;
        f.bassRatio = totalE > 0 ? bassE / totalE : 0.0;
        f.centroidHz = totalE > 0 ? centNum / totalE : 0.0;
        if (!prevMag_.empty()) {
            double flux = 0, low = 0, high = 0;
            for (int k = 1; k < bins; ++k) {
                const double d = std::log1p(20.0 * mag[std::size_t(k)]) -
                                 std::log1p(20.0 * prevMag_[std::size_t(k)]);
                if (d <= 0) continue;
                const double freq = double(k) * opt_.sampleRate / fft;
                flux += d;
                if (freq < 200) low += d;
                if (freq > 4000) high += d;
            }
            f.flux = flux / bins;
            f.lowFlux = low / std::max(1.0, 200.0 * fft / opt_.sampleRate);
            f.highFlux = high / bins;
        }
        prevMag_ = std::move(mag);
        consumed += std::size_t(hop);
        processFrame(f);
    }
    pending_.erase(pending_.begin(), pending_.begin() + std::ptrdiff_t(consumed));
}
void StreamingBeatTracker::maybeEstimateTempo(double nowSec) {
    if (knownBpm_ > 0) return;
    if (nowSec < opt_.acquireSec || nowSec - lastTempoEstSec_ < 1.0) return;
    lastTempoEstSec_ = nowSec;
    std::vector<OnsetFrame> frames(envelope_.begin(), envelope_.end());
    auto est = estimateTempo(frames, opt_.minBpm, opt_.maxBpm);
    if (est.bpm > 0 && est.confidence > 0.15) {
        bpm_ = bpm_ > 0 ? 0.6 * bpm_ + 0.4 * est.bpm : est.bpm;
        confidence_ = est.confidence;
    }
}
void StreamingBeatTracker::processFrame(const OnsetFrame& f) {
    envelope_.push_back(f);
    while (!envelope_.empty() && f.timeSec - envelope_.front().timeSec > 16.0)
        envelope_.pop_front();
    const double strength = f.flux + 0.7 * f.lowFlux;
    fluxHist_.push_back(strength);
    while (fluxHist_.size() > 400) fluxHist_.pop_front();
    maybeEstimateTempo(f.timeSec);

    // Causal onset peak: previous frame was a local max above adaptive floor.
    bool onset = false;
    double onsetTime = 0;
    if (havePrev_ && fluxHist_.size() > 40) {
        std::vector<double> hist(fluxHist_.begin(), fluxHist_.end());
        const double med = median(hist);
        const double p90 = percentile(hist, 90.0);
        const double thresh = med + 0.35 * (p90 - med);
        if (prevFlux_ > thresh && prevFlux_ >= prevPrevFlux_ && prevFlux_ >= strength &&
            prevFrame_.timeSec - lastOnsetSec_ > 0.12) {
            onset = true;
            onsetTime = prevFrame_.timeSec;
            lastOnsetSec_ = onsetTime;
            ++onsetCount_;
        }
    }
    const double period = bpm_ > 0 ? 60.0 / bpm_ : 0.0;
    if (period > 0) {
        if (nextPredictedSec_ < 0 && onset) {
            // First lock: this onset is a beat.
            lastBeatSec_ = onsetTime;
            nextPredictedSec_ = onsetTime + period;
            events_.push_back({onsetTime, bpm_, confidence_, false});
            ++beatCount_;
        } else if (nextPredictedSec_ > 0) {
            if (onset && std::abs(onsetTime - nextPredictedSec_) < 0.35 * period) {
                // Phase correction (PLL): pull prediction toward the onset.
                const double err = onsetTime - nextPredictedSec_;
                lastBeatSec_ = onsetTime;
                nextPredictedSec_ += period + 0.5 * err;
                events_.push_back({onsetTime, bpm_, confidence_, false});
                ++beatCount_;
            } else if (f.timeSec >= nextPredictedSec_ + 0.35 * period) {
                // No confirming onset: emit predicted beat, keep the grid alive.
                lastBeatSec_ = nextPredictedSec_;
                events_.push_back({nextPredictedSec_, bpm_, confidence_ * 0.7, true});
                ++beatCount_;
                nextPredictedSec_ += period;
            }
        }
    }
    prevPrevFlux_ = prevFlux_;
    prevFlux_ = strength;
    prevFrame_ = f;
    havePrev_ = true;
}
std::vector<BeatEvent> StreamingBeatTracker::pollBeatEvents() {
    auto out = std::move(events_);
    events_.clear();
    return out;
}
double StreamingBeatTracker::phaseAt(double t) const {
    if (bpm_ <= 0 || lastBeatSec_ < 0) return 0.0;
    const double period = 60.0 / bpm_;
    double ph = std::fmod(t - lastBeatSec_, period) / period;
    return ph < 0 ? ph + 1.0 : ph;
}
double StreamingBeatTracker::nextBeatInSec(double t) const {
    if (bpm_ <= 0 || nextPredictedSec_ < 0) return -1.0;
    const double period = 60.0 / bpm_;
    double next = nextPredictedSec_;
    while (next <= t) next += period;
    return next - t;
}

// ---- Serialisation ---------------------------------------------------------------------
std::string beatGridToJson(const BeatGrid& g) {
    std::string o = "{\"bpm\":" + fmt(g.bpm, 3) + ",\"confidence\":" + fmt(g.confidence, 3) +
                    ",\"durationSec\":" + fmt(g.durationSec, 3) + ",\"beats\":[";
    for (std::size_t i = 0; i < g.beats.size(); ++i) {
        const auto& b = g.beats[i];
        if (i) o += ",";
        o += "{\"t\":" + fmt(b.timeSec, 4) + ",\"i\":" + std::to_string(b.index) +
             ",\"strength\":" + fmt(b.strength, 3) + ",\"bar\":" + std::to_string(b.barIndex) +
             ",\"beatInBar\":" + std::to_string(b.beatInBar) +
             ",\"downbeat\":" + (b.downbeat ? "true" : "false") + "}";
    }
    return o + "]}";
}
std::string beatGridToCsv(const BeatGrid& g) {
    std::string o = "timeSec,index,strength,confidence,barIndex,beatInBar,downbeat\n";
    for (auto& b : g.beats) {
        o += fmt(b.timeSec, 4) + "," + std::to_string(b.index) + "," + fmt(b.strength, 3) +
             "," + fmt(b.confidence, 3) + "," + std::to_string(b.barIndex) + "," +
             std::to_string(b.beatInBar) + "," + (b.downbeat ? "1" : "0") + "\n";
    }
    return o;
}
bool beatGridFromCsv(const std::string& csv, BeatGrid& out, std::string* error) {
    out = BeatGrid{};
    std::istringstream in(csv);
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        if (first && line.rfind("timeSec", 0) == 0) { first = false; continue; }
        first = false;
        std::vector<std::string> tok;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, ',')) tok.push_back(cell);
        if (tok.empty()) continue;
        try {
            Beat b;
            b.timeSec = std::stod(tok[0]);
            b.index = tok.size() > 1 ? std::stoi(tok[1]) : int(out.beats.size());
            b.strength = tok.size() > 2 ? std::stod(tok[2]) : 0.0;
            b.confidence = tok.size() > 3 ? std::stod(tok[3]) : 0.0;
            b.barIndex = tok.size() > 4 ? std::stoi(tok[4]) : -1;
            b.beatInBar = tok.size() > 5 ? std::stoi(tok[5]) : -1;
            b.downbeat = tok.size() > 6 && tok[6] == "1";
            out.beats.push_back(b);
        } catch (...) {
            if (error) *error = "bad CSV line: " + line;
            return false;
        }
    }
    std::sort(out.beats.begin(), out.beats.end(),
              [](const Beat& a, const Beat& b) { return a.timeSec < b.timeSec; });
    for (std::size_t i = 0; i < out.beats.size(); ++i) out.beats[i].index = int(i);
    if (out.beats.size() >= 2) {
        std::vector<double> ibis;
        for (std::size_t i = 1; i < out.beats.size(); ++i)
            ibis.push_back(out.beats[i].timeSec - out.beats[i - 1].timeSec);
        const double m = median(ibis);
        if (m > 0) out.bpm = 60.0 / m;
        out.durationSec = out.beats.back().timeSec;
    }
    return true;
}
std::string explainBeatGrid(const BeatGrid& g) {
    if (g.beats.empty()) return "No beat grid: input too short, silent, or aperiodic.";
    return "Beat grid: " + fmt(g.bpm, 1) + " BPM, " + std::to_string(g.beats.size()) +
           " beats from " + fmt(g.beats.front().timeSec, 2) + "s to " +
           fmt(g.beats.back().timeSec, 2) + "s, confidence " + fmt(g.confidence, 2) +
           ", IBI std " + fmt(g.ibiStdSec() * 1000.0, 1) + " ms.";
}

}  // namespace lumen::audio3

// LUMEN audio7 — drum band-flux onsets, groove/swing, step grid, drift.
#include "lumen/audio7/rhythm.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio7 {
namespace {
double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
const double PI = 3.141592653589793;
// Hann-windowed Goertzel power at freq over frame starting at start.
double goertzelPower(std::span<const float> x, std::size_t start, std::size_t len,
                     double freq, int sr) {
    if (freq >= sr / 2.0 || len < 16) return 0.0;
    const double w = 2.0 * PI * freq / sr;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (std::size_t i = 0; i < len; ++i) {
        const double hann = 0.5 - 0.5 * std::cos(2.0 * PI * double(i) / double(len - 1));
        const double s = x[start + i] * hann + coeff * s1 - s2;
        s2 = s1; s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return std::max(0.0, power) / (double(len) * double(len) / 4.0);
}
} // namespace

const char* toString(DrumClass c) {
    switch (c) {
        case DrumClass::Kick: return "kick";
        case DrumClass::Snare: return "snare";
        case DrumClass::Hat: return "hat";
        default: return "other";
    }
}

std::vector<DrumOnset> detectDrumOnsets(std::span<const float> mono, int sampleRate,
                                        DrumOptions opt) {
    std::vector<DrumOnset> out;
    if (sampleRate <= 0 || mono.empty() || opt.frameSize < 64 || opt.hopSize <= 0) return out;
    const std::size_t frame = std::size_t(opt.frameSize), hop = std::size_t(opt.hopSize);
    struct Bands { double low, mid, high; };
    std::vector<Bands> bands;
    for (std::size_t start = 0; start + frame / 2 <= mono.size(); start += hop) {
        const std::size_t len = std::min(frame, mono.size() - start);
        Bands b;
        b.low = goertzelPower(mono, start, len, 60, sampleRate) +
                goertzelPower(mono, start, len, 100, sampleRate);
        b.mid = goertzelPower(mono, start, len, 500, sampleRate) +
                goertzelPower(mono, start, len, 1500, sampleRate);
        b.high = goertzelPower(mono, start, len, 6000, sampleRate) +
                 goertzelPower(mono, start, len, 9000, sampleRate) +
                 goertzelPower(mono, start, len, 12000, sampleRate);
        bands.push_back(b);
        if (len < frame) break;
    }
    if (bands.size() < 3) return out;
    // Per-band positive flux, each band normalised by its own maximum so a
    // loud kick cannot mask quiet hats (and vice versa). Frame 0 counts as
    // flux against silence so an onset at t=0 is not missed.
    std::vector<Bands> flux(bands.size(), {0, 0, 0});
    Bands bandMax{0, 0, 0};
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const Bands prev = i ? bands[i - 1] : Bands{0, 0, 0};
        flux[i].low = std::max(0.0, bands[i].low - prev.low);
        flux[i].mid = std::max(0.0, bands[i].mid - prev.mid);
        flux[i].high = std::max(0.0, bands[i].high - prev.high);
        bandMax.low = std::max(bandMax.low, flux[i].low);
        bandMax.mid = std::max(bandMax.mid, flux[i].mid);
        bandMax.high = std::max(bandMax.high, flux[i].high);
    }
    const std::vector<Bands> rawFlux = flux; // for classification fractions
    std::vector<double> total(bands.size(), 0.0);
    for (std::size_t i = 0; i < bands.size(); ++i) {
        if (bandMax.low > 0) flux[i].low /= bandMax.low;
        if (bandMax.mid > 0) flux[i].mid /= bandMax.mid;
        if (bandMax.high > 0) flux[i].high /= bandMax.high;
        total[i] = flux[i].low + flux[i].mid + flux[i].high;
    }
    const double peak = *std::max_element(total.begin(), total.end());
    if (peak <= 1e-12) return out;
    const double thresh = peak * clampd(opt.relativeThreshold, 0.01, 0.9);
    const std::size_t minSep = std::max<std::size_t>(1,
        std::size_t(opt.minSeparationSec * sampleRate / double(hop)));
    std::size_t lastPicked = 0; bool haveLast = false;
    for (std::size_t i = 0; i + 1 < total.size(); ++i) {
        if (total[i] < thresh || (i && total[i] < total[i - 1]) ||
            total[i] < total[i + 1]) continue;
        if (haveLast && i - lastPicked < minSep) {
            // Keep the stronger of two close peaks.
            if (!out.empty() && total[i] > out.back().strength01 * peak) {
                out.pop_back();
            } else continue;
        }
        DrumOnset o;
        o.timeSec = double(i * hop + frame / 2) / sampleRate;
        o.strength01 = total[i] / peak;
        // Classify on raw band-flux fractions: normalisation is only for
        // detection balance, it would distort the spectral signature.
        const double sum = std::max(1e-18,
            rawFlux[i].low + rawFlux[i].mid + rawFlux[i].high);
        o.low01 = rawFlux[i].low / sum; o.mid01 = rawFlux[i].mid / sum;
        o.high01 = rawFlux[i].high / sum;
        if (o.low01 >= 0.55) o.cls = DrumClass::Kick;
        else if (o.high01 >= 0.6) o.cls = DrumClass::Hat;
        else if (o.mid01 + o.high01 >= 0.6 && o.low01 < 0.4) o.cls = DrumClass::Snare;
        else o.cls = DrumClass::Other;
        out.push_back(o);
        lastPicked = i; haveLast = true;
    }
    return out;
}

GrooveInfo analyzeGroove(const std::vector<DrumOnset>& onsets, double bpm,
                         double firstBeatSec) {
    GrooveInfo g;
    g.stepDeviationMs.assign(16, 0.0);
    if (onsets.empty() || bpm <= 0) return g;
    const double spb = 60.0 / bpm, step = spb / 4.0;
    std::vector<double> devs;
    std::vector<double> stepSum(16, 0.0); std::vector<int> stepCount(16, 0);
    double syncNum = 0, syncDen = 0, offbeatSum = 0, onbeatSum = 0;
    int offbeatCount = 0, onbeatCount = 0;
    for (const auto& o : onsets) {
        const double posSteps = (o.timeSec - firstBeatSec) / step;
        const long nearest = std::lround(posSteps);
        const double devMs = (o.timeSec - (firstBeatSec + nearest * step)) * 1000.0;
        devs.push_back(devMs);
        const int s16 = int(((nearest % 16) + 16) % 16);
        stepSum[s16] += devMs; ++stepCount[s16];
        const int inBeat = s16 % 4;
        const double w = inBeat == 0 ? 0.0 : (inBeat == 2 ? 0.3 : 1.0);
        syncNum += w * o.strength01; syncDen += o.strength01;
        // Swing is measured against the nearest 8th-note position: a
        // triplet-swung offbeat is nearer the next 16th than its own slot,
        // so 16th-nearest assignment would hide the swing entirely.
        const long nearest8th = std::lround(posSteps / 2.0) * 2;
        const double dev8Ms = (o.timeSec - (firstBeatSec + nearest8th * step)) * 1000.0;
        const int inBeat8 = int(((nearest8th % 4) + 4) % 4);
        if (inBeat8 == 2) { offbeatSum += dev8Ms; ++offbeatCount; }
        if (inBeat8 == 0) { onbeatSum += dev8Ms; ++onbeatCount; }
    }
    double mean = 0; for (double d : devs) mean += d;
    mean /= double(devs.size());
    double var = 0; for (double d : devs) var += (d - mean) * (d - mean);
    g.valid = true;
    g.meanDeviationMs = mean;
    g.stdDeviationMs = std::sqrt(var / double(devs.size()));
    for (int i = 0; i < 16; ++i)
        if (stepCount[i]) g.stepDeviationMs[i] = stepSum[i] / stepCount[i];
    if (offbeatCount && onbeatCount) {
        const double delayBeats = ((offbeatSum / offbeatCount) -
                                   (onbeatSum / onbeatCount)) / 1000.0 / spb;
        g.swingRatio = clampd(0.5 + delayBeats, 0.4, 0.8);
    }
    g.syncopation01 = syncDen > 0 ? clampd(syncNum / syncDen, 0, 1) : 0.0;
    const double spanBeats = std::max(1.0, (onsets.back().timeSec - onsets.front().timeSec) / spb);
    g.densityPerBeat = double(onsets.size()) / spanBeats;
    if (g.swingRatio > 0.56) g.feel = "swung";
    else if (mean > 12.0) g.feel = "laid-back";
    else if (mean < -12.0) g.feel = "pushing";
    else if (g.stdDeviationMs > 25.0) g.feel = "loose";
    else g.feel = "straight";
    return g;
}

StepGrid quantizeToSteps(const std::vector<DrumOnset>& onsets, double bpm,
                         double firstBeatSec, int stepsPerBar) {
    StepGrid grid;
    grid.stepsPerBar = std::max(1, stepsPerBar);
    if (onsets.empty() || bpm <= 0) return grid;
    const double stepSec = 60.0 / bpm / (grid.stepsPerBar / 4.0);
    long maxStep = 0;
    std::vector<long> steps;
    for (const auto& o : onsets) {
        const long s = std::max(0L, std::lround((o.timeSec - firstBeatSec) / stepSec));
        steps.push_back(s); maxStep = std::max(maxStep, s);
    }
    grid.bars = int(maxStep / grid.stepsPerBar) + 1;
    grid.strength.assign(std::size_t(grid.bars * grid.stepsPerBar), 0.0);
    grid.drumClass.assign(grid.strength.size(), -1);
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        const std::size_t idx = std::size_t(steps[i]);
        if (onsets[i].strength01 >= grid.strength[idx]) {
            grid.strength[idx] = onsets[i].strength01;
            grid.drumClass[idx] = int(onsets[i].cls);
        }
    }
    for (double s : grid.strength) if (s > 0) ++grid.occupiedSteps;
    return grid;
}

TempoDrift analyzeTempoDrift(const std::vector<double>& beatTimesSec) {
    TempoDrift out;
    if (beatTimesSec.size() < 4) return out;
    std::vector<double> intervals, mids;
    for (std::size_t i = 1; i < beatTimesSec.size(); ++i) {
        const double iv = beatTimesSec[i] - beatTimesSec[i - 1];
        if (iv <= 0.1 || iv > 3.0) return out; // implausible beat spacing
        intervals.push_back(iv);
        mids.push_back(0.5 * (beatTimesSec[i] + beatTimesSec[i - 1]));
    }
    const double n = double(intervals.size());
    double mt = 0, mi = 0;
    for (std::size_t i = 0; i < intervals.size(); ++i) { mt += mids[i]; mi += intervals[i]; }
    mt /= n; mi /= n;
    double num = 0, den = 0, var = 0;
    for (std::size_t i = 0; i < intervals.size(); ++i) {
        num += (mids[i] - mt) * (intervals[i] - mi);
        den += (mids[i] - mt) * (mids[i] - mt);
        var += (intervals[i] - mi) * (intervals[i] - mi);
    }
    const double slope = den > 0 ? num / den : 0.0; // sec of interval per sec
    const double ivStart = mi + slope * (mids.front() - mt);
    const double ivEnd = mi + slope * (mids.back() - mt);
    out.valid = ivStart > 0 && ivEnd > 0;
    out.meanBpm = 60.0 / mi;
    out.startBpm = ivStart > 0 ? 60.0 / ivStart : 0;
    out.endBpm = ivEnd > 0 ? 60.0 / ivEnd : 0;
    const double spanMin = (beatTimesSec.back() - beatTimesSec.front()) / 60.0;
    out.driftBpmPerMinute = spanMin > 0 ? (out.endBpm - out.startBpm) / spanMin : 0;
    out.intervalStdMs = std::sqrt(var / n) * 1000.0;
    return out;
}

std::vector<double> applySwing(const std::vector<double>& timesSec, double bpm,
                               double firstBeatSec, double swingRatio) {
    std::vector<double> out = timesSec;
    if (bpm <= 0) return out;
    const double spb = 60.0 / bpm, step = spb / 4.0;
    const double shift = (clampd(swingRatio, 0.4, 0.8) - 0.5) * spb;
    for (double& t : out) {
        const long nearest = std::lround((t - firstBeatSec) / step);
        const int inBeat = int(((nearest % 4) + 4) % 4);
        const double gridT = firstBeatSec + nearest * step;
        if (inBeat == 2 && std::abs(t - gridT) < step * 0.6) t += shift;
    }
    return out;
}

std::string explainGroove(const GrooveInfo& g, const std::vector<DrumOnset>& onsets) {
    char buf[320];
    int kick = 0, snare = 0, hat = 0;
    for (const auto& o : onsets) {
        if (o.cls == DrumClass::Kick) ++kick;
        else if (o.cls == DrumClass::Snare) ++snare;
        else if (o.cls == DrumClass::Hat) ++hat;
    }
    if (!g.valid) {
        std::snprintf(buf, sizeof buf, "%zu drum onsets (kick %d, snare %d, hat %d); "
                      "groove needs a known bpm.", onsets.size(), kick, snare, hat);
        return buf;
    }
    std::snprintf(buf, sizeof buf,
        "%s feel: swing %.2f, mean deviation %+.0f ms (spread %.0f ms), "
        "syncopation %.2f, kick %d / snare %d / hat %d.",
        g.feel.c_str(), g.swingRatio, g.meanDeviationMs, g.stdDeviationMs,
        g.syncopation01, kick, snare, hat);
    return buf;
}

} // namespace lumen::audio7

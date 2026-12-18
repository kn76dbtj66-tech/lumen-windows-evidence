// LUMEN play14 implementation. Pure functions, demo-mode safe.
#include "lumen/play14/play14.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <unordered_map>
#include <utility>

namespace lumen::play14 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;

std::string fmt(double v, int prec = 3) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
std::string cueFmt(double n) {
    if (n < 0) return "-";
    if (std::abs(n - std::round(n)) < 1e-9)
        return std::to_string(static_cast<long long>(std::round(n)));
    return fmt(n, 2);
}
std::string joinWarnings(const std::vector<std::string>& w) {
    std::string s;
    for (auto& x : w) s += " warn[" + x + "]";
    return s;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

std::string validateSeq(const Sequence& seq) {
    std::set<double> seen;
    for (const Cue& cue : seq.cues) {
        if (!finite(cue.number)) return "non-finite cue number";
        if (!seen.insert(cue.number).second)
            return "duplicate cue number " + cueFmt(cue.number);
        for (const auto& [p, v] : cue.values) {
            (void)p;
            if (!finite(v.value)) return "non-finite stored value";
        }
        const auto& t = cue.timing;
        if (!finite(t.delayIn) || !finite(t.fadeIn) ||
            !finite(t.delayOut) || !finite(t.fadeOut) ||
            !finite(t.followTime) || !finite(t.timecodeSec))
            return "non-finite cue timing";
    }
    return {};
}

std::vector<ValueMap> settledStates(const Sequence& seq) {
    std::vector<ValueMap> out;
    out.reserve(seq.cues.size());
    ValueMap current;
    for (const Cue& cue : seq.cues) {
        if (!seq.tracking) {
            out.push_back(cue.values);
            continue;
        }
        if (cue.block) current.clear();
        for (auto& [p, v] : cue.values) current[p] = v;
        out.push_back(current);
    }
    return out;
}

struct ParamUniverse {
    std::vector<ParamId> ids;
    std::map<ParamId, AttrClass> cls;
};

ParamUniverse universeOf(const std::vector<ValueMap>& states) {
    ParamUniverse u;
    for (auto& s : states)
        for (auto& [p, v] : s)
            if (!u.cls.count(p)) u.cls[p] = v.cls;
    for (auto& [p, c] : u.cls) {
        (void)c;
        u.ids.push_back(p);
    }
    return u;
}

double valueOf(const ValueMap& s, ParamId p) {
    auto it = s.find(p);
    return it == s.end() ? 0.0 : clamp01(it->second.value);
}

// Mean settled intensity per cue; falls back to all parameters.
std::vector<double> intensityTrace(const std::vector<ValueMap>& states,
                                   const ParamUniverse& u,
                                   bool& usedFallback) {
    std::vector<ParamId> ids;
    for (ParamId p : u.ids)
        if (u.cls.at(p) == AttrClass::Intensity) ids.push_back(p);
    usedFallback = ids.empty();
    if (usedFallback) ids = u.ids;
    std::vector<double> trace;
    trace.reserve(states.size());
    for (auto& s : states) {
        if (ids.empty()) {
            trace.push_back(0.0);
            continue;
        }
        double sum = 0.0;
        for (ParamId p : ids) sum += valueOf(s, p);
        trace.push_back(sum / static_cast<double>(ids.size()));
    }
    return trace;
}

// Mean absolute settled deviation between two looks over the union.
double meanDeviation(const ValueMap& a, const ValueMap& b,
                     const ParamUniverse& u) {
    if (u.ids.empty()) return 0.0;
    double sum = 0.0;
    for (ParamId p : u.ids) sum += std::abs(valueOf(a, p) - valueOf(b, p));
    return sum / static_cast<double>(u.ids.size());
}

}  // namespace

// ---------------------------------------------------------- periodicity
PeriodicityReport analyzePeriodicity(const Sequence& seq,
                                     const PeriodicityOptions& opts) {
    PeriodicityReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (seq.cues.empty()) { r.error = "empty sequence"; return r; }
    if (opts.maxLag < 0 || !finite(opts.strongAutocorr)) {
        r.error = "invalid periodicity options";
        return r;
    }
    auto states = settledStates(seq);
    auto uni = universeOf(states);
    bool fallback = false;
    r.trace = intensityTrace(states, uni, fallback);
    if (fallback && !uni.ids.empty())
        r.warnings.push_back("no intensity parameters; trace is mean of all parameters");
    const int n = static_cast<int>(r.trace.size());
    r.mean = std::accumulate(r.trace.begin(), r.trace.end(), 0.0) / n;
    double ss = 0.0;
    for (double v : r.trace) ss += (v - r.mean) * (v - r.mean);
    r.variance = ss / n;
    r.constant = r.variance <= 1e-15;
    if (n < 4) r.warnings.push_back("fewer than 4 cues; periodicity is indicative only");

    int maxLag = opts.maxLag == 0 ? std::min(n - 1, 64)
                                  : std::min(opts.maxLag, n - 1);
    r.autocorr.assign(std::max(0, maxLag), 0.0);
    if (!r.constant) {
        for (int lag = 1; lag <= maxLag; ++lag) {
            double s = 0.0;
            for (int t = 0; t + lag < n; ++t)
                s += (r.trace[t] - r.mean) * (r.trace[t + lag] - r.mean);
            r.autocorr[lag - 1] = s / (n * r.variance);
        }
        for (int lag = 2; lag <= maxLag; ++lag) {
            if (r.bestLag == 0 || r.autocorr[lag - 1] > r.bestAutocorr) {
                r.bestLag = lag;
                r.bestAutocorr = r.autocorr[lag - 1];
            }
        }
        // Naive DFT over positive-frequency bins.
        std::vector<double> power;
        for (int k = 1; k <= n / 2; ++k) {
            double re = 0.0, im = 0.0;
            for (int t = 0; t < n; ++t) {
                double ang = -2.0 * kPi * k * t / n;
                double x = r.trace[t] - r.mean;
                re += x * std::cos(ang);
                im += x * std::sin(ang);
            }
            power.push_back(re * re + im * im);
        }
        double total = std::accumulate(power.begin(), power.end(), 0.0);
        if (total > 0.0 && !power.empty()) {
            auto it = std::max_element(power.begin(), power.end());
            int bin = static_cast<int>(it - power.begin()) + 1;
            r.dominantPeriodCues = static_cast<double>(n) / bin;
            r.dominantPowerFraction = *it / total;
            for (double p : power) {
                if (p <= 0.0) continue;
                double q = p / total;
                r.spectralEntropyBits -= q * std::log2(q);
            }
        }
    } else {
        r.warnings.push_back("constant intensity trace; no period");
    }
    r.strongPeriod = r.bestLag > 0 && r.bestAutocorr >= opts.strongAutocorr;
    if (!r.constant && !r.strongPeriod)
        r.warnings.push_back("no lag reaches the strong-autocorrelation threshold");
    r.valid = true;
    return r;
}

std::string PeriodicityReport::describe() const {
    if (!valid) return "periodicity invalid: " + error;
    return "periodicity cues=" + std::to_string(trace.size()) +
           " mean=" + fmt(mean) + " bestLag=" + std::to_string(bestLag) +
           " r=" + fmt(bestAutocorr) +
           " dominantPeriod=" + fmt(dominantPeriodCues, 2) +
           " powerFrac=" + fmt(dominantPowerFraction) +
           (strongPeriod ? " strong" : " weak") + joinWarnings(warnings);
}

// ------------------------------------------------------- Markov look model
MarkovReport analyzeMarkovLooks(const Sequence& seq,
                                const MarkovOptions& opts) {
    MarkovReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (seq.cues.empty()) { r.error = "empty sequence"; return r; }
    if (opts.bins < 1 || opts.bins > 64 || opts.topNext < 0) {
        r.error = "invalid Markov options";
        return r;
    }
    auto states = settledStates(seq);
    auto uni = universeOf(states);
    bool fallback = false;
    auto trace = intensityTrace(states, uni, fallback);
    (void)fallback;
    const int n = static_cast<int>(seq.cues.size());

    std::map<std::vector<int>, int> idOf;
    std::vector<double> intensitySum;
    r.stateOfCue.resize(n);
    for (int i = 0; i < n; ++i) {
        std::vector<int> sig;
        sig.reserve(uni.ids.size());
        for (ParamId p : uni.ids) {
            int b = static_cast<int>(valueOf(states[i], p) * opts.bins);
            sig.push_back(std::min(opts.bins - 1, std::max(0, b)));
        }
        auto [it, inserted] = idOf.try_emplace(
            sig, static_cast<int>(r.states.size()));
        if (inserted) {
            MarkovState st;
            st.id = it->second;
            st.firstCue = seq.cues[i].number;
            r.states.push_back(st);
            intensitySum.push_back(0.0);
        }
        int id = it->second;
        r.stateOfCue[i] = id;
        r.states[id].visits += 1;
        intensitySum[id] += trace[i];
    }
    const int m = static_cast<int>(r.states.size());
    for (int i = 0; i < m; ++i) {
        r.states[i].meanIntensity = intensitySum[i] / r.states[i].visits;
        r.states[i].singleton = r.states[i].visits == 1;
        if (r.states[i].singleton) ++r.singletonStates;
    }

    std::vector<std::vector<double>> counts(m, std::vector<double>(m, 0.0));
    int self = 0;
    for (int i = 0; i + 1 < n; ++i) {
        counts[r.stateOfCue[i]][r.stateOfCue[i + 1]] += 1.0;
        if (r.stateOfCue[i] == r.stateOfCue[i + 1]) ++self;
    }
    r.selfTransitionProb = n > 1 ? static_cast<double>(self) / (n - 1) : 0.0;
    r.transition.assign(m, std::vector<double>(m, 0.0));
    int deadRows = 0;
    for (int i = 0; i < m; ++i) {
        double rowSum = std::accumulate(counts[i].begin(), counts[i].end(), 0.0);
        if (rowSum == 0.0) {
            r.transition[i][i] = 1.0;
            ++deadRows;
        } else {
            for (int j = 0; j < m; ++j)
                r.transition[i][j] = counts[i][j] / rowSum;
        }
    }
    if (deadRows > 0)
        r.warnings.push_back(std::to_string(deadRows) +
                             " state(s) seen only as the final cue; self-loop assumed");
    if (r.singletonStates > 0)
        r.warnings.push_back(std::to_string(r.singletonStates) +
                             " singleton look state(s) never repeat");

    // Stationary distribution of the lazy chain (I+P)/2, iterated
    // over the sparse transition rows (out-degree <= visits).
    std::vector<std::vector<std::pair<int, double>>> sparse(m);
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < m; ++j)
            if (r.transition[i][j] > 0.0)
                sparse[i].push_back({j, r.transition[i][j]});
    r.stationary.assign(m, 1.0 / m);
    for (int iter = 0; iter < 100000; ++iter) {
        std::vector<double> next(m, 0.0);
        for (int i = 0; i < m; ++i) {
            next[i] += 0.5 * r.stationary[i];
            for (auto& [j, prob] : sparse[i])
                next[j] += 0.5 * r.stationary[i] * prob;
        }
        double delta = 0.0;
        for (int i = 0; i < m; ++i)
            delta = std::max(delta, std::abs(next[i] - r.stationary[i]));
        r.stationary = std::move(next);
        if (delta < 1e-13) break;
    }
    double sum = std::accumulate(r.stationary.begin(), r.stationary.end(), 0.0);
    if (sum > 0.0)
        for (double& v : r.stationary) v /= sum;

    for (int i = 0; i < m; ++i) {
        double h = 0.0;
        for (auto& [j, p] : sparse[i]) {
            (void)j;
            h -= p * std::log2(p);
        }
        r.entropyRateBits += r.stationary[i] * h;
    }

    int last = r.stateOfCue.back();
    std::vector<NextStatePrediction> preds;
    for (int j = 0; j < m; ++j)
        if (r.transition[last][j] > 0.0)
            preds.push_back({j, r.states[j].firstCue, r.transition[last][j]});
    std::sort(preds.begin(), preds.end(),
              [](const NextStatePrediction& a, const NextStatePrediction& b) {
                  if (a.probability != b.probability)
                      return a.probability > b.probability;
                  return a.stateId < b.stateId;
              });
    if (static_cast<int>(preds.size()) > opts.topNext)
        preds.resize(opts.topNext);
    r.predictedNext = std::move(preds);
    r.valid = true;
    return r;
}

std::string MarkovReport::describe() const {
    if (!valid) return "markov invalid: " + error;
    std::string s = "markov states=" + std::to_string(states.size()) +
                    " entropyRate=" + fmt(entropyRateBits) + "bit/cue" +
                    " self=" + fmt(selfTransitionProb) +
                    " singletons=" + std::to_string(singletonStates);
    if (!predictedNext.empty())
        s += " next=cue" + cueFmt(predictedNext[0].firstCue) + "@" +
             fmt(predictedNext[0].probability, 2);
    return s + joinWarnings(warnings);
}

// ------------------------------------------------------------- thermal duty
ThermalReport simulateThermalDuty(const Sequence& seq,
                                  const ThermalOptions& opts) {
    ThermalReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (seq.cues.empty()) { r.error = "empty sequence"; return r; }
    if (!finite(opts.ambientC) || !finite(opts.maxRiseC) ||
        opts.maxRiseC < 0.0 || !finite(opts.tauHeatSec) ||
        opts.tauHeatSec <= 0.0 || !finite(opts.tauCoolSec) ||
        opts.tauCoolSec <= 0.0 || !finite(opts.threshold) ||
        opts.threshold <= 0.0 || opts.threshold >= 1.0 ||
        !finite(opts.defaultDwellSec) || opts.defaultDwellSec < 0.0) {
        r.error = "invalid thermal options";
        return r;
    }
    const int n = static_cast<int>(seq.cues.size());
    std::vector<double> durations;
    if (!opts.cueDurationsSec.empty()) {
        if (static_cast<int>(opts.cueDurationsSec.size()) != n) {
            r.error = "cueDurationsSec size does not match cue count";
            return r;
        }
        durations = opts.cueDurationsSec;
    } else {
        for (const Cue& cue : seq.cues) {
            double dwell = cue.timing.trigger == pb::TriggerMode::Follow &&
                                   cue.timing.followTime >= 0.0
                               ? cue.timing.followTime
                               : opts.defaultDwellSec;
            durations.push_back(cue.timing.delayIn + cue.timing.fadeIn + dwell);
        }
    }
    for (double d : durations) {
        if (!finite(d) || d < 0.0) {
            r.error = "negative or non-finite cue duration";
            return r;
        }
        r.totalDurationSec += d;
    }

    auto states = settledStates(seq);
    auto uni = universeOf(states);
    std::vector<ParamId> ids;
    for (ParamId p : uni.ids)
        if (uni.cls.at(p) == AttrClass::Intensity) ids.push_back(p);
    if (ids.empty()) {
        r.error = "no intensity parameters to simulate";
        return r;
    }

    for (ParamId p : ids) {
        ParamThermal pt;
        pt.param = p;
        double theta = 0.0, driveTime = 0.0;
        for (int i = 0; i < n; ++i) {
            double v = valueOf(states[i], p);
            double drive = v * v;
            double dt = durations[i];
            driveTime += drive * dt;
            if (dt > 0.0) {
                double tau = drive > theta ? opts.tauHeatSec : opts.tauCoolSec;
                double end = drive + (theta - drive) * std::exp(-dt / tau);
                // Time over threshold within this monotone segment.
                bool startOver = theta >= opts.threshold;
                bool endOver = end >= opts.threshold;
                if (startOver && endOver) {
                    pt.secondsOverThreshold += dt;
                } else if (startOver != endOver &&
                           std::abs(theta - drive) > 1e-15) {
                    double ratio = (opts.threshold - drive) / (theta - drive);
                    double tc = -tau * std::log(std::clamp(ratio, 1e-300, 1.0));
                    tc = std::clamp(tc, 0.0, dt);
                    pt.secondsOverThreshold += startOver ? tc : dt - tc;
                }
                theta = end;
            }
            if (theta > pt.peakTheta) {
                pt.peakTheta = theta;
                pt.peakCue = seq.cues[i].number;
            }
        }
        pt.finalTheta = theta;
        pt.peakTempC = opts.ambientC + pt.peakTheta * opts.maxRiseC;
        pt.meanDrive = r.totalDurationSec > 0.0
                           ? driveTime / r.totalDurationSec
                           : 0.0;
        pt.overThreshold = pt.peakTheta >= opts.threshold;
        r.params.push_back(pt);
    }
    std::sort(r.params.begin(), r.params.end(),
              [](const ParamThermal& a, const ParamThermal& b) {
                  if (a.peakTheta != b.peakTheta)
                      return a.peakTheta > b.peakTheta;
                  return a.param < b.param;
              });
    r.hottestTempC = r.params.front().peakTempC;
    r.hottestParam = r.params.front().param;
    for (auto& pt : r.params) {
        if (pt.overThreshold) ++r.paramsOverThreshold;
        r.paramSecondsOver += pt.secondsOverThreshold;
    }
    if (r.paramsOverThreshold > 0)
        r.warnings.push_back(std::to_string(r.paramsOverThreshold) +
                             " parameter(s) exceed the thermal threshold");
    r.valid = true;
    return r;
}

std::string ThermalReport::describe() const {
    if (!valid) return "thermal invalid: " + error;
    return "thermal params=" + std::to_string(params.size()) +
           " duration=" + fmt(totalDurationSec, 1) + "s" +
           " hottest=param" + std::to_string(hottestParam) + "@" +
           fmt(hottestTempC, 1) + "C over=" +
           std::to_string(paramsOverThreshold) + joinWarnings(warnings);
}

// -------------------------------------------------------- timecode clock fit
double ClockFitReport::wallForTimecode(double tc) const {
    if (!valid || std::abs(slope) < 1e-12)
        return std::numeric_limits<double>::quiet_NaN();
    return (tc - offsetSec) / slope;
}

ClockFitReport fitTimecodeClock(const std::vector<ClockSample>& samples,
                                const ClockFitOptions& opts) {
    ClockFitReport r;
    r.samples = static_cast<int>(samples.size());
    if (samples.size() < 2) { r.error = "need at least 2 clock samples"; return r; }
    if (!finite(opts.driftWarnPpm) || !finite(opts.residualWarnSec)) {
        r.error = "invalid clock-fit options";
        return r;
    }
    double wSum = 0.0, xMean = 0.0, yMean = 0.0;
    for (auto& s : samples) {
        if (!finite(s.wallSec) || !finite(s.timecodeSec) ||
            !finite(s.weight) || s.weight <= 0.0) {
            r.error = "non-finite sample or non-positive weight";
            return r;
        }
        wSum += s.weight;
        xMean += s.weight * s.wallSec;
        yMean += s.weight * s.timecodeSec;
    }
    xMean /= wSum;
    yMean /= wSum;
    double sxx = 0.0, sxy = 0.0;
    for (auto& s : samples) {
        sxx += s.weight * (s.wallSec - xMean) * (s.wallSec - xMean);
        sxy += s.weight * (s.wallSec - xMean) * (s.timecodeSec - yMean);
    }
    if (sxx <= 0.0) { r.error = "all wall times identical; slope undefined"; return r; }
    r.slope = sxy / sxx;
    r.offsetSec = yMean - r.slope * xMean;
    r.driftPpm = (r.slope - 1.0) * 1e6;

    double ssRes = 0.0, ssTot = 0.0;
    for (int i = 0; i < static_cast<int>(samples.size()); ++i) {
        double res = samples[i].timecodeSec -
                     (r.offsetSec + r.slope * samples[i].wallSec);
        ssRes += samples[i].weight * res * res;
        ssTot += samples[i].weight *
                 (samples[i].timecodeSec - yMean) *
                 (samples[i].timecodeSec - yMean);
        if (std::abs(res) > r.maxAbsResidualSec) {
            r.maxAbsResidualSec = std::abs(res);
            r.worstSample = i;
        }
    }
    r.rmseSec = std::sqrt(ssRes / wSum);
    r.rSquared = ssTot > 0.0 ? 1.0 - ssRes / ssTot
                             : (ssRes == 0.0 ? 1.0 : 0.0);

    // Theil-Sen slope over a deterministically strided subset.
    std::vector<int> idx;
    int stride = std::max(1, static_cast<int>(samples.size()) / 512);
    for (int i = 0; i < static_cast<int>(samples.size()); i += stride)
        idx.push_back(i);
    std::vector<double> slopes;
    for (std::size_t a = 0; a < idx.size(); ++a)
        for (std::size_t b = a + 1; b < idx.size(); ++b) {
            double dx = samples[idx[b]].wallSec - samples[idx[a]].wallSec;
            if (dx != 0.0)
                slopes.push_back((samples[idx[b]].timecodeSec -
                                  samples[idx[a]].timecodeSec) / dx);
        }
    if (!slopes.empty()) {
        std::sort(slopes.begin(), slopes.end());
        std::size_t mid = slopes.size() / 2;
        r.theilSenSlope = slopes.size() % 2 == 1
                              ? slopes[mid]
                              : 0.5 * (slopes[mid - 1] + slopes[mid]);
    } else {
        r.theilSenSlope = r.slope;
    }
    r.theilSenDriftPpm = (r.theilSenSlope - 1.0) * 1e6;

    if (std::abs(r.driftPpm) > opts.driftWarnPpm)
        r.warnings.push_back("drift " + fmt(r.driftPpm, 1) +
                             " ppm exceeds warning threshold");
    if (r.maxAbsResidualSec > opts.residualWarnSec)
        r.warnings.push_back("max residual " + fmt(r.maxAbsResidualSec) +
                             "s at sample " + std::to_string(r.worstSample));
    if (std::abs(r.driftPpm - r.theilSenDriftPpm) > opts.driftWarnPpm)
        r.warnings.push_back("least-squares and Theil-Sen drift disagree; outliers likely");
    r.valid = true;
    return r;
}

std::string ClockFitReport::describe() const {
    if (!valid) return "clockfit invalid: " + error;
    return "clockfit samples=" + std::to_string(samples) +
           " offset=" + fmt(offsetSec) + "s drift=" + fmt(driftPpm, 1) +
           "ppm theilSen=" + fmt(theilSenDriftPpm, 1) + "ppm rmse=" +
           fmt(rmseSec, 4) + "s r2=" + fmt(rSquared, 4) +
           joinWarnings(warnings);
}

// ---------------------------------------------------- Kalman fader estimate
namespace {
struct Vec2 { double x = 0.0, v = 0.0; };
struct Mat2 { double a00 = 0, a01 = 0, a10 = 0, a11 = 0; };
Mat2 mul(const Mat2& A, const Mat2& B) {
    return {A.a00 * B.a00 + A.a01 * B.a10, A.a00 * B.a01 + A.a01 * B.a11,
            A.a10 * B.a00 + A.a11 * B.a10, A.a10 * B.a01 + A.a11 * B.a11};
}
Mat2 transpose(const Mat2& A) { return {A.a00, A.a10, A.a01, A.a11}; }
}  // namespace

KalmanReport estimateFaderKalman(const std::vector<FaderSample>& samples,
                                 const KalmanOptions& opts) {
    KalmanReport r;
    if (samples.empty()) { r.error = "no fader samples"; return r; }
    if (!finite(opts.processNoise) || opts.processNoise < 0.0 ||
        !finite(opts.measurementNoise) || opts.measurementNoise <= 0.0 ||
        !finite(opts.initialVelocity)) {
        r.error = "invalid Kalman options";
        return r;
    }
    if (!opts.truth.empty() && opts.truth.size() != samples.size()) {
        r.error = "truth size does not match sample count";
        return r;
    }
    const int n = static_cast<int>(samples.size());
    for (int i = 0; i < n; ++i) {
        if (!finite(samples[i].timeSec) || !finite(samples[i].position) ||
            (i > 0 && samples[i].timeSec <= samples[i - 1].timeSec)) {
            r.error = "sample times must be finite and strictly increasing";
            return r;
        }
    }
    for (double t : opts.truth)
        if (!finite(t)) { r.error = "non-finite truth value"; return r; }

    std::vector<Vec2> xPred(n), xFilt(n);
    std::vector<Mat2> pPred(n), pFilt(n);
    std::vector<double> dts(n, 0.0);
    Vec2 x{samples[0].position, opts.initialVelocity};
    Mat2 P{opts.measurementNoise, 0.0, 0.0, 100.0};
    double innovSum = 0.0;
    int innovCount = 0;
    for (int i = 0; i < n; ++i) {
        if (i > 0) {
            double dt = samples[i].timeSec - samples[i - 1].timeSec;
            dts[i] = dt;
            Mat2 F{1.0, dt, 0.0, 1.0};
            double q = opts.processNoise;
            Mat2 Q{q * dt * dt * dt / 3.0, q * dt * dt / 2.0,
                   q * dt * dt / 2.0, q * dt};
            x = {x.x + dt * x.v, x.v};
            P = mul(mul(F, P), transpose(F));
            P.a00 += Q.a00; P.a01 += Q.a01; P.a10 += Q.a10; P.a11 += Q.a11;
        }
        xPred[i] = x;
        pPred[i] = P;
        double innov = samples[i].position - x.x;
        if (i > 0) {
            innovSum += std::abs(innov);
            r.maxAbsInnovation = std::max(r.maxAbsInnovation, std::abs(innov));
            ++innovCount;
        }
        double S = P.a00 + opts.measurementNoise;
        double k0 = P.a00 / S, k1 = P.a10 / S;
        x = {x.x + k0 * innov, x.v + k1 * innov};
        // Joseph-free covariance update P = (I - K H) P, H = [1 0].
        Mat2 Pn{(1.0 - k0) * P.a00, (1.0 - k0) * P.a01,
                P.a10 - k1 * P.a00, P.a11 - k1 * P.a01};
        P = Pn;
        xFilt[i] = x;
        pFilt[i] = P;
    }
    r.meanAbsInnovation = innovCount ? innovSum / innovCount : 0.0;

    // Rauch-Tung-Striebel smoother.
    std::vector<Vec2> xSmooth(n);
    xSmooth[n - 1] = xFilt[n - 1];
    for (int i = n - 2; i >= 0; --i) {
        double dt = dts[i + 1];
        Mat2 F{1.0, dt, 0.0, 1.0};
        const Mat2& Pp = pPred[i + 1];
        double det = Pp.a00 * Pp.a11 - Pp.a01 * Pp.a10;
        Mat2 G;
        if (std::abs(det) > 1e-300) {
            Mat2 inv{Pp.a11 / det, -Pp.a01 / det, -Pp.a10 / det, Pp.a00 / det};
            G = mul(mul(pFilt[i], transpose(F)), inv);
        }
        double dx = xSmooth[i + 1].x - xPred[i + 1].x;
        double dv = xSmooth[i + 1].v - xPred[i + 1].v;
        xSmooth[i] = {xFilt[i].x + G.a00 * dx + G.a01 * dv,
                      xFilt[i].v + G.a10 * dx + G.a11 * dv};
    }

    r.filtered.resize(n);
    r.filteredVelocity.resize(n);
    r.smoothed.resize(n);
    r.smoothedVelocity.resize(n);
    double corrSum = 0.0;
    for (int i = 0; i < n; ++i) {
        r.filtered[i] = xFilt[i].x;
        r.filteredVelocity[i] = xFilt[i].v;
        r.smoothed[i] = xSmooth[i].x;
        r.smoothedVelocity[i] = xSmooth[i].v;
        corrSum += std::abs(r.smoothed[i] - samples[i].position);
    }
    r.meanAbsCorrection = corrSum / n;
    if (!opts.truth.empty()) {
        double raw = 0.0, filt = 0.0, smooth = 0.0;
        for (int i = 0; i < n; ++i) {
            raw += (samples[i].position - opts.truth[i]) *
                   (samples[i].position - opts.truth[i]);
            filt += (r.filtered[i] - opts.truth[i]) *
                    (r.filtered[i] - opts.truth[i]);
            smooth += (r.smoothed[i] - opts.truth[i]) *
                      (r.smoothed[i] - opts.truth[i]);
        }
        r.rawRmse = std::sqrt(raw / n);
        r.filteredRmse = std::sqrt(filt / n);
        r.smoothedRmse = std::sqrt(smooth / n);
    }
    if (r.maxAbsInnovation > 5.0 * std::sqrt(opts.measurementNoise))
        r.warnings.push_back("innovation exceeds 5 sigma of measurement noise; jump or dropout likely");
    r.valid = true;
    return r;
}

std::string KalmanReport::describe() const {
    if (!valid) return "kalman invalid: " + error;
    std::string s = "kalman samples=" + std::to_string(filtered.size()) +
                    " meanInnov=" + fmt(meanAbsInnovation, 4) +
                    " meanCorrection=" + fmt(meanAbsCorrection, 4);
    if (rawRmse >= 0.0)
        s += " rmse raw=" + fmt(rawRmse, 4) + " filt=" + fmt(filteredRmse, 4) +
             " smooth=" + fmt(smoothedRmse, 4);
    return s + joinWarnings(warnings);
}

// --------------------------------------------------------- HMM intent (Viterbi)
HmmReport inferHmmIntent(const std::vector<double>& observations,
                         const std::vector<HmmState>& states,
                         const HmmOptions& opts) {
    HmmReport r;
    const int m = static_cast<int>(states.size());
    const int n = static_cast<int>(observations.size());
    if (n == 0) { r.error = "no observations"; return r; }
    if (m == 0) { r.error = "no HMM states"; return r; }
    for (double o : observations)
        if (!finite(o)) { r.error = "non-finite observation"; return r; }
    for (auto& s : states)
        if (!finite(s.mean) || !finite(s.sigma) || s.sigma <= 0.0) {
            r.error = "invalid emission parameters";
            return r;
        }
    auto checkRow = [](const std::vector<double>& row, int expect) {
        if (static_cast<int>(row.size()) != expect) return false;
        double sum = 0.0;
        for (double v : row) {
            if (!finite(v) || v < 0.0) return false;
            sum += v;
        }
        return std::abs(sum - 1.0) <= 1e-6;
    };
    if (!checkRow(opts.initial, m) ||
        static_cast<int>(opts.transition.size()) != m) {
        r.error = "initial/transition shape or row sums invalid";
        return r;
    }
    for (auto& row : opts.transition)
        if (!checkRow(row, m)) {
            r.error = "transition row does not sum to 1";
            return r;
        }

    auto logProb = [](double p) { return p > 0.0 ? std::log(p) : -kInf; };
    auto logEmit = [&](int t, int s) {
        double z = (observations[t] - states[s].mean) / states[s].sigma;
        return -0.5 * z * z - std::log(states[s].sigma) -
               0.5 * std::log(2.0 * kPi);
    };

    // Viterbi in log space.
    std::vector<std::vector<double>> delta(n, std::vector<double>(m, -kInf));
    std::vector<std::vector<int>> back(n, std::vector<int>(m, -1));
    for (int s = 0; s < m; ++s)
        delta[0][s] = logProb(opts.initial[s]) + logEmit(0, s);
    for (int t = 1; t < n; ++t)
        for (int s = 0; s < m; ++s) {
            double best = -kInf;
            int arg = -1;
            for (int p = 0; p < m; ++p) {
                double cand = delta[t - 1][p] + logProb(opts.transition[p][s]);
                if (cand > best) { best = cand; arg = p; }
            }
            delta[t][s] = best + logEmit(t, s);
            back[t][s] = arg;
        }
    int lastState = 0;
    for (int s = 1; s < m; ++s)
        if (delta[n - 1][s] > delta[n - 1][lastState]) lastState = s;
    r.pathLogProb = delta[n - 1][lastState];
    if (!finite(r.pathLogProb)) {
        r.error = "observations impossible under this model";
        return r;
    }
    r.path.assign(n, 0);
    r.path[n - 1] = lastState;
    for (int t = n - 1; t > 0; --t) r.path[t - 1] = back[t][r.path[t]];
    r.pathNames.resize(n);
    for (int t = 0; t < n; ++t) r.pathNames[t] = states[r.path[t]].name;
    for (int t = 1; t < n; ++t)
        if (r.path[t] != r.path[t - 1]) ++r.transitionCount;
    for (int t = 0; t < n;) {
        int end = t;
        while (end + 1 < n && r.path[end + 1] == r.path[t]) ++end;
        r.runs.push_back({r.path[t], states[r.path[t]].name, t, end,
                          end - t + 1});
        t = end + 1;
    }

    // Scaled forward-backward.
    std::vector<std::vector<double>> alpha(n, std::vector<double>(m, 0.0));
    std::vector<double> scale(n, 0.0);
    for (int s = 0; s < m; ++s)
        alpha[0][s] = opts.initial[s] * std::exp(logEmit(0, s));
    scale[0] = std::accumulate(alpha[0].begin(), alpha[0].end(), 0.0);
    if (scale[0] <= 0.0) { r.error = "observations impossible under this model"; return r; }
    for (double& v : alpha[0]) v /= scale[0];
    r.logLikelihood = std::log(scale[0]);
    for (int t = 1; t < n; ++t) {
        for (int s = 0; s < m; ++s) {
            double sum = 0.0;
            for (int p = 0; p < m; ++p)
                sum += alpha[t - 1][p] * opts.transition[p][s];
            alpha[t][s] = sum * std::exp(logEmit(t, s));
        }
        scale[t] = std::accumulate(alpha[t].begin(), alpha[t].end(), 0.0);
        if (scale[t] <= 0.0) {
            r.error = "observations impossible under this model";
            return r;
        }
        for (double& v : alpha[t]) v /= scale[t];
        r.logLikelihood += std::log(scale[t]);
    }
    std::vector<std::vector<double>> beta(n, std::vector<double>(m, 0.0));
    for (int s = 0; s < m; ++s) beta[n - 1][s] = 1.0 / scale[n - 1];
    for (int t = n - 2; t >= 0; --t)
        for (int s = 0; s < m; ++s) {
            double sum = 0.0;
            for (int q = 0; q < m; ++q)
                sum += opts.transition[s][q] * std::exp(logEmit(t + 1, q)) *
                       beta[t + 1][q];
            beta[t][s] = sum / scale[t];
        }
    r.posterior.assign(n, std::vector<double>(m, 0.0));
    double confSum = 0.0;
    for (int t = 0; t < n; ++t) {
        double sum = 0.0;
        for (int s = 0; s < m; ++s) {
            r.posterior[t][s] = alpha[t][s] * beta[t][s] * scale[t];
            sum += r.posterior[t][s];
        }
        if (sum > 0.0)
            for (double& v : r.posterior[t]) v /= sum;
        confSum += r.posterior[t][r.path[t]];
    }
    r.meanConfidence = confSum / n;
    if (r.meanConfidence < 0.6)
        r.warnings.push_back("mean posterior confidence below 0.6; state path is ambiguous");
    r.valid = true;
    return r;
}

std::string HmmReport::describe() const {
    if (!valid) return "hmm invalid: " + error;
    std::string s = "hmm obs=" + std::to_string(path.size()) +
                    " runs=" + std::to_string(runs.size()) +
                    " transitions=" + std::to_string(transitionCount) +
                    " logLik=" + fmt(logLikelihood, 2) +
                    " confidence=" + fmt(meanConfidence, 2) + " path=";
    for (std::size_t i = 0; i < runs.size() && i < 6; ++i) {
        if (i) s += ">";
        s += runs[i].name + "(" + std::to_string(runs[i].length) + ")";
    }
    if (runs.size() > 6) s += ">...";
    return s + joinWarnings(warnings);
}

// ---------------------------------------------------------- Fiedler partition
FiedlerReport fiedlerPartition(const Sequence& seq,
                               const FiedlerOptions& opts) {
    FiedlerReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    const int n = static_cast<int>(seq.cues.size());
    if (n < 2) { r.error = "need at least 2 cues to partition"; return r; }
    if (!finite(opts.sigma) || opts.sigma <= 0.0 || opts.maxCues < 2) {
        r.error = "invalid Fiedler options";
        return r;
    }
    if (n > opts.maxCues) {
        r.error = "cue count exceeds dense eigensolver cap maxCues";
        return r;
    }
    auto states = settledStates(seq);
    auto uni = universeOf(states);
    std::vector<std::vector<double>> w(n, std::vector<double>(n, 0.0));
    std::vector<double> degree(n, 0.0);
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            double dev = meanDeviation(states[i], states[j], uni);
            double sim = std::exp(-(dev / opts.sigma) * (dev / opts.sigma));
            w[i][j] = w[j][i] = sim;
            degree[i] += sim;
            degree[j] += sim;
        }
    // Laplacian A = D - W; cyclic Jacobi eigendecomposition A = V diag V^T.
    std::vector<std::vector<double>> a(n, std::vector<double>(n, 0.0));
    std::vector<std::vector<double>> v(n, std::vector<double>(n, 0.0));
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) a[i][j] = (i == j) ? degree[i] : -w[i][j];
        v[i][i] = 1.0;
    }
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (int p = 0; p < n; ++p)
            for (int q = p + 1; q < n; ++q) off += a[p][q] * a[p][q];
        if (off < 1e-24) break;
        for (int p = 0; p < n; ++p)
            for (int q = p + 1; q < n; ++q) {
                if (std::abs(a[p][q]) < 1e-15) continue;
                double tau = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                double t = (tau >= 0.0 ? 1.0 : -1.0) /
                           (std::abs(tau) + std::sqrt(1.0 + tau * tau));
                double c = 1.0 / std::sqrt(1.0 + t * t);
                double s = t * c;
                for (int k = 0; k < n; ++k) {
                    double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (int k = 0; k < n; ++k) {
                    double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (int k = 0; k < n; ++k) {
                    double vkp = v[k][p], vkq = v[k][q];
                    v[k][p] = c * vkp - s * vkq;
                    v[k][q] = s * vkp + c * vkq;
                }
            }
    }
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&](int x, int y) { return a[x][x] < a[y][y]; });
    r.algebraicConnectivity = std::max(0.0, a[order[1]][order[1]]);
    r.eigengap = n >= 3 ? std::max(0.0, a[order[2]][order[2]] -
                                           a[order[1]][order[1]])
                        : 0.0;
    r.fiedlerVector.resize(n);
    int col = order[1];
    double norm = 0.0;
    for (int i = 0; i < n; ++i) {
        r.fiedlerVector[i] = v[i][col];
        norm += r.fiedlerVector[i] * r.fiedlerVector[i];
    }
    norm = std::sqrt(norm);
    if (norm > 0.0)
        for (double& x : r.fiedlerVector) x /= norm;
    // Deterministic orientation: largest-|component| entry positive.
    int pivot = 0;
    for (int i = 1; i < n; ++i)
        if (std::abs(r.fiedlerVector[i]) > std::abs(r.fiedlerVector[pivot]))
            pivot = i;
    if (r.fiedlerVector[pivot] < 0.0)
        for (double& x : r.fiedlerVector) x = -x;

    std::vector<int> side(n, 0);
    int countA = 0;
    for (int i = 0; i < n; ++i) {
        side[i] = r.fiedlerVector[i] >= 0.0 ? 0 : 1;
        if (side[i] == 0) ++countA;
    }
    if (countA == 0 || countA == n) {
        // Median split by Fiedler value.
        std::vector<int> byVal(n);
        std::iota(byVal.begin(), byVal.end(), 0);
        std::sort(byVal.begin(), byVal.end(), [&](int x, int y) {
            if (r.fiedlerVector[x] != r.fiedlerVector[y])
                return r.fiedlerVector[x] < r.fiedlerVector[y];
            return x < y;
        });
        for (int i = 0; i < n; ++i) side[byVal[i]] = i < n / 2 ? 1 : 0;
        r.warnings.push_back("sign split degenerate; median split used");
    }
    double volA = 0.0, volB = 0.0;
    for (int i = 0; i < n; ++i) {
        (side[i] == 0 ? r.sideA : r.sideB).push_back(seq.cues[i].number);
        (side[i] == 0 ? volA : volB) += degree[i];
        for (int j = i + 1; j < n; ++j)
            if (side[i] != side[j]) r.cutWeight += w[i][j];
    }
    double minVol = std::min(volA, volB);
    r.conductance = minVol > 0.0 ? r.cutWeight / minVol : 0.0;
    if (r.conductance > 0.5)
        r.warnings.push_back("conductance above 0.5; no clean two-family split");
    if (r.eigengap < 1e-9 && n >= 3)
        r.warnings.push_back("near-zero eigengap; partition direction is ill-determined");
    r.valid = true;
    return r;
}

std::string FiedlerReport::describe() const {
    if (!valid) return "fiedler invalid: " + error;
    return "fiedler lambda2=" + fmt(algebraicConnectivity, 4) +
           " eigengap=" + fmt(eigengap, 4) +
           " sides=" + std::to_string(sideA.size()) + "/" +
           std::to_string(sideB.size()) +
           " conductance=" + fmt(conductance, 4) + joinWarnings(warnings);
}

// ------------------------------------------------------ prep-task scheduling
PrepScheduleReport schedulePrepTasks(const std::vector<PrepTask>& tasks,
                                     const PrepScheduleOptions& opts) {
    PrepScheduleReport r;
    const int n = static_cast<int>(tasks.size());
    const int nRes = static_cast<int>(opts.capacities.size());
    for (int c : opts.capacities)
        if (c <= 0) { r.error = "resource capacities must be > 0"; return r; }
    std::unordered_map<int, int> indexOf;
    for (int i = 0; i < n; ++i) {
        const PrepTask& t = tasks[i];
        if (t.id <= 0 || indexOf.count(t.id)) {
            r.error = "task ids must be unique and > 0";
            return r;
        }
        if (!finite(t.durationSec) || t.durationSec < 0.0) {
            r.error = "task duration must be finite and >= 0";
            return r;
        }
        if (!t.resourceDemand.empty() &&
            static_cast<int>(t.resourceDemand.size()) != nRes) {
            r.error = "resourceDemand size does not match capacities";
            return r;
        }
        for (int d : t.resourceDemand)
            if (d < 0) { r.error = "negative resource demand"; return r; }
        for (int k = 0; k < nRes; ++k) {
            int d = t.resourceDemand.empty() ? 0 : t.resourceDemand[k];
            if (d > opts.capacities[k]) {
                r.error = "task " + std::to_string(t.id) +
                          " demand exceeds capacity; infeasible";
                return r;
            }
        }
        indexOf[t.id] = i;
    }
    std::vector<std::vector<int>> preds(n), succs(n);
    for (int i = 0; i < n; ++i) {
        std::set<int> seen;
        for (int pid : tasks[i].predecessors) {
            auto it = indexOf.find(pid);
            if (it == indexOf.end()) {
                r.error = "unknown predecessor id " + std::to_string(pid);
                return r;
            }
            if (it->second == i) { r.error = "task depends on itself"; return r; }
            if (seen.insert(it->second).second) {
                preds[i].push_back(it->second);
                succs[it->second].push_back(i);
            }
        }
    }
    // Topological order (Kahn, input order tie-break).
    std::vector<int> indeg(n);
    for (int i = 0; i < n; ++i) indeg[i] = static_cast<int>(preds[i].size());
    std::queue<int> ready;
    for (int i = 0; i < n; ++i)
        if (indeg[i] == 0) ready.push(i);
    std::vector<int> topo;
    while (!ready.empty()) {
        int u = ready.front();
        ready.pop();
        topo.push_back(u);
        for (int s : succs[u])
            if (--indeg[s] == 0) ready.push(s);
    }
    if (static_cast<int>(topo.size()) != n) {
        r.error = "precedence cycle detected";
        return r;
    }
    if (n == 0) {
        r.ruleUsed = "input";
        r.resourceUtilization.assign(nRes, 0.0);
        r.valid = true;
        return r;
    }
    // Lower bounds and priority keys.
    std::vector<double> earliestFinish(n, 0.0);
    for (int u : topo) {
        double start = 0.0;
        for (int p : preds[u]) start = std::max(start, earliestFinish[p]);
        earliestFinish[u] = start + tasks[u].durationSec;
        r.criticalPathSec = std::max(r.criticalPathSec, earliestFinish[u]);
    }
    std::vector<double> work(nRes, 0.0);
    for (auto& t : tasks)
        for (int k = 0; k < nRes; ++k)
            work[k] += (t.resourceDemand.empty() ? 0 : t.resourceDemand[k]) *
                       t.durationSec;
    for (int k = 0; k < nRes; ++k)
        r.resourceBoundSec =
            std::max(r.resourceBoundSec, work[k] / opts.capacities[k]);
    r.lowerBoundSec = std::max(r.criticalPathSec, r.resourceBoundSec);

    std::vector<double> rank(n, 0.0);  // longest path to end, incl. own dur
    std::vector<std::vector<char>> reach(n, std::vector<char>(n, 0));
    for (int ti = n - 1; ti >= 0; --ti) {
        int u = topo[ti];
        double best = 0.0;
        for (int s : succs[u]) {
            best = std::max(best, rank[s]);
            reach[u][s] = 1;
            for (int j = 0; j < n; ++j)
                if (reach[s][j]) reach[u][j] = 1;
        }
        rank[u] = tasks[u].durationSec + best;
    }
    std::vector<double> succCount(n, 0.0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (reach[i][j]) succCount[i] += 1.0;

    struct Rule { std::string name; std::vector<double> key; };
    std::vector<Rule> rules;
    {
        Rule input{"input", std::vector<double>(n)};
        Rule longest{"longest-duration", std::vector<double>(n)};
        for (int i = 0; i < n; ++i) {
            input.key[i] = -static_cast<double>(i);
            longest.key[i] = tasks[i].durationSec;
        }
        rules.push_back(std::move(input));
        rules.push_back(std::move(longest));
        rules.push_back({"most-successors", succCount});
        rules.push_back({"critical-rank", rank});
    }

    auto demandOf = [&](int i, int k) {
        return tasks[i].resourceDemand.empty() ? 0 : tasks[i].resourceDemand[k];
    };
    // Serial schedule-generation scheme for one priority rule.
    auto runRule = [&](const Rule& rule) {
        std::vector<double> start(n, -1.0), finish(n, -1.0);
        std::vector<char> done(n, 0);
        // Resource-usage profile: usage[i] holds on [bp[i], bp[i+1]);
        // the final segment extends to +infinity with zero usage.
        std::vector<double> bp{0.0};
        std::vector<std::vector<int>> usage{std::vector<int>(nRes, 0)};
        auto addBreakpoint = [&](double t) {
            auto it = std::lower_bound(bp.begin(), bp.end(), t);
            if (it != bp.end() && *it == t) return;
            std::size_t pos = static_cast<std::size_t>(it - bp.begin());
            std::vector<int> carried =
                pos == 0 ? std::vector<int>(nRes, 0) : usage[pos - 1];
            bp.insert(it, t);
            usage.insert(usage.begin() + static_cast<long>(pos), carried);
        };
        auto fitsAt = [&](int task, double t0, double dur) {
            for (std::size_t i = 0; i < bp.size(); ++i) {
                double segEnd = i + 1 < bp.size() ? bp[i + 1] : kInf;
                if (segEnd <= t0 || bp[i] >= t0 + dur) continue;
                for (int k = 0; k < nRes; ++k)
                    if (usage[i][k] + demandOf(task, k) > opts.capacities[k])
                        return false;
            }
            return true;
        };
        for (int placed = 0; placed < n; ++placed) {
            int pick = -1;
            for (int i = 0; i < n; ++i) {
                if (done[i]) continue;
                bool eligible = true;
                for (int pr : preds[i])
                    if (!done[pr]) { eligible = false; break; }
                if (!eligible) continue;
                if (pick < 0 || rule.key[i] > rule.key[pick] ||
                    (rule.key[i] == rule.key[pick] && i < pick))
                    pick = i;
            }
            double readyAt = 0.0;
            for (int pr : preds[pick]) readyAt = std::max(readyAt, finish[pr]);
            double dur = tasks[pick].durationSec;
            double chosen = readyAt;
            if (dur > 0.0 && nRes > 0) {
                std::vector<double> candidates{readyAt};
                for (int i = 0; i < n; ++i)
                    if (done[i] && finish[i] >= readyAt)
                        candidates.push_back(finish[i]);
                std::sort(candidates.begin(), candidates.end());
                candidates.erase(std::unique(candidates.begin(), candidates.end()),
                                 candidates.end());
                chosen = candidates.back();  // last candidate always fits
                for (double t0 : candidates)
                    if (fitsAt(pick, t0, dur)) { chosen = t0; break; }
            }
            start[pick] = chosen;
            finish[pick] = chosen + dur;
            done[pick] = 1;
            if (dur > 0.0 && nRes > 0) {
                addBreakpoint(chosen);
                addBreakpoint(chosen + dur);
                for (std::size_t i = 0; i < bp.size(); ++i) {
                    double segEnd = i + 1 < bp.size() ? bp[i + 1] : kInf;
                    if (segEnd <= chosen || bp[i] >= chosen + dur) continue;
                    for (int k = 0; k < nRes; ++k)
                        usage[i][k] += demandOf(pick, k);
                }
            }
        }
        double makespan = 0.0;
        for (double f : finish) makespan = std::max(makespan, f);
        return std::pair{makespan, start};
    };

    double bestMakespan = kInf;
    std::vector<double> bestStart;
    for (auto& rule : rules) {
        auto [makespan, start] = runRule(rule);
        if (makespan < bestMakespan - 1e-12) {
            bestMakespan = makespan;
            bestStart = std::move(start);
            r.ruleUsed = rule.name;
        }
    }
    r.makespanSec = bestMakespan;
    for (int i = 0; i < n; ++i)
        r.schedule.push_back({tasks[i].id, tasks[i].name, bestStart[i],
                              bestStart[i] + tasks[i].durationSec});
    std::sort(r.schedule.begin(), r.schedule.end(),
              [](const ScheduledTask& a, const ScheduledTask& b) {
                  if (a.startSec != b.startSec) return a.startSec < b.startSec;
                  return a.id < b.id;
              });
    r.gapFraction = r.lowerBoundSec > 0.0
                        ? r.makespanSec / r.lowerBoundSec - 1.0
                        : 0.0;
    r.resourceUtilization.assign(nRes, 0.0);
    for (int k = 0; k < nRes; ++k)
        if (r.makespanSec > 0.0)
            r.resourceUtilization[k] =
                work[k] / (opts.capacities[k] * r.makespanSec);
    if (r.gapFraction > 0.25)
        r.warnings.push_back("makespan more than 25% above the lower bound; consider more capacity or re-sequencing");
    r.valid = true;
    return r;
}

std::string PrepScheduleReport::describe() const {
    if (!valid) return "prepsched invalid: " + error;
    return "prepsched tasks=" + std::to_string(schedule.size()) +
           " makespan=" + fmt(makespanSec, 1) + "s lowerBound=" +
           fmt(lowerBoundSec, 1) + "s gap=" + fmt(gapFraction * 100.0, 1) +
           "% rule=" + ruleUsed + joinWarnings(warnings);
}

}  // namespace lumen::play14

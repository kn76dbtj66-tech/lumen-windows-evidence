// LUMEN play16 implementation. Pure functions, demo-mode safe.
#include "lumen/play16/play16.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::play16 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kPi = 3.14159265358979323846;

std::string fmt(double v, int prec = 3) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
std::string cueFmt(double n) {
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
    if (seq.cues.empty()) return "empty sequence";
    std::set<double> seen;
    for (const Cue& cue : seq.cues) {
        if (!finite(cue.number)) return "non-finite cue number";
        if (!seen.insert(cue.number).second)
            return "duplicate cue number " + cueFmt(cue.number);
        for (const auto& [p, v] : cue.values) {
            (void)p;
            if (!finite(v.value)) return "non-finite stored value";
        }
    }
    return {};
}

// Settled mean-intensity trace (tracking/block applied, absent = 0),
// falling back to all parameters when no intensity parameter exists.
std::vector<double> intensityTrace(const Sequence& seq, bool& fallback) {
    std::vector<ValueMap> states;
    ValueMap current;
    for (const Cue& cue : seq.cues) {
        if (!seq.tracking) {
            states.push_back(cue.values);
            continue;
        }
        if (cue.block) current.clear();
        for (auto& [p, v] : cue.values) current[p] = v;
        states.push_back(current);
    }
    std::map<ParamId, AttrClass> cls;
    for (auto& s : states)
        for (auto& [p, v] : s)
            if (!cls.count(p)) cls[p] = v.cls;
    std::vector<ParamId> ids;
    for (auto& [p, c] : cls)
        if (c == AttrClass::Intensity) ids.push_back(p);
    fallback = ids.empty();
    if (fallback)
        for (auto& [p, c] : cls) { (void)c; ids.push_back(p); }
    std::vector<double> trace;
    for (auto& s : states) {
        if (ids.empty()) { trace.push_back(0.0); continue; }
        double sum = 0.0;
        for (ParamId p : ids) {
            auto it = s.find(p);
            sum += it == s.end() ? 0.0 : clamp01(it->second.value);
        }
        trace.push_back(sum / static_cast<double>(ids.size()));
    }
    return trace;
}
const char* kFallbackWarn =
    "no intensity parameters; trace is the mean over all parameters";

}  // namespace

// ------------------------------------------------------- isotonic regression
IsotonicReport fitIsotonicIntensity(const Sequence& seq,
                                    const IsotonicOptions& opts) {
    IsotonicReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    const std::size_t n = seq.cues.size();
    std::vector<double> w(n, 1.0);
    if (!opts.weights.empty()) {
        if (opts.weights.size() != n) {
            r.error = "weights size does not match cue count";
            return r;
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (!finite(opts.weights[i]) || opts.weights[i] <= 0.0) {
                r.error = "weights must be positive and finite";
                return r;
            }
            w[i] = opts.weights[i];
        }
    }
    bool fallback = false;
    r.trace = intensityTrace(seq, fallback);
    if (fallback) r.warnings.emplace_back(kFallbackWarn);
    const double sign = opts.decreasing ? -1.0 : 1.0;

    // PAVA on sign*trace for an increasing fit.
    struct Block { std::size_t start, end; double sumW, sumWY; };
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < n; ++i) {
        blocks.push_back({i, i, w[i], w[i] * sign * r.trace[i]});
        while (blocks.size() >= 2) {
            Block& b = blocks.back();
            Block& a = blocks[blocks.size() - 2];
            if (a.sumWY / a.sumW <= b.sumWY / b.sumW + 1e-15) break;
            a.end = b.end;
            a.sumW += b.sumW;
            a.sumWY += b.sumWY;
            blocks.pop_back();
        }
    }
    r.fitted.assign(n, 0.0);
    double totalW = 0.0, totalWY = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        totalW += w[i];
        totalWY += w[i] * r.trace[i];
    }
    const double mean = totalWY / totalW;
    for (const Block& b : blocks) {
        const double value = sign * b.sumWY / b.sumW;
        IsotonicBlock ib;
        ib.startIndex = static_cast<int>(b.start);
        ib.endIndex = static_cast<int>(b.end);
        ib.startCue = seq.cues[b.start].number;
        ib.endCue = seq.cues[b.end].number;
        ib.value = value;
        ib.weight = b.sumW;
        r.blocks.push_back(ib);
        for (std::size_t i = b.start; i <= b.end; ++i) r.fitted[i] = value;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const double d = r.trace[i] - r.fitted[i];
        r.weightedSse += w[i] * d * d;
        const double dm = r.trace[i] - mean;
        r.weightedSst += w[i] * dm * dm;
        r.maxAbsDeviation = std::max(r.maxAbsDeviation, std::abs(d));
        if (i > 0) {
            const double step = sign * (r.trace[i] - r.trace[i - 1]);
            if (step < -1e-12) {
                ++r.violationPairs;
                r.totalViolation += -step;
            }
        }
    }
    r.rSquared = r.weightedSst > 0.0
                     ? 1.0 - r.weightedSse / r.weightedSst
                     : (r.weightedSse == 0.0 ? 1.0 : 0.0);
    r.monotoneAlready = r.violationPairs == 0;
    if (!r.monotoneAlready)
        r.warnings.push_back("trace is not monotone: " +
                             std::to_string(r.violationPairs) +
                             " wrong-way adjacent step(s), total " +
                             fmt(r.totalViolation));
    r.valid = true;
    return r;
}
std::string IsotonicReport::describe() const {
    if (!valid) return "isotonic: invalid (" + error + ")";
    return "isotonic: " + std::to_string(blocks.size()) + " block(s), R2=" +
           fmt(rSquared) + ", maxDev=" + fmt(maxAbsDeviation) +
           ", violations=" + std::to_string(violationPairs) +
           joinWarnings(warnings);
}

// ---------------------------------------------------------- Gaussian mixture
namespace {

struct GmmFit {
    std::vector<GmmComponent> comps;  // unsorted during fitting
    std::vector<std::vector<double>> resp;
    double logLik = 0.0;
    int iterations = 0;
    bool converged = false;
};

GmmFit fitGmmK(const std::vector<double>& x, int k, double minVar,
               double tol, int maxIter) {
    const std::size_t n = x.size();
    std::vector<double> sorted = x;
    std::sort(sorted.begin(), sorted.end());
    const double mean = std::accumulate(x.begin(), x.end(), 0.0) /
                        static_cast<double>(n);
    double var = 0.0;
    for (double v : x) var += (v - mean) * (v - mean);
    var = std::max(var / static_cast<double>(n), minVar);
    const double range = sorted.back() - sorted.front();

    std::vector<GmmComponent> comps(static_cast<std::size_t>(k));
    for (int j = 0; j < k; ++j) {
        const double q = (j + 0.5) / k;
        std::size_t idx = static_cast<std::size_t>(
            std::min(q * static_cast<double>(n), static_cast<double>(n - 1)));
        comps[static_cast<std::size_t>(j)].mean = sorted[idx];
        comps[static_cast<std::size_t>(j)].weight = 1.0 / k;
        comps[static_cast<std::size_t>(j)].variance = var;
    }
    // Perturb duplicate quantile means so identical components can split.
    for (int j = 1; j < k; ++j) {
        auto& c = comps[static_cast<std::size_t>(j)];
        if (std::abs(c.mean - comps[static_cast<std::size_t>(j - 1)].mean) <
            1e-12)
            c.mean += (j - (k - 1) / 2.0) *
                      std::max(1e-4, 0.02 * range);
    }

    GmmFit fit;
    fit.resp.assign(n, std::vector<double>(static_cast<std::size_t>(k), 0.0));
    double prevLl = -std::numeric_limits<double>::infinity();
    for (int iter = 1; iter <= maxIter; ++iter) {
        fit.iterations = iter;
        // E step in the log domain.
        double ll = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            std::vector<double> logp(static_cast<std::size_t>(k));
            double mx = -std::numeric_limits<double>::infinity();
            for (int j = 0; j < k; ++j) {
                const auto& c = comps[static_cast<std::size_t>(j)];
                const double d = x[i] - c.mean;
                logp[static_cast<std::size_t>(j)] =
                    std::log(std::max(c.weight, 1e-300)) -
                    0.5 * (std::log(2.0 * kPi * c.variance) +
                           d * d / c.variance);
                mx = std::max(mx, logp[static_cast<std::size_t>(j)]);
            }
            double sum = 0.0;
            for (int j = 0; j < k; ++j) {
                fit.resp[i][static_cast<std::size_t>(j)] =
                    std::exp(logp[static_cast<std::size_t>(j)] - mx);
                sum += fit.resp[i][static_cast<std::size_t>(j)];
            }
            for (int j = 0; j < k; ++j)
                fit.resp[i][static_cast<std::size_t>(j)] /= sum;
            ll += mx + std::log(sum);
        }
        fit.logLik = ll;
        if (iter > 1 &&
            std::abs(ll - prevLl) <= tol * (1.0 + std::abs(ll))) {
            fit.converged = true;
            break;
        }
        prevLl = ll;
        if (iter == maxIter) break;
        // M step.
        for (int j = 0; j < k; ++j) {
            double nk = 0.0, mu = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                nk += fit.resp[i][static_cast<std::size_t>(j)];
                mu += fit.resp[i][static_cast<std::size_t>(j)] * x[i];
            }
            auto& c = comps[static_cast<std::size_t>(j)];
            if (nk < 1e-10) {  // dead component: keep mean, tiny weight
                c.weight = 1e-10;
                c.variance = var;
                continue;
            }
            mu /= nk;
            double v = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                const double d = x[i] - mu;
                v += fit.resp[i][static_cast<std::size_t>(j)] * d * d;
            }
            c.weight = nk / static_cast<double>(n);
            c.mean = mu;
            c.variance = std::max(v / nk, minVar);
        }
        double wsum = 0.0;
        for (auto& c : comps) wsum += c.weight;
        for (auto& c : comps) c.weight /= wsum;
    }
    fit.comps = comps;
    return fit;
}

}  // namespace

GmmReport fitIntensityMixture(const Sequence& seq, const GmmOptions& opts) {
    GmmReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (opts.components < 1 || opts.components > 8 ||
        opts.maxComponents < 1 || opts.maxComponents > 8) {
        r.error = "component count must be in 1..8";
        return r;
    }
    if (!finite(opts.minVariance) || opts.minVariance <= 0.0 ||
        !finite(opts.tolerance) || opts.tolerance <= 0.0 ||
        opts.maxIterations < 1) {
        r.error = "invalid minVariance/tolerance/maxIterations";
        return r;
    }
    bool fallback = false;
    r.trace = intensityTrace(seq, fallback);
    if (fallback) r.warnings.emplace_back(kFallbackWarn);
    const std::size_t n = r.trace.size();
    const int kMax = opts.selectByBic ? opts.maxComponents : opts.components;
    const int kMin = opts.selectByBic ? 1 : opts.components;
    if (kMax > static_cast<int>(n) && !opts.selectByBic) {
        r.error = "more components than cues";
        return r;
    }
    GmmFit best;
    int bestK = kMin;
    double bestBic = std::numeric_limits<double>::infinity();
    for (int k = kMin; k <= std::min(kMax, static_cast<int>(n)); ++k) {
        GmmFit fit = fitGmmK(r.trace, k, opts.minVariance, opts.tolerance,
                             opts.maxIterations);
        const double params = 3.0 * k - 1.0;
        const double aic = 2.0 * params - 2.0 * fit.logLik;
        const double bic = params * std::log(static_cast<double>(n)) -
                           2.0 * fit.logLik;
        if (opts.selectByBic)
            r.candidates.push_back({k, fit.logLik, aic, bic});
        if (!opts.selectByBic || bic < bestBic - 1e-12) {
            bestBic = bic;
            bestK = k;
            best = std::move(fit);
            r.aic = aic;
            r.bic = bic;
        }
    }
    // Sort components by mean and permute responsibilities to match.
    std::vector<int> order(static_cast<std::size_t>(bestK));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return best.comps[static_cast<std::size_t>(a)].mean <
               best.comps[static_cast<std::size_t>(b)].mean;
    });
    for (int j : order) {
        GmmComponent c = best.comps[static_cast<std::size_t>(j)];
        c.stdDev = std::sqrt(c.variance);
        r.components.push_back(c);
        if (c.variance <= opts.minVariance * (1.0 + 1e-9) && n > 1)
            r.warnings.push_back(
                "a component variance hit the floor (collapsed regime)");
        if (c.weight < 1e-6)
            r.warnings.push_back("a component has near-zero weight");
    }
    r.responsibilities.assign(
        n, std::vector<double>(static_cast<std::size_t>(bestK), 0.0));
    r.assignments.assign(n, 0);
    double entropy = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        int argmax = 0;
        for (int j = 0; j < bestK; ++j) {
            const double p =
                best.resp[i][static_cast<std::size_t>(order[static_cast<std::size_t>(j)])];
            r.responsibilities[i][static_cast<std::size_t>(j)] = p;
            if (p > r.responsibilities[i][static_cast<std::size_t>(argmax)])
                argmax = j;
            if (p > 0.0) entropy -= p * std::log(p);
        }
        r.assignments[i] = argmax;
    }
    r.meanAssignmentEntropy = entropy / static_cast<double>(n);
    r.logLikelihood = best.logLik;
    r.iterations = best.iterations;
    r.converged = best.converged;
    if (!best.converged)
        r.warnings.push_back("EM did not converge within maxIterations");
    const auto [lo, hi] = std::minmax_element(r.trace.begin(), r.trace.end());
    if (*hi - *lo < 1e-12)
        r.warnings.push_back("constant trace: regimes are degenerate");
    r.valid = true;
    return r;
}
std::string GmmReport::describe() const {
    if (!valid) return "gmm: invalid (" + error + ")";
    std::string s = "gmm: k=" + std::to_string(components.size()) + " means[";
    for (std::size_t i = 0; i < components.size(); ++i) {
        if (i) s += ",";
        s += fmt(components[i].mean);
    }
    return s + "] ll=" + fmt(logLikelihood, 2) + " bic=" + fmt(bic, 2) +
           joinWarnings(warnings);
}

// ------------------------------------------------------------- Lomb-Scargle
namespace {
// Solve a small dense linear system by Gaussian elimination with
// partial pivoting. Returns false when (near-)singular.
bool solveSmall(std::vector<std::vector<double>> a, std::vector<double> b,
                std::vector<double>& x) {
    const std::size_t m = b.size();
    for (std::size_t col = 0; col < m; ++col) {
        std::size_t piv = col;
        for (std::size_t row = col + 1; row < m; ++row)
            if (std::abs(a[row][col]) > std::abs(a[piv][col])) piv = row;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (std::size_t row = col + 1; row < m; ++row) {
            const double f = a[row][col] / a[col][col];
            for (std::size_t j = col; j < m; ++j) a[row][j] -= f * a[col][j];
            b[row] -= f * b[col];
        }
    }
    x.assign(m, 0.0);
    for (std::size_t i = m; i-- > 0;) {
        double s = b[i];
        for (std::size_t j = i + 1; j < m; ++j) s -= a[i][j] * x[j];
        x[i] = s / a[i][i];
    }
    return true;
}
}  // namespace

LombScargleReport analyzeLombScargle(const std::vector<TimedSample>& samples,
                                     const LombScargleOptions& opts) {
    LombScargleReport r;
    if (samples.size() < 5) { r.error = "need at least 5 samples"; return r; }
    if (opts.gridSize < 16 || opts.gridSize > 20000) {
        r.error = "gridSize must be in 16..20000";
        return r;
    }
    std::vector<TimedSample> s = samples;
    for (auto& p : s)
        if (!finite(p.time) || !finite(p.value)) {
            r.error = "non-finite sample";
            return r;
        }
    std::sort(s.begin(), s.end(),
              [](const TimedSample& a, const TimedSample& b) {
                  return a.time < b.time;
              });
    for (std::size_t i = 1; i < s.size(); ++i)
        if (s[i].time - s[i - 1].time < 1e-12) {
            r.error = "duplicate sample times";
            return r;
        }
    const std::size_t n = s.size();
    r.sampleCount = static_cast<int>(n);
    r.timeSpan = s.back().time - s.front().time;
    std::vector<double> gaps;
    for (std::size_t i = 1; i < n; ++i) gaps.push_back(s[i].time - s[i - 1].time);
    std::sort(gaps.begin(), gaps.end());
    const double medianGap = gaps[gaps.size() / 2];
    const double minPeriod = opts.minPeriod > 0 ? opts.minPeriod
                                                : 2.0 * medianGap;
    const double maxPeriod = opts.maxPeriod > 0 ? opts.maxPeriod : r.timeSpan;
    if (!finite(minPeriod) || !finite(maxPeriod) || minPeriod <= 0.0 ||
        maxPeriod <= minPeriod) {
        r.error = "invalid period range";
        return r;
    }
    if (opts.minPeriod < 0 || opts.maxPeriod < 0) {
        r.error = "period bounds must be >= 0 (0 = automatic)";
        return r;
    }
    const double mean =
        std::accumulate(s.begin(), s.end(), 0.0,
                        [](double a, const TimedSample& p) { return a + p.value; }) /
        static_cast<double>(n);
    double var = 0.0;
    for (auto& p : s) var += (p.value - mean) * (p.value - mean);
    var /= static_cast<double>(n);
    r.fittedMean = mean;

    r.periods.resize(static_cast<std::size_t>(opts.gridSize));
    r.powers.assign(static_cast<std::size_t>(opts.gridSize), 0.0);
    const double logLo = std::log(minPeriod), logHi = std::log(maxPeriod);
    for (int g = 0; g < opts.gridSize; ++g) {
        const double frac = opts.gridSize == 1
                                ? 0.0
                                : static_cast<double>(g) / (opts.gridSize - 1);
        r.periods[static_cast<std::size_t>(g)] =
            std::exp(logLo + frac * (logHi - logLo));
    }
    if (var < 1e-30) {
        r.warnings.push_back("constant series: zero power at every period");
        r.bestPeriod = r.periods.front();
        r.bestFrequency = 1.0 / r.bestPeriod;
        r.valid = true;
        return r;
    }
    for (int g = 0; g < opts.gridSize; ++g) {
        const double period = r.periods[static_cast<std::size_t>(g)];
        const double w = 2.0 * kPi / period;
        double s2 = 0.0, c2 = 0.0;
        for (auto& p : s) {
            s2 += std::sin(2.0 * w * p.time);
            c2 += std::cos(2.0 * w * p.time);
        }
        const double tau = std::atan2(s2, c2) / (2.0 * w);
        double yc = 0.0, ys = 0.0, cc = 0.0, ss = 0.0;
        for (auto& p : s) {
            const double ph = w * (p.time - tau);
            const double c = std::cos(ph), sn = std::sin(ph);
            const double y = p.value - mean;
            yc += y * c;
            ys += y * sn;
            cc += c * c;
            ss += sn * sn;
        }
        double power = 0.0;
        if (cc > 1e-14) power += yc * yc / cc;
        if (ss > 1e-14) power += ys * ys / ss;
        r.powers[static_cast<std::size_t>(g)] = power / (2.0 * var);
    }
    std::size_t best = 0;
    for (std::size_t g = 1; g < r.powers.size(); ++g)
        if (r.powers[g] > r.powers[best]) best = g;
    r.bestPeriod = r.periods[best];
    r.bestFrequency = 1.0 / r.bestPeriod;
    r.bestPower = r.powers[best];
    r.falseAlarmApprox =
        1.0 - std::pow(1.0 - std::exp(-r.bestPower),
                       static_cast<double>(opts.gridSize));
    if (best == 0 || best + 1 == r.powers.size())
        r.warnings.push_back(
            "best period sits at the grid edge; widen the period range");

    // Least-squares sinusoid (with intercept) at the best period.
    const double w = 2.0 * kPi / r.bestPeriod;
    std::vector<std::vector<double>> ata(3, std::vector<double>(3, 0.0));
    std::vector<double> atb(3, 0.0);
    for (auto& p : s) {
        const double basis[3] = {1.0, std::cos(w * p.time),
                                 std::sin(w * p.time)};
        for (int i = 0; i < 3; ++i) {
            atb[static_cast<std::size_t>(i)] += basis[i] * p.value;
            for (int j = 0; j < 3; ++j)
                ata[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +=
                    basis[i] * basis[j];
        }
    }
    std::vector<double> coef;
    if (solveSmall(ata, atb, coef)) {
        r.fittedMean = coef[0];
        r.amplitude = std::hypot(coef[1], coef[2]);
        r.phase = std::atan2(coef[2], coef[1]);
        double sse = 0.0, sst = 0.0;
        for (auto& p : s) {
            const double pred = coef[0] + coef[1] * std::cos(w * p.time) +
                                coef[2] * std::sin(w * p.time);
            sse += (p.value - pred) * (p.value - pred);
            sst += (p.value - mean) * (p.value - mean);
        }
        r.fitRSquared = sst > 0.0 ? 1.0 - sse / sst : 0.0;
    } else {
        r.warnings.push_back("sinusoid refit was singular at best period");
    }
    r.valid = true;
    return r;
}
std::string LombScargleReport::describe() const {
    if (!valid) return "lomb-scargle: invalid (" + error + ")";
    return "lomb-scargle: bestPeriod=" + fmt(bestPeriod) +
           " power=" + fmt(bestPower, 2) + " amp=" + fmt(amplitude) +
           " R2=" + fmt(fitRSquared) + " FAP~" + fmt(falseAlarmApprox, 4) +
           joinWarnings(warnings);
}

// ------------------------------------------------------------- min-cost flow
FlowReport solveMinCostFlow(const FlowProblem& problem) {
    FlowReport r;
    const int n = problem.nodeCount;
    if (n < 2 || n > 500) { r.error = "nodeCount must be in 2..500"; return r; }
    if (problem.source < 0 || problem.source >= n || problem.sink < 0 ||
        problem.sink >= n || problem.source == problem.sink) {
        r.error = "invalid source/sink";
        return r;
    }
    if (problem.edges.size() > 5000) {
        r.error = "too many edges (cap 5000)";
        return r;
    }
    if (problem.desiredFlow == 0) {
        r.valid = true;
        r.feasible = true;
        r.edgeFlows.assign(problem.edges.size(), 0);
        r.residualReachable.assign(static_cast<std::size_t>(n), 0);
        r.residualReachable[static_cast<std::size_t>(problem.source)] = 1;
        r.warnings.push_back("desired flow is zero; nothing routed");
        return r;
    }
    struct Edge { int from, to; long long cap; double cost; int rev; int id; };
    std::vector<std::vector<Edge>> g(static_cast<std::size_t>(n));
    auto addEdge = [&](int from, int to, long long cap, double cost, int id) {
        Edge fwd{from, to, cap, cost,
                 static_cast<int>(g[static_cast<std::size_t>(to)].size()), id};
        Edge rev{to, from, 0, -cost,
                 static_cast<int>(g[static_cast<std::size_t>(from)].size()), -1};
        g[static_cast<std::size_t>(from)].push_back(fwd);
        g[static_cast<std::size_t>(to)].push_back(rev);
    };
    for (std::size_t i = 0; i < problem.edges.size(); ++i) {
        const auto& e = problem.edges[i];
        if (e.from < 0 || e.from >= n || e.to < 0 || e.to >= n ||
            e.from == e.to || e.capacity <= 0 || !finite(e.costPerUnit)) {
            r.error = "invalid edge at index " + std::to_string(i);
            return r;
        }
        addEdge(e.from, e.to, e.capacity, e.costPerUnit, static_cast<int>(i));
    }
    r.edgeFlows.assign(problem.edges.size(), 0);
    const double kInf = std::numeric_limits<double>::infinity();
    long long flow = 0;
    double cost = 0.0;
    while (problem.desiredFlow < 0 || flow < problem.desiredFlow) {
        // Bellman-Ford shortest path in the residual graph.
        std::vector<double> dist(static_cast<std::size_t>(n), kInf);
        std::vector<int> prevNode(static_cast<std::size_t>(n), -1);
        std::vector<int> prevEdge(static_cast<std::size_t>(n), -1);
        dist[static_cast<std::size_t>(problem.source)] = 0.0;
        bool updated = true;
        for (int iter = 0; iter < n && updated; ++iter) {
            updated = false;
            for (int u = 0; u < n; ++u) {
                if (dist[static_cast<std::size_t>(u)] == kInf) continue;
                auto& adj = g[static_cast<std::size_t>(u)];
                for (int ei = 0; ei < static_cast<int>(adj.size()); ++ei) {
                    const Edge& e = adj[static_cast<std::size_t>(ei)];
                    if (e.cap > 0 &&
                        dist[static_cast<std::size_t>(u)] + e.cost <
                            dist[static_cast<std::size_t>(e.to)] - 1e-12) {
                        dist[static_cast<std::size_t>(e.to)] =
                            dist[static_cast<std::size_t>(u)] + e.cost;
                        prevNode[static_cast<std::size_t>(e.to)] = u;
                        prevEdge[static_cast<std::size_t>(e.to)] = ei;
                        updated = true;
                    }
                }
            }
            if (iter == n - 1 && updated) {
                r.error = "negative-cost cycle reachable in residual graph";
                return r;
            }
        }
        if (dist[static_cast<std::size_t>(problem.sink)] == kInf) break;
        long long aug = std::numeric_limits<long long>::max();
        if (problem.desiredFlow >= 0)
            aug = std::min(aug, problem.desiredFlow - flow);
        for (int v = problem.sink; v != problem.source;) {
            const int u = prevNode[static_cast<std::size_t>(v)];
            const Edge& e = g[static_cast<std::size_t>(u)]
                             [static_cast<std::size_t>(
                                 prevEdge[static_cast<std::size_t>(v)])];
            aug = std::min(aug, e.cap);
            v = u;
        }
        for (int v = problem.sink; v != problem.source;) {
            const int u = prevNode[static_cast<std::size_t>(v)];
            Edge& e = g[static_cast<std::size_t>(u)]
                       [static_cast<std::size_t>(
                           prevEdge[static_cast<std::size_t>(v)])];
            e.cap -= aug;
            g[static_cast<std::size_t>(v)][static_cast<std::size_t>(e.rev)].cap += aug;
            if (e.id >= 0)
                r.edgeFlows[static_cast<std::size_t>(e.id)] += aug;
            else {
                // Cancelling flow on the reverse of an original edge:
                // find it via the paired forward edge.
                const Edge& fwd = g[static_cast<std::size_t>(v)]
                                   [static_cast<std::size_t>(e.rev)];
                if (fwd.id >= 0)
                    r.edgeFlows[static_cast<std::size_t>(fwd.id)] -= aug;
            }
            v = u;
        }
        flow += aug;
        cost += static_cast<double>(aug) *
                dist[static_cast<std::size_t>(problem.sink)];
        ++r.augmentations;
    }
    r.flowValue = flow;
    r.totalCost = cost;
    r.feasible = problem.desiredFlow < 0 ? true : flow == problem.desiredFlow;
    // Residual reachability (min-cut certificate when no augmenting path).
    r.residualReachable.assign(static_cast<std::size_t>(n), 0);
    std::queue<int> q;
    q.push(problem.source);
    r.residualReachable[static_cast<std::size_t>(problem.source)] = 1;
    while (!q.empty()) {
        const int u = q.front(); q.pop();
        for (const Edge& e : g[static_cast<std::size_t>(u)])
            if (e.cap > 0 && !r.residualReachable[static_cast<std::size_t>(e.to)]) {
                r.residualReachable[static_cast<std::size_t>(e.to)] = 1;
                q.push(e.to);
            }
    }
    r.isMinCut = !r.residualReachable[static_cast<std::size_t>(problem.sink)];
    if (r.isMinCut) {
        long long cut = 0;
        for (const auto& e : problem.edges)
            if (r.residualReachable[static_cast<std::size_t>(e.from)] &&
                !r.residualReachable[static_cast<std::size_t>(e.to)])
                cut += e.capacity;
        r.minCutCapacity = cut;
    }
    if (flow == 0)
        r.warnings.push_back("no source-sink path carries any flow");
    if (!r.feasible)
        r.warnings.push_back("desired flow exceeds network capacity; sent " +
                             std::to_string(flow));
    r.valid = true;
    return r;
}
std::string FlowReport::describe() const {
    if (!valid) return "min-cost-flow: invalid (" + error + ")";
    return "min-cost-flow: flow=" + std::to_string(flowValue) +
           " cost=" + fmt(totalCost, 2) +
           (isMinCut ? " minCut=" + std::to_string(minCutCapacity)
                     : std::string()) +
           joinWarnings(warnings);
}

// -------------------------------------------------------------- exact set cover
namespace {
using Bits = std::vector<unsigned long long>;
bool coveredBit(const Bits& b, int e) {
    return (b[static_cast<std::size_t>(e / 64)] >> (e % 64)) & 1ULL;
}
int popcountBits(const Bits& b) {
    int c = 0;
    for (unsigned long long w : b) c += std::popcount(w);
    return c;
}
}  // namespace

SetCoverReport solveExactSetCover(int universeSize,
                                  const std::vector<CoverSet>& sets,
                                  const SetCoverOptions& opts) {
    SetCoverReport r;
    if (universeSize < 0 || universeSize > 1024) {
        r.error = "universeSize must be in 0..1024";
        return r;
    }
    if (sets.size() > 256) { r.error = "too many sets (cap 256)"; return r; }
    if (opts.nodeLimit <= 0) { r.error = "nodeLimit must be > 0"; return r; }
    const int words = (universeSize + 63) / 64;
    std::vector<Bits> coverBits(sets.size(), Bits(static_cast<std::size_t>(std::max(words, 1)), 0));
    std::vector<std::vector<int>> setsCovering(
        static_cast<std::size_t>(universeSize));
    for (std::size_t i = 0; i < sets.size(); ++i) {
        if (!finite(sets[i].cost) || sets[i].cost <= 0.0) {
            r.error = "set costs must be positive and finite";
            return r;
        }
        std::set<int> seen;
        for (int e : sets[i].covers) {
            if (e < 0 || e >= universeSize) {
                r.error = "cover element out of range in set " +
                          std::to_string(i);
                return r;
            }
            if (!seen.insert(e).second) continue;
            coverBits[i][static_cast<std::size_t>(e / 64)] |=
                1ULL << (e % 64);
            setsCovering[static_cast<std::size_t>(e)].push_back(
                static_cast<int>(i));
        }
    }
    r.valid = true;
    if (universeSize == 0) {
        r.feasible = true;
        r.optimalProven = true;
        return r;
    }
    for (int e = 0; e < universeSize; ++e)
        if (setsCovering[static_cast<std::size_t>(e)].empty())
            r.uncoverableElements.push_back(e);
    if (!r.uncoverableElements.empty()) {
        r.warnings.push_back(std::to_string(r.uncoverableElements.size()) +
                             " element(s) are covered by no set");
        return r;  // valid but infeasible
    }
    r.feasible = true;

    auto uncoveredCount = [&](const Bits& covered) {
        return universeSize - popcountBits(covered);
    };
    // Greedy upper bound: cheapest cost per newly covered element.
    {
        Bits covered(static_cast<std::size_t>(std::max(words, 1)), 0);
        std::vector<char> used(sets.size(), 0);
        while (uncoveredCount(covered) > 0) {
            int bestIdx = -1;
            double bestRatio = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i < sets.size(); ++i) {
                if (used[i]) continue;
                int fresh = 0;
                for (int e : sets[i].covers)
                    if (!(covered[static_cast<std::size_t>(e / 64)] >>
                          (e % 64) & 1ULL))
                        ++fresh;
                if (fresh == 0) continue;
                const double ratio = sets[i].cost / fresh;
                if (ratio < bestRatio - 1e-15) {
                    bestRatio = ratio;
                    bestIdx = static_cast<int>(i);
                }
            }
            // Feasibility was checked, so bestIdx exists.
            used[static_cast<std::size_t>(bestIdx)] = 1;
            r.greedyIndices.push_back(bestIdx);
            r.greedyCost += sets[static_cast<std::size_t>(bestIdx)].cost;
            for (int wI = 0; wI < words; ++wI)
                covered[static_cast<std::size_t>(wI)] |=
                    coverBits[static_cast<std::size_t>(bestIdx)]
                             [static_cast<std::size_t>(wI)];
        }
        std::sort(r.greedyIndices.begin(), r.greedyIndices.end());
    }

    // Lower bound for completing a partial cover: max of a counting
    // bound and a maximal-packing bound (packed elements pairwise
    // share no set, so each needs its own set at >= its cheapest
    // covering cost).
    auto lowerBoundFor = [&](const Bits& covered) {
        const int uncovered = uncoveredCount(covered);
        if (uncovered == 0) return 0.0;
        int maxFresh = 0;
        double minCost = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < sets.size(); ++i) {
            int fresh = 0;
            for (int e : sets[i].covers)
                if (!(covered[static_cast<std::size_t>(e / 64)] >> (e % 64) &
                      1ULL))
                    ++fresh;
            if (fresh > 0) {
                maxFresh = std::max(maxFresh, fresh);
                minCost = std::min(minCost, sets[i].cost);
            }
        }
        double bound = std::ceil(static_cast<double>(uncovered) / maxFresh) *
                       minCost;
        // Packing bound, most expensive-to-cover elements first.
        std::vector<int> elems;
        for (int e = 0; e < universeSize; ++e)
            if (!(covered[static_cast<std::size_t>(e / 64)] >> (e % 64) &
                  1ULL))
                elems.push_back(e);
        auto cheapestCover = [&](int e) {
            double c = std::numeric_limits<double>::infinity();
            for (int si : setsCovering[static_cast<std::size_t>(e)])
                c = std::min(c, sets[static_cast<std::size_t>(si)].cost);
            return c;
        };
        std::sort(elems.begin(), elems.end(), [&](int a, int b) {
            return cheapestCover(a) > cheapestCover(b);
        });
        std::vector<char> blocked(static_cast<std::size_t>(universeSize), 0);
        double packing = 0.0;
        for (int e : elems) {
            if (blocked[static_cast<std::size_t>(e)]) continue;
            packing += cheapestCover(e);
            for (int si : setsCovering[static_cast<std::size_t>(e)])
                for (int e2 : sets[static_cast<std::size_t>(si)].covers)
                    blocked[static_cast<std::size_t>(e2)] = 1;
        }
        return std::max(bound, packing);
    };

    Bits rootCovered(static_cast<std::size_t>(std::max(words, 1)), 0);
    const double rootBound = lowerBoundFor(rootCovered);
    double bestCost = r.greedyCost;
    std::vector<int> bestSelection = r.greedyIndices;
    bool limitHit = false;

    // Iterative DFS branch and bound.
    struct Node {
        Bits covered;
        std::vector<int> chosen;
        double cost;
    };
    std::vector<Node> stack;
    stack.push_back({rootCovered, {}, 0.0});
    while (!stack.empty()) {
        if (r.nodesExplored >= opts.nodeLimit) { limitHit = true; break; }
        Node node = std::move(stack.back());
        stack.pop_back();
        ++r.nodesExplored;
        if (uncoveredCount(node.covered) == 0) {
            if (node.cost < bestCost - 1e-12) {
                bestCost = node.cost;
                bestSelection = node.chosen;
            }
            continue;
        }
        if (node.cost + lowerBoundFor(node.covered) >= bestCost - 1e-12)
            continue;
        // Branch on the uncovered element with fewest covering sets.
        int branchElem = -1;
        std::size_t fewest = std::numeric_limits<std::size_t>::max();
        for (int e = 0; e < universeSize; ++e) {
            if (coveredBit(node.covered, e)) continue;
            if (setsCovering[static_cast<std::size_t>(e)].size() < fewest) {
                fewest = setsCovering[static_cast<std::size_t>(e)].size();
                branchElem = e;
            }
        }
        std::vector<int> branches =
            setsCovering[static_cast<std::size_t>(branchElem)];
        // Try cheapest-per-new-element last-pushed = explored first:
        // sort descending ratio so the best branch is pushed last.
        auto freshOf = [&](int si) {
            int fresh = 0;
            for (int e : sets[static_cast<std::size_t>(si)].covers)
                if (!coveredBit(node.covered, e)) ++fresh;
            return std::max(fresh, 1);
        };
        std::sort(branches.begin(), branches.end(), [&](int a, int b) {
            return sets[static_cast<std::size_t>(a)].cost / freshOf(a) >
                   sets[static_cast<std::size_t>(b)].cost / freshOf(b);
        });
        for (int si : branches) {
            if (std::find(node.chosen.begin(), node.chosen.end(), si) !=
                node.chosen.end())
                continue;  // cannot happen: branchElem uncovered
            Node child = node;
            for (int wI = 0; wI < words; ++wI)
                child.covered[static_cast<std::size_t>(wI)] |=
                    coverBits[static_cast<std::size_t>(si)]
                             [static_cast<std::size_t>(wI)];
            child.chosen.push_back(si);
            child.cost += sets[static_cast<std::size_t>(si)].cost;
            if (child.cost < bestCost - 1e-12 ||
                uncoveredCount(child.covered) == 0)
                stack.push_back(std::move(child));
        }
    }
    std::sort(bestSelection.begin(), bestSelection.end());
    r.selectedIndices = bestSelection;
    r.totalCost = bestCost;
    r.optimalProven = !limitHit;
    r.lowerBound = limitHit ? rootBound : bestCost;
    if (limitHit)
        r.warnings.push_back(
            "node limit hit: cover is best found, not proven optimal");
    return r;
}
std::string SetCoverReport::describe() const {
    if (!valid) return "set-cover: invalid (" + error + ")";
    if (!feasible) return "set-cover: infeasible" + joinWarnings(warnings);
    return "set-cover: cost=" + fmt(totalCost, 2) + " sets=" +
           std::to_string(selectedIndices.size()) +
           " greedy=" + fmt(greedyCost, 2) +
           (optimalProven ? " optimal" : " NOT proven optimal") +
           joinWarnings(warnings);
}

// ------------------------------------------------------------ beta posterior
namespace {
// Regularised incomplete beta I_x(a,b) via continued fraction.
double betaContinuedFraction(double a, double b, double x) {
    constexpr int kMaxIter = 500;
    constexpr double kEps = 3e-14, kTiny = 1e-300;
    const double qab = a + b, qap = a + 1.0, qam = a - 1.0;
    double c = 1.0, d = 1.0 - qab * x / qap;
    if (std::abs(d) < kTiny) d = kTiny;
    d = 1.0 / d;
    double h = d;
    for (int m = 1; m <= kMaxIter; ++m) {
        const int m2 = 2 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d;
        if (std::abs(d) < kTiny) d = kTiny;
        c = 1.0 + aa / c;
        if (std::abs(c) < kTiny) c = kTiny;
        d = 1.0 / d;
        h *= d * c;
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d;
        if (std::abs(d) < kTiny) d = kTiny;
        c = 1.0 + aa / c;
        if (std::abs(c) < kTiny) c = kTiny;
        d = 1.0 / d;
        const double delta = d * c;
        h *= delta;
        if (std::abs(delta - 1.0) < kEps) break;
    }
    return h;
}
double regularizedBeta(double x, double a, double b) {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    const double bt = std::exp(std::lgamma(a + b) - std::lgamma(a) -
                               std::lgamma(b) + a * std::log(x) +
                               b * std::log(1.0 - x));
    if (x < (a + 1.0) / (a + b + 2.0))
        return bt * betaContinuedFraction(a, b, x) / a;
    return 1.0 - bt * betaContinuedFraction(b, a, 1.0 - x) / b;
}
double betaQuantile(double p, double a, double b) {
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (regularizedBeta(mid, a, b) < p) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}
double logChoose(long long n, long long k) {
    return std::lgamma(static_cast<double>(n + 1)) -
           std::lgamma(static_cast<double>(k + 1)) -
           std::lgamma(static_cast<double>(n - k + 1));
}
}  // namespace

BetaReport analyzeBetaReliability(long long successes, long long trials,
                                  const BetaOptions& opts) {
    BetaReport r;
    if (trials < 0 || successes < 0 || successes > trials) {
        r.error = "need 0 <= successes <= trials";
        return r;
    }
    if (!finite(opts.priorAlpha) || !finite(opts.priorBeta) ||
        opts.priorAlpha <= 0.0 || opts.priorBeta <= 0.0) {
        r.error = "prior parameters must be positive";
        return r;
    }
    if (!finite(opts.credibleLevel) || opts.credibleLevel <= 0.0 ||
        opts.credibleLevel >= 1.0 || !finite(opts.threshold) ||
        opts.threshold < 0.0 || opts.threshold > 1.0) {
        r.error = "credibleLevel in (0,1), threshold in [0,1] required";
        return r;
    }
    if (opts.futureTrials < 0 || opts.futureTrials > 100000 ||
        opts.futureAtLeast < 0 || opts.futureAtLeast > opts.futureTrials + 1) {
        r.error = "invalid futureTrials/futureAtLeast";
        return r;
    }
    const double a = opts.priorAlpha + static_cast<double>(successes);
    const double b =
        opts.priorBeta + static_cast<double>(trials - successes);
    r.posteriorAlpha = a;
    r.posteriorBeta = b;
    r.mean = a / (a + b);
    r.variance = a * b / ((a + b) * (a + b) * (a + b + 1.0));
    r.stdDev = std::sqrt(r.variance);
    if (a > 1.0 && b > 1.0) {
        r.mode = (a - 1.0) / (a + b - 2.0);
    } else if (a <= 1.0 && b > 1.0) {
        r.mode = 0.0;
        r.modeAtBoundary = true;
    } else if (a > 1.0 && b <= 1.0) {
        r.mode = 1.0;
        r.modeAtBoundary = true;
    } else {
        r.mode = -1.0;
        r.modeAtBoundary = true;
        r.warnings.push_back("posterior is bimodal at both boundaries");
    }
    r.median = betaQuantile(0.5, a, b);
    const double tail = (1.0 - opts.credibleLevel) / 2.0;
    r.ciLow = betaQuantile(tail, a, b);
    r.ciHigh = betaQuantile(1.0 - tail, a, b);
    r.probAboveThreshold = 1.0 - regularizedBeta(opts.threshold, a, b);
    r.predictiveNextSuccess = r.mean;
    if (opts.futureTrials > 0) {
        // Beta-binomial tail P(X >= k).
        double total = 0.0;
        const double logBetaAB =
            std::lgamma(a) + std::lgamma(b) - std::lgamma(a + b);
        for (int x = opts.futureAtLeast; x <= opts.futureTrials; ++x) {
            const double logPmf =
                logChoose(opts.futureTrials, x) +
                std::lgamma(a + x) + std::lgamma(b + opts.futureTrials - x) -
                std::lgamma(a + b + opts.futureTrials) - logBetaAB;
            total += std::exp(logPmf);
        }
        r.predictiveAtLeast = std::clamp(total, 0.0, 1.0);
    }
    if (trials == 0)
        r.warnings.push_back("no observations: posterior equals the prior");
    if (trials > 0 && trials < 10)
        r.warnings.push_back("few observations: interval is prior-sensitive");
    r.valid = true;
    return r;
}
std::string BetaReport::describe() const {
    if (!valid) return "beta-reliability: invalid (" + error + ")";
    return "beta-reliability: mean=" + fmt(mean) + " CI[" + fmt(ciLow) +
           "," + fmt(ciHigh) + "] P(p>thr)=" + fmt(probAboveThreshold) +
           joinWarnings(warnings);
}

// ------------------------------------------------------------------ PID servo
PidReport simulatePidServo(const PidOptions& opts) {
    PidReport r;
    if (!finite(opts.kp) || !finite(opts.ki) || !finite(opts.kd) ||
        opts.kp < 0.0 || opts.ki < 0.0 || opts.kd < 0.0) {
        r.error = "gains must be finite and >= 0";
        return r;
    }
    if (!finite(opts.dt) || opts.dt <= 0.0 || opts.steps < 1 ||
        opts.steps > 100000) {
        r.error = "dt > 0 and steps in 1..100000 required";
        return r;
    }
    if (!finite(opts.setpoint) || !finite(opts.initial) ||
        !finite(opts.setpointStepAt) || opts.setpointStepAt < 0.0 ||
        opts.setpointStepAt > opts.steps * opts.dt ||
        !finite(opts.outputMin) || !finite(opts.outputMax) ||
        opts.outputMin >= opts.outputMax || !finite(opts.plantGain) ||
        opts.plantGain <= 0.0 || !finite(opts.plantTau) ||
        opts.plantTau < 0.0) {
        r.error = "invalid setpoint/limits/plant parameters";
        return r;
    }
    const int n = opts.steps;
    r.times.resize(static_cast<std::size_t>(n + 1));
    r.outputs.resize(static_cast<std::size_t>(n + 1));
    r.controls.resize(static_cast<std::size_t>(n + 1));
    r.errors.resize(static_cast<std::size_t>(n + 1));
    double y = opts.initial;
    double integral = 0.0;
    double prevError = (opts.setpointStepAt <= 0.0 ? opts.setpoint : opts.initial) - y;
    double prevY = y;
    int saturated = 0;
    const double decay =
        opts.plantTau > 0.0 ? std::exp(-opts.dt / opts.plantTau) : 0.0;
    for (int i = 0; i <= n; ++i) {
        const double sp = i * opts.dt >= opts.setpointStepAt - 1e-12
                              ? opts.setpoint
                              : opts.initial;
        const double e = sp - y;
        double derivative = 0.0;
        if (i > 0)
            derivative = opts.derivativeOnMeasurement
                             ? -(y - prevY) / opts.dt
                             : (e - prevError) / opts.dt;
        // Tentative integral; conditional integration rejects it when
        // the actuator is saturated and the error pushes further in.
        const double tentativeIntegral = integral + e * opts.dt;
        double u = opts.kp * e + opts.ki * tentativeIntegral +
                   opts.kd * derivative;
        const double uClamped = std::clamp(u, opts.outputMin, opts.outputMax);
        const bool pushesFurther =
            (u > opts.outputMax && e > 0.0) || (u < opts.outputMin && e < 0.0);
        if (!opts.antiWindup || !pushesFurther) {
            integral = tentativeIntegral;
        } else {
            u = opts.kp * e + opts.ki * integral + opts.kd * derivative;
        }
        const double control = std::clamp(u, opts.outputMin, opts.outputMax);
        if (control != u || uClamped != u) ++saturated;
        r.times[static_cast<std::size_t>(i)] = i * opts.dt;
        r.outputs[static_cast<std::size_t>(i)] = y;
        r.controls[static_cast<std::size_t>(i)] = control;
        r.errors[static_cast<std::size_t>(i)] = e;
        prevError = e;
        prevY = y;
        if (i == n) break;
        const double steady = opts.plantGain * control;
        y = opts.plantTau > 0.0 ? steady + (y - steady) * decay : steady;
    }
    r.saturationFraction =
        static_cast<double>(saturated) / static_cast<double>(n + 1);
    r.maxControl = *std::max_element(r.controls.begin(), r.controls.end());
    r.minControl = *std::min_element(r.controls.begin(), r.controls.end());
    r.steadyStateError = r.errors.back();
    for (int i = 0; i <= n; ++i) {
        const double wgt = (i == 0 || i == n) ? 0.5 : 1.0;  // trapezoid
        r.iae += wgt * std::abs(r.errors[static_cast<std::size_t>(i)]) * opts.dt;
        const double e = r.errors[static_cast<std::size_t>(i)];
        r.ise += wgt * e * e * opts.dt;
    }
    const double step = opts.setpoint - opts.initial;
    if (std::abs(step) < 1e-15) {
        r.warnings.push_back("zero step: rise/overshoot/settling undefined");
        r.riseTime = 0.0;
        r.settlingTime = 0.0;
    } else {
        const double dir = step > 0 ? 1.0 : -1.0;
        double t10 = -1.0, t90 = -1.0;
        double peakBeyond = 0.0;
        const double band = 0.02 * std::abs(step);
        double lastOutside = -1.0;
        for (int i = 0; i <= n; ++i) {
            if (r.times[static_cast<std::size_t>(i)] <
                opts.setpointStepAt - 1e-12)
                continue;
            const double frac =
                dir * (r.outputs[static_cast<std::size_t>(i)] - opts.initial) /
                std::abs(step);
            if (t10 < 0.0 && frac >= 0.1) t10 = r.times[static_cast<std::size_t>(i)];
            if (t90 < 0.0 && frac >= 0.9) t90 = r.times[static_cast<std::size_t>(i)];
            peakBeyond = std::max(
                peakBeyond,
                dir * (r.outputs[static_cast<std::size_t>(i)] - opts.setpoint));
            if (std::abs(r.errors[static_cast<std::size_t>(i)]) > band)
                lastOutside = r.times[static_cast<std::size_t>(i)];
        }
        if (t10 >= 0.0 && t90 >= 0.0) r.riseTime = t90 - t10;
        r.overshootFraction = std::max(0.0, peakBeyond / std::abs(step));
        if (std::abs(r.steadyStateError) <= band)
            r.settlingTime = lastOutside < 0.0
                                 ? 0.0
                                 : lastOutside + opts.dt - opts.setpointStepAt;
        else
            r.warnings.push_back("not settled within the 2% band by the end");
        if (r.riseTime < 0.0)
            r.warnings.push_back("output never reached 90% of the step");
    }
    if (r.saturationFraction > 0.5)
        r.warnings.push_back("actuator saturated for over half the run");
    r.valid = true;
    return r;
}
std::string PidReport::describe() const {
    if (!valid) return "pid-servo: invalid (" + error + ")";
    return "pid-servo: rise=" + fmt(riseTime) +
           " overshoot=" + fmt(overshootFraction) +
           " settle=" + fmt(settlingTime) +
           " ssErr=" + fmt(steadyStateError, 4) + " iae=" + fmt(iae) +
           joinWarnings(warnings);
}

// ------------------------------------------------------------ linear program
namespace {
// Invert a dense square matrix by Gauss-Jordan with partial pivoting.
bool invertMatrix(std::vector<std::vector<double>> a,
                  std::vector<std::vector<double>>& inv) {
    const std::size_t m = a.size();
    inv.assign(m, std::vector<double>(m, 0.0));
    for (std::size_t i = 0; i < m; ++i) inv[i][i] = 1.0;
    for (std::size_t col = 0; col < m; ++col) {
        std::size_t piv = col;
        for (std::size_t row = col + 1; row < m; ++row)
            if (std::abs(a[row][col]) > std::abs(a[piv][col])) piv = row;
        if (std::abs(a[piv][col]) < 1e-12) return false;
        std::swap(a[piv], a[col]);
        std::swap(inv[piv], inv[col]);
        const double d = a[col][col];
        for (std::size_t j = 0; j < m; ++j) {
            a[col][j] /= d;
            inv[col][j] /= d;
        }
        for (std::size_t row = 0; row < m; ++row) {
            if (row == col) continue;
            const double f = a[row][col];
            if (f == 0.0) continue;
            for (std::size_t j = 0; j < m; ++j) {
                a[row][j] -= f * a[col][j];
                inv[row][j] -= f * inv[col][j];
            }
        }
    }
    return true;
}

// Revised simplex for max c^T z, A z = b (b >= 0), z >= 0, from a
// feasible basis. Bland's rule throughout. Returns 0 optimal,
// 1 unbounded, -1 singular basis / iteration cap.
int revisedSimplex(const std::vector<std::vector<double>>& A,
                   const std::vector<double>& b,
                   const std::vector<double>& c, std::vector<int>& basis,
                   std::vector<double>& z, int& iterations,
                   std::vector<double>* dualsOut) {
    const int m = static_cast<int>(A.size());
    const int total = static_cast<int>(c.size());
    constexpr double kEps = 1e-9;
    for (int iter = 0; iter < 10000; ++iter) {
        ++iterations;
        // B^{-1}
        std::vector<std::vector<double>> basisMat(
            static_cast<std::size_t>(m),
            std::vector<double>(static_cast<std::size_t>(m), 0.0));
        for (int row = 0; row < m; ++row)
            for (int col = 0; col < m; ++col)
                basisMat[static_cast<std::size_t>(row)]
                        [static_cast<std::size_t>(col)] =
                    A[static_cast<std::size_t>(row)]
                     [static_cast<std::size_t>(basis[static_cast<std::size_t>(col)])];
        std::vector<std::vector<double>> binv;
        if (!invertMatrix(basisMat, binv)) return -1;
        std::vector<double> xb(static_cast<std::size_t>(m), 0.0);
        for (int row = 0; row < m; ++row)
            for (int col = 0; col < m; ++col)
                xb[static_cast<std::size_t>(row)] +=
                    binv[static_cast<std::size_t>(row)]
                        [static_cast<std::size_t>(col)] *
                    b[static_cast<std::size_t>(col)];
        // Duals y = c_B B^{-1}.
        std::vector<double> y(static_cast<std::size_t>(m), 0.0);
        for (int col = 0; col < m; ++col)
            for (int row = 0; row < m; ++row)
                y[static_cast<std::size_t>(col)] +=
                    c[static_cast<std::size_t>(basis[static_cast<std::size_t>(row)])] *
                    binv[static_cast<std::size_t>(row)]
                        [static_cast<std::size_t>(col)];
        std::vector<char> inBasis(static_cast<std::size_t>(total), 0);
        for (int v : basis) inBasis[static_cast<std::size_t>(v)] = 1;
        int entering = -1;
        for (int j = 0; j < total; ++j) {  // Bland: smallest index
            if (inBasis[static_cast<std::size_t>(j)]) continue;
            double rc = c[static_cast<std::size_t>(j)];
            for (int row = 0; row < m; ++row)
                rc -= y[static_cast<std::size_t>(row)] *
                      A[static_cast<std::size_t>(row)]
                       [static_cast<std::size_t>(j)];
            if (rc > kEps) { entering = j; break; }
        }
        z.assign(static_cast<std::size_t>(total), 0.0);
        for (int row = 0; row < m; ++row)
            z[static_cast<std::size_t>(basis[static_cast<std::size_t>(row)])] =
                std::max(0.0, xb[static_cast<std::size_t>(row)]);
        if (dualsOut) *dualsOut = y;
        if (entering < 0) return 0;  // optimal
        std::vector<double> dir(static_cast<std::size_t>(m), 0.0);
        for (int row = 0; row < m; ++row)
            for (int col = 0; col < m; ++col)
                dir[static_cast<std::size_t>(row)] +=
                    binv[static_cast<std::size_t>(row)]
                        [static_cast<std::size_t>(col)] *
                    A[static_cast<std::size_t>(col)]
                     [static_cast<std::size_t>(entering)];
        int leaving = -1;
        double bestRatio = std::numeric_limits<double>::infinity();
        for (int row = 0; row < m; ++row) {
            if (dir[static_cast<std::size_t>(row)] <= kEps) continue;
            const double ratio = std::max(0.0, xb[static_cast<std::size_t>(row)]) /
                                 dir[static_cast<std::size_t>(row)];
            // Bland tie-break: smallest basic variable index.
            if (ratio < bestRatio - 1e-12 ||
                (std::abs(ratio - bestRatio) <= 1e-12 && leaving >= 0 &&
                 basis[static_cast<std::size_t>(row)] <
                     basis[static_cast<std::size_t>(leaving)])) {
                bestRatio = ratio;
                leaving = row;
            }
        }
        if (leaving < 0) return 1;  // unbounded
        basis[static_cast<std::size_t>(leaving)] = entering;
    }
    return -1;
}
}  // namespace

LpReport solveLinearProgram(const LpProblem& problem) {
    LpReport r;
    const int nVars = static_cast<int>(problem.objective.size());
    const int m = static_cast<int>(problem.constraints.size());
    if (nVars < 1 || nVars > 200 || m > 200) {
        r.error = "need 1..200 variables and at most 200 constraints";
        return r;
    }
    for (double c : problem.objective)
        if (!finite(c)) { r.error = "non-finite objective"; return r; }
    for (const auto& con : problem.constraints) {
        if (static_cast<int>(con.coefficients.size()) != nVars ||
            !finite(con.rhs)) {
            r.error = "constraint shape mismatch or non-finite rhs";
            return r;
        }
        for (double a : con.coefficients)
            if (!finite(a)) { r.error = "non-finite coefficient"; return r; }
    }
    r.valid = true;
    if (m == 0) {
        bool anyPositive = false;
        for (double c : problem.objective) anyPositive |= c > 1e-12;
        r.status = anyPositive ? LpStatus::Unbounded : LpStatus::Optimal;
        r.x.assign(static_cast<std::size_t>(nVars), 0.0);
        return r;
    }
    // Standard form: variables x, then one slack/surplus per row.
    // Rows are sign-flipped so rhs >= 0 (sense flips with them).
    const int total = nVars + m;
    std::vector<std::vector<double>> A(
        static_cast<std::size_t>(m),
        std::vector<double>(static_cast<std::size_t>(total), 0.0));
    std::vector<double> b(static_cast<std::size_t>(m), 0.0);
    std::vector<double> rowSign(static_cast<std::size_t>(m), 1.0);
    for (int i = 0; i < m; ++i) {
        const auto& con = problem.constraints[static_cast<std::size_t>(i)];
        double sign = 1.0;
        LpSense sense = con.sense;
        if (con.rhs < 0.0) {
            sign = -1.0;
            if (sense == LpSense::LessEqual) sense = LpSense::GreaterEqual;
            else if (sense == LpSense::GreaterEqual) sense = LpSense::LessEqual;
        }
        rowSign[static_cast<std::size_t>(i)] = sign;
        for (int j = 0; j < nVars; ++j)
            A[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                sign * con.coefficients[static_cast<std::size_t>(j)];
        A[static_cast<std::size_t>(i)]
         [static_cast<std::size_t>(nVars + i)] =
            sense == LpSense::LessEqual ? 1.0
            : sense == LpSense::GreaterEqual ? -1.0
                                             : 0.0;
        b[static_cast<std::size_t>(i)] = sign * con.rhs;
    }
    // Fast path: all-<= rows (after flipping) have a feasible slack
    // basis, so phase I is unnecessary.
    bool slackFeasible = true;
    for (int i = 0; i < m; ++i) {
        const auto& con = problem.constraints[static_cast<std::size_t>(i)];
        LpSense sense = con.sense;
        if (con.rhs < 0.0) {
            if (sense == LpSense::LessEqual) sense = LpSense::GreaterEqual;
            else if (sense == LpSense::GreaterEqual) sense = LpSense::LessEqual;
        }
        if (sense != LpSense::LessEqual) slackFeasible = false;
    }
    std::vector<int> keepRows;
    std::vector<int> basis(static_cast<std::size_t>(m));
    std::vector<double> z;
    if (slackFeasible) {
        for (int i = 0; i < m; ++i) {
            basis[static_cast<std::size_t>(i)] = nVars + i;
            keepRows.push_back(i);
        }
    } else {
    // Phase I: artificial variables, minimise their sum.
    const int totalPhase1 = total + m;
    std::vector<std::vector<double>> A1(
        static_cast<std::size_t>(m),
        std::vector<double>(static_cast<std::size_t>(totalPhase1), 0.0));
    for (int i = 0; i < m; ++i) {
        for (int j = 0; j < total; ++j)
            A1[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                A[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
        A1[static_cast<std::size_t>(i)][static_cast<std::size_t>(total + i)] =
            1.0;
    }
    std::vector<double> c1(static_cast<std::size_t>(totalPhase1), 0.0);
    for (int i = 0; i < m; ++i)
        c1[static_cast<std::size_t>(total + i)] = -1.0;
    std::iota(basis.begin(), basis.end(), total);
    int rc = revisedSimplex(A1, b, c1, basis, z, r.iterations, nullptr);
    if (rc != 0) {
        r.error = "phase I failed numerically";
        r.status = LpStatus::Invalid;
        r.valid = false;
        return r;
    }
    double artificialSum = 0.0;
    for (int i = 0; i < m; ++i)
        artificialSum += z[static_cast<std::size_t>(total + i)];
    if (artificialSum > 1e-7) {
        r.status = LpStatus::Infeasible;
        return r;
    }
    // Drive any remaining basic artificials out (degenerate rows), or
    // drop rows that are linear combinations of the others.
    for (int i = 0; i < m; ++i) {
        if (basis[static_cast<std::size_t>(i)] < total) {
            keepRows.push_back(i);
            continue;
        }
        // Find a non-artificial column to pivot into this row.
        std::vector<std::vector<double>> basisMat(
            static_cast<std::size_t>(m),
            std::vector<double>(static_cast<std::size_t>(m), 0.0));
        for (int row = 0; row < m; ++row)
            for (int col = 0; col < m; ++col)
                basisMat[static_cast<std::size_t>(row)]
                        [static_cast<std::size_t>(col)] =
                    A1[static_cast<std::size_t>(row)]
                      [static_cast<std::size_t>(
                          basis[static_cast<std::size_t>(col)])];
        std::vector<std::vector<double>> binv;
        bool pivoted = false;
        if (invertMatrix(basisMat, binv)) {
            std::vector<char> inBasis(static_cast<std::size_t>(total), 0);
            for (int v : basis)
                if (v < total) inBasis[static_cast<std::size_t>(v)] = 1;
            for (int j = 0; j < total && !pivoted; ++j) {
                if (inBasis[static_cast<std::size_t>(j)]) continue;
                double entry = 0.0;
                for (int col = 0; col < m; ++col)
                    entry += binv[static_cast<std::size_t>(i)]
                                 [static_cast<std::size_t>(col)] *
                             A1[static_cast<std::size_t>(col)]
                               [static_cast<std::size_t>(j)];
                if (std::abs(entry) > 1e-9) {
                    basis[static_cast<std::size_t>(i)] = j;
                    pivoted = true;
                }
            }
        }
        if (pivoted) keepRows.push_back(i);
        // else: redundant row, dropped from phase II (dual = 0).
    }
    }  // end phase I
    const int m2 = static_cast<int>(keepRows.size());
    std::vector<std::vector<double>> A2;
    std::vector<double> b2;
    std::vector<int> basis2;
    for (int i : keepRows) {
        A2.push_back(A[static_cast<std::size_t>(i)]);
        b2.push_back(b[static_cast<std::size_t>(i)]);
        basis2.push_back(basis[static_cast<std::size_t>(i)]);
    }
    std::vector<double> c(static_cast<std::size_t>(total), 0.0);
    for (int j = 0; j < nVars; ++j)
        c[static_cast<std::size_t>(j)] =
            problem.objective[static_cast<std::size_t>(j)];
    std::vector<double> duals2;
    if (m2 == 0) {
        bool anyPositive = false;
        for (double v : problem.objective) anyPositive |= v > 1e-12;
        r.status = anyPositive ? LpStatus::Unbounded : LpStatus::Optimal;
        r.x.assign(static_cast<std::size_t>(nVars), 0.0);
        r.slacks.assign(static_cast<std::size_t>(m), 0.0);
        r.duals.assign(static_cast<std::size_t>(m), 0.0);
        return r;
    }
    int rc = revisedSimplex(A2, b2, c, basis2, z, r.iterations, &duals2);
    if (rc == 1) {
        r.status = LpStatus::Unbounded;
        return r;
    }
    if (rc != 0) {
        r.error = "phase II failed numerically";
        r.status = LpStatus::Invalid;
        r.valid = false;
        return r;
    }
    r.status = LpStatus::Optimal;
    r.x.assign(z.begin(), z.begin() + nVars);
    for (double& v : r.x)
        if (std::abs(v) < 1e-12) v = 0.0;
    r.objectiveValue = 0.0;
    for (int j = 0; j < nVars; ++j)
        r.objectiveValue += problem.objective[static_cast<std::size_t>(j)] *
                            r.x[static_cast<std::size_t>(j)];
    r.slacks.assign(static_cast<std::size_t>(m), 0.0);
    r.duals.assign(static_cast<std::size_t>(m), 0.0);
    for (int idx = 0; idx < m2; ++idx) {
        const int i = keepRows[static_cast<std::size_t>(idx)];
        // y is for the sign-flipped equality row; d(obj)/d(original
        // rhs) picks up the flip sign.
        r.duals[static_cast<std::size_t>(i)] =
            rowSign[static_cast<std::size_t>(i)] *
            duals2[static_cast<std::size_t>(idx)];
    }
    for (int i = 0; i < m; ++i) {
        const auto& con = problem.constraints[static_cast<std::size_t>(i)];
        double ax = 0.0;
        for (int j = 0; j < nVars; ++j)
            ax += con.coefficients[static_cast<std::size_t>(j)] *
                  r.x[static_cast<std::size_t>(j)];
        r.slacks[static_cast<std::size_t>(i)] =
            con.sense == LpSense::LessEqual ? con.rhs - ax : ax - con.rhs;
        if (std::abs(r.duals[static_cast<std::size_t>(i)]) < 1e-12)
            r.duals[static_cast<std::size_t>(i)] = 0.0;
    }
    return r;
}
std::string LpReport::describe() const {
    if (!valid) return "linear-program: invalid (" + error + ")";
    const char* s = status == LpStatus::Optimal    ? "optimal"
                    : status == LpStatus::Infeasible ? "infeasible"
                    : status == LpStatus::Unbounded  ? "unbounded"
                                                     : "invalid";
    std::string out = std::string("linear-program: ") + s;
    if (status == LpStatus::Optimal)
        out += " objective=" + fmt(objectiveValue, 4);
    return out + joinWarnings(warnings);
}

}  // namespace lumen::play16

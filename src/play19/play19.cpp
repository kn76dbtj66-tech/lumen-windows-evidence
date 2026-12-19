// LUMEN play19 implementation. Pure functions / value state, demo-mode safe.
#include "lumen/play19/play19.hpp"
#include <bit>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::play19 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kInf = std::numeric_limits<double>::infinity();

std::string fmt(double v, int prec = 3) {
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    if (std::isnan(v)) return "nan";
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

// splitmix64: deterministic across platforms/runs.
struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) : state(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    // Uniform in (0,1): never 0 or 1, so pow(u, 1/w) is safe.
    double uniformOpen() {
        return (static_cast<double>(next() >> 11) + 0.5) *
               (1.0 / 9007199254740992.0);
    }
    // Uniform in [0, bound) by rejection (no modulo bias).
    std::uint64_t bounded(std::uint64_t bound) {
        const std::uint64_t limit =
            std::numeric_limits<std::uint64_t>::max() -
            (std::numeric_limits<std::uint64_t>::max() % bound);
        std::uint64_t v;
        do { v = next(); } while (v >= limit);
        return v % bound;
    }
};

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

std::vector<ValueMap> settledStates(const Sequence& seq) {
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
    return states;
}

std::vector<double> intensityTrace(const Sequence& seq, bool& fallback) {
    auto states = settledStates(seq);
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

bool allFinite(const std::vector<double>& v) {
    for (double x : v)
        if (!finite(x)) return false;
    return true;
}

}  // namespace

// ------------------------------------------------------- conformal prediction
ConformalReport analyzeConformal(const std::vector<double>& calibrationPredicted,
                                 const std::vector<double>& calibrationActual,
                                 const std::vector<double>& queries,
                                 const std::vector<double>& queryActuals,
                                 const ConformalOptions& opts) {
    ConformalReport r;
    const std::size_t n = calibrationPredicted.size();
    if (n == 0 || n > 1000000) {
        r.error = "calibration set must have 1..1000000 points";
        return r;
    }
    if (calibrationActual.size() != n) {
        r.error = "calibration predicted/actual size mismatch";
        return r;
    }
    if (queries.size() > 1000000) { r.error = "too many queries"; return r; }
    if (!queryActuals.empty() && queryActuals.size() != queries.size()) {
        r.error = "query actuals size != queries size";
        return r;
    }
    if (!finite(opts.alpha) || opts.alpha <= 0.0 || opts.alpha >= 1.0) {
        r.error = "alpha must be in (0,1)";
        return r;
    }
    if (!allFinite(calibrationPredicted) || !allFinite(calibrationActual) ||
        !allFinite(queries) || !allFinite(queryActuals)) {
        r.error = "non-finite input";
        return r;
    }
    std::vector<double> scores(n);
    for (std::size_t i = 0; i < n; ++i)
        scores[i] = std::abs(calibrationActual[i] - calibrationPredicted[i]);
    std::sort(scores.begin(), scores.end());
    r.calibrationCount = static_cast<int>(n);
    const double rankD =
        std::ceil((static_cast<double>(n) + 1.0) * (1.0 - opts.alpha));
    r.quantileRank = static_cast<int>(rankD);
    if (r.quantileRank > static_cast<int>(n)) {
        r.unbounded = true;
        r.halfWidth = kInf;
        r.warnings.push_back(
            "calibration set too small for alpha=" + fmt(opts.alpha) +
            " (need n >= " +
            std::to_string(static_cast<long long>(
                std::ceil((1.0 - opts.alpha) / opts.alpha))) +
            "); intervals are unbounded");
    } else {
        r.halfWidth = scores[static_cast<std::size_t>(r.quantileRank) - 1];
    }
    r.lower.resize(queries.size());
    r.upper.resize(queries.size());
    for (std::size_t i = 0; i < queries.size(); ++i) {
        r.lower[i] = queries[i] - r.halfWidth;
        r.upper[i] = queries[i] + r.halfWidth;
    }
    if (!queryActuals.empty()) {
        int covered = 0;
        for (std::size_t i = 0; i < queries.size(); ++i) {
            if (queryActuals[i] >= r.lower[i] && queryActuals[i] <= r.upper[i])
                ++covered;
            else
                r.missIndices.push_back(static_cast<int>(i));
        }
        r.coverage = queries.empty()
                         ? -1.0
                         : static_cast<double>(covered) /
                               static_cast<double>(queries.size());
        if (!r.unbounded && !queries.empty()) r.meanWidth = 2.0 * r.halfWidth;
        if (r.coverage >= 0.0 && queries.size() >= 30 &&
            r.coverage < 1.0 - opts.alpha - 0.1)
            r.warnings.push_back(
                "empirical coverage well below 1-alpha; calibration and "
                "query data may not be exchangeable");
    }
    if (n < 20)
        r.warnings.push_back("small calibration set; the quantile is coarse");
    r.valid = true;
    return r;
}

std::string ConformalReport::describe() const {
    if (!valid) return "conformal: invalid (" + error + ")";
    return "conformal: n=" + std::to_string(calibrationCount) +
           " rank=" + std::to_string(quantileRank) +
           " halfWidth=" + fmt(halfWidth) +
           " queries=" + std::to_string(lower.size()) +
           (coverage >= 0.0 ? " coverage=" + fmt(coverage) : "") +
           joinWarnings(warnings);
}

CueConformalReport analyzeCueConformal(const Sequence& seq,
                                       const CueConformalOptions& opts) {
    CueConformalReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (seq.cues.size() > 20000) { r.error = "sequence capped at 20000 cues"; return r; }
    if (!finite(opts.calibrationFraction) || opts.calibrationFraction <= 0.0 ||
        opts.calibrationFraction >= 1.0) {
        r.error = "calibrationFraction must be in (0,1)";
        return r;
    }
    bool fallback = false;
    r.trace = intensityTrace(seq, fallback);
    if (fallback) r.warnings.push_back(kFallbackWarn);
    if (r.trace.size() < 4) {
        r.error = "need at least 4 cues for a calibration/query split";
        return r;
    }
    // Persistence residuals for cues 1..end, split in cue order.
    const std::size_t m = r.trace.size() - 1;
    std::size_t calib = static_cast<std::size_t>(
        std::floor(opts.calibrationFraction * static_cast<double>(m)));
    calib = std::clamp<std::size_t>(calib, 1, m - 1);
    std::vector<double> calPred, calAct, qPred, qAct;
    for (std::size_t i = 1; i <= m; ++i) {
        if (i <= calib) {
            calPred.push_back(r.trace[i - 1]);
            calAct.push_back(r.trace[i]);
        } else {
            qPred.push_back(r.trace[i - 1]);
            qAct.push_back(r.trace[i]);
            r.queryCueNumbers.push_back(seq.cues[i].number);
        }
    }
    ConformalOptions co;
    co.alpha = opts.alpha;
    auto inner = analyzeConformal(calPred, calAct, qPred, qAct, co);
    if (!inner.valid) { r.error = inner.error; return r; }
    r.calibrationCount = inner.calibrationCount;
    r.queryCount = static_cast<int>(qPred.size());
    r.halfWidth = inner.halfWidth;
    r.unbounded = inner.unbounded;
    r.lower = inner.lower;
    r.upper = inner.upper;
    for (std::size_t i = 0; i < r.lower.size(); ++i) {
        r.lower[i] = clamp01(r.lower[i]);
        r.upper[i] = clamp01(r.upper[i]);
    }
    // Coverage recomputed after clipping (clipping to [0,1] cannot lose
    // a trace value, which itself lies in [0,1]).
    int covered = 0;
    for (std::size_t i = 0; i < qAct.size(); ++i) {
        if (qAct[i] >= r.lower[i] && qAct[i] <= r.upper[i])
            ++covered;
        else
            r.missCueNumbers.push_back(r.queryCueNumbers[i]);
    }
    r.coverage = qAct.empty() ? -1.0
                              : static_cast<double>(covered) /
                                    static_cast<double>(qAct.size());
    for (auto& w : inner.warnings) r.warnings.push_back(w);
    r.warnings.push_back(
        "split is in cue order; conformal coverage assumes the "
        "calibration and query residuals are exchangeable");
    r.valid = true;
    return r;
}

std::string CueConformalReport::describe() const {
    if (!valid) return "cue-conformal: invalid (" + error + ")";
    return "cue-conformal: calib=" + std::to_string(calibrationCount) +
           " queries=" + std::to_string(queryCount) +
           " halfWidth=" + fmt(halfWidth) +
           " coverage=" + fmt(coverage) +
           " misses=" + std::to_string(missCueNumbers.size()) +
           joinWarnings(warnings);
}

// ---------------------------------------------------------------- UCB bandit
BanditReport analyzeBandit(const std::vector<BanditArm>& arms,
                           const BanditOptions& opts) {
    BanditReport r;
    if (arms.empty() || arms.size() > 10000) {
        r.error = "arms must have 1..10000 entries";
        return r;
    }
    if (!finite(opts.exploration) || opts.exploration < 0.0) {
        r.error = "exploration must be >= 0";
        return r;
    }
    long long total = 0;
    bool outOfRange = false;
    for (const auto& a : arms) {
        if (a.pulls < 0) { r.error = "pulls must be >= 0"; return r; }
        if (!finite(a.totalReward)) { r.error = "non-finite totalReward"; return r; }
        if (a.pulls == 0 && a.totalReward != 0.0) {
            r.error = "unpulled arm with nonzero totalReward";
            return r;
        }
        total += a.pulls;
        if (a.pulls > 0) {
            const double mean = a.totalReward / static_cast<double>(a.pulls);
            if (mean < 0.0 || mean > 1.0) outOfRange = true;
        }
    }
    r.totalPulls = total;
    double bestMean = -kInf;
    for (std::size_t i = 0; i < arms.size(); ++i) {
        if (arms[i].pulls == 0) continue;
        const double mean =
            arms[i].totalReward / static_cast<double>(arms[i].pulls);
        if (mean > bestMean) {
            bestMean = mean;
            r.bestMeanIndex = static_cast<int>(i);
        }
    }
    const double logT = total > 1 ? std::log(static_cast<double>(total)) : 0.0;
    double bestUcb = -kInf;
    for (std::size_t i = 0; i < arms.size(); ++i) {
        BanditEntry e;
        e.index = static_cast<int>(i);
        e.label = arms[i].label;
        e.pulls = arms[i].pulls;
        e.pullShare = total > 0 ? static_cast<double>(arms[i].pulls) /
                                      static_cast<double>(total)
                                : 0.0;
        if (arms[i].pulls == 0) {
            e.mean = 0.0;
            e.bonus = kInf;
            e.ucb = kInf;
            e.lcb = -kInf;
        } else {
            e.mean = arms[i].totalReward / static_cast<double>(arms[i].pulls);
            e.bonus = opts.exploration *
                      std::sqrt(logT / static_cast<double>(arms[i].pulls));
            e.ucb = e.mean + e.bonus;
            e.lcb = e.mean - e.bonus;
            e.empiricalRegret = static_cast<double>(arms[i].pulls) *
                                (bestMean - e.mean);
        }
        r.totalEmpiricalRegret += e.empiricalRegret;
        // Strict > keeps the first unpulled arm / earliest tie.
        if (e.ucb > bestUcb) {
            bestUcb = e.ucb;
            r.recommendedIndex = static_cast<int>(i);
        }
        r.entries.push_back(std::move(e));
    }
    if (total == 0)
        r.warnings.push_back("no trials yet; recommendation is arm 0 by convention");
    if (outOfRange)
        r.warnings.push_back(
            "some empirical means lie outside [0,1]; the exploration "
            "bonus is calibrated for that range -- rescale rewards or "
            "the exploration coefficient");
    if (opts.exploration == 0.0)
        r.warnings.push_back("exploration = 0: pure greedy, may lock onto a lucky arm");
    r.valid = true;
    return r;
}

std::string BanditReport::describe() const {
    if (!valid) return "bandit: invalid (" + error + ")";
    std::string rec = recommendedIndex >= 0
                          ? entries[static_cast<std::size_t>(recommendedIndex)].label
                          : "?";
    return "bandit: arms=" + std::to_string(entries.size()) +
           " pulls=" + std::to_string(totalPulls) +
           " recommend=" + rec +
           " regret=" + fmt(totalEmpiricalRegret) + joinWarnings(warnings);
}

// ------------------------------------------------------------------- Shapley
ShapleyReport analyzeShapley(const std::vector<double>& coalitionValues,
                             const std::vector<std::string>& names) {
    ShapleyReport r;
    const std::size_t size = coalitionValues.size();
    int n = 0;
    while ((std::size_t{1} << n) < size) ++n;
    if (size < 2 || (std::size_t{1} << n) != size || n > 20) {
        r.error = "coalition table size must be 2^n with n in 1..20";
        return r;
    }
    if (!names.empty() && names.size() != static_cast<std::size_t>(n)) {
        r.error = "names size != player count";
        return r;
    }
    if (!allFinite(coalitionValues)) { r.error = "non-finite coalition value"; return r; }
    r.playerCount = n;
    r.emptyValue = coalitionValues[0];
    r.grandValue = coalitionValues[size - 1];
    // weight[s] = s! (n-s-1)! / n!
    std::vector<double> fact(static_cast<std::size_t>(n) + 1, 1.0);
    for (int i = 1; i <= n; ++i)
        fact[static_cast<std::size_t>(i)] =
            fact[static_cast<std::size_t>(i) - 1] * static_cast<double>(i);
    std::vector<double> weight(static_cast<std::size_t>(n), 0.0);
    for (int s = 0; s < n; ++s)
        weight[static_cast<std::size_t>(s)] =
            fact[static_cast<std::size_t>(s)] *
            fact[static_cast<std::size_t>(n - s - 1)] /
            fact[static_cast<std::size_t>(n)];
    r.values.assign(static_cast<std::size_t>(n), 0.0);
    r.minMarginal.assign(static_cast<std::size_t>(n), kInf);
    r.maxMarginal.assign(static_cast<std::size_t>(n), -kInf);
    for (int i = 0; i < n; ++i) {
        const std::size_t bit = std::size_t{1} << i;
        double sum = 0.0;
        for (std::size_t mask = 0; mask < size; ++mask) {
            if (mask & bit) continue;
            const int s = std::popcount(static_cast<unsigned long long>(mask));
            const double marginal = coalitionValues[mask | bit] - coalitionValues[mask];
            sum += weight[static_cast<std::size_t>(s)] * marginal;
            r.minMarginal[static_cast<std::size_t>(i)] =
                std::min(r.minMarginal[static_cast<std::size_t>(i)], marginal);
            r.maxMarginal[static_cast<std::size_t>(i)] =
                std::max(r.maxMarginal[static_cast<std::size_t>(i)], marginal);
        }
        r.values[static_cast<std::size_t>(i)] = sum;
        if (r.minMarginal[static_cast<std::size_t>(i)] == 0.0 &&
            r.maxMarginal[static_cast<std::size_t>(i)] == 0.0)
            r.dummyIndices.push_back(i);
    }
    const double denom = r.grandValue - r.emptyValue;
    r.shares.assign(static_cast<std::size_t>(n), 0.0);
    if (denom != 0.0)
        for (int i = 0; i < n; ++i)
            r.shares[static_cast<std::size_t>(i)] =
                r.values[static_cast<std::size_t>(i)] / denom;
    else
        r.warnings.push_back("v(N) == v(empty); shares are all zero");
    r.efficiencyResidual =
        std::accumulate(r.values.begin(), r.values.end(), 0.0) - denom;
    r.ranking.resize(static_cast<std::size_t>(n));
    std::iota(r.ranking.begin(), r.ranking.end(), 0);
    std::stable_sort(r.ranking.begin(), r.ranking.end(), [&](int a, int b) {
        return r.values[static_cast<std::size_t>(a)] >
               r.values[static_cast<std::size_t>(b)];
    });
    if (n > 16)
        r.warnings.push_back("exact enumeration over 2^n coalitions; n > 16 is slow");
    r.valid = true;
    return r;
}

std::string ShapleyReport::describe() const {
    if (!valid) return "shapley: invalid (" + error + ")";
    std::string s = "shapley: players=" + std::to_string(playerCount) +
                    " grand=" + fmt(grandValue) + " values=[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) s += ",";
        s += fmt(values[i]);
    }
    return s + "]" + joinWarnings(warnings);
}

// ------------------------------------------------------------- Huber regression
namespace {
// Weighted least squares for y ~ intercept + slope*x (intercept may be
// pinned to 0). Caller guarantees the design is non-degenerate.
void wls(const std::vector<double>& x, const std::vector<double>& y,
         const std::vector<double>& w, bool fitIntercept, double& slope,
         double& intercept) {
    double sw = 0, swx = 0, swy = 0, swxx = 0, swxy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sw += w[i];
        swx += w[i] * x[i];
        swy += w[i] * y[i];
        swxx += w[i] * x[i] * x[i];
        swxy += w[i] * x[i] * y[i];
    }
    if (!fitIntercept) {
        slope = swxy / swxx;
        intercept = 0.0;
        return;
    }
    const double det = sw * swxx - swx * swx;
    slope = (sw * swxy - swx * swy) / det;
    intercept = (swy - slope * swx) / sw;
}
double medianOf(std::vector<double> v) {
    const std::size_t mid = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(mid),
                     v.end());
    if (v.size() % 2 == 1) return v[mid];
    const double hi = v[mid];
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(mid - 1),
                     v.end());
    return 0.5 * (hi + v[mid - 1]);
}
}  // namespace

HuberReport fitHuber(const std::vector<double>& x,
                     const std::vector<double>& y, const HuberOptions& opts) {
    HuberReport r;
    const std::size_t n = x.size();
    const std::size_t minN = opts.fitIntercept ? 3 : 2;
    if (n < minN || n > 1000000) {
        r.error = "need " + std::to_string(minN) + "..1000000 points";
        return r;
    }
    if (y.size() != n) { r.error = "x/y size mismatch"; return r; }
    if (!finite(opts.delta) || opts.delta <= 0.0) {
        r.error = "delta must be > 0";
        return r;
    }
    if (opts.maxIterations < 1) { r.error = "maxIterations must be >= 1"; return r; }
    if (!finite(opts.tolerance) || opts.tolerance <= 0.0) {
        r.error = "tolerance must be > 0";
        return r;
    }
    if (!allFinite(x) || !allFinite(y)) { r.error = "non-finite input"; return r; }
    if (opts.fitIntercept) {
        const auto [lo, hi] = std::minmax_element(x.begin(), x.end());
        if (*hi == *lo) { r.error = "x is constant; slope is unidentified"; return r; }
    } else if (std::all_of(x.begin(), x.end(), [](double v) { return v == 0.0; })) {
        r.error = "x is all zero; slope is unidentified";
        return r;
    }
    std::vector<double> w(n, 1.0);
    wls(x, y, w, opts.fitIntercept, r.olsSlope, r.olsIntercept);
    r.slope = r.olsSlope;
    r.intercept = r.olsIntercept;
    std::vector<double> resid(n);
    auto residualsOf = [&](double slope, double intercept) {
        for (std::size_t i = 0; i < n; ++i)
            resid[i] = y[i] - (intercept + slope * x[i]);
    };
    residualsOf(r.slope, r.intercept);
    std::vector<double> absResid(n);
    for (std::size_t i = 0; i < n; ++i) absResid[i] = std::abs(resid[i]);
    r.scale = 1.4826 * medianOf(absResid);
    // Floor the scale at numerical noise level relative to |y|: on a
    // (near-)exact line the MAD is ~1e-13 and IRLS would otherwise
    // down-weight rounding error and walk away from the exact fit.
    {
        double yss = 0.0;
        for (double v : y) yss += v * v;
        const double floorScale =
            1e-12 * (1.0 + std::sqrt(yss / static_cast<double>(n)));
        if (r.scale < floorScale) r.scale = floorScale;
    }
    if (r.scale == 0.0) {
        // MAD collapsed (over half the points fit OLS exactly). Fall
        // back to RMS; if that is also 0 the fit is already perfect.
        double ss = 0.0;
        for (double v : resid) ss += v * v;
        r.scale = std::sqrt(ss / static_cast<double>(n));
        if (r.scale == 0.0) {
            r.residuals = resid;
            r.weights.assign(n, 1.0);
            r.converged = true;
            r.valid = true;
            return r;
        }
        r.warnings.push_back("MAD scale collapsed to 0; using RMS scale instead");
    }
    const double cut = opts.delta * r.scale;
    for (int iter = 1; iter <= opts.maxIterations; ++iter) {
        residualsOf(r.slope, r.intercept);
        for (std::size_t i = 0; i < n; ++i) {
            const double a = std::abs(resid[i]);
            w[i] = a <= cut ? 1.0 : cut / a;
        }
        double slope = 0, intercept = 0;
        wls(x, y, w, opts.fitIntercept, slope, intercept);
        const double change =
            std::max(std::abs(slope - r.slope), std::abs(intercept - r.intercept));
        r.slope = slope;
        r.intercept = intercept;
        r.iterations = iter;
        if (change <= opts.tolerance) { r.converged = true; break; }
    }
    residualsOf(r.slope, r.intercept);
    r.residuals = resid;
    r.weights.resize(n);
    double ss = 0.0, sa = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double a = std::abs(resid[i]);
        r.weights[i] = a <= cut ? 1.0 : cut / a;
        if (r.weights[i] < 1.0) r.downweightedIndices.push_back(static_cast<int>(i));
        ss += resid[i] * resid[i];
        sa += a;
    }
    r.rmse = std::sqrt(ss / static_cast<double>(n));
    r.mae = sa / static_cast<double>(n);
    const double yMean =
        std::accumulate(y.begin(), y.end(), 0.0) / static_cast<double>(n);
    double sst = 0.0;
    for (double v : y) sst += (v - yMean) * (v - yMean);
    r.rSquared = sst > 0.0 ? 1.0 - ss / sst : 0.0;
    if (!r.converged)
        r.warnings.push_back("IRLS did not converge within maxIterations");
    if (r.downweightedIndices.size() > n / 2)
        r.warnings.push_back(
            "over half the points are down-weighted; the line may be "
            "fitting a minority -- check delta/scale");
    r.valid = true;
    return r;
}

std::string HuberReport::describe() const {
    if (!valid) return "huber: invalid (" + error + ")";
    return "huber: slope=" + fmt(slope) + " intercept=" + fmt(intercept) +
           " (ols " + fmt(olsSlope) + "/" + fmt(olsIntercept) + ")" +
           " scale=" + fmt(scale) +
           " downweighted=" + std::to_string(downweightedIndices.size()) +
           " iters=" + std::to_string(iterations) + joinWarnings(warnings);
}

// --------------------------------------------------------------------- GARCH
GarchReport analyzeGarch(const std::vector<double>& series,
                         const GarchOptions& opts) {
    GarchReport r;
    const std::size_t n = series.size();
    if (n == 0 || n > 1000000) { r.error = "series must have 1..1000000 points"; return r; }
    if (!finite(opts.omega) || opts.omega <= 0.0) { r.error = "omega must be > 0"; return r; }
    if (!finite(opts.alpha) || opts.alpha < 0.0) { r.error = "alpha must be >= 0"; return r; }
    if (!finite(opts.beta) || opts.beta < 0.0) { r.error = "beta must be >= 0"; return r; }
    if (!finite(opts.mean)) { r.error = "mean must be finite"; return r; }
    if (opts.forecastHorizon < 0 || opts.forecastHorizon > 1000) {
        r.error = "forecastHorizon must be in 0..1000";
        return r;
    }
    if (!allFinite(series)) { r.error = "non-finite input"; return r; }
    r.persistence = opts.alpha + opts.beta;
    r.stationary = r.persistence < 1.0;
    if (r.stationary) {
        r.unconditionalVariance = opts.omega / (1.0 - r.persistence);
        r.halfLife = r.persistence == 0.0
                         ? 0.0
                         : std::log(0.5) / std::log(r.persistence);
    } else {
        r.warnings.push_back(
            "alpha + beta >= 1: variance shocks never decay (IGARCH/"
            "explosive); no unconditional variance");
    }
    double var = 0.0;
    if (opts.initialVariance > 0.0 && finite(opts.initialVariance)) {
        var = opts.initialVariance;
    } else if (r.stationary) {
        var = r.unconditionalVariance;
    } else {
        double ss = 0.0;
        for (double v : series) ss += (v - opts.mean) * (v - opts.mean);
        var = ss / static_cast<double>(n);
        if (var <= 0.0) var = opts.omega;
        r.warnings.push_back("initial variance set to the sample variance");
    }
    r.variances.resize(n);
    r.stdDevs.resize(n);
    r.standardized.resize(n);
    constexpr double kLog2Pi = 1.83787706640934548356;
    double ll = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double e = series[i] - opts.mean;
        r.variances[i] = var;
        r.stdDevs[i] = std::sqrt(var);
        r.standardized[i] = e / r.stdDevs[i];
        ll += -0.5 * (kLog2Pi + std::log(var) + e * e / var);
        if (r.stdDevs[i] > r.maxStdDev) {
            r.maxStdDev = r.stdDevs[i];
            r.maxStdDevIndex = static_cast<int>(i);
        }
        if (std::abs(r.standardized[i]) > 4.0) ++r.extremeCount;
        var = opts.omega + opts.alpha * e * e + opts.beta * var;
    }
    r.logLikelihood = ll;
    // Forecast: `var` is now E[variance] one step past the data; the
    // term structure then mean-reverts at rate alpha+beta.
    double f = var;
    for (int h = 0; h < opts.forecastHorizon; ++h) {
        r.forecastVariances.push_back(f);
        f = opts.omega + r.persistence * f;
    }
    if (n >= 4) {
        double m2 = 0.0, m4 = 0.0;
        for (double z : r.standardized) {
            m2 += z * z;
            m4 += z * z * z * z;
        }
        m2 /= static_cast<double>(n);
        m4 /= static_cast<double>(n);
        r.standardizedKurtosis = m2 > 0.0 ? m4 / (m2 * m2) - 3.0 : 0.0;
        if (r.standardizedKurtosis > 3.0)
            r.warnings.push_back(
                "standardized residuals are heavy-tailed (excess "
                "kurtosis > 3); Gaussian GARCH understates extremes");
    }
    r.valid = true;
    return r;
}

std::string GarchReport::describe() const {
    if (!valid) return "garch: invalid (" + error + ")";
    return "garch: n=" + std::to_string(variances.size()) +
           " persistence=" + fmt(persistence) +
           " logLik=" + fmt(logLikelihood, 1) +
           " maxStdDev=" + fmt(maxStdDev) +
           " halfLife=" + fmt(halfLife, 1) + joinWarnings(warnings);
}

// --------------------------------------------------------------- Bloom filter
BloomFilter::BloomFilter(const BloomOptions& opts) {
    if (opts.bits > 0) {
        bits_ = opts.bits;
    } else {
        if (opts.expectedItems < 1 || !finite(opts.targetFpr) ||
            opts.targetFpr <= 0.0 || opts.targetFpr >= 1.0)
            return;  // invalid: bits_ stays 0
        const double ln2 = std::log(2.0);
        const double m = -static_cast<double>(opts.expectedItems) *
                         std::log(opts.targetFpr) / (ln2 * ln2);
        bits_ = static_cast<std::size_t>(std::ceil(m));
    }
    if (bits_ == 0 || bits_ > (std::size_t{64} << 20)) {  // 64M-bit cap
        bits_ = 0;
        return;
    }
    if (opts.hashCount > 0) {
        hashCount_ = opts.hashCount;
    } else if (opts.expectedItems >= 1) {
        const double k = static_cast<double>(bits_) /
                         static_cast<double>(opts.expectedItems) * std::log(2.0);
        hashCount_ = std::max(1, static_cast<int>(std::llround(k)));
    } else {
        hashCount_ = 7;
    }
    if (hashCount_ > 64) hashCount_ = 64;
    words_.assign((bits_ + 63) / 64, 0);
}

namespace {
void bloomHashes(const std::string& key, std::uint64_t& h1, std::uint64_t& h2) {
    std::uint64_t h = 1469598103934665603ULL;  // FNV-1a offset basis
    for (unsigned char c : key) {
        h ^= c;
        h *= 1099511628211ULL;  // FNV prime
    }
    h1 = h;
    Rng rng(h);
    h2 = rng.next() | 1ULL;  // odd step for double hashing
}
}  // namespace

bool BloomFilter::insert(const std::string& key) {
    if (!valid()) return false;
    std::uint64_t h1, h2;
    bloomHashes(key, h1, h2);
    for (int i = 0; i < hashCount_; ++i) {
        const std::size_t pos = static_cast<std::size_t>(
            (h1 + static_cast<std::uint64_t>(i) * h2) % bits_);
        words_[pos / 64] |= std::uint64_t{1} << (pos % 64);
    }
    ++insertCalls_;
    return true;
}

bool BloomFilter::contains(const std::string& key) const {
    if (!valid()) return false;
    std::uint64_t h1, h2;
    bloomHashes(key, h1, h2);
    for (int i = 0; i < hashCount_; ++i) {
        const std::size_t pos = static_cast<std::size_t>(
            (h1 + static_cast<std::uint64_t>(i) * h2) % bits_);
        if (!(words_[pos / 64] & (std::uint64_t{1} << (pos % 64))))
            return false;
    }
    return true;
}

bool BloomFilter::merge(const BloomFilter& other) {
    if (!valid() || !other.valid() || bits_ != other.bits_ ||
        hashCount_ != other.hashCount_)
        return false;
    for (std::size_t i = 0; i < words_.size(); ++i) words_[i] |= other.words_[i];
    insertCalls_ += other.insertCalls_;
    return true;
}

std::size_t BloomFilter::setBits() const {
    std::size_t total = 0;
    for (std::uint64_t w : words_)
        total += static_cast<std::size_t>(std::popcount(w));
    return total;
}

double BloomFilter::fillRatio() const {
    return valid() ? static_cast<double>(setBits()) /
                         static_cast<double>(bits_)
                   : 0.0;
}

double BloomFilter::estimatedFpr() const {
    if (!valid()) return 1.0;
    const double base = 1.0 - std::exp(-static_cast<double>(hashCount_) *
                                       static_cast<double>(insertCalls_) /
                                       static_cast<double>(bits_));
    return std::pow(base, hashCount_);
}

double BloomFilter::estimatedItems() const {
    if (!valid()) return 0.0;
    const double fill = fillRatio();
    if (fill >= 1.0) return kInf;
    return -static_cast<double>(bits_) / static_cast<double>(hashCount_) *
           std::log(1.0 - fill);
}

std::string BloomFilter::describe() const {
    if (!valid()) return "bloom: invalid";
    return "bloom: bits=" + std::to_string(bits_) +
           " k=" + std::to_string(hashCount_) +
           " inserts=" + std::to_string(insertCalls_) +
           " fill=" + fmt(fillRatio()) +
           " estFpr=" + fmt(estimatedFpr(), 4) +
           " estItems=" + fmt(estimatedItems(), 0);
}

// --------------------------------------------------------- reservoir sampling
ReservoirReport reservoirSampleIndices(long long streamSize, int capacity,
                                       std::uint64_t seed) {
    ReservoirReport r;
    r.streamSize = streamSize;
    r.capacity = capacity;
    if (streamSize < 0 || streamSize > 100000000LL) {
        r.error = "streamSize must be in 0..100000000";
        return r;
    }
    if (capacity < 1 || capacity > 1000000) {
        r.error = "capacity must be in 1..1000000";
        return r;
    }
    Rng rng(seed);
    for (long long i = 0; i < streamSize; ++i) {
        if (static_cast<long long>(r.indices.size()) < capacity) {
            r.indices.push_back(i);
        } else {
            // Item i enters with probability capacity/(i+1).
            const std::uint64_t j =
                rng.bounded(static_cast<std::uint64_t>(i + 1));
            if (j < static_cast<std::uint64_t>(capacity))
                r.indices[static_cast<std::size_t>(j)] = i;
        }
    }
    r.sortedIndices = r.indices;
    std::sort(r.sortedIndices.begin(), r.sortedIndices.end());
    r.inclusionProbability =
        streamSize > 0
            ? std::min(1.0, static_cast<double>(capacity) /
                                static_cast<double>(streamSize))
            : 0.0;
    if (capacity >= streamSize && streamSize > 0)
        r.warnings.push_back("capacity >= stream size; the sample is the whole stream");
    if (streamSize == 0) r.warnings.push_back("empty stream; empty sample");
    r.valid = true;
    return r;
}

ReservoirReport weightedReservoirIndices(const std::vector<double>& weights,
                                         int capacity, std::uint64_t seed) {
    ReservoirReport r;
    r.streamSize = static_cast<long long>(weights.size());
    r.capacity = capacity;
    if (weights.size() > 1000000) { r.error = "weights capped at 1000000"; return r; }
    if (capacity < 1 || capacity > 1000000) {
        r.error = "capacity must be in 1..1000000";
        return r;
    }
    for (double w : weights) {
        if (!finite(w) || w <= 0.0) {
            r.error = "weights must be > 0 and finite";
            return r;
        }
    }
    Rng rng(seed);
    // Min-heap of (key, index); keep the capacity largest keys.
    using Node = std::pair<double, long long>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> heap;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        const double key = std::pow(rng.uniformOpen(), 1.0 / weights[i]);
        if (static_cast<int>(heap.size()) < capacity) {
            heap.emplace(key, static_cast<long long>(i));
        } else if (key > heap.top().first) {
            heap.pop();
            heap.emplace(key, static_cast<long long>(i));
        }
    }
    while (!heap.empty()) {
        r.indices.push_back(heap.top().second);
        heap.pop();
    }
    std::reverse(r.indices.begin(), r.indices.end());  // largest key first
    r.sortedIndices = r.indices;
    std::sort(r.sortedIndices.begin(), r.sortedIndices.end());
    if (capacity >= static_cast<int>(weights.size()) && !weights.empty())
        r.warnings.push_back("capacity >= stream size; the sample is the whole stream");
    if (weights.empty()) r.warnings.push_back("empty stream; empty sample");
    r.valid = true;
    return r;
}

std::string ReservoirReport::describe() const {
    if (!valid) return "reservoir: invalid (" + error + ")";
    return "reservoir: stream=" + std::to_string(streamSize) +
           " capacity=" + std::to_string(capacity) +
           " sampled=" + std::to_string(indices.size()) +
           (inclusionProbability >= 0.0
                ? " inclusion=" + fmt(inclusionProbability, 4)
                : " weighted") +
           joinWarnings(warnings);
}

// ------------------------------------------------------------- stable matching
MatchingReport stableMatching(
    const std::vector<std::vector<int>>& proposerPrefs,
    const std::vector<std::vector<int>>& receiverPrefs) {
    MatchingReport r;
    const std::size_t np = proposerPrefs.size();
    const std::size_t nr = receiverPrefs.size();
    if (np > 2000 || nr > 2000) { r.error = "each side capped at 2000"; return r; }
    auto validate = [](const std::vector<std::vector<int>>& prefs,
                       std::size_t otherSide, const char* who) -> std::string {
        for (const auto& list : prefs) {
            std::set<int> seen;
            for (int v : list) {
                if (v < 0 || static_cast<std::size_t>(v) >= otherSide)
                    return std::string(who) + " preference index out of range";
                if (!seen.insert(v).second)
                    return std::string(who) + " preference list has a duplicate";
            }
        }
        return {};
    };
    if (std::string e = validate(proposerPrefs, nr, "proposer"); !e.empty()) {
        r.error = e;
        return r;
    }
    if (std::string e = validate(receiverPrefs, np, "receiver"); !e.empty()) {
        r.error = e;
        return r;
    }
    // receiverRank[rec][prop]: position in rec's list, or -1 unacceptable.
    std::vector<std::vector<int>> receiverRank(
        nr, std::vector<int>(np, -1));
    for (std::size_t rec = 0; rec < nr; ++rec)
        for (std::size_t pos = 0; pos < receiverPrefs[rec].size(); ++pos)
            receiverRank[rec][static_cast<std::size_t>(receiverPrefs[rec][pos])] =
                static_cast<int>(pos);
    r.proposerMatch.assign(np, -1);
    r.receiverMatch.assign(nr, -1);
    std::vector<std::size_t> nextProposal(np, 0);
    std::queue<int> freeProposers;
    for (std::size_t p = 0; p < np; ++p)
        if (!proposerPrefs[p].empty()) freeProposers.push(static_cast<int>(p));
    while (!freeProposers.empty()) {
        const int p = freeProposers.front();
        freeProposers.pop();
        if (r.proposerMatch[static_cast<std::size_t>(p)] != -1) continue;
        if (nextProposal[static_cast<std::size_t>(p)] >=
            proposerPrefs[static_cast<std::size_t>(p)].size())
            continue;  // exhausted: stays unmatched
        const int rec = proposerPrefs[static_cast<std::size_t>(p)]
                                     [nextProposal[static_cast<std::size_t>(p)]++];
        ++r.proposals;
        const int rank = receiverRank[static_cast<std::size_t>(rec)]
                                     [static_cast<std::size_t>(p)];
        const int current = r.receiverMatch[static_cast<std::size_t>(rec)];
        if (rank < 0) {
            // Unacceptable to the receiver: rejected outright.
            if (nextProposal[static_cast<std::size_t>(p)] <
                proposerPrefs[static_cast<std::size_t>(p)].size())
                freeProposers.push(p);
        } else if (current == -1) {
            r.receiverMatch[static_cast<std::size_t>(rec)] = p;
            r.proposerMatch[static_cast<std::size_t>(p)] = rec;
        } else if (rank < receiverRank[static_cast<std::size_t>(rec)]
                                      [static_cast<std::size_t>(current)]) {
            r.proposerMatch[static_cast<std::size_t>(current)] = -1;
            r.receiverMatch[static_cast<std::size_t>(rec)] = p;
            r.proposerMatch[static_cast<std::size_t>(p)] = rec;
            if (nextProposal[static_cast<std::size_t>(current)] <
                proposerPrefs[static_cast<std::size_t>(current)].size())
                freeProposers.push(current);
        } else {
            if (nextProposal[static_cast<std::size_t>(p)] <
                proposerPrefs[static_cast<std::size_t>(p)].size())
                freeProposers.push(p);
        }
    }
    for (std::size_t p = 0; p < np; ++p) {
        if (r.proposerMatch[p] >= 0) ++r.matchedPairs;
        else r.unmatchedProposers.push_back(static_cast<int>(p));
    }
    for (std::size_t rec = 0; rec < nr; ++rec)
        if (r.receiverMatch[rec] < 0)
            r.unmatchedReceivers.push_back(static_cast<int>(rec));
    // Blocking-pair scan (the stability proof, not just the claim).
    // proposerRank[p][rec] likewise; unlisted = unacceptable = +inf rank
    // but such a pair can never block because p would not defect to an
    // unacceptable receiver.
    std::vector<std::vector<int>> proposerRank(
        np, std::vector<int>(nr, -1));
    for (std::size_t p = 0; p < np; ++p)
        for (std::size_t pos = 0; pos < proposerPrefs[p].size(); ++pos)
            proposerRank[p][static_cast<std::size_t>(proposerPrefs[p][pos])] =
                static_cast<int>(pos);
    for (std::size_t p = 0; p < np; ++p) {
        const int myRec = r.proposerMatch[p];
        const int myRank = myRec >= 0 ? proposerRank[p][static_cast<std::size_t>(myRec)]
                                      : std::numeric_limits<int>::max();
        for (std::size_t rec = 0; rec < nr; ++rec) {
            if (static_cast<int>(rec) == myRec) continue;
            const int pRank = proposerRank[p][rec];
            if (pRank < 0 || pRank >= myRank) continue;  // p not interested
            const int recRank = receiverRank[rec][p];
            if (recRank < 0) continue;  // p unacceptable to rec
            const int recPartner = r.receiverMatch[rec];
            const int recPartnerRank =
                recPartner >= 0
                    ? receiverRank[rec][static_cast<std::size_t>(recPartner)]
                    : std::numeric_limits<int>::max();
            if (recRank < recPartnerRank)
                r.blockingPairs.emplace_back(static_cast<int>(p),
                                             static_cast<int>(rec));
        }
    }
    r.stable = r.blockingPairs.empty();
    if (np != nr)
        r.warnings.push_back("unequal sides; the larger side leaves unmatched members");
    bool incomplete = false;
    for (auto& l : proposerPrefs) if (l.size() < nr) incomplete = true;
    for (auto& l : receiverPrefs) if (l.size() < np) incomplete = true;
    if (incomplete)
        r.warnings.push_back(
            "incomplete preference lists; unlisted partners are treated "
            "as unacceptable");
    r.valid = true;
    return r;
}

std::string MatchingReport::describe() const {
    if (!valid) return "matching: invalid (" + error + ")";
    return "matching: pairs=" + std::to_string(matchedPairs) +
           " proposals=" + std::to_string(proposals) +
           " stable=" + (stable ? "yes" : "no") +
           " blocking=" + std::to_string(blockingPairs.size()) +
           joinWarnings(warnings);
}

}  // namespace lumen::play19

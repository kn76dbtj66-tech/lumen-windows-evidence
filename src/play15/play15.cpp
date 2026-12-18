// LUMEN play15 implementation. Pure functions, demo-mode safe.
#include "lumen/play15/play15.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::play15 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kInf = std::numeric_limits<double>::infinity();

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

struct TraceBundle {
    std::vector<ValueMap> states;
    ParamUniverse universe;
    std::vector<double> trace;
    bool fallback = false;
};

TraceBundle bundleOf(const Sequence& seq) {
    TraceBundle b;
    b.states = settledStates(seq);
    b.universe = universeOf(b.states);
    b.trace = intensityTrace(b.states, b.universe, b.fallback);
    return b;
}

const char* kFallbackWarn =
    "no intensity parameters; trace is the mean over all parameters";

double medianOf(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    std::size_t m = v.size() / 2;
    return v.size() % 2 ? v[m] : 0.5 * (v[m - 1] + v[m]);
}

}  // namespace

// ------------------------------------------------------------ Haar wavelet
namespace {

// Forward orthonormal Haar: returns approx + details finest-first.
void haarForward(std::vector<double> cur, int levels,
                 std::vector<double>& approx,
                 std::vector<std::vector<double>>& details) {
    const double inv = 1.0 / std::sqrt(2.0);
    details.clear();
    for (int lev = 0; lev < levels; ++lev) {
        std::vector<double> next(cur.size() / 2), det(cur.size() / 2);
        for (std::size_t i = 0; i < next.size(); ++i) {
            next[i] = (cur[2 * i] + cur[2 * i + 1]) * inv;
            det[i] = (cur[2 * i] - cur[2 * i + 1]) * inv;
        }
        details.push_back(std::move(det));
        cur = std::move(next);
    }
    approx = std::move(cur);
}

std::vector<double> haarInverse(std::vector<double> cur,
                                const std::vector<std::vector<double>>& details) {
    const double inv = 1.0 / std::sqrt(2.0);
    for (int lev = static_cast<int>(details.size()) - 1; lev >= 0; --lev) {
        const auto& det = details[static_cast<std::size_t>(lev)];
        std::vector<double> next(cur.size() * 2);
        for (std::size_t i = 0; i < cur.size(); ++i) {
            next[2 * i] = (cur[i] + det[i]) * inv;
            next[2 * i + 1] = (cur[i] - det[i]) * inv;
        }
        cur = std::move(next);
    }
    return cur;
}

}  // namespace

WaveletReport analyzeWavelet(const Sequence& seq, const WaveletOptions& opts) {
    WaveletReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (opts.levels < 0) { r.error = "levels must be >= 0"; return r; }
    if (opts.threshold != -1.0 && (!finite(opts.threshold) || opts.threshold < 0)) {
        r.error = "threshold must be >= 0 or -1 (universal)";
        return r;
    }
    TraceBundle b = bundleOf(seq);
    r.trace = b.trace;
    if (b.fallback) r.warnings.push_back(kFallbackWarn);
    const int n = static_cast<int>(r.trace.size());
    int padded = 1;
    while (padded < n) padded *= 2;
    r.paddedLength = padded;
    if (padded != n)
        r.warnings.push_back("trace padded from " + std::to_string(n) + " to " +
                             std::to_string(padded) +
                             " by repeating the last value");
    int maxLevels = 0;
    while ((1 << (maxLevels + 1)) <= padded) ++maxLevels;
    int levels = opts.levels == 0 ? maxLevels : opts.levels;
    if (levels > maxLevels) {
        r.error = "levels exceeds log2(paddedLength)";
        return r;
    }
    if (opts.keepTopK < -1 || opts.keepTopK > padded) {
        r.error = "keepTopK must be -1 or in [0, paddedLength]";
        return r;
    }
    r.levelsUsed = levels;
    std::vector<double> signal = r.trace;
    signal.resize(static_cast<std::size_t>(padded), r.trace.back());
    for (double v : signal) r.totalEnergy += v * v;

    haarForward(signal, levels, r.approx, r.details);
    for (double v : r.approx) r.approxEnergy += v * v;
    double detailTotal = 0.0;
    for (auto& d : r.details) {
        double e = 0.0;
        for (double v : d) e += v * v;
        r.detailEnergy.push_back(e);
        detailTotal += e;
    }
    r.detailEnergyFraction =
        r.totalEnergy > 0 ? detailTotal / r.totalEnergy : 0.0;

    // Untouched inverse: measured reconstruction error (Parseval twin).
    std::vector<double> recon = haarInverse(r.approx, r.details);
    for (int i = 0; i < padded; ++i)
        r.reconstructionMaxError = std::max(
            r.reconstructionMaxError,
            std::abs(recon[static_cast<std::size_t>(i)] -
                     signal[static_cast<std::size_t>(i)]));

    // Denoising: MAD sigma from the finest detail scale.
    if (!r.details.empty() && !r.details[0].empty()) {
        std::vector<double> absDet;
        for (double v : r.details[0]) absDet.push_back(std::abs(v));
        r.sigmaEstimate = medianOf(absDet) / 0.6745;
    }
    r.thresholdUsed = opts.threshold >= 0
                          ? opts.threshold
                          : (padded > 1 ? r.sigmaEstimate *
                                              std::sqrt(2.0 * std::log(
                                                            static_cast<double>(padded)))
                                        : 0.0);
    auto thresholded = r.details;
    for (auto& d : thresholded)
        for (double& v : d) {
            if (opts.softThreshold)
                v = std::copysign(std::max(0.0, std::abs(v) - r.thresholdUsed), v);
            else if (std::abs(v) <= r.thresholdUsed)
                v = 0.0;
        }
    std::vector<double> den = haarInverse(r.approx, thresholded);
    r.denoised.assign(den.begin(), den.begin() + n);

    if (opts.keepTopK >= 0) {
        r.topKKept = opts.keepTopK;
        // Flatten coefficients with addresses, keep largest |.|.
        struct Coef { double mag; int kind; std::size_t i; };  // kind -1 approx
        std::vector<Coef> coefs;
        for (std::size_t i = 0; i < r.approx.size(); ++i)
            coefs.push_back({std::abs(r.approx[i]), -1, i});
        for (std::size_t lev = 0; lev < r.details.size(); ++lev)
            for (std::size_t i = 0; i < r.details[lev].size(); ++i)
                coefs.push_back({std::abs(r.details[lev][i]),
                                 static_cast<int>(lev), i});
        std::vector<Coef> ranked = coefs;
        std::sort(ranked.begin(), ranked.end(), [](const Coef& x, const Coef& y) {
            if (x.mag != y.mag) return x.mag > y.mag;
            if (x.kind != y.kind) return x.kind < y.kind;
            return x.i < y.i;
        });
        std::vector<double> approxK(r.approx.size(), 0.0);
        std::vector<std::vector<double>> detailsK = r.details;
        for (auto& d : detailsK) std::fill(d.begin(), d.end(), 0.0);
        double keptEnergy = 0.0;
        for (int k = 0; k < opts.keepTopK; ++k) {
            const Coef& c = ranked[static_cast<std::size_t>(k)];
            keptEnergy += c.mag * c.mag;
            if (c.kind < 0) approxK[c.i] = r.approx[c.i];
            else detailsK[static_cast<std::size_t>(c.kind)][c.i] =
                     r.details[static_cast<std::size_t>(c.kind)][c.i];
        }
        std::vector<double> recK = haarInverse(approxK, detailsK);
        r.topKReconstruction.assign(recK.begin(), recK.begin() + n);
        for (int i = 0; i < n; ++i)
            r.topKMaxError = std::max(
                r.topKMaxError,
                std::abs(recK[static_cast<std::size_t>(i)] -
                         r.trace[static_cast<std::size_t>(i)]));
        r.topKEnergyFraction =
            r.totalEnergy > 0 ? keptEnergy / r.totalEnergy : 0.0;
    }
    if (r.totalEnergy == 0.0)
        r.warnings.push_back("trace is identically zero; no energy at any scale");
    r.valid = true;
    return r;
}

std::string WaveletReport::describe() const {
    if (!valid) return "wavelet: invalid (" + error + ")";
    std::string s = "wavelet: cues=" + std::to_string(trace.size()) +
                    " padded=" + std::to_string(paddedLength) +
                    " levels=" + std::to_string(levelsUsed) +
                    " detailEnergy=" + fmt(detailEnergyFraction * 100.0, 1) +
                    "% sigma=" + fmt(sigmaEstimate, 4) +
                    " threshold=" + fmt(thresholdUsed, 4) +
                    " reconErr=" + fmt(reconstructionMaxError, 9);
    if (topKKept >= 0)
        s += " topK=" + std::to_string(topKKept) + " energy=" +
             fmt(topKEnergyFraction * 100.0, 1) + "% maxErr=" +
             fmt(topKMaxError, 4);
    return s + joinWarnings(warnings);
}

// ------------------------------------------------------------- changepoints
ChangepointReport detectChangepoints(const Sequence& seq,
                                     const ChangepointOptions& opts) {
    ChangepointReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    const int n = static_cast<int>(seq.cues.size());
    if (n > 1000) { r.error = "changepoint DP capped at 1000 cues"; return r; }
    if (opts.minSegmentLength < 1) { r.error = "minSegmentLength must be >= 1"; return r; }
    if (opts.maxSegments < 0) { r.error = "maxSegments must be >= 0"; return r; }
    if (opts.penaltyPerSegment != -1.0 &&
        (!finite(opts.penaltyPerSegment) || opts.penaltyPerSegment < 0)) {
        r.error = "penaltyPerSegment must be >= 0 or -1 (automatic)";
        return r;
    }
    TraceBundle b = bundleOf(seq);
    if (b.fallback) r.warnings.push_back(kFallbackWarn);
    const auto& ids = b.universe.ids;
    const int d = static_cast<int>(ids.size());
    r.dimensions = d;
    if (static_cast<double>(n) * n * std::max(1, d) > 2.0e8) {
        r.error = "changepoint DP work cap exceeded (cues^2 * params)";
        return r;
    }
    if (d == 0) {
        r.warnings.push_back("no parameters stored; single empty segment");
        ChangepointSegment seg;
        seg.startIndex = 0; seg.endIndex = n - 1;
        seg.startCue = seq.cues.front().number;
        seg.endCue = seq.cues.back().number;
        r.segments.push_back(seg);
        r.valid = true;
        return r;
    }
    // Flat data matrix + prefix sums for O(d) segment SSE.
    std::vector<double> x(static_cast<std::size_t>(n * d));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < d; ++j)
            x[static_cast<std::size_t>(i * d + j)] =
                valueOf(b.states[static_cast<std::size_t>(i)],
                        ids[static_cast<std::size_t>(j)]);
    std::vector<double> pref(static_cast<std::size_t>((n + 1) * d), 0.0);
    std::vector<double> prefSq(static_cast<std::size_t>(n + 1), 0.0);
    for (int i = 0; i < n; ++i) {
        double sq = 0.0;
        for (int j = 0; j < d; ++j) {
            double v = x[static_cast<std::size_t>(i * d + j)];
            pref[static_cast<std::size_t>((i + 1) * d + j)] =
                pref[static_cast<std::size_t>(i * d + j)] + v;
            sq += v * v;
        }
        prefSq[static_cast<std::size_t>(i + 1)] =
            prefSq[static_cast<std::size_t>(i)] + sq;
    }
    auto segCost = [&](int a, int bb) {  // [a, bb)
        double len = static_cast<double>(bb - a);
        double cost = prefSq[static_cast<std::size_t>(bb)] -
                      prefSq[static_cast<std::size_t>(a)];
        const double* pa = &pref[static_cast<std::size_t>(a * d)];
        const double* pb = &pref[static_cast<std::size_t>(bb * d)];
        for (int j = 0; j < d; ++j) {
            double sum = pb[j] - pa[j];
            cost -= sum * sum / len;
        }
        return std::max(0.0, cost);
    };
    r.singleSegmentSse = segCost(0, n);

    // Robust noise scale from first differences (median per-dim mean
    // squared step / 2): jumps inflate only a few steps, the median
    // ignores them.
    if (n >= 2) {
        std::vector<double> steps;
        for (int i = 1; i < n; ++i) {
            double sq = 0.0;
            for (int j = 0; j < d; ++j) {
                double dv = x[static_cast<std::size_t>(i * d + j)] -
                            x[static_cast<std::size_t>((i - 1) * d + j)];
                sq += dv * dv;
            }
            steps.push_back(sq / static_cast<double>(d));
        }
        r.sigma2Estimate = medianOf(steps) / 2.0;
    }
    r.penaltyUsed = opts.penaltyPerSegment >= 0
                        ? opts.penaltyPerSegment
                        : static_cast<double>(d) *
                              std::log(static_cast<double>(std::max(2, n))) *
                              r.sigma2Estimate;
    if (opts.penaltyPerSegment < 0 && r.sigma2Estimate == 0.0)
        r.warnings.push_back(
            "automatic penalty is zero (median step is zero); every "
            "distinct look becomes its own segment -- set a penalty");

    const int minLen = std::min(opts.minSegmentLength, n);
    if (opts.minSegmentLength > n)
        r.warnings.push_back("minSegmentLength exceeds cue count; clamped");
    const int maxSegByLen = std::max(1, n / minLen);
    const int maxSeg = opts.maxSegments == 0
                           ? maxSegByLen
                           : std::min(opts.maxSegments, maxSegByLen);

    // DP over (segments used, cues covered). Unlimited case still runs
    // this table but bounded by maxSegByLen; n<=1000 keeps it honest.
    // To avoid O(n^3) when minLen==1 and unlimited, use the classic
    // penalised 1-D DP there (penalty already prices each segment).
    std::vector<int> bounds;  // segment start indices, plus final n
    if (opts.maxSegments == 0) {
        std::vector<double> dp(static_cast<std::size_t>(n + 1), kInf);
        std::vector<int> prev(static_cast<std::size_t>(n + 1), -1);
        dp[0] = 0.0;
        for (int i = minLen; i <= n; ++i) {
            // Last segment [j, i); whole-stack segment always allowed
            // even if shorter than minLen (n < minLen was clamped).
            for (int j = 0; j + minLen <= i; ++j) {
                if (dp[static_cast<std::size_t>(j)] == kInf) continue;
                if (j != 0 && j < minLen) continue;
                double cand = dp[static_cast<std::size_t>(j)] + segCost(j, i) +
                              r.penaltyUsed;
                if (cand < dp[static_cast<std::size_t>(i)] - 1e-12) {
                    dp[static_cast<std::size_t>(i)] = cand;
                    prev[static_cast<std::size_t>(i)] = j;
                }
            }
        }
        if (prev[static_cast<std::size_t>(n)] < 0 && n >= minLen) {
            // Only reachable if n not tileable by minLen segments and
            // single segment disallowed by loop bounds; fall back.
            bounds = {0, n};
        } else {
            std::vector<int> rev;
            for (int i = n; i > 0;) {
                rev.push_back(i);
                i = prev[static_cast<std::size_t>(i)];
                if (i < 0) break;
            }
            rev.push_back(0);
            bounds.assign(rev.rbegin(), rev.rend());
        }
        r.objective = dp[static_cast<std::size_t>(n)];
    } else {
        // dp[k][i], parent[k][i]
        std::vector<std::vector<double>> dp(
            static_cast<std::size_t>(maxSeg + 1),
            std::vector<double>(static_cast<std::size_t>(n + 1), kInf));
        std::vector<std::vector<int>> par(
            static_cast<std::size_t>(maxSeg + 1),
            std::vector<int>(static_cast<std::size_t>(n + 1), -1));
        dp[0][0] = 0.0;
        for (int k = 1; k <= maxSeg; ++k)
            for (int i = k * minLen; i <= n; ++i)
                for (int j = (k - 1) * minLen; j + minLen <= i; ++j) {
                    if (dp[static_cast<std::size_t>(k - 1)][static_cast<std::size_t>(j)] == kInf)
                        continue;
                    double cand =
                        dp[static_cast<std::size_t>(k - 1)][static_cast<std::size_t>(j)] +
                        segCost(j, i) + r.penaltyUsed;
                    if (cand < dp[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] - 1e-12) {
                        dp[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] = cand;
                        par[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] = j;
                    }
                }
        int bestK = -1;
        double best = kInf;
        for (int k = 1; k <= maxSeg; ++k)
            if (dp[static_cast<std::size_t>(k)][static_cast<std::size_t>(n)] < best - 1e-12) {
                best = dp[static_cast<std::size_t>(k)][static_cast<std::size_t>(n)];
                bestK = k;
            }
        if (bestK < 0) { bounds = {0, n}; r.objective = r.singleSegmentSse + r.penaltyUsed; }
        else {
            r.objective = best;
            std::vector<int> rev;
            int i = n;
            for (int k = bestK; k >= 1; --k) {
                rev.push_back(i);
                i = par[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)];
            }
            rev.push_back(0);
            bounds.assign(rev.rbegin(), rev.rend());
        }
    }
    if (bounds.size() < 2) bounds = {0, n};
    for (std::size_t s = 0; s + 1 < bounds.size(); ++s) {
        int a = bounds[s], bb = bounds[s + 1];
        ChangepointSegment seg;
        seg.startIndex = a;
        seg.endIndex = bb - 1;
        seg.startCue = seq.cues[static_cast<std::size_t>(a)].number;
        seg.endCue = seq.cues[static_cast<std::size_t>(bb - 1)].number;
        seg.sse = segCost(a, bb);
        double sum = 0.0;
        for (int i = a; i < bb; ++i) sum += b.trace[static_cast<std::size_t>(i)];
        seg.meanIntensity = sum / static_cast<double>(bb - a);
        r.totalSse += seg.sse;
        if (s > 0) r.changepointCues.push_back(seg.startCue);
        r.segments.push_back(seg);
    }
    if (!finite(r.objective))
        r.objective = r.totalSse +
                      r.penaltyUsed * static_cast<double>(r.segments.size());
    r.sseReductionFraction =
        r.singleSegmentSse > 0
            ? 1.0 - r.totalSse / r.singleSegmentSse
            : 0.0;
    if (r.segments.size() == 1)
        r.warnings.push_back("no changepoint clears the penalty; one regime");
    r.valid = true;
    return r;
}

std::string ChangepointReport::describe() const {
    if (!valid) return "changepoints: invalid (" + error + ")";
    std::string s = "changepoints: segments=" +
                    std::to_string(segments.size()) + " at cues";
    for (double c : changepointCues) s += " " + cueFmt(c);
    s += " sseReduction=" + fmt(sseReductionFraction * 100.0, 1) +
         "% penalty=" + fmt(penaltyUsed, 4);
    return s + joinWarnings(warnings);
}

// --------------------------------------------------------- cross-correlation
CrossCorrReport analyzeCrossCorrelation(const Sequence& a, const Sequence& b,
                                        const CrossCorrOptions& opts) {
    CrossCorrReport r;
    if (std::string e = validateSeq(a); !e.empty()) { r.error = "A: " + e; return r; }
    if (std::string e = validateSeq(b); !e.empty()) { r.error = "B: " + e; return r; }
    if (opts.maxLag < 0) { r.error = "maxLag must be >= 0"; return r; }
    TraceBundle ba = bundleOf(a), bb = bundleOf(b);
    r.traceA = ba.trace;
    r.traceB = bb.trace;
    if (ba.fallback || bb.fallback) r.warnings.push_back(kFallbackWarn);
    const int n = static_cast<int>(r.traceA.size());
    const int m = static_cast<int>(r.traceB.size());
    if (n < 2 || m < 2) { r.error = "both stacks need at least 2 cues"; return r; }
    int maxLag = opts.maxLag == 0 ? std::min({n, m}) - 1 : opts.maxLag;
    if (opts.maxLag == 0 && maxLag > 64) maxLag = 64;
    if (maxLag >= std::min(n, m)) {
        r.error = "maxLag must leave at least 2 overlapping cues";
        return r;
    }
    int undefined = 0;
    for (int lag = -maxLag; lag <= maxLag; ++lag) {
        // Pairs (A[t], B[t+lag]).
        int t0 = std::max(0, -lag);
        int t1 = std::min(n, m - lag);  // exclusive
        int cnt = t1 - t0;
        double ma = 0.0, mb = 0.0;
        for (int t = t0; t < t1; ++t) {
            ma += r.traceA[static_cast<std::size_t>(t)];
            mb += r.traceB[static_cast<std::size_t>(t + lag)];
        }
        ma /= cnt; mb /= cnt;
        double sab = 0.0, saa = 0.0, sbb = 0.0;
        for (int t = t0; t < t1; ++t) {
            double da = r.traceA[static_cast<std::size_t>(t)] - ma;
            double db = r.traceB[static_cast<std::size_t>(t + lag)] - mb;
            sab += da * db; saa += da * da; sbb += db * db;
        }
        double corr = 0.0;
        if (saa > 0 && sbb > 0) corr = sab / std::sqrt(saa * sbb);
        else ++undefined;
        r.lags.push_back(lag);
        r.correlations.push_back(std::clamp(corr, -1.0, 1.0));
        if (lag == 0) r.zeroLagCorrelation = r.correlations.back();
    }
    if (undefined == static_cast<int>(r.lags.size()))
        r.warnings.push_back(
            "every overlap has a constant side; correlations undefined, "
            "reported as 0");
    else if (undefined > 0)
        r.warnings.push_back(std::to_string(undefined) +
                             " lag(s) have a constant overlap side; "
                             "correlation reported as 0 there");
    // Best: max correlation, ties to smaller |lag|, then positive lag.
    std::size_t best = 0;
    for (std::size_t i = 1; i < r.lags.size(); ++i) {
        double c = r.correlations[i], bc = r.correlations[best];
        if (c > bc + 1e-12 ||
            (std::abs(c - bc) <= 1e-12 &&
             (std::abs(r.lags[i]) < std::abs(r.lags[best]) ||
              (std::abs(r.lags[i]) == std::abs(r.lags[best]) &&
               r.lags[i] > r.lags[best]))))
            best = i;
    }
    r.bestLag = r.lags[best];
    r.bestCorrelation = r.correlations[best];
    int t0 = std::max(0, -r.bestLag);
    int t1 = std::min(n, m - r.bestLag);
    r.overlapAtBest = t1 - t0;
    r.significanceThreshold =
        r.overlapAtBest > 0 ? 2.0 / std::sqrt(static_cast<double>(r.overlapAtBest))
                            : 0.0;
    r.significant = r.bestCorrelation > r.significanceThreshold;
    if (!r.significant)
        r.warnings.push_back(
            "best correlation does not clear the rough 2/sqrt(overlap) "
            "threshold; treat the lead/lag as unproven");
    r.valid = true;
    return r;
}

std::string CrossCorrReport::describe() const {
    if (!valid) return "cross-correlation: invalid (" + error + ")";
    std::string who = bestLag > 0 ? "B lags A" : bestLag < 0 ? "B leads A"
                                                             : "in step";
    return "cross-correlation: bestLag=" + std::to_string(bestLag) + " (" +
           who + ") r=" + fmt(bestCorrelation) +
           " zeroLag r=" + fmt(zeroLagCorrelation) +
           " overlap=" + std::to_string(overlapAtBest) +
           (significant ? " significant" : " not-significant") +
           joinWarnings(warnings);
}

// ------------------------------------------------------------ cue centrality
CentralityReport analyzeCueCentrality(const Sequence& seq,
                                      const CentralityOptions& opts) {
    CentralityReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    const int n = static_cast<int>(seq.cues.size());
    if (n > 500) { r.error = "centrality capped at 500 cues"; return r; }
    if (!(opts.damping > 0.0 && opts.damping < 1.0)) {
        r.error = "damping must be in (0,1)";
        return r;
    }
    if (opts.tolerance <= 0 || !finite(opts.tolerance) || opts.maxIterations < 1) {
        r.error = "tolerance/maxIterations invalid";
        return r;
    }
    if (n == 1) {
        CueCentrality c;
        c.cue = seq.cues[0].number;
        c.pageRank = 1.0;
        r.cues.push_back(c);
        r.topPageRankCue = r.topBetweennessCue = c.cue;
        r.converged = true;
        r.warnings.push_back("single cue; centrality is trivial");
        r.valid = true;
        return r;
    }
    if (opts.kNeighbors < 1 || opts.kNeighbors > n - 1) {
        r.error = "kNeighbors must be in [1, cues-1]";
        return r;
    }
    TraceBundle b = bundleOf(seq);
    const auto& ids = b.universe.ids;
    if (static_cast<double>(n) * n * std::max<std::size_t>(1, ids.size()) >
        2.0e8) {
        r.error = "centrality work cap exceeded (cues^2 * params)";
        return r;
    }
    const int d = static_cast<int>(ids.size());
    std::vector<double> mat(static_cast<std::size_t>(n) *
                            static_cast<std::size_t>(std::max(1, d)), 0.0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < d; ++j)
            mat[static_cast<std::size_t>(i * d + j)] =
                valueOf(b.states[static_cast<std::size_t>(i)],
                        ids[static_cast<std::size_t>(j)]);
    auto deviation = [&](int i, int j) {
        if (d == 0) return 0.0;
        const double* xi = &mat[static_cast<std::size_t>(i * d)];
        const double* xj = &mat[static_cast<std::size_t>(j * d)];
        double sum = 0.0;
        for (int t = 0; t < d; ++t) sum += std::abs(xi[t] - xj[t]);
        return sum / static_cast<double>(d);
    };
    std::vector<std::vector<int>> adj(static_cast<std::size_t>(n));
    std::vector<std::vector<double>> adjDev(static_cast<std::size_t>(n));
    double devSum = 0.0;
    for (int i = 0; i < n; ++i) {
        std::vector<std::pair<double, int>> cand;
        for (int j = 0; j < n; ++j)
            if (j != i) cand.push_back({deviation(i, j), j});
        std::sort(cand.begin(), cand.end(),
                  [](const auto& x, const auto& y) {
                      if (x.first != y.first) return x.first < y.first;
                      return x.second < y.second;
                  });
        for (int k = 0; k < opts.kNeighbors; ++k) {
            adj[static_cast<std::size_t>(i)].push_back(
                cand[static_cast<std::size_t>(k)].second);
            adjDev[static_cast<std::size_t>(i)].push_back(
                cand[static_cast<std::size_t>(k)].first);
            devSum += cand[static_cast<std::size_t>(k)].first;
        }
    }
    r.edgeCount = n * opts.kNeighbors;
    r.meanEdgeDeviation = devSum / static_cast<double>(r.edgeCount);
    if (ids.empty())
        r.warnings.push_back(
            "no parameters stored; all looks identical, graph is by index");

    // PageRank power iteration (no dangling nodes: out-degree = k).
    std::vector<double> pr(static_cast<std::size_t>(n), 1.0 / n), next(pr.size());
    for (int iter = 1; iter <= opts.maxIterations; ++iter) {
        std::fill(next.begin(), next.end(), (1.0 - opts.damping) / n);
        for (int i = 0; i < n; ++i) {
            double share = opts.damping * pr[static_cast<std::size_t>(i)] /
                           static_cast<double>(opts.kNeighbors);
            for (int j : adj[static_cast<std::size_t>(i)])
                next[static_cast<std::size_t>(j)] += share;
        }
        double delta = 0.0;
        for (int i = 0; i < n; ++i)
            delta += std::abs(next[static_cast<std::size_t>(i)] -
                              pr[static_cast<std::size_t>(i)]);
        pr = next;
        r.iterations = iter;
        if (delta < opts.tolerance) { r.converged = true; break; }
    }
    if (!r.converged)
        r.warnings.push_back("PageRank did not converge within maxIterations");

    // Brandes betweenness, directed unweighted.
    std::vector<double> betw(static_cast<std::size_t>(n), 0.0);
    std::vector<std::vector<int>> pred(static_cast<std::size_t>(n));
    std::vector<double> sigma(static_cast<std::size_t>(n));
    std::vector<int> dist(static_cast<std::size_t>(n));
    std::vector<int> order;
    std::vector<double> delta(static_cast<std::size_t>(n));
    for (int s = 0; s < n; ++s) {
        for (auto& pr : pred) pr.clear();
        std::fill(sigma.begin(), sigma.end(), 0.0);
        std::fill(dist.begin(), dist.end(), -1);
        order.clear();
        std::queue<int> q;
        sigma[static_cast<std::size_t>(s)] = 1.0;
        dist[static_cast<std::size_t>(s)] = 0;
        q.push(s);
        while (!q.empty()) {
            int v = q.front(); q.pop();
            order.push_back(v);
            for (int w : adj[static_cast<std::size_t>(v)]) {
                if (dist[static_cast<std::size_t>(w)] < 0) {
                    dist[static_cast<std::size_t>(w)] =
                        dist[static_cast<std::size_t>(v)] + 1;
                    q.push(w);
                }
                if (dist[static_cast<std::size_t>(w)] ==
                    dist[static_cast<std::size_t>(v)] + 1) {
                    sigma[static_cast<std::size_t>(w)] +=
                        sigma[static_cast<std::size_t>(v)];
                    pred[static_cast<std::size_t>(w)].push_back(v);
                }
            }
        }
        std::fill(delta.begin(), delta.end(), 0.0);
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            int w = *it;
            for (int v : pred[static_cast<std::size_t>(w)])
                delta[static_cast<std::size_t>(v)] +=
                    (sigma[static_cast<std::size_t>(v)] /
                     sigma[static_cast<std::size_t>(w)]) *
                    (1.0 + delta[static_cast<std::size_t>(w)]);
            if (w != s) betw[static_cast<std::size_t>(w)] +=
                            delta[static_cast<std::size_t>(w)];
        }
    }
    double norm = n > 2 ? static_cast<double>((n - 1) * (n - 2)) : 1.0;

    r.cues.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        auto& c = r.cues[static_cast<std::size_t>(i)];
        c.cue = seq.cues[static_cast<std::size_t>(i)].number;
        c.pageRank = pr[static_cast<std::size_t>(i)];
        c.betweenness = betw[static_cast<std::size_t>(i)] / norm;
        c.outDegree = opts.kNeighbors;
        double dev = 0.0;
        for (double dv : adjDev[static_cast<std::size_t>(i)]) dev += dv;
        c.meanNeighborDeviation = dev / static_cast<double>(opts.kNeighbors);
        for (int j : adj[static_cast<std::size_t>(i)])
            ++r.cues[static_cast<std::size_t>(j)].inDegree;
    }
    auto topBy = [&](double CueCentrality::*field) {
        int best = 0;
        for (int i = 1; i < n; ++i)
            if (r.cues[static_cast<std::size_t>(i)].*field >
                r.cues[static_cast<std::size_t>(best)].*field + 1e-15)
                best = i;
        return r.cues[static_cast<std::size_t>(best)].cue;
    };
    r.topPageRankCue = topBy(&CueCentrality::pageRank);
    r.topBetweennessCue = topBy(&CueCentrality::betweenness);
    r.valid = true;
    return r;
}

std::string CentralityReport::describe() const {
    if (!valid) return "centrality: invalid (" + error + ")";
    return "centrality: cues=" + std::to_string(cues.size()) +
           " edges=" + std::to_string(edgeCount) +
           " topPageRank cue " + cueFmt(topPageRankCue) +
           " topBetweenness cue " + cueFmt(topBetweennessCue) +
           " meanEdgeDeviation=" + fmt(meanEdgeDeviation) +
           joinWarnings(warnings);
}

// ----------------------------------------------------------------- knapsack
KnapsackReport planKnapsack(const std::vector<KnapsackItem>& items,
                            const KnapsackOptions& opts) {
    KnapsackReport r;
    if (opts.budget < 0) { r.error = "budget must be >= 0"; return r; }
    if (opts.budget > 2000000) {
        r.error = "budget capped at 2,000,000 units (scale costs down)";
        return r;
    }
    for (const auto& it : items) {
        if (it.cost <= 0) { r.error = "item cost must be > 0"; return r; }
        if (!finite(it.value) || it.value < 0) {
            r.error = "item value must be finite and >= 0";
            return r;
        }
        if (!finite(it.cue)) { r.error = "non-finite item cue"; return r; }
    }
    const long long budget = opts.budget;
    const std::size_t n = items.size();
    if (static_cast<double>(n) * static_cast<double>(budget + 1) > 50.0e6) {
        r.error = "knapsack DP capped at 50M cells";
        return r;
    }
    // Fractional (LP) upper bound + density greedy, for honest context.
    std::vector<int> byDensity(n);
    std::iota(byDensity.begin(), byDensity.end(), 0);
    std::sort(byDensity.begin(), byDensity.end(), [&](int x, int y) {
        double dx = items[static_cast<std::size_t>(x)].value /
                    static_cast<double>(items[static_cast<std::size_t>(x)].cost);
        double dy = items[static_cast<std::size_t>(y)].value /
                    static_cast<double>(items[static_cast<std::size_t>(y)].cost);
        if (dx != dy) return dx > dy;
        return x < y;
    });
    {
        long long room = budget;
        for (int idx : byDensity) {
            const auto& it = items[static_cast<std::size_t>(idx)];
            if (it.cost <= room) {
                room -= it.cost;
                r.fractionalUpperBound += it.value;
            } else {
                r.fractionalUpperBound +=
                    it.value * static_cast<double>(room) /
                    static_cast<double>(it.cost);
                room = 0;
                break;
            }
        }
        long long roomG = budget;
        for (int idx : byDensity) {
            const auto& it = items[static_cast<std::size_t>(idx)];
            if (it.cost <= roomG) {
                roomG -= it.cost;
                r.greedyCost += it.cost;
                r.greedyValue += it.value;
            }
        }
    }
    // Exact DP. keep[i][c] = item i taken in the optimum for the
    // first i+1 items at capacity c; rows are full snapshots so
    // reconstruction is a plain walk back.
    const std::size_t B = static_cast<std::size_t>(budget);
    std::vector<double> dp(B + 1, 0.0);
    std::vector<std::vector<char>> keep(n, std::vector<char>(B + 1, 0));
    for (std::size_t i = 0; i < n; ++i) {
        std::vector<double> prev = dp;
        for (std::size_t c = 0; c <= B; ++c) {
            double best = prev[c];
            char take = 0;
            long long cost = items[i].cost;
            if (cost <= static_cast<long long>(c)) {
                double cand = prev[c - static_cast<std::size_t>(cost)] +
                              items[i].value;
                if (cand > best + 1e-12) { best = cand; take = 1; }
            }
            dp[c] = best;
            keep[i][c] = take;
        }
    }
    // Cheapest capacity achieving the optimum (tie -> lower cost).
    std::size_t bestCap = B;
    if (n > 0) {
        double bestVal = dp[B];
        for (std::size_t c = 0; c <= B; ++c)
            if (dp[c] >= bestVal - 1e-12) { bestCap = c; break; }
    } else {
        bestCap = 0;
    }
    std::vector<int> chosen;
    std::size_t cap = bestCap;
    for (std::size_t ii = n; ii-- > 0;) {
        if (keep[ii][cap]) {
            chosen.push_back(static_cast<int>(ii));
            cap -= static_cast<std::size_t>(items[ii].cost);
        }
    }
    std::reverse(chosen.begin(), chosen.end());
    r.selectedIndices = chosen;
    for (int idx : chosen) {
        r.selectedCues.push_back(items[static_cast<std::size_t>(idx)].cue);
        r.totalCost += items[static_cast<std::size_t>(idx)].cost;
        r.totalValue += items[static_cast<std::size_t>(idx)].value;
    }
    r.unusedBudget = budget - r.totalCost;
    r.boundGapFraction =
        r.fractionalUpperBound > 0
            ? std::max(0.0, (r.fractionalUpperBound - r.totalValue) /
                                r.fractionalUpperBound)
            : 0.0;
    int overBudget = 0;
    for (const auto& it : items)
        if (it.cost > budget) ++overBudget;
    if (overBudget > 0)
        r.warnings.push_back(std::to_string(overBudget) +
                             " item(s) cost more than the whole budget "
                             "and can never be selected");
    if (r.greedyValue < r.totalValue - 1e-12)
        r.warnings.push_back("density greedy leaves value on the table: " +
                             fmt(r.greedyValue) + " vs optimal " +
                             fmt(r.totalValue));
    r.valid = true;
    return r;
}

std::string KnapsackReport::describe() const {
    if (!valid) return "knapsack: invalid (" + error + ")";
    std::string s = "knapsack: selected cues";
    for (double c : selectedCues) s += " " + cueFmt(c);
    s += " cost=" + std::to_string(totalCost) +
         " value=" + fmt(totalValue) +
         " unused=" + std::to_string(unusedBudget) +
         " boundGap=" + fmt(boundGapFraction * 100.0, 1) + "%";
    return s + joinWarnings(warnings);
}

// ----------------------------------------------------------- exact assignment
AssignmentReport solveExactAssignment(const AssignmentProblem& problem) {
    AssignmentReport r;
    const std::size_t rows = problem.cost.size();
    if (rows == 0) { r.error = "cost matrix has no rows"; return r; }
    const std::size_t cols = problem.cost[0].size();
    if (cols == 0) { r.error = "cost matrix has no columns"; return r; }
    if (rows > 300 || cols > 300) {
        r.error = "assignment capped at 300 per side";
        return r;
    }
    for (const auto& row : problem.cost) {
        if (row.size() != cols) { r.error = "cost matrix is ragged"; return r; }
        for (double v : row)
            if (!finite(v) || std::abs(v) > 1e15) {
                r.error = "cost must be finite with |cost| <= 1e15";
                return r;
            }
    }
    const bool hasForbidden = !problem.forbidden.empty();
    if (hasForbidden) {
        if (problem.forbidden.size() != rows) {
            r.error = "forbidden matrix shape mismatch";
            return r;
        }
        for (const auto& row : problem.forbidden)
            if (row.size() != cols) {
                r.error = "forbidden matrix shape mismatch";
                return r;
            }
    }
    auto isForbidden = [&](std::size_t i, std::size_t j) {
        return hasForbidden && problem.forbidden[i][j] != 0;
    };
    r.valid = true;

    // Row-order greedy comparison (each row takes its cheapest free
    // allowed column); -1 when it gets stuck.
    {
        std::vector<char> used(cols, 0);
        double total = 0.0;
        bool ok = rows <= cols;
        for (std::size_t i = 0; ok && i < rows; ++i) {
            int bestJ = -1;
            for (std::size_t j = 0; j < cols; ++j) {
                if (used[j] || isForbidden(i, j)) continue;
                if (bestJ < 0 ||
                    problem.cost[i][j] <
                        problem.cost[i][static_cast<std::size_t>(bestJ)])
                    bestJ = static_cast<int>(j);
            }
            if (bestJ < 0) ok = false;
            else {
                used[static_cast<std::size_t>(bestJ)] = 1;
                total += problem.cost[i][static_cast<std::size_t>(bestJ)];
            }
        }
        r.greedyTotalCost = ok ? total : -1.0;
    }

    // Square padding; shift so all allowed costs >= 0; big-M for
    // forbidden strictly exceeds any feasible assignment total.
    const std::size_t n = std::max(rows, cols);
    double minCost = kInf, maxCost = -kInf;
    for (std::size_t i = 0; i < rows; ++i)
        for (std::size_t j = 0; j < cols; ++j)
            if (!isForbidden(i, j)) {
                minCost = std::min(minCost, problem.cost[i][j]);
                maxCost = std::max(maxCost, problem.cost[i][j]);
            }
    if (minCost == kInf) {
        r.feasible = false;
        r.error = "every cell is forbidden";
        return r;
    }
    const double shift = minCost < 0 ? -minCost : 0.0;
    const double bigM =
        static_cast<double>(n) * (maxCost + shift + 1.0) + 1.0;
    // 1-indexed cost a[1..n][1..n] for the potentials algorithm.
    std::vector<std::vector<double>> a(n + 1, std::vector<double>(n + 1, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            double v = 0.0;  // dummy row/col
            if (i < rows && j < cols)
                v = isForbidden(i, j) ? bigM : problem.cost[i][j] + shift;
            a[i + 1][j + 1] = v;
        }
    // Hungarian (potentials, O(n^3)); p[j] = row assigned to column j.
    std::vector<double> u(n + 1, 0.0), v(n + 1, 0.0);
    std::vector<int> p(n + 1, 0), way(n + 1, 0);
    for (std::size_t i = 1; i <= n; ++i) {
        p[0] = static_cast<int>(i);
        std::size_t j0 = 0;
        std::vector<double> minv(n + 1, kInf);
        std::vector<char> used(n + 1, 0);
        do {
            used[j0] = 1;
            std::size_t i0 = static_cast<std::size_t>(p[j0]);
            double delta = kInf;
            std::size_t j1 = 0;
            for (std::size_t j = 1; j <= n; ++j) {
                if (used[j]) continue;
                double cur = a[i0][j] - u[i0] - v[j];
                if (cur < minv[j]) { minv[j] = cur; way[j] = static_cast<int>(j0); }
                if (minv[j] < delta) { delta = minv[j]; j1 = j; }
            }
            for (std::size_t j = 0; j <= n; ++j) {
                if (used[j]) {
                    u[static_cast<std::size_t>(p[j])] += delta;
                    v[j] -= delta;
                } else {
                    minv[j] -= delta;
                }
            }
            j0 = j1;
        } while (p[j0] != 0);
        do {
            std::size_t j1 = static_cast<std::size_t>(way[j0]);
            p[j0] = p[j1];
            j0 = j1;
        } while (j0 != 0);
    }
    std::vector<int> rowToCol(n, -1);
    for (std::size_t j = 1; j <= n; ++j)
        if (p[j] != 0) rowToCol[static_cast<std::size_t>(p[j] - 1)] =
                            static_cast<int>(j - 1);

    bool feasible = true;
    std::vector<char> rowAssigned(rows, 0), colAssigned(cols, 0);
    for (std::size_t i = 0; i < rows; ++i) {
        int j = rowToCol[i];
        if (j < 0 || static_cast<std::size_t>(j) >= cols) continue;
        if (isForbidden(i, static_cast<std::size_t>(j))) feasible = false;
        AssignmentPair pair;
        pair.row = static_cast<int>(i);
        pair.col = j;
        pair.cost = problem.cost[i][static_cast<std::size_t>(j)];
        r.pairs.push_back(pair);
        rowAssigned[i] = 1;
        colAssigned[static_cast<std::size_t>(j)] = 1;
        r.totalCost += pair.cost;
    }
    // When rows > cols the padding leaves rows unassigned by design;
    // feasibility is about the assigned real pairs avoiding forbidden.
    // But if some column went to a dummy row while a real row is
    // unassigned, that still assigns every column -- fine. A real
    // pair landing on forbidden means no feasible full assignment.
    if (rows <= cols && r.pairs.size() != rows) feasible = false;
    if (cols < rows && r.pairs.size() != cols) feasible = false;
    r.feasible = feasible;
    if (!feasible) {
        r.error = "no feasible assignment avoids the forbidden cells";
        r.pairs.clear();
        r.totalCost = 0.0;
        return r;
    }
    for (std::size_t i = 0; i < rows; ++i)
        if (!rowAssigned[i]) r.unassignedRows.push_back(static_cast<int>(i));
    for (std::size_t j = 0; j < cols; ++j)
        if (!colAssigned[j]) r.unassignedCols.push_back(static_cast<int>(j));
    if (r.greedyTotalCost >= 0)
        r.improvementVsGreedy = r.greedyTotalCost - r.totalCost;

    // Uniqueness margin = extra cost of the best alternative
    // assignment. A single zero reduced cost does not imply a tied
    // optimum; an alternating cycle does. On the padded square,
    // build the bipartite digraph row->col for non-assigned allowed
    // cells (weight = reduced cost >= 0) and col->row for assigned
    // cells (weight 0); the cheapest alternative through cell (i,j)
    // costs rc(i,j) + dist(col j -> row i). Dijkstra from each
    // column node: O(n^3) total, same order as the solver.
    auto reducedCost = [&](std::size_t i, std::size_t j) {
        return std::max(0.0, a[i + 1][j + 1] - u[i + 1] - v[j + 1]);
    };
    auto cellAllowed = [&](std::size_t i, std::size_t j) {
        return !(i < rows && j < cols && isForbidden(i, j));
    };
    double margin = kInf;
    // Collapse col->assigned-row (weight 0) into a column graph:
    // edge j -> j' has weight rc(row assigned to j, j') for j' != j.
    // Closing cell (i, src) costs rc(i, src) + dist(src -> col of i).
    std::vector<int> colOfRow(n, -1);
    for (std::size_t i = 0; i < n; ++i) colOfRow[i] = rowToCol[i];
    for (std::size_t src = 0; src < n; ++src) {
        std::vector<double> dist(n, kInf);
        std::vector<char> done(n, 0);
        dist[src] = 0.0;
        for (std::size_t iter = 0; iter < n; ++iter) {
            std::size_t node = n;
            double bestD = kInf;
            for (std::size_t t = 0; t < n; ++t)
                if (!done[t] && dist[t] < bestD) { bestD = dist[t]; node = t; }
            if (node == n) break;
            done[node] = 1;
            int i = p[node + 1] - 1;  // row assigned to this column
            if (i < 0) continue;
            for (std::size_t j = 0; j < n; ++j) {
                if (j == node || done[j]) continue;
                if (!cellAllowed(static_cast<std::size_t>(i), j)) continue;
                double nd = bestD + reducedCost(static_cast<std::size_t>(i), j);
                if (nd < dist[j]) dist[j] = nd;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (rowToCol[i] == static_cast<int>(src)) continue;
            if (!cellAllowed(i, src)) continue;
            int ci = colOfRow[i];
            if (ci < 0 || dist[static_cast<std::size_t>(ci)] == kInf) continue;
            margin = std::min(margin, reducedCost(i, src) +
                                          dist[static_cast<std::size_t>(ci)]);
        }
    }
    r.uniquenessMargin = margin == kInf ? -1.0 : std::max(0.0, margin);
    r.uniqueOptimal = r.uniquenessMargin < 0.0 || r.uniquenessMargin > 1e-9;
    if (!r.uniqueOptimal)
        r.warnings.push_back(
            "an alternative assignment ties the optimum (alternating-"
            "cycle margin ~0); the choice between them is free");
    if (rows != cols)
        r.warnings.push_back(
            rows < cols ? "more columns than rows; some columns unassigned"
                        : "more rows than columns; some rows unassigned");
    return r;
}

std::string AssignmentReport::describe() const {
    if (!valid) return "assignment: invalid (" + error + ")";
    if (!feasible) return "assignment: infeasible (" + error + ")";
    std::string s = "assignment: pairs=" + std::to_string(pairs.size()) +
                    " totalCost=" + fmt(totalCost);
    if (greedyTotalCost >= 0)
        s += " greedy=" + fmt(greedyTotalCost) +
             " improvement=" + fmt(improvementVsGreedy);
    s += " uniquenessMargin=" + fmt(uniquenessMargin, 4);
    return s + joinWarnings(warnings);
}

// ------------------------------------------------------------------ survival
SurvivalReport analyzeSurvival(const std::vector<SurvivalEvent>& events,
                               const SurvivalOptions& opts) {
    SurvivalReport r;
    if (events.empty()) { r.error = "no events"; return r; }
    for (const auto& e : events)
        if (!finite(e.time) || e.time <= 0) {
            r.error = "event times must be finite and > 0";
            return r;
        }
    if (opts.horizon != -1.0 && (!finite(opts.horizon) || opts.horizon <= 0)) {
        r.error = "horizon must be > 0 or -1 (max time)";
        return r;
    }
    r.subjects = static_cast<int>(events.size());
    double maxTime = 0.0;
    for (const auto& e : events) {
        maxTime = std::max(maxTime, e.time);
        if (e.failed) ++r.failures; else ++r.censored;
    }
    r.horizonUsed = opts.horizon > 0 ? opts.horizon : maxTime;

    // Kaplan-Meier over distinct failure times, one sorted sweep.
    std::vector<SurvivalEvent> sorted = events;
    std::sort(sorted.begin(), sorted.end(),
              [](const SurvivalEvent& x, const SurvivalEvent& y) {
                  return x.time < y.time;
              });
    double survival = 1.0, greenwoodSum = 0.0;
    for (std::size_t gi = 0; gi < sorted.size();) {
        std::size_t gj = gi;
        int d = 0, c = 0;
        while (gj < sorted.size() && sorted[gj].time == sorted[gi].time) {
            if (sorted[gj].failed) ++d; else ++c;
            ++gj;
        }
        const double t = sorted[gi].time;
        const int atRisk = static_cast<int>(sorted.size() - gi);
        gi = gj;
        if (d == 0) continue;
        if (atRisk > d)
            greenwoodSum += static_cast<double>(d) /
                            (static_cast<double>(atRisk) *
                             static_cast<double>(atRisk - d));
        survival *= 1.0 - static_cast<double>(d) / static_cast<double>(atRisk);
        SurvivalStep step;
        step.time = t;
        step.atRisk = atRisk;
        step.failures = d;
        step.censored = c;
        step.survival = survival;
        step.stdError = survival * std::sqrt(greenwoodSum);
        step.ciLow = clamp01(survival - 1.96 * step.stdError);
        step.ciHigh = clamp01(survival + 1.96 * step.stdError);
        r.steps.push_back(step);
        if (!r.medianReached && survival <= 0.5) {
            r.medianReached = true;
            r.medianSurvival = t;
        }
    }
    // Restricted mean: integral of the KM step function to horizon.
    {
        double area = 0.0, prevT = 0.0, s = 1.0;
        for (const auto& step : r.steps) {
            if (step.time > r.horizonUsed) break;
            area += s * (step.time - prevT);
            prevT = step.time;
            s = step.survival;
        }
        area += s * (r.horizonUsed - prevT);
        r.restrictedMean = area;
        r.survivalAtHorizon = s;
    }
    if (!r.medianReached)
        r.warnings.push_back(
            "median survival not reached within the observed window; "
            "more than half the subjects outlived it");
    if (r.censored > 0)
        r.warnings.push_back(std::to_string(r.censored) +
                             " censored subject(s) contribute exposure "
                             "only; KM/Weibull handle them, a plain mean "
                             "of failure times would not");

    // Censored Weibull MLE via the profile score equation in k.
    if (r.failures == 0) {
        r.warnings.push_back(
            "no failures observed; Weibull fit undefined, KM stays at 1");
        r.valid = true;
        return r;
    }
    const double t0 = maxTime;  // normalise for numerical range
    std::vector<double> sAll, logFail;
    for (const auto& e : events) {
        sAll.push_back(e.time / t0);
        if (e.failed) logFail.push_back(std::log(e.time / t0));
    }
    double meanLogFail =
        std::accumulate(logFail.begin(), logFail.end(), 0.0) /
        static_cast<double>(logFail.size());
    if (meanLogFail == 0.0) {
        // Every failure sits at the maximum observed time: the score
        // is positive for all k, so the MLE shape is unbounded.
        r.warnings.push_back(
            "all failures at the maximum observed time; Weibull shape "
            "is unbounded (degenerate), fit not reported");
        r.valid = true;
        return r;
    }
    std::vector<double> logAll;
    logAll.reserve(sAll.size());
    for (double s : sAll) logAll.push_back(std::log(s));
    auto score = [&](double k) {
        double num = 0.0, den = 0.0;
        for (double lg : logAll) {
            double w = std::exp(k * lg);
            den += w;
            num += w * lg;
        }
        return 1.0 / k + meanLogFail - num / den;
    };
    // score decreases in k; bracket then bisect.
    double lo = 1e-3, hi = 1.0;
    if (score(lo) < 0) {
        r.warnings.push_back("Weibull shape at lower bracket; degenerate data");
        hi = lo;
    } else {
        while (score(hi) > 0 && hi < 1e5) hi *= 2.0;
        for (int it = 0; it < 80; ++it) {
            double mid = 0.5 * (lo + hi);
            if (score(mid) > 0) lo = mid; else hi = mid;
        }
    }
    const double k = 0.5 * (lo + hi);
    double sumPow = 0.0;
    for (double s : sAll) sumPow += std::pow(s, k);
    const double lambdaNorm =
        std::pow(sumPow / static_cast<double>(r.failures), 1.0 / k);
    r.weibullShape = k;
    r.weibullScale = lambdaNorm * t0;
    r.weibullMean = r.weibullScale * std::tgamma(1.0 + 1.0 / k);
    r.b10Life = r.weibullScale * std::pow(-std::log(0.9), 1.0 / k);
    // Log-likelihood on the original time scale.
    double ll = 0.0;
    for (const auto& e : events) {
        double z = e.time / r.weibullScale;
        ll -= std::pow(z, k);
        if (e.failed)
            ll += std::log(k) - std::log(r.weibullScale) +
                  (k - 1.0) * (std::log(e.time) - std::log(r.weibullScale));
    }
    r.weibullLogLik = ll;
    r.weibullAic = 4.0 - 2.0 * ll;
    if (k < 0.9)
        r.warnings.push_back("Weibull shape < 0.9: infant-mortality pattern "
                             "(early failures dominate)");
    else if (k > 1.1)
        r.warnings.push_back("Weibull shape > 1.1: wear-out pattern "
                             "(hazard rises with age; schedule service "
                             "before B10)");
    r.valid = true;
    return r;
}

std::string SurvivalReport::describe() const {
    if (!valid) return "survival: invalid (" + error + ")";
    std::string s = "survival: subjects=" + std::to_string(subjects) +
                    " failures=" + std::to_string(failures) +
                    " censored=" + std::to_string(censored) +
                    " median=" +
                    (medianReached ? fmt(medianSurvival) : std::string("not-reached")) +
                    " restrictedMean=" + fmt(restrictedMean);
    if (weibullShape > 0)
        s += " Weibull k=" + fmt(weibullShape) +
             " lambda=" + fmt(weibullScale) + " B10=" + fmt(b10Life);
    return s + joinWarnings(warnings);
}

// --------------------------------------------------------------- AR forecast
namespace {

// Solve A x = b by Gaussian elimination with partial pivoting.
bool solveLinear(std::vector<std::vector<double>> a, std::vector<double> b,
                 std::vector<double>& x) {
    const std::size_t n = b.size();
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t piv = col;
        for (std::size_t row = col + 1; row < n; ++row)
            if (std::abs(a[row][col]) > std::abs(a[piv][col])) piv = row;
        if (std::abs(a[piv][col]) < 1e-300) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (std::size_t row = col + 1; row < n; ++row) {
            double f = a[row][col] / a[col][col];
            for (std::size_t j = col; j < n; ++j) a[row][j] -= f * a[col][j];
            b[row] -= f * b[col];
        }
    }
    x.assign(n, 0.0);
    for (std::size_t ii = n; ii-- > 0;) {
        double s = b[ii];
        for (std::size_t j = ii + 1; j < n; ++j) s -= a[ii][j] * x[j];
        x[ii] = s / a[ii][ii];
    }
    return true;
}

// OLS AR(p) with intercept on samples t in [tStart, n): design
// [1, y_{t-1}, ..., y_{t-p}]. (Centring on the sample mean instead
// would bias phi whenever the trace mean is not the process mean.)
// Returns intercept + phi + RSS.
bool fitAr(const std::vector<double>& y, int p, int tStart,
           double ridge, double& intercept, std::vector<double>& phi,
           double& rss) {
    const int n = static_cast<int>(y.size());
    const int dim = p + 1;
    phi.assign(static_cast<std::size_t>(p), 0.0);
    intercept = 0.0;
    rss = 0.0;
    std::vector<std::vector<double>> xtx(
        static_cast<std::size_t>(dim),
        std::vector<double>(static_cast<std::size_t>(dim), 0.0));
    std::vector<double> xty(static_cast<std::size_t>(dim), 0.0);
    auto design = [&](int t, int i) {
        return i == 0 ? 1.0
                      : y[static_cast<std::size_t>(t - i)];
    };
    for (int t = tStart; t < n; ++t) {
        double target = y[static_cast<std::size_t>(t)];
        for (int i = 0; i < dim; ++i) {
            double xi = design(t, i);
            xty[static_cast<std::size_t>(i)] += xi * target;
            for (int j = 0; j < dim; ++j)
                xtx[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] +=
                    xi * design(t, j);
        }
    }
    double scale = 0.0;
    for (int i = 1; i < dim; ++i)
        scale = std::max(scale, xtx[static_cast<std::size_t>(i)]
                                   [static_cast<std::size_t>(i)]);
    for (int i = 1; i < dim; ++i)  // ridge on phi block, not intercept
        xtx[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] +=
            ridge * (scale > 0 ? scale : 1.0);
    std::vector<double> beta;
    if (!solveLinear(xtx, xty, beta)) return false;
    intercept = beta[0];
    for (int i = 0; i < p; ++i)
        phi[static_cast<std::size_t>(i)] = beta[static_cast<std::size_t>(i + 1)];
    for (int t = tStart; t < n; ++t) {
        double pred = intercept;
        for (int i = 0; i < p; ++i)
            pred += phi[static_cast<std::size_t>(i)] *
                    y[static_cast<std::size_t>(t - 1 - i)];
        double e = y[static_cast<std::size_t>(t)] - pred;
        rss += e * e;
    }
    return true;
}

// Largest root modulus of z^p - phi1 z^(p-1) - ... - phip via
// Durand-Kerner. p<=12 by option validation.
double maxRootModulus(const std::vector<double>& phi) {
    const int p = static_cast<int>(phi.size());
    if (p == 0) return 0.0;
    if (p == 1) return std::abs(phi[0]);
    std::vector<std::complex<double>> roots(static_cast<std::size_t>(p));
    for (int i = 0; i < p; ++i)
        roots[static_cast<std::size_t>(i)] =
            std::polar(1.0 + 0.1 * i, 2.0 * 3.141592653589793 * i / p + 0.3);
    auto poly = [&](std::complex<double> z) {
        std::complex<double> val = std::pow(z, p);
        for (int i = 0; i < p; ++i)
            val -= phi[static_cast<std::size_t>(i)] * std::pow(z, p - 1 - i);
        return val;
    };
    for (int iter = 0; iter < 500; ++iter) {
        double maxDelta = 0.0;
        for (int i = 0; i < p; ++i) {
            std::complex<double> denom(1.0, 0.0);
            for (int j = 0; j < p; ++j)
                if (j != i)
                    denom *= roots[static_cast<std::size_t>(i)] -
                             roots[static_cast<std::size_t>(j)];
            if (std::abs(denom) < 1e-300) continue;
            std::complex<double> delta =
                poly(roots[static_cast<std::size_t>(i)]) / denom;
            roots[static_cast<std::size_t>(i)] -= delta;
            maxDelta = std::max(maxDelta, std::abs(delta));
        }
        if (maxDelta < 1e-14) break;
    }
    double m = 0.0;
    for (auto& z : roots) m = std::max(m, std::abs(z));
    return m;
}

}  // namespace

ArReport forecastIntensityAr(const Sequence& seq, const ArOptions& opts) {
    ArReport r;
    if (std::string e = validateSeq(seq); !e.empty()) { r.error = e; return r; }
    if (opts.maxOrder < 0 || opts.maxOrder > 12) {
        r.error = "maxOrder must be in [0,12]";
        return r;
    }
    if (opts.fixedOrder < -1 || opts.fixedOrder > 12) {
        r.error = "fixedOrder must be -1 or in [0,12]";
        return r;
    }
    if (opts.horizon < 1 || opts.horizon > 256) {
        r.error = "horizon must be in [1,256]";
        return r;
    }
    if (!finite(opts.ridge) || opts.ridge < 0) {
        r.error = "ridge must be finite and >= 0";
        return r;
    }
    TraceBundle b = bundleOf(seq);
    r.trace = b.trace;
    if (b.fallback) r.warnings.push_back(kFallbackWarn);
    const int n = static_cast<int>(r.trace.size());
    if (n < 4) { r.error = "AR forecast needs at least 4 cues"; return r; }
    r.mean = std::accumulate(r.trace.begin(), r.trace.end(), 0.0) / n;
    for (double v : r.trace) r.variance += (v - r.mean) * (v - r.mean);
    r.variance /= n;

    if (r.variance == 0.0) {
        r.selectedOrder = 0;
        r.intercept = r.mean;
        r.stationary = true;
        r.forecast.assign(static_cast<std::size_t>(opts.horizon), r.mean);
        r.forecastClamped = r.forecast;
        r.forecastStdError.assign(static_cast<std::size_t>(opts.horizon), 0.0);
        r.warnings.push_back("constant trace; forecast is the constant");
        r.valid = true;
        return r;
    }

    int maxOrder = opts.maxOrder;
    // Common selection sample needs m = n - maxOrder > maxOrder + 1.
    while (maxOrder > 0 && n - maxOrder <= maxOrder + 1) --maxOrder;
    if (maxOrder < opts.maxOrder)
        r.warnings.push_back("maxOrder reduced to " +
                             std::to_string(maxOrder) +
                             " for the available cue count");
    int selected = opts.fixedOrder;
    if (selected >= 0 && selected > maxOrder && opts.fixedOrder > 0) {
        // Fixed order still needs its own sample: n - p > p.
        if (n - selected <= 1) {
            r.error = "fixedOrder too large for the cue count";
            return r;
        }
    }
    if (selected < 0) {
        const int tStart = maxOrder;
        const int m = n - tStart;
        double bestScore = kInf;
        selected = 0;
        for (int p = 0; p <= maxOrder; ++p) {
            std::vector<double> phi;
            double rss = 0.0, icpt = 0.0;
            if (!fitAr(r.trace, p, tStart, opts.ridge, icpt, phi, rss)) {
                r.error = "singular AR design";
                return r;
            }
            ArOrderScore sc;
            sc.order = p;
            sc.rss = rss;
            double floored = std::max(rss, 1e-300);
            sc.aic = m * std::log(floored / m) + 2.0 * (p + 2);
            sc.bic = m * std::log(floored / m) +
                     std::log(static_cast<double>(m)) * (p + 2);
            r.orderScores.push_back(sc);
            double score =
                opts.criterion == ArCriterion::Bic ? sc.bic : sc.aic;
            if (score < bestScore - 1e-12) {
                bestScore = score;
                selected = p;
            }
        }
    }
    r.selectedOrder = selected;
    // Refit chosen order on its full sample.
    double rss = 0.0;
    if (!fitAr(r.trace, selected, selected, opts.ridge, r.intercept,
               r.coefficients, rss)) {
        r.error = "singular AR design";
        return r;
    }
    const int mFull = n - selected;
    r.residualVariance =
        rss / static_cast<double>(std::max(1, mFull - selected - 1));
    r.maxRootModulus = maxRootModulus(r.coefficients);
    r.stationary = r.maxRootModulus < 1.0 - 1e-9;
    if (!r.stationary)
        r.warnings.push_back(
            "fitted AR is not stationary (max root modulus " +
            fmt(r.maxRootModulus) +
            "); forecasts may diverge -- treat as diagnostic only");

    // Recursive forecast + psi-weight standard errors.
    std::vector<double> hist = r.trace;
    std::vector<double> psi(static_cast<std::size_t>(opts.horizon), 0.0);
    if (opts.horizon > 0) psi[0] = 1.0;
    for (int h = 1; h < opts.horizon; ++h) {
        double s = 0.0;
        for (int i = 0; i < std::min(selected, h); ++i)
            s += r.coefficients[static_cast<std::size_t>(i)] *
                 psi[static_cast<std::size_t>(h - 1 - i)];
        psi[static_cast<std::size_t>(h)] = s;
    }
    double psiSqSum = 0.0;
    bool outside = false;
    for (int h = 0; h < opts.horizon; ++h) {
        double pred = r.intercept;
        for (int i = 0; i < selected; ++i)
            pred += r.coefficients[static_cast<std::size_t>(i)] *
                    hist[hist.size() - 1 - static_cast<std::size_t>(i)];
        hist.push_back(pred);
        r.forecast.push_back(pred);
        r.forecastClamped.push_back(clamp01(pred));
        if (pred < 0.0 || pred > 1.0) outside = true;
        psiSqSum += psi[static_cast<std::size_t>(h)] *
                    psi[static_cast<std::size_t>(h)];
        r.forecastStdError.push_back(
            std::sqrt(r.residualVariance * psiSqSum));
    }
    if (outside)
        r.warnings.push_back(
            "raw forecast leaves [0,1]; forecastClamped is provided, "
            "the excursion itself is diagnostic");
    r.valid = true;
    return r;
}

std::string ArReport::describe() const {
    if (!valid) return "AR forecast: invalid (" + error + ")";
    std::string s = "AR forecast: order=" + std::to_string(selectedOrder) +
                    " phi=[";
    for (std::size_t i = 0; i < coefficients.size(); ++i) {
        if (i) s += ",";
        s += fmt(coefficients[i]);
    }
    s += "] residualVar=" + fmt(residualVariance, 5) +
         " maxRoot=" + fmt(maxRootModulus) +
         (stationary ? " stationary" : " NON-stationary") + " next=" +
         (forecast.empty() ? std::string("-") : fmt(forecast[0]));
    return s + joinWarnings(warnings);
}

}  // namespace lumen::play15

// LUMEN play20 implementation. Pure functions / value state, demo-mode safe.
#include "lumen/play20/play20.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::play20 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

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

// splitmix64 finaliser / FNV-1a: deterministic across platforms/runs.
std::uint64_t splitmix64(std::uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
std::uint64_t hashKey(const std::string& key) {
    std::uint64_t h = 1469598103934665603ULL;  // FNV offset basis
    for (unsigned char c : key) {
        h ^= c;
        h *= 1099511628211ULL;  // FNV prime
    }
    return splitmix64(h + 0x9e3779b97f4a7c15ULL);
}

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
        if (!finite(cue.timing.delayIn) || !finite(cue.timing.fadeIn))
            return "non-finite cue timing";
    }
    return {};
}

// Settled values per cue in cue order (tracking/block applied by the
// sequence itself; cues are taken in stored order).
std::vector<ValueMap> settledStates(const Sequence& seq) {
    std::vector<ValueMap> out;
    out.reserve(seq.cues.size());
    for (std::size_t i = 0; i < seq.cues.size(); ++i)
        out.push_back(seq.trackedValues(i));
    return out;
}

// Mean settled intensity per cue; absent intensity counts as 0 over
// the union of intensity params, with an all-parameter fallback
// (warned) when the stack stores no intensity at all.
std::vector<double> meanIntensityTrace(const Sequence& seq,
                                       std::vector<std::string>& warnings) {
    auto states = settledStates(seq);
    std::set<ParamId> intensityParams, allParams;
    for (auto& st : states)
        for (auto& [p, v] : st) {
            allParams.insert(p);
            if (v.cls == AttrClass::Intensity) intensityParams.insert(p);
        }
    const std::set<ParamId>* params = &intensityParams;
    if (intensityParams.empty()) {
        params = &allParams;
        warnings.push_back("no intensity parameters; using all parameters");
    }
    std::vector<double> trace;
    trace.reserve(states.size());
    for (auto& st : states) {
        if (params->empty()) {
            trace.push_back(0.0);
            continue;
        }
        double sum = 0.0;
        for (ParamId p : *params) {
            auto it = st.find(p);
            if (it != st.end()) sum += clamp01(it->second.value);
        }
        trace.push_back(sum / static_cast<double>(params->size()));
    }
    return trace;
}

}  // namespace

// ------------------------------------------------------- Holt-Winters forecast
namespace {

struct HwRun {
    double level = 0.0, trend = 0.0;
    std::vector<double> seasonal;
    std::vector<double> fitted, residuals;
    double sse = 0.0;
};

// One Holt-Winters pass with fixed smoothing parameters. Caller has
// validated inputs (seasonal: n >= 2*period; Holt: n >= 3).
HwRun runHoltWinters(const std::vector<double>& x, double alpha, double beta,
                     double gamma, int period) {
    HwRun r;
    const int n = static_cast<int>(x.size());
    int start = 0;
    if (period >= 2) {
        double mean1 = 0.0, mean2 = 0.0;
        for (int i = 0; i < period; ++i) mean1 += x[static_cast<std::size_t>(i)];
        for (int i = 0; i < period; ++i)
            mean2 += x[static_cast<std::size_t>(period + i)];
        mean1 /= period;
        mean2 /= period;
        r.trend = (mean2 - mean1) / period;
        // State as of the end of the first period: level on the
        // deseasonalised trend line there, seasonal indices measured
        // against that line (not the flat mean, which would let the
        // trend leak into the seasonal pattern).
        const double mid = (period - 1) / 2.0;
        r.level = mean1 + r.trend * mid;
        r.seasonal.assign(static_cast<std::size_t>(period), 0.0);
        double sSum = 0.0;
        for (int i = 0; i < period; ++i) {
            r.seasonal[static_cast<std::size_t>(i)] =
                x[static_cast<std::size_t>(i)] -
                (mean1 + r.trend * (i - mid));
            sSum += r.seasonal[static_cast<std::size_t>(i)];
        }
        for (double& s : r.seasonal) s -= sSum / period;  // sum to zero
        start = period;
    } else {
        r.level = x[0];
        r.trend = x[1] - x[0];
        start = 1;
    }
    for (int i = start; i < n; ++i) {
        const std::size_t idx = static_cast<std::size_t>(i);
        const double sOld =
            period >= 2 ? r.seasonal[idx % static_cast<std::size_t>(period)]
                        : 0.0;
        const double fit = r.level + r.trend + sOld;
        r.fitted.push_back(fit);
        r.residuals.push_back(x[idx] - fit);
        r.sse += (x[idx] - fit) * (x[idx] - fit);
        const double levelOld = r.level;
        r.level = alpha * (x[idx] - sOld) +
                  (1.0 - alpha) * (levelOld + r.trend);
        r.trend = beta * (r.level - levelOld) + (1.0 - beta) * r.trend;
        if (period >= 2) {
            double& s = r.seasonal[idx % static_cast<std::size_t>(period)];
            s = gamma * (x[idx] - r.level) + (1.0 - gamma) * sOld;
        }
    }
    return r;
}

}  // namespace

std::string HoltWintersReport::describe() const {
    if (!valid) return "holt-winters invalid: " + error;
    return "holt-winters n=" + std::to_string(n) +
           " period=" + std::to_string(period) +
           " alpha=" + fmt(alpha, 2) + " beta=" + fmt(beta, 2) +
           " gamma=" + fmt(gamma, 2) + " level=" + fmt(level) +
           " trend=" + fmt(trend) + " rmse=" + fmt(rmse) +
           " forecast=" + std::to_string(forecast.size()) + " steps" +
           (gridSearched ? " grid=" + std::to_string(gridEvaluations) : "") +
           joinWarnings(warnings);
}

HoltWintersReport analyzeHoltWinters(const std::vector<double>& series,
                                     const HoltWintersOptions& opts) {
    HoltWintersReport r;
    auto fail = [&r](const std::string& e) {
        r.error = e;
        return r;
    };
    if (!(opts.alpha > 0.0 && opts.alpha < 1.0))
        return fail("alpha must be in (0,1)");
    if (!(opts.beta >= 0.0 && opts.beta <= 1.0))
        return fail("beta must be in [0,1]");
    if (!(opts.gamma >= 0.0 && opts.gamma <= 1.0))
        return fail("gamma must be in [0,1]");
    if (opts.period < 0) return fail("period must be >= 0");
    if (opts.horizon < 0 || opts.horizon > 1000)
        return fail("horizon must be in [0,1000]");
    if (series.size() > 1000000) return fail("series capped at 1e6 points");
    if (opts.gridSearch && series.size() > 50000)
        return fail("grid search capped at 50000 points");
    for (double v : series)
        if (!finite(v)) return fail("non-finite series value");
    const int period = opts.period >= 2 ? opts.period : 0;
    const int n = static_cast<int>(series.size());
    if (period >= 2 && n < 2 * period)
        return fail("seasonal mode needs n >= 2*period");
    if (period == 0 && n < 3) return fail("Holt mode needs n >= 3");

    double alpha = opts.alpha, beta = opts.beta, gamma = opts.gamma;
    HwRun run;
    if (opts.gridSearch) {
        r.gridSearched = true;
        double bestSse = kInf;
        const double grid[] = {0.1, 0.2, 0.3, 0.4, 0.5,
                               0.6, 0.7, 0.8, 0.9};
        const int gammaSteps = period >= 2 ? 9 : 1;
        for (double a : grid)
            for (double b : grid)
                for (int gi = 0; gi < gammaSteps; ++gi) {
                    const double g = period >= 2 ? grid[gi] : gamma;
                    HwRun cand = runHoltWinters(series, a, b, g, period);
                    ++r.gridEvaluations;
                    if (cand.sse < bestSse) {
                        bestSse = cand.sse;
                        alpha = a;
                        beta = b;
                        gamma = g;
                        run = std::move(cand);
                    }
                }
    } else {
        run = runHoltWinters(series, alpha, beta, gamma, period);
    }

    r.valid = true;
    r.n = n;
    r.period = period;
    r.alpha = alpha;
    r.beta = beta;
    r.gamma = gamma;
    r.level = run.level;
    r.trend = run.trend;
    r.seasonal = run.seasonal;
    r.fittedStart = period >= 2 ? period : 1;
    r.fitted = std::move(run.fitted);
    r.residuals = std::move(run.residuals);
    r.sse = run.sse;
    const double m = static_cast<double>(r.residuals.size());
    r.rmse = m > 0 ? std::sqrt(r.sse / m) : 0.0;
    double absSum = 0.0;
    for (double e : r.residuals) absSum += std::abs(e);
    r.mae = m > 0 ? absSum / m : 0.0;
    r.residualStd = r.rmse;
    for (int h = 1; h <= opts.horizon; ++h) {
        double f = r.level + h * r.trend;
        if (period >= 2)
            f += r.seasonal[static_cast<std::size_t>(n + h - 1) %
                            static_cast<std::size_t>(period)];
        const double band = 1.96 * r.residualStd * std::sqrt(h);
        r.forecast.push_back(f);
        r.forecastLower.push_back(f - band);
        r.forecastUpper.push_back(f + band);
    }
    if (period == 0 && opts.gamma != 0.0 && !opts.gridSearch)
        r.warnings.push_back("gamma ignored without a seasonal period");
    if (opts.horizon > n && n > 0)
        r.warnings.push_back("horizon longer than the series; trend "
                             "extrapolation dominates");
    return r;
}

std::string CueForecastReport::describe() const {
    if (!valid) return "cue-forecast invalid: " + error;
    return "cue-forecast cues=" + std::to_string(trace.size()) + " " +
           model.describe() + joinWarnings(warnings);
}

CueForecastReport analyzeCueForecast(const Sequence& seq,
                                     const HoltWintersOptions& opts) {
    CueForecastReport r;
    if (std::string e = validateSeq(seq); !e.empty()) {
        r.error = e;
        return r;
    }
    r.trace = meanIntensityTrace(seq, r.warnings);
    for (const Cue& c : seq.cues) r.cueNumbers.push_back(c.number);
    r.model = analyzeHoltWinters(r.trace, opts);
    if (!r.model.valid) {
        r.error = r.model.error;
        return r;
    }
    bool clipped = false;
    for (double f : r.model.forecast) {
        if (f < 0.0 || f > 1.0) clipped = true;
        r.forecastClipped.push_back(clamp01(f));
    }
    if (clipped)
        r.warnings.push_back(
            "raw forecast leaves [0,1]; forecastClipped is clamped, "
            "model.forecast is not");
    r.valid = true;
    return r;
}

// -------------------------------------------------------- logistic regression
namespace {

double sigmoid(double z) {
    if (z >= 0.0) return 1.0 / (1.0 + std::exp(-z));
    const double e = std::exp(z);
    return e / (1.0 + e);
}

// Solve A x = b by Gaussian elimination with partial pivoting.
// Returns false when (near-)singular. A and b are consumed.
bool solveLinear(std::vector<std::vector<double>> a, std::vector<double> b,
                 std::vector<double>& x) {
    const std::size_t d = b.size();
    for (std::size_t col = 0; col < d; ++col) {
        std::size_t piv = col;
        for (std::size_t row = col + 1; row < d; ++row)
            if (std::abs(a[row][col]) > std::abs(a[piv][col])) piv = row;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (std::size_t row = col + 1; row < d; ++row) {
            const double f = a[row][col] / a[col][col];
            if (f == 0.0) continue;
            for (std::size_t k = col; k < d; ++k) a[row][k] -= f * a[col][k];
            b[row] -= f * b[col];
        }
    }
    x.assign(d, 0.0);
    for (std::size_t i = d; i-- > 0;) {
        double s = b[i];
        for (std::size_t k = i + 1; k < d; ++k) s -= a[i][k] * x[k];
        x[i] = s / a[i][i];
    }
    return true;
}

}  // namespace

std::string LogisticReport::describe() const {
    if (!valid) return "logistic invalid: " + error;
    return "logistic n=" + std::to_string(n) +
           " d=" + std::to_string(featureCount) +
           " pos=" + std::to_string(positives) +
           " acc=" + fmt(accuracy) + " logLoss=" + fmt(logLoss) +
           " brier=" + fmt(brier) +
           " iters=" + std::to_string(iterations) +
           (converged ? " converged" : " NOT-converged") +
           joinWarnings(warnings);
}

LogisticReport fitLogistic(const std::vector<std::vector<double>>& features,
                           const std::vector<int>& labels,
                           const LogisticOptions& opts) {
    LogisticReport r;
    auto fail = [&r](const std::string& e) {
        r.error = e;
        return r;
    };
    if (!(opts.lambda >= 0.0) || !finite(opts.lambda))
        return fail("lambda must be >= 0 and finite");
    if (opts.maxIterations < 1 || opts.maxIterations > 10000)
        return fail("maxIterations must be in [1,10000]");
    if (!(opts.tolerance > 0.0) || !finite(opts.tolerance))
        return fail("tolerance must be > 0");
    if (!(opts.threshold > 0.0 && opts.threshold < 1.0))
        return fail("threshold must be in (0,1)");
    const std::size_t n = features.size();
    if (n != labels.size()) return fail("features/labels size mismatch");
    if (n < 4) return fail("need at least 4 samples");
    if (n > 200000) return fail("samples capped at 200000");
    const std::size_t d = features[0].size();
    if (d < 1 || d > 64) return fail("feature count must be in [1,64]");
    if (n * d > 4000000) return fail("n*d capped at 4e6");
    int positives = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (features[i].size() != d) return fail("ragged feature rows");
        for (double v : features[i])
            if (!finite(v)) return fail("non-finite feature value");
        if (labels[i] != 0 && labels[i] != 1)
            return fail("labels must be 0 or 1");
        positives += labels[i];
    }
    if (positives == 0 || positives == static_cast<int>(n))
        return fail("both classes are required");

    // Standardise (population std); constant features get scale 1 and
    // a permanently-zero standardised column.
    r.means.assign(d, 0.0);
    r.scales.assign(d, 1.0);
    for (auto& row : features)
        for (std::size_t j = 0; j < d; ++j) r.means[j] += row[j];
    for (double& m : r.means) m /= static_cast<double>(n);
    std::vector<double> var(d, 0.0);
    for (auto& row : features)
        for (std::size_t j = 0; j < d; ++j) {
            const double diff = row[j] - r.means[j];
            var[j] += diff * diff;
        }
    std::vector<char> constant(d, 0);
    for (std::size_t j = 0; j < d; ++j) {
        const double sd = std::sqrt(var[j] / static_cast<double>(n));
        if (sd < 1e-14) {
            constant[j] = 1;
            r.warnings.push_back("feature " + std::to_string(j) +
                                 " is constant; coefficient fixed at 0");
        } else {
            r.scales[j] = sd;
        }
    }
    // Design matrix with intercept column 0.
    const std::size_t p = d + 1;
    std::vector<std::vector<double>> z(n, std::vector<double>(p, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        z[i][0] = 1.0;
        for (std::size_t j = 0; j < d; ++j)
            z[i][j + 1] = constant[j]
                              ? 0.0
                              : (features[i][j] - r.means[j]) / r.scales[j];
    }
    const double reg = opts.lambda / static_cast<double>(n);
    auto objective = [&](const std::vector<double>& beta) {
        double nll = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            double eta = 0.0;
            for (std::size_t j = 0; j < p; ++j) eta += z[i][j] * beta[j];
            // log(1+exp(eta)) - y*eta, stably.
            nll += std::max(eta, 0.0) + std::log1p(std::exp(-std::abs(eta))) -
                   labels[i] * eta;
        }
        double pen = 0.0;
        for (std::size_t j = 1; j < p; ++j) pen += beta[j] * beta[j];
        return nll / static_cast<double>(n) + 0.5 * reg * pen;
    };

    std::vector<double> beta(p, 0.0);
    double obj = objective(beta);
    bool converged = false;
    int iterations = 0;
    double gradNorm = kInf;
    for (int iter = 0; iter < opts.maxIterations; ++iter) {
        iterations = iter + 1;
        std::vector<double> grad(p, 0.0);
        std::vector<std::vector<double>> hess(p, std::vector<double>(p, 0.0));
        for (std::size_t i = 0; i < n; ++i) {
            double eta = 0.0;
            for (std::size_t j = 0; j < p; ++j) eta += z[i][j] * beta[j];
            const double prob = sigmoid(eta);
            const double resid = prob - labels[i];
            const double w = std::max(prob * (1.0 - prob), 1e-12);
            for (std::size_t a = 0; a < p; ++a) {
                grad[a] += z[i][a] * resid;
                for (std::size_t b = a; b < p; ++b)
                    hess[a][b] += z[i][a] * z[i][b] * w;
            }
        }
        for (std::size_t a = 0; a < p; ++a) {
            grad[a] /= static_cast<double>(n);
            for (std::size_t b = a; b < p; ++b) {
                hess[a][b] /= static_cast<double>(n);
                hess[b][a] = hess[a][b];
            }
        }
        for (std::size_t j = 1; j < p; ++j) {
            grad[j] += reg * beta[j];
            hess[j][j] += reg;
        }
        // Tiny ridge on every diagonal keeps the Newton system
        // solvable under separation / collinearity without moving
        // the optimum materially.
        for (std::size_t j = 0; j < p; ++j) hess[j][j] += 1e-12;
        gradNorm = 0.0;
        for (double g : grad) gradNorm = std::max(gradNorm, std::abs(g));
        if (gradNorm <= opts.tolerance) {
            converged = true;
            iterations = iter;
            break;
        }
        std::vector<double> step;
        if (!solveLinear(hess, grad, step)) {
            r.warnings.push_back("singular Newton system; stopped early");
            break;
        }
        // Step halving: never accept an objective increase.
        double scale = 1.0;
        bool accepted = false;
        for (int halve = 0; halve < 60; ++halve) {
            std::vector<double> cand(p);
            for (std::size_t j = 0; j < p; ++j)
                cand[j] = beta[j] - scale * step[j];
            const double candObj = objective(cand);
            if (finite(candObj) && candObj <= obj + 1e-15) {
                beta = std::move(cand);
                obj = candObj;
                accepted = true;
                break;
            }
            scale *= 0.5;
        }
        if (!accepted) {
            r.warnings.push_back("line search failed; stopped early");
            break;
        }
    }
    // Final gradient norm at the returned point (the loop's last
    // value may predate the final step).
    {
        std::vector<double> grad(p, 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            double eta = 0.0;
            for (std::size_t j = 0; j < p; ++j) eta += z[i][j] * beta[j];
            const double resid = sigmoid(eta) - labels[i];
            for (std::size_t a = 0; a < p; ++a) grad[a] += z[i][a] * resid;
        }
        gradNorm = 0.0;
        for (std::size_t a = 0; a < p; ++a) {
            double g = grad[a] / static_cast<double>(n);
            if (a >= 1) g += reg * beta[a];
            gradNorm = std::max(gradNorm, std::abs(g));
        }
        if (gradNorm <= opts.tolerance) converged = true;
    }

    r.valid = true;
    r.n = static_cast<int>(n);
    r.featureCount = static_cast<int>(d);
    r.positives = positives;
    r.standardizedIntercept = beta[0];
    r.standardizedCoefficients.assign(beta.begin() + 1, beta.end());
    r.coefficients.assign(d, 0.0);
    r.intercept = beta[0];
    for (std::size_t j = 0; j < d; ++j) {
        r.coefficients[j] = constant[j] ? 0.0 : beta[j + 1] / r.scales[j];
        r.intercept -= beta[j + 1] * r.means[j] / r.scales[j];
    }
    r.iterations = iterations;
    r.converged = converged;
    r.gradientNorm = gradNorm;
    double logLoss = 0.0, brier = 0.0;
    int correct = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double eta = 0.0;
        for (std::size_t j = 0; j < p; ++j) eta += z[i][j] * beta[j];
        const double prob = sigmoid(eta);
        r.probabilities.push_back(prob);
        const int pred = prob >= opts.threshold ? 1 : 0;
        r.predicted.push_back(pred);
        const double pc = std::clamp(prob, 1e-15, 1.0 - 1e-15);
        logLoss += -(labels[i] ? std::log(pc) : std::log(1.0 - pc));
        brier += (prob - labels[i]) * (prob - labels[i]);
        if (pred == labels[i]) ++correct;
        if (pred == 1 && labels[i] == 1) ++r.truePositives;
        if (pred == 1 && labels[i] == 0) ++r.falsePositives;
        if (pred == 0 && labels[i] == 0) ++r.trueNegatives;
        if (pred == 0 && labels[i] == 1) ++r.falseNegatives;
    }
    r.logLoss = logLoss / static_cast<double>(n);
    r.brier = brier / static_cast<double>(n);
    r.accuracy = static_cast<double>(correct) / static_cast<double>(n);
    if (r.truePositives + r.falseNegatives > 0)
        r.sensitivity = static_cast<double>(r.truePositives) /
                        (r.truePositives + r.falseNegatives);
    if (r.trueNegatives + r.falsePositives > 0)
        r.specificity = static_cast<double>(r.trueNegatives) /
                        (r.trueNegatives + r.falsePositives);
    if (r.truePositives + r.falsePositives > 0)
        r.precision = static_cast<double>(r.truePositives) /
                      (r.truePositives + r.falsePositives);
    double maxBeta = 0.0;
    for (double b : r.standardizedCoefficients)
        maxBeta = std::max(maxBeta, std::abs(b));
    if (opts.lambda == 0.0 && r.accuracy == 1.0 && maxBeta > 5.0)
        r.warnings.push_back(
            "separable data with lambda=0: coefficients keep growing; "
            "probabilities are overconfident");
    if (!converged)
        r.warnings.push_back("did not converge within maxIterations");
    return r;
}

double predictLogisticProbability(const LogisticReport& model,
                                  const std::vector<double>& features) {
    if (!model.valid ||
        features.size() != static_cast<std::size_t>(model.featureCount))
        return kNaN;
    double eta = model.intercept;
    for (std::size_t j = 0; j < features.size(); ++j) {
        if (!finite(features[j])) return kNaN;
        eta += model.coefficients[j] * features[j];
    }
    return sigmoid(eta);
}

// -------------------------------------------------------------- HyperLogLog
HyperLogLog::HyperLogLog(const HyperLogLogOptions& opts) {
    if (opts.precision < 4 || opts.precision > 18) return;  // invalid
    precision_ = opts.precision;
    regs_.assign(std::size_t{1} << precision_, 0);
}

std::size_t HyperLogLog::zeroRegisters() const {
    std::size_t z = 0;
    for (std::uint8_t v : regs_)
        if (v == 0) ++z;
    return z;
}

double HyperLogLog::standardError() const {
    if (!valid()) return kNaN;
    return 1.04 / std::sqrt(static_cast<double>(regs_.size()));
}

double HyperLogLog::estimate() const {
    if (!valid()) return kNaN;
    const double m = static_cast<double>(regs_.size());
    double alpha;
    if (regs_.size() == 16) alpha = 0.673;
    else if (regs_.size() == 32) alpha = 0.697;
    else if (regs_.size() == 64) alpha = 0.709;
    else alpha = 0.7213 / (1.0 + 1.079 / m);
    double sum = 0.0;
    std::size_t zeros = 0;
    for (std::uint8_t v : regs_) {
        sum += std::ldexp(1.0, -static_cast<int>(v));
        if (v == 0) ++zeros;
    }
    double est = alpha * m * m / sum;
    // Small-range correction: linear counting.
    if (est <= 2.5 * m && zeros > 0)
        est = m * std::log(m / static_cast<double>(zeros));
    return est;
}

bool HyperLogLog::addHash(std::uint64_t hash) {
    if (!valid()) return false;
    const std::size_t idx =
        static_cast<std::size_t>(hash >> (64 - precision_));
    const std::uint64_t rest = hash << precision_;
    // rho = position of first 1-bit in the remaining bits, 1-based,
    // capped at 64-p+1 when the rest is all zero.
    int rho = 1;
    if (rest == 0) {
        rho = 64 - precision_ + 1;
    } else {
        rho = std::countl_zero(rest) + 1;
        if (rho > 64 - precision_ + 1) rho = 64 - precision_ + 1;
    }
    auto& reg = regs_[idx];
    if (rho > reg) reg = static_cast<std::uint8_t>(rho);
    ++insertCalls_;
    return true;
}

bool HyperLogLog::add(const std::string& key) {
    return addHash(hashKey(key));
}

bool HyperLogLog::merge(const HyperLogLog& other) {
    if (!valid() || !other.valid() || precision_ != other.precision_)
        return false;
    for (std::size_t i = 0; i < regs_.size(); ++i)
        regs_[i] = std::max(regs_[i], other.regs_[i]);
    insertCalls_ += other.insertCalls_;
    return true;
}

std::string HyperLogLog::describe() const {
    if (!valid()) return "hyperloglog invalid";
    return "hyperloglog p=" + std::to_string(precision_) +
           " m=" + std::to_string(regs_.size()) +
           " inserts=" + std::to_string(insertCalls_) +
           " estimate=" + fmt(estimate(), 1) +
           " se=" + fmt(standardError(), 4);
}

// ------------------------------------------------------------ Count-Min sketch
CountMinSketch::CountMinSketch(const CountMinOptions& opts) {
    std::size_t width = opts.width;
    int depth = opts.depth;
    if (width == 0) {
        if (!(opts.epsilon > 0.0 && opts.epsilon < 1.0)) return;
        width = static_cast<std::size_t>(
            std::ceil(std::exp(1.0) / opts.epsilon));
    }
    if (depth == 0) {
        if (!(opts.delta > 0.0 && opts.delta < 1.0)) return;
        depth = static_cast<int>(std::ceil(std::log(1.0 / opts.delta)));
    }
    if (width < 1 || width > 1000000 || depth < 1 || depth > 64) return;
    if (width * static_cast<std::size_t>(depth) > 16000000) return;
    width_ = width;
    depth_ = depth;
    cells_.assign(width_ * static_cast<std::size_t>(depth_), 0);
}

double CountMinSketch::effectiveEpsilon() const {
    if (!valid()) return kNaN;
    return std::exp(1.0) / static_cast<double>(width_);
}

double CountMinSketch::errorBound() const {
    if (!valid()) return kNaN;
    return effectiveEpsilon() * static_cast<double>(total_);
}

namespace {
// Double hashing: cell_i = (h1 + i*h2) mod width, h2 forced odd.
std::pair<std::uint64_t, std::uint64_t> hashPair(const std::string& key) {
    const std::uint64_t h1 = hashKey(key);
    const std::uint64_t h2 = splitmix64(h1 ^ 0xa0761d6478bd642fULL) | 1ULL;
    return {h1, h2};
}
}  // namespace

bool CountMinSketch::add(const std::string& key, long long count) {
    if (!valid() || count <= 0) return false;
    const auto [h1, h2] = hashPair(key);
    for (int row = 0; row < depth_; ++row) {
        const std::size_t col = static_cast<std::size_t>(
            (h1 + static_cast<std::uint64_t>(row) * h2) % width_);
        cells_[static_cast<std::size_t>(row) * width_ + col] += count;
    }
    total_ += count;
    return true;
}

long long CountMinSketch::estimate(const std::string& key) const {
    if (!valid()) return -1;
    const auto [h1, h2] = hashPair(key);
    long long best = std::numeric_limits<long long>::max();
    for (int row = 0; row < depth_; ++row) {
        const std::size_t col = static_cast<std::size_t>(
            (h1 + static_cast<std::uint64_t>(row) * h2) % width_);
        best = std::min(best,
                        cells_[static_cast<std::size_t>(row) * width_ + col]);
    }
    return best;
}

bool CountMinSketch::merge(const CountMinSketch& other) {
    if (!valid() || !other.valid() || width_ != other.width_ ||
        depth_ != other.depth_)
        return false;
    for (std::size_t i = 0; i < cells_.size(); ++i)
        cells_[i] += other.cells_[i];
    total_ += other.total_;
    return true;
}

std::vector<std::pair<std::string, long long>> CountMinSketch::heavyHitters(
    const std::vector<std::string>& candidates, long long minEstimate) const {
    std::vector<std::pair<std::string, long long>> out;
    if (!valid()) return out;
    std::vector<std::pair<long long, std::size_t>> scored;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const long long est = estimate(candidates[i]);
        if (est >= minEstimate) scored.emplace_back(est, i);
    }
    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) {
                  if (a.first != b.first) return a.first > b.first;
                  return a.second < b.second;
              });
    for (auto& [est, i] : scored) out.emplace_back(candidates[i], est);
    return out;
}

std::string CountMinSketch::describe() const {
    if (!valid()) return "count-min invalid";
    return "count-min width=" + std::to_string(width_) +
           " depth=" + std::to_string(depth_) +
           " total=" + std::to_string(total_) +
           " eps=" + fmt(effectiveEpsilon(), 5) +
           " errBound=" + fmt(errorBound(), 1);
}

// ---------------------------------------------------------------- Fenwick tree
FenwickTree::FenwickTree(std::size_t size)
    : values_(size, 0.0), bit_(size + 1, 0.0) {}

FenwickTree FenwickTree::fromValues(const std::vector<double>& values) {
    for (double v : values)
        if (!finite(v)) return FenwickTree{};
    FenwickTree t(values.size());
    t.values_ = values;
    // O(n) build: seed leaves, then propagate to parent ranges.
    for (std::size_t i = 0; i < values.size(); ++i)
        t.bit_[i + 1] = values[i];
    for (std::size_t i = 1; i <= values.size(); ++i) {
        const std::size_t parent = i + (i & (~i + 1));
        if (parent <= values.size()) t.bit_[parent] += t.bit_[i];
    }
    return t;
}

double FenwickTree::pointValue(std::size_t index) const {
    if (index >= values_.size()) return kNaN;
    return values_[index];
}

double FenwickTree::prefixSum(std::size_t count) const {
    if (count > values_.size()) count = values_.size();
    double sum = 0.0;
    for (std::size_t i = count; i > 0; i -= (i & (~i + 1))) sum += bit_[i];
    return sum;
}

double FenwickTree::total() const { return prefixSum(values_.size()); }

double FenwickTree::rangeSum(std::size_t first,
                             std::size_t lastExclusive) const {
    if (first >= lastExclusive || first >= values_.size()) return 0.0;
    return prefixSum(lastExclusive) - prefixSum(first);
}

bool FenwickTree::add(std::size_t index, double delta) {
    if (index >= values_.size() || !finite(delta)) return false;
    values_[index] += delta;
    for (std::size_t i = index + 1; i <= values_.size(); i += (i & (~i + 1)))
        bit_[i] += delta;
    return true;
}

bool FenwickTree::set(std::size_t index, double value) {
    if (index >= values_.size() || !finite(value)) return false;
    return add(index, value - values_[index]);
}

long long FenwickTree::findByCumulative(double target) const {
    if (values_.empty() || !finite(target) || target <= 0.0) return -1;
    for (double v : values_)
        if (v < 0.0) return -1;  // binary lifting needs non-negative
    if (target > total()) return -1;
    // Largest power of two <= n, then descend keeping prefix < target.
    std::size_t idx = 0;
    std::size_t step = 1;
    while (step * 2 <= values_.size()) step *= 2;
    double acc = 0.0;
    for (std::size_t s = step; s > 0; s >>= 1) {
        const std::size_t next = idx + s;
        if (next <= values_.size() && acc + bit_[next] < target) {
            idx = next;
            acc += bit_[next];
        }
    }
    // idx is the count of elements strictly before the crossing one.
    if (idx >= values_.size()) return -1;
    return static_cast<long long>(idx);
}

std::string FenwickTree::describe() const {
    if (!valid()) return "fenwick invalid";
    return "fenwick n=" + std::to_string(values_.size()) +
           " total=" + fmt(total());
}

double CueRangeIndexReport::rangeMeanIntensity(std::size_t first,
                                               std::size_t last) const {
    if (!valid || first > last || last >= cueNumbers.size()) return -1.0;
    return intensityIndex.rangeSum(first, last + 1) /
           static_cast<double>(last - first + 1);
}

double CueRangeIndexReport::cumulativeFadeBefore(std::size_t index) const {
    if (!valid || index > cueNumbers.size()) return -1.0;
    return fadeIndex.prefixSum(index);
}

std::string CueRangeIndexReport::describe() const {
    if (!valid) return "cue-range-index invalid: " + error;
    return "cue-range-index cues=" + std::to_string(cueNumbers.size()) +
           " intensityTotal=" + fmt(intensityIndex.total()) +
           " fadeTotal=" + fmt(fadeIndex.total()) + "s" +
           joinWarnings(warnings);
}

CueRangeIndexReport buildCueRangeIndex(const Sequence& seq) {
    CueRangeIndexReport r;
    if (std::string e = validateSeq(seq); !e.empty()) {
        r.error = e;
        return r;
    }
    r.meanIntensity = meanIntensityTrace(seq, r.warnings);
    for (const Cue& c : seq.cues) {
        r.cueNumbers.push_back(c.number);
        const double fade = std::max(0.0, c.timing.delayIn) +
                            std::max(0.0, c.timing.fadeIn);
        if (c.timing.delayIn < 0.0 || c.timing.fadeIn < 0.0)
            r.warnings.push_back("cue " + cueFmt(c.number) +
                                 " has negative timing; clamped to 0");
        r.fadeSeconds.push_back(fade);
    }
    r.intensityIndex = FenwickTree::fromValues(r.meanIntensity);
    r.fadeIndex = FenwickTree::fromValues(r.fadeSeconds);
    r.valid = r.intensityIndex.valid() && r.fadeIndex.valid();
    if (!r.valid) r.error = "index build failed";
    return r;
}

// ------------------------------------------------- SCC / condensation / topo
std::string DependencyReport::describe() const {
    if (!valid) return "dependencies invalid: " + error;
    return "dependencies nodes=" + std::to_string(nodeCount) +
           " edges=" + std::to_string(uniqueEdgeCount) +
           " components=" + std::to_string(componentCount) +
           " cyclic=" + std::to_string(cyclicComponents.size()) +
           (isDag ? " dag" : " CYCLIC") +
           " longestChain=" + std::to_string(longestChainLength) +
           joinWarnings(warnings);
}

DependencyReport analyzeDependencies(
    int nodeCount, const std::vector<std::pair<int, int>>& edges) {
    DependencyReport r;
    auto fail = [&r](const std::string& e) {
        r.error = e;
        return r;
    };
    if (nodeCount < 1 || nodeCount > 200000)
        return fail("nodeCount must be in [1,200000]");
    if (edges.size() > 2000000) return fail("edges capped at 2e6");
    r.nodeCount = nodeCount;
    r.edgeCount = static_cast<long long>(edges.size());

    std::vector<std::pair<int, int>> uniq = edges;
    for (auto& [u, v] : uniq)
        if (u < 0 || u >= nodeCount || v < 0 || v >= nodeCount)
            return fail("edge endpoint out of range");
    std::sort(uniq.begin(), uniq.end());
    uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
    r.uniqueEdgeCount = static_cast<long long>(uniq.size());
    if (r.uniqueEdgeCount < r.edgeCount)
        r.warnings.push_back("duplicate edges removed");

    const std::size_t n = static_cast<std::size_t>(nodeCount);
    std::vector<std::vector<int>> adj(n), radj(n);
    std::vector<char> selfLoop(n, 0);
    for (auto& [u, v] : uniq) {
        if (u == v) {
            selfLoop[static_cast<std::size_t>(u)] = 1;
            continue;
        }
        adj[static_cast<std::size_t>(u)].push_back(v);
        radj[static_cast<std::size_t>(v)].push_back(u);
    }
    for (std::size_t i = 0; i < n; ++i) {
        std::sort(adj[i].begin(), adj[i].end());
        std::sort(radj[i].begin(), radj[i].end());
        if (selfLoop[i]) r.selfLoopNodes.push_back(static_cast<int>(i));
    }

    // Kosaraju pass 1: iterative DFS finishing order.
    std::vector<char> visited(n, 0);
    std::vector<int> finishOrder;
    finishOrder.reserve(n);
    for (std::size_t s = 0; s < n; ++s) {
        if (visited[s]) continue;
        std::vector<std::pair<int, std::size_t>> stack;
        stack.emplace_back(static_cast<int>(s), 0);
        visited[s] = 1;
        while (!stack.empty()) {
            auto& [node, nextIdx] = stack.back();
            const auto& nbrs = adj[static_cast<std::size_t>(node)];
            if (nextIdx < nbrs.size()) {
                const int nb = nbrs[nextIdx++];
                if (!visited[static_cast<std::size_t>(nb)]) {
                    visited[static_cast<std::size_t>(nb)] = 1;
                    stack.emplace_back(nb, 0);
                }
            } else {
                finishOrder.push_back(node);
                stack.pop_back();
            }
        }
    }
    // Pass 2: assign components on the reversed graph.
    std::vector<int> comp(n, -1);
    std::vector<std::vector<int>> comps;
    for (std::size_t fi = finishOrder.size(); fi-- > 0;) {
        const int s = finishOrder[fi];
        if (comp[static_cast<std::size_t>(s)] != -1) continue;
        const int cid = static_cast<int>(comps.size());
        std::vector<int> members;
        std::vector<int> stack{s};
        comp[static_cast<std::size_t>(s)] = cid;
        while (!stack.empty()) {
            const int node = stack.back();
            stack.pop_back();
            members.push_back(node);
            for (int nb : radj[static_cast<std::size_t>(node)])
                if (comp[static_cast<std::size_t>(nb)] == -1) {
                    comp[static_cast<std::size_t>(nb)] = cid;
                    stack.push_back(nb);
                }
        }
        std::sort(members.begin(), members.end());
        comps.push_back(std::move(members));
    }
    // Renumber components by smallest member for determinism.
    std::vector<int> order(comps.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return comps[static_cast<std::size_t>(a)].front() <
               comps[static_cast<std::size_t>(b)].front();
    });
    std::vector<int> remap(comps.size());
    r.components.resize(comps.size());
    for (std::size_t newId = 0; newId < order.size(); ++newId) {
        remap[static_cast<std::size_t>(order[newId])] =
            static_cast<int>(newId);
        r.components[newId] = comps[static_cast<std::size_t>(order[newId])];
    }
    r.componentOf.assign(n, -1);
    for (std::size_t i = 0; i < n; ++i)
        r.componentOf[i] = remap[static_cast<std::size_t>(comp[i])];
    r.componentCount = static_cast<int>(r.components.size());
    const std::size_t cnum = r.components.size();

    for (std::size_t c = 0; c < cnum; ++c) {
        bool cyclic = r.components[c].size() > 1;
        if (!cyclic && selfLoop[static_cast<std::size_t>(
                           r.components[c].front())])
            cyclic = true;
        if (cyclic) r.cyclicComponents.push_back(static_cast<int>(c));
    }
    r.isDag = r.cyclicComponents.empty();

    // Condensation edges + Kahn topological order (smallest id first).
    std::set<std::pair<int, int>> condSet;
    for (auto& [u, v] : uniq) {
        const int cu = r.componentOf[static_cast<std::size_t>(u)];
        const int cv = r.componentOf[static_cast<std::size_t>(v)];
        if (cu != cv) condSet.emplace(cu, cv);
    }
    r.condensationEdges.assign(condSet.begin(), condSet.end());
    std::vector<std::vector<int>> cadj(cnum);
    std::vector<int> indeg(cnum, 0), outdeg(cnum, 0);
    for (auto& [cu, cv] : r.condensationEdges) {
        cadj[static_cast<std::size_t>(cu)].push_back(cv);
        ++indeg[static_cast<std::size_t>(cv)];
        ++outdeg[static_cast<std::size_t>(cu)];
    }
    for (std::size_t c = 0; c < cnum; ++c) {
        if (indeg[c] == 0) r.sourceComponents.push_back(static_cast<int>(c));
        if (outdeg[c] == 0) r.sinkComponents.push_back(static_cast<int>(c));
    }
    std::priority_queue<int, std::vector<int>, std::greater<int>> ready;
    std::vector<int> indegWork = indeg;
    for (std::size_t c = 0; c < cnum; ++c)
        if (indegWork[c] == 0) ready.push(static_cast<int>(c));
    while (!ready.empty()) {
        const int c = ready.top();
        ready.pop();
        r.topologicalOrder.push_back(c);
        for (int nb : cadj[static_cast<std::size_t>(c)])
            if (--indegWork[static_cast<std::size_t>(nb)] == 0)
                ready.push(nb);
    }
    // Longest chain DP over the topological order.
    std::vector<int> depth(cnum, 1), pred(cnum, -1);
    for (int c : r.topologicalOrder)
        for (int nb : cadj[static_cast<std::size_t>(c)]) {
            const int cand = depth[static_cast<std::size_t>(c)] + 1;
            if (cand > depth[static_cast<std::size_t>(nb)]) {
                depth[static_cast<std::size_t>(nb)] = cand;
                pred[static_cast<std::size_t>(nb)] = c;
            }
        }
    int bestEnd = -1;
    for (std::size_t c = 0; c < cnum; ++c)
        if (bestEnd == -1 || depth[c] > depth[static_cast<std::size_t>(bestEnd)])
            bestEnd = static_cast<int>(c);
    r.longestChainLength = bestEnd == -1 ? 0 : depth[static_cast<std::size_t>(bestEnd)];
    for (int c = bestEnd; c != -1; c = pred[static_cast<std::size_t>(c)])
        r.longestChain.push_back(c);
    std::reverse(r.longestChain.begin(), r.longestChain.end());

    if (!r.isDag)
        r.warnings.push_back(
            std::to_string(r.cyclicComponents.size()) +
            " cyclic component(s): dependency cycle present");
    r.valid = true;
    return r;
}

// ------------------------------------------------------ Levenshtein / fuzzy
namespace {

struct Codepoint {
    std::uint32_t code;
    std::string bytes;
};

// Decode UTF-8 into codepoints; any invalid byte becomes its own
// symbol (code >= 0x110000) so distance stays well-defined on
// arbitrary byte strings.
std::vector<Codepoint> decodeUtf8(const std::string& s) {
    std::vector<Codepoint> out;
    std::size_t i = 0;
    while (i < s.size()) {
        const auto b0 = static_cast<unsigned char>(s[i]);
        std::size_t len = 0;
        std::uint32_t code = 0;
        if (b0 < 0x80) { len = 1; code = b0; }
        else if ((b0 & 0xE0) == 0xC0) { len = 2; code = b0 & 0x1F; }
        else if ((b0 & 0xF0) == 0xE0) { len = 3; code = b0 & 0x0F; }
        else if ((b0 & 0xF8) == 0xF0) { len = 4; code = b0 & 0x07; }
        bool ok = len > 0 && i + len <= s.size();
        if (ok && len > 1) {
            for (std::size_t k = 1; k < len; ++k) {
                const auto bk = static_cast<unsigned char>(s[i + k]);
                if ((bk & 0xC0) != 0x80) { ok = false; break; }
                code = (code << 6) | (bk & 0x3F);
            }
            // Reject overlong forms and surrogates/out-of-range.
            const std::uint32_t minCode =
                len == 2 ? 0x80 : len == 3 ? 0x800 : 0x10000;
            if (code < minCode || code > 0x10FFFF ||
                (code >= 0xD800 && code <= 0xDFFF))
                ok = false;
        }
        if (!ok) {
            out.push_back({0x110000u + b0, s.substr(i, 1)});
            ++i;
        } else {
            out.push_back({code, s.substr(i, len)});
            i += len;
        }
    }
    return out;
}

std::uint32_t foldCode(std::uint32_t code, bool caseSensitive) {
    if (!caseSensitive && code >= 'A' && code <= 'Z') code += 'a' - 'A';
    return code;
}

std::string validateEditOptions(const EditOptions& o) {
    if (!(o.insertCost > 0.0) || !finite(o.insertCost))
        return "insertCost must be > 0";
    if (!(o.deleteCost > 0.0) || !finite(o.deleteCost))
        return "deleteCost must be > 0";
    if (!(o.substituteCost > 0.0) || !finite(o.substituteCost))
        return "substituteCost must be > 0";
    return {};
}

// Full DP with traceback; caller validated sizes/costs.
EditReport editImpl(const std::string& a, const std::string& b,
                    const EditOptions& opts) {
    EditReport r;
    const auto ca = decodeUtf8(a);
    const auto cb = decodeUtf8(b);
    const std::size_t na = ca.size(), nb = cb.size();
    r.lengthA = static_cast<int>(na);
    r.lengthB = static_cast<int>(nb);
    // dp[i][j] = cost of turning a[:i] into b[:j].
    std::vector<std::vector<double>> dp(na + 1,
                                        std::vector<double>(nb + 1, 0.0));
    for (std::size_t i = 1; i <= na; ++i) dp[i][0] = i * opts.deleteCost;
    for (std::size_t j = 1; j <= nb; ++j) dp[0][j] = j * opts.insertCost;
    for (std::size_t i = 1; i <= na; ++i)
        for (std::size_t j = 1; j <= nb; ++j) {
            const bool same = foldCode(ca[i - 1].code, opts.caseSensitive) ==
                              foldCode(cb[j - 1].code, opts.caseSensitive);
            const double sub =
                dp[i - 1][j - 1] + (same ? 0.0 : opts.substituteCost);
            const double del = dp[i - 1][j] + opts.deleteCost;
            const double ins = dp[i][j - 1] + opts.insertCost;
            dp[i][j] = std::min({sub, del, ins});
        }
    r.cost = dp[na][nb];
    const std::size_t longest = std::max(na, nb);
    r.similarity = longest == 0
                       ? 1.0
                       : clamp01(1.0 - r.cost / static_cast<double>(longest));
    // Traceback, preferring diagonal (keep/substitute), then delete,
    // then insert on ties -- deterministic alignment.
    std::vector<EditOp> rev;
    std::size_t i = na, j = nb;
    const double eps = 1e-12;
    while (i > 0 || j > 0) {
        if (i > 0 && j > 0) {
            const bool same = foldCode(ca[i - 1].code, opts.caseSensitive) ==
                              foldCode(cb[j - 1].code, opts.caseSensitive);
            const double sub =
                dp[i - 1][j - 1] + (same ? 0.0 : opts.substituteCost);
            if (std::abs(dp[i][j] - sub) <= eps) {
                rev.push_back({same ? EditOpKind::Keep
                                    : EditOpKind::Substitute,
                               ca[i - 1].bytes, cb[j - 1].bytes});
                --i;
                --j;
                continue;
            }
        }
        if (i > 0 && std::abs(dp[i][j] - (dp[i - 1][j] + opts.deleteCost)) <=
                         eps) {
            rev.push_back({EditOpKind::Delete, ca[i - 1].bytes, {}});
            --i;
            continue;
        }
        // Insert is the only remaining move.
        rev.push_back({EditOpKind::Insert, {}, cb[j - 1].bytes});
        --j;
    }
    r.alignment.assign(rev.rbegin(), rev.rend());
    r.valid = true;
    return r;
}

}  // namespace

std::string EditReport::describe() const {
    if (!valid) return "edit-distance invalid: " + error;
    return "edit-distance cost=" + fmt(cost, 2) +
           " len=" + std::to_string(lengthA) + "/" +
           std::to_string(lengthB) + " similarity=" + fmt(similarity) +
           joinWarnings(warnings);
}

EditReport editDistance(const std::string& a, const std::string& b,
                        const EditOptions& opts) {
    EditReport r;
    if (std::string e = validateEditOptions(opts); !e.empty()) {
        r.error = e;
        return r;
    }
    const std::size_t na = decodeUtf8(a).size();
    const std::size_t nb = decodeUtf8(b).size();
    if (na > 10000 || nb > 10000) {
        r.error = "strings capped at 10000 codepoints";
        return r;
    }
    if ((na + 1) * (nb + 1) > 4000000) {
        r.error = "DP table capped at 4e6 cells";
        return r;
    }
    return editImpl(a, b, opts);
}

std::string FuzzyReport::describe() const {
    if (!valid) return "fuzzy-search invalid: " + error;
    std::string s = "fuzzy-search evaluated=" + std::to_string(evaluated) +
                    " matches=" + std::to_string(matches.size());
    if (!matches.empty())
        s += " best=\"" + matches.front().candidate +
             "\" cost=" + fmt(matches.front().cost, 2);
    return s + joinWarnings(warnings);
}

FuzzyReport fuzzySearchNames(const std::string& query,
                             const std::vector<std::string>& candidates,
                             const FuzzyOptions& opts) {
    FuzzyReport r;
    auto fail = [&r](const std::string& e) {
        r.error = e;
        return r;
    };
    if (std::string e = validateEditOptions(opts.edit); !e.empty())
        return fail(e);
    if (opts.topK < 1) return fail("topK must be >= 1");
    if (candidates.size() > 100000) return fail("candidates capped at 100000");
    const std::size_t qlen = decodeUtf8(query).size();
    if (qlen > 10000) return fail("query capped at 10000 codepoints");
    long long cells = 0;
    for (const auto& c : candidates) {
        const std::size_t clen = decodeUtf8(c).size();
        if (clen > 10000) return fail("candidate capped at 10000 codepoints");
        cells += static_cast<long long>((qlen + 1) * (clen + 1));
        if (cells > 50000000) return fail("total DP cells capped at 50e6");
    }
    std::vector<FuzzyMatch> all;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        EditReport e = editImpl(query, candidates[i], opts.edit);
        ++r.evaluated;
        if (opts.maxCost >= 0.0 && e.cost > opts.maxCost) continue;
        all.push_back({static_cast<int>(i), candidates[i], e.cost,
                       e.similarity});
    }
    std::sort(all.begin(), all.end(), [](const FuzzyMatch& x,
                                         const FuzzyMatch& y) {
        if (x.cost != y.cost) return x.cost < y.cost;
        return x.index < y.index;
    });
    if (static_cast<int>(all.size()) > opts.topK)
        all.resize(static_cast<std::size_t>(opts.topK));
    r.matches = std::move(all);
    if (candidates.empty()) r.warnings.push_back("no candidates supplied");
    r.valid = true;
    return r;
}

// -------------------------------------------------------------- Nelder-Mead
std::string NelderMeadReport::describe() const {
    if (!valid) return "nelder-mead invalid: " + error;
    return "nelder-mead dim=" + std::to_string(best.size()) +
           " best=" + fmt(bestValue, 6) +
           " iters=" + std::to_string(iterations) +
           " evals=" + std::to_string(evaluations) +
           (converged ? " converged" : " NOT-converged") +
           (feasible ? "" : " INFEASIBLE") + joinWarnings(warnings);
}

NelderMeadReport minimizeNelderMead(
    const std::function<double(const std::vector<double>&)>& objective,
    const std::vector<double>& x0, const NelderMeadOptions& opts) {
    NelderMeadReport r;
    auto fail = [&r](const std::string& e) {
        r.error = e;
        return r;
    };
    if (!objective) return fail("objective is empty");
    const std::size_t dim = x0.size();
    if (dim < 1 || dim > 64) return fail("dimension must be in [1,64]");
    for (double v : x0)
        if (!finite(v)) return fail("non-finite start point");
    if (opts.maxIterations < 1 || opts.maxIterations > 100000)
        return fail("maxIterations must be in [1,100000]");
    if (opts.maxEvaluations < 1 || opts.maxEvaluations > 1000000)
        return fail("maxEvaluations must be in [1,1e6]");
    if (!(opts.tolerance > 0.0) || !finite(opts.tolerance))
        return fail("tolerance must be > 0");
    std::vector<double> steps(dim, opts.initialStep);
    if (!opts.steps.empty()) {
        if (opts.steps.size() != dim) return fail("steps size mismatch");
        steps = opts.steps;
    }
    for (double s : steps)
        if (s == 0.0 || !finite(s)) return fail("steps must be non-zero");
    const bool bounded = !opts.lowerBounds.empty() ||
                         !opts.upperBounds.empty();
    if (bounded) {
        if (opts.lowerBounds.size() != dim ||
            opts.upperBounds.size() != dim)
            return fail("bounds size mismatch");
        if (!(opts.boundPenalty > 0.0) || !finite(opts.boundPenalty))
            return fail("boundPenalty must be > 0");
        for (std::size_t i = 0; i < dim; ++i) {
            if (!finite(opts.lowerBounds[i]) ||
                !finite(opts.upperBounds[i]) ||
                opts.lowerBounds[i] > opts.upperBounds[i])
                return fail("invalid bounds");
        }
        for (std::size_t i = 0; i < dim; ++i)
            if (x0[i] < opts.lowerBounds[i] || x0[i] > opts.upperBounds[i])
                r.warnings.push_back(
                    "start point outside the box; penalty will pull it in");
    }

    long long evaluations = 0;
    long long nonFinite = 0;
    auto penalised = [&](const std::vector<double>& x) {
        ++evaluations;
        double f = objective(x);
        if (!finite(f)) {
            ++nonFinite;
            f = kInf;
        }
        if (bounded && f < kInf) {
            double violation = 0.0;
            for (std::size_t i = 0; i < dim; ++i) {
                if (x[i] < opts.lowerBounds[i])
                    violation += (opts.lowerBounds[i] - x[i]) *
                                 (opts.lowerBounds[i] - x[i]);
                if (x[i] > opts.upperBounds[i])
                    violation += (x[i] - opts.upperBounds[i]) *
                                 (x[i] - opts.upperBounds[i]);
            }
            f += opts.boundPenalty * (violation + std::sqrt(violation));
        }
        return f;
    };

    // Initial simplex.
    std::vector<std::vector<double>> simplex(dim + 1, x0);
    for (std::size_t i = 0; i < dim; ++i) simplex[i + 1][i] += steps[i];
    std::vector<double> values(dim + 1);
    for (std::size_t i = 0; i <= dim; ++i) values[i] = penalised(simplex[i]);
    if (std::all_of(values.begin(), values.end(),
                    [](double v) { return std::isinf(v); }))
        return fail("objective is non-finite at every simplex vertex");

    constexpr double kAlpha = 1.0, kGamma = 2.0, kRho = 0.5, kSigma = 0.5;
    bool converged = false;
    int iterations = 0;
    auto sortSimplex = [&]() {
        std::vector<std::size_t> idx(dim + 1);
        std::iota(idx.begin(), idx.end(), 0);
        std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
            return values[a] < values[b];
        });
        std::vector<std::vector<double>> s2(dim + 1);
        std::vector<double> v2(dim + 1);
        for (std::size_t i = 0; i <= dim; ++i) {
            s2[i] = simplex[idx[i]];
            v2[i] = values[idx[i]];
        }
        simplex = std::move(s2);
        values = std::move(v2);
    };

    for (int iter = 0; iter < opts.maxIterations; ++iter) {
        sortSimplex();
        iterations = iter + 1;
        r.bestHistory.push_back(values[0]);
        // Convergence: value spread and simplex diameter both small.
        double diameter = 0.0;
        for (std::size_t i = 1; i <= dim; ++i) {
            double dist2 = 0.0;
            for (std::size_t j = 0; j < dim; ++j) {
                const double diff = simplex[i][j] - simplex[0][j];
                dist2 += diff * diff;
            }
            diameter = std::max(diameter, std::sqrt(dist2));
        }
        double xScale = 1.0;
        for (double v : simplex[0]) xScale = std::max(xScale, std::abs(v));
        const double spread = values[dim] - values[0];
        if (spread <= opts.tolerance * (1.0 + std::abs(values[0])) &&
            diameter <= std::max(opts.tolerance, 1e-12) * xScale) {
            converged = true;
            break;
        }
        if (evaluations >= opts.maxEvaluations) {
            r.warnings.push_back("evaluation budget exhausted");
            break;
        }
        // Centroid of all but the worst vertex.
        std::vector<double> centroid(dim, 0.0);
        for (std::size_t i = 0; i < dim; ++i)
            for (std::size_t j = 0; j < dim; ++j)
                centroid[j] += simplex[i][j] / static_cast<double>(dim);
        auto reflect = [&](double coeff) {
            std::vector<double> x(dim);
            for (std::size_t j = 0; j < dim; ++j)
                x[j] = centroid[j] +
                       coeff * (centroid[j] - simplex[dim][j]);
            return x;
        };
        std::vector<double> xr = reflect(kAlpha);
        const double fr = penalised(xr);
        if (fr < values[0]) {
            std::vector<double> xe = reflect(kGamma);
            const double fe = penalised(xe);
            if (fe < fr) {
                simplex[dim] = std::move(xe);
                values[dim] = fe;
            } else {
                simplex[dim] = std::move(xr);
                values[dim] = fr;
            }
            continue;
        }
        if (fr < values[dim - 1]) {
            simplex[dim] = std::move(xr);
            values[dim] = fr;
            continue;
        }
        // Contraction: outside if reflection beat the worst, else inside.
        const bool outside = fr < values[dim];
        std::vector<double> xc(dim);
        for (std::size_t j = 0; j < dim; ++j)
            xc[j] = outside ? centroid[j] + kRho * (xr[j] - centroid[j])
                            : centroid[j] +
                                  kRho * (simplex[dim][j] - centroid[j]);
        const double fc = penalised(xc);
        if ((outside && fc <= fr) || (!outside && fc < values[dim])) {
            simplex[dim] = std::move(xc);
            values[dim] = fc;
            continue;
        }
        // Shrink toward the best vertex.
        for (std::size_t i = 1; i <= dim; ++i) {
            for (std::size_t j = 0; j < dim; ++j)
                simplex[i][j] = simplex[0][j] +
                                kSigma * (simplex[i][j] - simplex[0][j]);
            values[i] = penalised(simplex[i]);
            if (evaluations >= opts.maxEvaluations) break;
        }
    }
    sortSimplex();

    r.best = simplex[0];
    r.feasible = true;
    if (bounded) {
        for (std::size_t i = 0; i < dim; ++i)
            r.best[i] = std::clamp(r.best[i], opts.lowerBounds[i],
                                   opts.upperBounds[i]);
    }
    // True objective at the reported point (one extra evaluation,
    // counted).
    ++evaluations;
    double trueValue = objective(r.best);
    if (!finite(trueValue)) {
        ++nonFinite;
        trueValue = kInf;
    }
    r.bestValue = trueValue;
    if (bounded)
        for (std::size_t i = 0; i < dim; ++i)
            if (r.best[i] < opts.lowerBounds[i] ||
                r.best[i] > opts.upperBounds[i])
                r.feasible = false;
    r.iterations = iterations;
    r.evaluations = evaluations;
    r.nonFiniteEvaluations = nonFinite;
    r.converged = converged;
    double diameter = 0.0;
    for (std::size_t i = 1; i <= dim; ++i) {
        double dist2 = 0.0;
        for (std::size_t j = 0; j < dim; ++j) {
            const double diff = simplex[i][j] - simplex[0][j];
            dist2 += diff * diff;
        }
        diameter = std::max(diameter, std::sqrt(dist2));
    }
    r.simplexDiameter = diameter;
    if (nonFinite > 0)
        r.warnings.push_back(std::to_string(nonFinite) +
                             " non-finite objective evaluation(s) "
                             "treated as +infinity");
    if (!converged)
        r.warnings.push_back("did not converge within the budget");
    r.valid = true;
    return r;
}

}  // namespace lumen::play20

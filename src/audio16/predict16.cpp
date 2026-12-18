// LUMEN audio16 — state estimation / change detection implementation.
#include "lumen/audio16/predict16.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio16 {
namespace {
bool finiteSpan(std::span<const double> y) {
    for (double v : y)
        if (!std::isfinite(v)) return false;
    return true;
}
double medianOf(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}
}  // namespace

Kalman1dResult kalman1d(std::span<const double> y, double processVar,
                        double measVar, double x0, double p0) {
    Kalman1dResult r;
    if (y.empty() || processVar < 0.0 || measVar <= 0.0 || p0 < 0.0 ||
        !finiteSpan(y) || !std::isfinite(x0)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = y.size();
    r.filtered.resize(n);
    r.predicted.resize(n);
    r.variances.resize(n);
    r.gains.resize(n);
    r.innovations.resize(n);
    double x = x0, p = p0, ll = 0.0, innovSq = 0.0;
    constexpr double kTwoPi = 6.283185307179586;
    for (std::size_t t = 0; t < n; ++t) {
        if (t > 0) p += processVar;  // predict (mean unchanged, random walk)
        const double s = p + measVar;
        const double k = p / s;
        const double innov = y[t] - x;
        r.predicted[t] = x;
        r.innovations[t] = innov;
        r.gains[t] = k;
        x += k * innov;
        p = (1.0 - k) * p;
        r.filtered[t] = x;
        r.variances[t] = p;
        ll += -0.5 * (std::log(kTwoPi * s) + innov * innov / s);
        innovSq += innov * innov;
    }
    r.logLikelihood = ll;
    r.innovationRms = std::sqrt(innovSq / double(n));
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"final\":%.6f,\"finalVar\":%.6g,"
                  "\"logLikelihood\":%.4f,\"innovationRms\":%.6f}",
                  n, r.filtered.back(), r.variances.back(), ll,
                  r.innovationRms);
    r.diagnosticsJson = buf;
    return r;
}

RtsResult rtsSmoother(std::span<const double> y, double processVar,
                      double measVar, double x0, double p0) {
    RtsResult r;
    if (y.empty() || processVar < 0.0 || measVar <= 0.0 || p0 < 0.0 ||
        !finiteSpan(y)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = y.size();
    std::vector<double> xf(n), pf(n), xp(n), pp(n);
    double x = x0, p = p0;
    for (std::size_t t = 0; t < n; ++t) {
        if (t > 0) p += processVar;
        xp[t] = x;
        pp[t] = p;
        const double k = p / (p + measVar);
        x += k * (y[t] - x);
        p = (1.0 - k) * p;
        xf[t] = x;
        pf[t] = p;
    }
    r.smoothed.assign(n, 0.0);
    r.variances.assign(n, 0.0);
    r.filtered = xf;
    r.smoothed[n - 1] = xf[n - 1];
    r.variances[n - 1] = pf[n - 1];
    for (std::size_t t = n - 1; t-- > 0;) {
        const double g = pp[t + 1] > 0.0 ? pf[t] / pp[t + 1] : 0.0;
        r.smoothed[t] = xf[t] + g * (r.smoothed[t + 1] - xp[t + 1]);
        r.variances[t] =
            std::max(0.0, pf[t] + g * g * (r.variances[t + 1] - pp[t + 1]));
    }
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"firstSmoothed\":%.6f,"
                  "\"firstVar\":%.6g,\"lastSmoothed\":%.6f}",
                  n, r.smoothed.front(), r.variances.front(),
                  r.smoothed.back());
    r.diagnosticsJson = buf;
    return r;
}

KalmanCvResult kalmanConstantVelocity(std::span<const double> y, double dt,
                                      double accelVar, double measVar) {
    KalmanCvResult r;
    if (y.empty() || dt <= 0.0 || accelVar < 0.0 || measVar <= 0.0 ||
        !finiteSpan(y)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = y.size();
    r.position.resize(n);
    r.velocity.resize(n);
    r.posVariance.resize(n);
    r.innovations.resize(n);
    // State [pos, vel]; P starts diffuse on velocity, tight-ish on pos.
    double pos = y[0], vel = 0.0;
    double p00 = measVar, p01 = 0.0, p11 = 1e4;
    const double q00 = accelVar * dt * dt * dt * dt / 4.0;
    const double q01 = accelVar * dt * dt * dt / 2.0;
    const double q11 = accelVar * dt * dt;
    constexpr double kTwoPi = 6.283185307179586;
    double ll = 0.0;
    for (std::size_t t = 0; t < n; ++t) {
        if (t > 0) {
            pos += vel * dt;
            const double np00 = p00 + 2.0 * dt * p01 + dt * dt * p11 + q00;
            const double np01 = p01 + dt * p11 + q01;
            const double np11 = p11 + q11;
            p00 = np00;
            p01 = np01;
            p11 = np11;
        }
        const double s = p00 + measVar;
        const double k0 = p00 / s, k1 = p01 / s;
        const double innov = y[t] - pos;
        r.innovations[t] = innov;
        pos += k0 * innov;
        vel += k1 * innov;
        const double np00 = (1.0 - k0) * p00;
        const double np01 = (1.0 - k0) * p01;
        const double np11 = p11 - k1 * p01;
        p00 = np00;
        p01 = np01;
        p11 = std::max(np11, 0.0);
        r.position[t] = pos;
        r.velocity[t] = vel;
        r.posVariance[t] = p00;
        ll += -0.5 * (std::log(kTwoPi * s) + innov * innov / s);
    }
    r.logLikelihood = ll;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"finalPos\":%.6f,"
                  "\"finalVel\":%.6f,\"logLikelihood\":%.4f}",
                  n, pos, vel, ll);
    r.diagnosticsJson = buf;
    return r;
}

HoltResult holtLinear(std::span<const double> y, double alpha, double beta,
                      std::size_t horizon) {
    HoltResult r;
    if (y.size() < 2 || alpha <= 0.0 || alpha > 1.0 || beta < 0.0 ||
        beta > 1.0 || !finiteSpan(y)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.alpha = alpha;
    r.beta = beta;
    double level = y[0];
    double trend = y[1] - y[0];
    r.fitted.resize(y.size());
    r.fitted[0] = y[0];
    double sse = 0.0;
    for (std::size_t t = 1; t < y.size(); ++t) {
        const double pred = level + trend;
        r.fitted[t] = pred;
        sse += (y[t] - pred) * (y[t] - pred);
        const double newLevel = alpha * y[t] + (1.0 - alpha) * pred;
        trend = beta * (newLevel - level) + (1.0 - beta) * trend;
        level = newLevel;
    }
    r.level = level;
    r.trend = trend;
    r.sse = sse;
    r.forecast.resize(horizon);
    for (std::size_t h = 0; h < horizon; ++h)
        r.forecast[h] = level + double(h + 1) * trend;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"alpha\":%.4f,\"beta\":%.4f,"
                  "\"level\":%.6f,\"trend\":%.6f,\"sse\":%.6g}",
                  alpha, beta, level, trend, sse);
    r.diagnosticsJson = buf;
    return r;
}

HoltResult holtOptimize(std::span<const double> y, std::size_t horizon) {
    HoltResult best;
    best.diagnosticsJson = "{\"valid\":false}";
    if (y.size() < 3) return best;
    double bestSse = 1e300;
    for (int ai = 1; ai <= 19; ++ai)
        for (int bi = 0; bi <= 19; ++bi) {
            HoltResult cand =
                holtLinear(y, ai * 0.05, bi * 0.05, horizon);
            if (cand.valid && cand.sse < bestSse) {
                bestSse = cand.sse;
                best = cand;
            }
        }
    return best;
}

CusumResult cusumDetect(std::span<const double> y, double threshold,
                        std::size_t minDistance) {
    CusumResult r;
    if (y.size() < 4 || threshold <= 0.0 || !finiteSpan(y)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t minSeg = std::max<std::size_t>(minDistance, 2);
    std::vector<double> all(y.begin(), y.end());
    r.reference = medianOf(all);
    // Noise scale from successive differences: a level shift inflates
    // the plain MAD (bimodal data) but barely touches the diff MAD.
    auto sigmaOf = [&](std::size_t lo, std::size_t hi) {
        if (hi - lo < 3) return 0.0;
        std::vector<double> diffs;
        diffs.reserve(hi - lo - 1);
        for (std::size_t i = lo + 1; i < hi; ++i)
            diffs.push_back(y[i] - y[i - 1]);
        const double med = medianOf(diffs);
        std::vector<double> dev;
        dev.reserve(diffs.size());
        for (double d : diffs) dev.push_back(std::abs(d - med));
        double sigma = 1.4826 * medianOf(dev) / std::sqrt(2.0);
        if (sigma <= 1e-12) {  // fall back to segment std-dev
            double mean = 0.0;
            for (std::size_t i = lo; i < hi; ++i) mean += y[i];
            mean /= double(hi - lo);
            double var = 0.0;
            for (std::size_t i = lo; i < hi; ++i)
                var += (y[i] - mean) * (y[i] - mean);
            sigma = std::sqrt(var / double(hi - lo));
        }
        return sigma;
    };
    r.sigma = sigmaOf(0, y.size());
    r.cusumPos.assign(y.size(), 0.0);
    r.cusumNeg.assign(y.size(), 0.0);
    if (r.sigma <= 1e-12) {  // constant series: valid, no changes
        r.valid = true;
        r.diagnosticsJson = "{\"valid\":true,\"changepoints\":0,\"sigma\":0}";
        return r;
    }
    // Whole-series normalised cumulative-sum path (for display/tests).
    {
        double mean = 0.0;
        for (double v : y) mean += v;
        mean /= double(y.size());
        const double scale = r.sigma * std::sqrt(double(y.size()));
        double run = 0.0;
        for (std::size_t t = 0; t < y.size(); ++t) {
            run += y[t] - mean;
            r.cusumPos[t] = std::max(run, 0.0) / scale;
            r.cusumNeg[t] = std::min(run, 0.0) / scale;
            r.maxStatistic =
                std::max(r.maxStatistic, std::abs(run) / scale);
        }
    }
    // Binary segmentation.
    std::vector<std::pair<std::size_t, std::size_t>> stack{{0, y.size()}};
    while (!stack.empty()) {
        const auto [lo, hi] = stack.back();
        stack.pop_back();
        if (hi - lo < 2 * minSeg) continue;
        const double sigma = sigmaOf(lo, hi);
        if (sigma <= 1e-12) continue;
        double mean = 0.0;
        for (std::size_t i = lo; i < hi; ++i) mean += y[i];
        mean /= double(hi - lo);
        const double scale = sigma * std::sqrt(double(hi - lo));
        double run = 0.0, best = 0.0;
        std::size_t bestAt = lo;
        for (std::size_t t = lo; t + 1 < hi; ++t) {
            run += y[t] - mean;
            if (t + 1 - lo >= minSeg && hi - (t + 1) >= minSeg &&
                std::abs(run) > best) {
                best = std::abs(run);
                bestAt = t + 1;  // first index of the new segment
            }
        }
        if (best / scale > threshold) {
            r.changepoints.push_back(bestAt);
            stack.emplace_back(lo, bestAt);
            stack.emplace_back(bestAt, hi);
        }
    }
    std::sort(r.changepoints.begin(), r.changepoints.end());
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"changepoints\":%zu,"
                  "\"reference\":%.6f,\"sigma\":%.6f,\"maxStatistic\":%.4f}",
                  y.size(), r.changepoints.size(), r.reference, r.sigma,
                  r.maxStatistic);
    r.diagnosticsJson = buf;
    return r;
}

std::string explainKalman(const Kalman1dResult& r) {
    if (!r.valid) return "kalman16: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "kalman16: %zu steps, final %.4f (var %.3g), innovation "
                  "RMS %.4f, log-likelihood %.2f",
                  r.filtered.size(), r.filtered.back(), r.variances.back(),
                  r.innovationRms, r.logLikelihood);
    return buf;
}

std::string explainCusum(const CusumResult& r) {
    if (!r.valid) return "cusum16: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "cusum16: %zu change-point(s), reference %.4f, sigma "
                  "%.4f, max statistic %.2f",
                  r.changepoints.size(), r.reference, r.sigma,
                  r.maxStatistic);
    return buf;
}

}  // namespace lumen::audio16

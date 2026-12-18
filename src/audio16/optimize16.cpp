// LUMEN audio16 — convex / constrained optimisation.
#include "lumen/audio16/optimize16.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::audio16 {
namespace {
bool rectangular(const Matrix16& a, std::size_t& rows, std::size_t& cols) {
    if (a.empty() || a[0].empty()) return false;
    rows = a.size();
    cols = a[0].size();
    for (const auto& row : a) {
        if (row.size() != cols) return false;
        for (double v : row)
            if (!std::isfinite(v)) return false;
    }
    return true;
}
std::vector<double> matVec(const Matrix16& a, const std::vector<double>& x) {
    std::vector<double> y(a.size(), 0.0);
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t j = 0; j < x.size(); ++j) y[i] += a[i][j] * x[j];
    return y;
}
std::vector<double> matTVec(const Matrix16& a, const std::vector<double>& y) {
    std::vector<double> x(a.empty() ? 0 : a[0].size(), 0.0);
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t j = 0; j < x.size(); ++j) x[j] += a[i][j] * y[i];
    return x;
}
double norm2(const std::vector<double>& v) {
    double s = 0.0;
    for (double e : v) s += e * e;
    return std::sqrt(s);
}
// Solve symmetric-ish system via Gaussian elimination w/ partial pivot.
bool solveLinear(Matrix16 a, std::vector<double> b, std::vector<double>& x) {
    const std::size_t n = b.size();
    if (n == 0) { x.clear(); return true; }
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t piv = col;
        for (std::size_t r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (std::size_t r = col + 1; r < n; ++r) {
            const double f = a[r][col] / a[col][col];
            for (std::size_t c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    x.assign(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t c = i + 1; c < n; ++c) s -= a[i][c] * x[c];
        x[i] = s / a[i][i];
    }
    return true;
}
}  // namespace

std::vector<double> projectSimplex(std::span<const double> v, double sum) {
    std::vector<double> out(v.size(), 0.0);
    if (v.empty() || sum <= 0.0) return out;
    std::vector<double> u(v.begin(), v.end());
    std::sort(u.begin(), u.end(), std::greater<double>());
    double css = 0.0, theta = 0.0;
    for (std::size_t i = 0; i < u.size(); ++i) {
        css += u[i];
        const double t = (css - sum) / double(i + 1);
        if (u[i] - t > 0.0) theta = t;
        else break;
    }
    for (std::size_t i = 0; i < v.size(); ++i)
        out[i] = std::max(v[i] - theta, 0.0);
    return out;
}

std::vector<double> projectBox(std::span<const double> v, double lo,
                               double hi) {
    if (hi < lo) std::swap(lo, hi);
    std::vector<double> out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i)
        out[i] = std::clamp(v[i], lo, hi);
    return out;
}

LassoResult16 lassoFista(const Matrix16& a, std::span<const double> b,
                         double lambda, int iterations) {
    LassoResult16 r;
    std::size_t rows = 0, cols = 0;
    if (!rectangular(a, rows, cols) || b.size() != rows || lambda < 0.0 ||
        iterations < 1) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    for (double v : b)
        if (!std::isfinite(v)) {
            r.diagnosticsJson = "{\"valid\":false}";
            return r;
        }
    const std::vector<double> bv(b.begin(), b.end());
    // Lipschitz constant L = lambda_max(A^T A) by power iteration.
    std::vector<double> v(cols, 1.0 / std::sqrt(double(cols)));
    double lipschitz = 0.0;
    for (int it = 0; it < 200; ++it) {
        std::vector<double> w = matTVec(a, matVec(a, v));
        const double nw = norm2(w);
        if (nw <= 0.0) break;
        lipschitz = nw;  // v is unit-norm
        for (double& e : w) e /= nw;
        double diff = 0.0;
        for (std::size_t j = 0; j < cols; ++j)
            diff = std::max(diff, std::abs(w[j] - v[j]));
        v = w;
        if (diff < 1e-12) break;
    }
    std::vector<double> x(cols, 0.0), yk(cols, 0.0);
    if (lipschitz > 0.0) {
        double tk = 1.0;
        const double step = 1.0 / lipschitz;
        for (int it = 0; it < iterations; ++it) {
            std::vector<double> resid = matVec(a, yk);
            for (std::size_t i = 0; i < rows; ++i) resid[i] -= bv[i];
            const std::vector<double> grad = matTVec(a, resid);
            std::vector<double> xNew(cols);
            const double thresh = lambda * step;
            for (std::size_t j = 0; j < cols; ++j) {
                const double z = yk[j] - step * grad[j];
                xNew[j] = z > thresh ? z - thresh
                          : z < -thresh ? z + thresh : 0.0;
            }
            const double tNew = 0.5 * (1.0 + std::sqrt(1.0 + 4.0 * tk * tk));
            const double mom = (tk - 1.0) / tNew;
            double change = 0.0;
            for (std::size_t j = 0; j < cols; ++j) {
                yk[j] = xNew[j] + mom * (xNew[j] - x[j]);
                change = std::max(change, std::abs(xNew[j] - x[j]));
            }
            x = xNew;
            tk = tNew;
            r.iterations = it + 1;
            if (change < 1e-13) break;
        }
    }
    std::vector<double> resid = matVec(a, x);
    for (std::size_t i = 0; i < rows; ++i) resid[i] -= bv[i];
    r.residualNorm = norm2(resid);
    double l1 = 0.0;
    for (double e : x) l1 += std::abs(e);
    r.objective = 0.5 * r.residualNorm * r.residualNorm + lambda * l1;
    r.coefficients = x;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"cols\":%zu,\"lambda\":%.6g,"
                  "\"objective\":%.8g,\"residualNorm\":%.8g,"
                  "\"iterations\":%d}",
                  cols, lambda, r.objective, r.residualNorm, r.iterations);
    r.diagnosticsJson = buf;
    return r;
}

NnlsResult16 nnls(const Matrix16& a, std::span<const double> b) {
    NnlsResult16 r;
    std::size_t rows = 0, cols = 0;
    if (!rectangular(a, rows, cols) || b.size() != rows) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::vector<double> bv(b.begin(), b.end());
    std::vector<double> x(cols, 0.0);
    std::vector<char> passive(cols, 0);
    // Lawson-Hanson: gradient w = A^T (b - A x).
    for (int outer = 0; outer < int(cols) * 4 + 4; ++outer) {
        std::vector<double> resid = bv;
        const std::vector<double> ax = matVec(a, x);
        for (std::size_t i = 0; i < rows; ++i) resid[i] -= ax[i];
        const std::vector<double> w = matTVec(a, resid);
        int best = -1;
        double bestW = 1e-12;
        for (std::size_t j = 0; j < cols; ++j)
            if (!passive[j] && w[j] > bestW) {
                bestW = w[j];
                best = int(j);
            }
        if (best < 0) break;
        passive[std::size_t(best)] = 1;
        // Inner loop: unconstrained LS on passive set, restore positivity.
        for (int inner = 0; inner < int(cols) * 4 + 4; ++inner) {
            std::vector<std::size_t> idx;
            for (std::size_t j = 0; j < cols; ++j)
                if (passive[j]) idx.push_back(j);
            const std::size_t m = idx.size();
            Matrix16 gram(m, std::vector<double>(m, 0.0));
            std::vector<double> rhs(m, 0.0);
            for (std::size_t p = 0; p < m; ++p) {
                for (std::size_t q = 0; q < m; ++q)
                    for (std::size_t i = 0; i < rows; ++i)
                        gram[p][q] += a[i][idx[p]] * a[i][idx[q]];
                gram[p][p] += 1e-14;  // ridge against singular passive sets
                for (std::size_t i = 0; i < rows; ++i)
                    rhs[p] += a[i][idx[p]] * bv[i];
            }
            std::vector<double> sol;
            if (!solveLinear(gram, rhs, sol)) break;
            std::vector<double> s(cols, 0.0);
            for (std::size_t p = 0; p < m; ++p) s[idx[p]] = sol[p];
            double minSol = std::numeric_limits<double>::max();
            for (std::size_t p = 0; p < m; ++p)
                minSol = std::min(minSol, sol[p]);
            if (minSol > 0.0) {
                x = s;
                break;
            }
            double alpha = 1.0;
            for (std::size_t p = 0; p < m; ++p)
                if (sol[p] <= 0.0 && x[idx[p]] - sol[p] > 0.0)
                    alpha = std::min(alpha, x[idx[p]] /
                                                (x[idx[p]] - sol[p]));
            for (std::size_t j = 0; j < cols; ++j)
                x[j] += alpha * (s[j] - x[j]);
            for (std::size_t p = 0; p < m; ++p)
                if (x[idx[p]] <= 1e-14) {
                    x[idx[p]] = 0.0;
                    passive[idx[p]] = 0;
                }
        }
    }
    std::vector<double> resid = bv;
    const std::vector<double> ax = matVec(a, x);
    for (std::size_t i = 0; i < rows; ++i) resid[i] -= ax[i];
    r.residualNorm = norm2(resid);
    r.coefficients = x;
    r.activeCount = 0;
    for (double e : x)
        if (e > 0.0) ++r.activeCount;
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"cols\":%zu,\"residualNorm\":%.8g,"
                  "\"active\":%d}",
                  cols, r.residualNorm, r.activeCount);
    r.diagnosticsJson = buf;
    return r;
}

IsotonicResult16 isotonicRegression(std::span<const double> y,
                                    std::span<const double> weights,
                                    bool increasing) {
    IsotonicResult16 r;
    if (y.empty() || (!weights.empty() && weights.size() != y.size())) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    for (double v : y)
        if (!std::isfinite(v)) {
            r.diagnosticsJson = "{\"valid\":false}";
            return r;
        }
    const double sign = increasing ? 1.0 : -1.0;
    struct Block { double sumW, sumWY; std::size_t count; };
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double w = weights.empty() ? 1.0 : std::max(weights[i], 0.0);
        blocks.push_back({w, w * sign * y[i], 1});
        while (blocks.size() >= 2) {
            const Block& b2 = blocks[blocks.size() - 1];
            const Block& b1 = blocks[blocks.size() - 2];
            const double m1 = b1.sumW > 0 ? b1.sumWY / b1.sumW : 0.0;
            const double m2 = b2.sumW > 0 ? b2.sumWY / b2.sumW : 0.0;
            if (m1 <= m2) break;
            Block merged{b1.sumW + b2.sumW, b1.sumWY + b2.sumWY,
                         b1.count + b2.count};
            blocks.pop_back();
            blocks.pop_back();
            blocks.push_back(merged);
        }
    }
    r.fitted.resize(y.size());
    std::size_t pos = 0;
    for (const Block& b : blocks) {
        const double mean = b.sumW > 0 ? sign * b.sumWY / b.sumW : 0.0;
        for (std::size_t k = 0; k < b.count; ++k) r.fitted[pos++] = mean;
    }
    r.blocks = int(blocks.size());
    double sse = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        const double w = weights.empty() ? 1.0 : std::max(weights[i], 0.0);
        sse += w * (y[i] - r.fitted[i]) * (y[i] - r.fitted[i]);
    }
    r.sse = sse;
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"blocks\":%d,\"sse\":%.8g}",
                  y.size(), r.blocks, sse);
    r.diagnosticsJson = buf;
    return r;
}

WaterFillingResult16 waterFilling(std::span<const double> gains,
                                  double budget,
                                  std::span<const double> caps) {
    WaterFillingResult16 r;
    if (gains.empty() || budget < 0.0 ||
        (!caps.empty() && caps.size() != gains.size())) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = gains.size();
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> cap(n, inf);
    if (!caps.empty())
        for (std::size_t i = 0; i < n; ++i) cap[i] = std::max(caps[i], 0.0);
    auto allocAt = [&](double mu, std::vector<double>* out) {
        double total = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            double xi = 0.0;
            if (gains[i] > 0.0 && std::isfinite(gains[i]))
                xi = std::clamp(mu - 1.0 / gains[i], 0.0, cap[i]);
            if (out) (*out)[i] = xi;
            total += xi;
        }
        return total;
    };
    double totalCap = 0.0;
    bool anyGain = false;
    for (std::size_t i = 0; i < n; ++i)
        if (gains[i] > 0.0 && std::isfinite(gains[i])) {
            anyGain = true;
            totalCap += cap[i];
        }
    r.allocation.assign(n, 0.0);
    if (!anyGain || budget == 0.0) {
        r.valid = true;
        r.diagnosticsJson = "{\"valid\":true,\"used\":0,\"objective\":0}";
        return r;
    }
    if (totalCap <= budget) {  // everyone saturated; budget left over
        double mu = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            if (gains[i] > 0.0 && std::isfinite(gains[i])) {
                r.allocation[i] = cap[i];
                mu = std::max(mu, cap[i] + 1.0 / gains[i]);
            }
        r.waterLevel = mu;
    } else {
        double lo = 0.0, hi = 1.0;
        while (allocAt(hi, nullptr) < budget) hi *= 2.0;
        for (int it = 0; it < 200; ++it) {
            const double mid = 0.5 * (lo + hi);
            if (allocAt(mid, nullptr) < budget) lo = mid;
            else hi = mid;
        }
        r.waterLevel = 0.5 * (lo + hi);
        allocAt(r.waterLevel, &r.allocation);
    }
    r.used = std::accumulate(r.allocation.begin(), r.allocation.end(), 0.0);
    double obj = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        if (gains[i] > 0.0 && std::isfinite(gains[i]))
            obj += std::log1p(gains[i] * r.allocation[i]);
    r.objective = obj;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"n\":%zu,\"budget\":%.8g,\"used\":%.8g,"
                  "\"waterLevel\":%.8g,\"objective\":%.8g}",
                  n, budget, r.used, r.waterLevel, obj);
    r.diagnosticsJson = buf;
    return r;
}

NelderMeadResult16 nelderMead(
    const std::function<double(const std::vector<double>&)>& f,
    std::span<const double> x0, double step, int maxEvaluations, double tol) {
    NelderMeadResult16 r;
    if (!f || x0.empty() || step == 0.0 || maxEvaluations < 1) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = x0.size();
    std::vector<std::vector<double>> simplex(n + 1,
                                             std::vector<double>(x0.begin(),
                                                                 x0.end()));
    for (std::size_t i = 0; i < n; ++i) simplex[i + 1][i] += step;
    std::vector<double> vals(n + 1);
    int evals = 0;
    for (std::size_t i = 0; i <= n; ++i) {
        vals[i] = f(simplex[i]);
        ++evals;
    }
    auto centroidOfBest = [&]() {
        std::vector<double> c(n, 0.0);
        for (std::size_t i = 0; i < n; ++i)  // all but worst (index n)
            for (std::size_t j = 0; j < n; ++j) c[j] += simplex[i][j];
        for (double& e : c) e /= double(n);
        return c;
    };
    bool converged = false;
    while (evals < maxEvaluations) {
        std::vector<std::size_t> order(n + 1);
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::sort(order.begin(), order.end(),
                  [&](std::size_t a, std::size_t b) { return vals[a] < vals[b]; });
        std::vector<std::vector<double>> sortedSimplex(n + 1);
        std::vector<double> sortedVals(n + 1);
        for (std::size_t i = 0; i <= n; ++i) {
            sortedSimplex[i] = simplex[order[i]];
            sortedVals[i] = vals[order[i]];
        }
        simplex = sortedSimplex;
        vals = sortedVals;
        double spread = 0.0;
        for (std::size_t i = 1; i <= n; ++i)
            for (std::size_t j = 0; j < n; ++j)
                spread = std::max(spread,
                                  std::abs(simplex[i][j] - simplex[0][j]));
        if (spread < tol) { converged = true; break; }
        const std::vector<double> centroid = centroidOfBest();
        auto pointAt = [&](double coeff) {
            std::vector<double> p(n);
            for (std::size_t j = 0; j < n; ++j)
                p[j] = centroid[j] +
                       coeff * (centroid[j] - simplex[n][j]);
            return p;
        };
        std::vector<double> reflected = pointAt(1.0);
        const double fr = f(reflected);
        ++evals;
        if (fr < vals[0]) {
            std::vector<double> expanded = pointAt(2.0);
            const double fe = f(expanded);
            ++evals;
            if (fe < fr) {
                simplex[n] = expanded;
                vals[n] = fe;
            } else {
                simplex[n] = reflected;
                vals[n] = fr;
            }
        } else if (fr < vals[n - 1]) {
            simplex[n] = reflected;
            vals[n] = fr;
        } else {
            const double coeff = fr < vals[n] ? 0.5 : -0.5;  // out/in
            std::vector<double> contracted = pointAt(coeff);
            const double fc = f(contracted);
            ++evals;
            if (fc < std::min(fr, vals[n])) {
                simplex[n] = contracted;
                vals[n] = fc;
            } else {  // shrink toward best
                for (std::size_t i = 1; i <= n && evals < maxEvaluations;
                     ++i) {
                    for (std::size_t j = 0; j < n; ++j)
                        simplex[i][j] = simplex[0][j] +
                                        0.5 * (simplex[i][j] - simplex[0][j]);
                    vals[i] = f(simplex[i]);
                    ++evals;
                }
            }
        }
    }
    std::size_t best = 0;
    for (std::size_t i = 1; i <= n; ++i)
        if (vals[i] < vals[best]) best = i;
    r.x = simplex[best];
    r.value = vals[best];
    r.evaluations = evals;
    r.converged = converged;
    r.valid = std::isfinite(r.value);
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"dim\":%zu,\"value\":%.8g,"
                  "\"evaluations\":%d,\"converged\":%s}",
                  r.valid ? "true" : "false", n, r.value, evals,
                  converged ? "true" : "false");
    r.diagnosticsJson = buf;
    return r;
}

GoldenResult16 goldenSectionMin(const std::function<double(double)>& f,
                                double a, double b, double tol) {
    GoldenResult16 r;
    if (!f || !(b > a) || tol <= 0.0) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const double invPhi = (std::sqrt(5.0) - 1.0) / 2.0;
    double c = b - invPhi * (b - a);
    double d = a + invPhi * (b - a);
    double fc = f(c), fd = f(d);
    int evals = 2;
    while (b - a > tol && evals < 10000) {
        if (fc < fd) {
            b = d;
            d = c;
            fd = fc;
            c = b - invPhi * (b - a);
            fc = f(c);
        } else {
            a = c;
            c = d;
            fc = fd;
            d = a + invPhi * (b - a);
            fd = f(d);
        }
        ++evals;
    }
    r.x = 0.5 * (a + b);
    r.value = f(r.x);
    r.evaluations = evals + 1;
    r.valid = std::isfinite(r.value);
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"x\":%.10g,\"value\":%.10g,"
                  "\"evaluations\":%d}",
                  r.valid ? "true" : "false", r.x, r.value, r.evaluations);
    r.diagnosticsJson = buf;
    return r;
}

std::string explainWaterFilling(const WaterFillingResult16& r) {
    if (!r.valid) return "waterfilling16: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "waterfilling16: used %.4f of budget over %zu channels, "
                  "water level %.4f, objective %.4f",
                  r.used, r.allocation.size(), r.waterLevel, r.objective);
    return buf;
}

}  // namespace lumen::audio16

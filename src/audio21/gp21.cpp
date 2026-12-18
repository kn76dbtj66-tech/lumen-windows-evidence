// LUMEN audio21 Gaussian processes & kernel methods. See gp21.hpp.
#include "lumen/audio21/gp21.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::audio21 {
namespace {

constexpr double kPi = 3.14159265358979323846;
double nan21() { return std::numeric_limits<double>::quiet_NaN(); }

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    std::uint64_t next() {
        s += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uni() { return double(next() >> 11) / 9007199254740992.0; }
};

std::string num(double v) {
    char buf[64];
    if (!std::isfinite(v)) return "null";
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
bool finiteVec(const Vec21& v) {
    for (double x : v)
        if (!std::isfinite(x)) return false;
    return true;
}
bool validData(const Matrix21& x) {
    if (x.empty() || x[0].empty()) return false;
    for (const auto& row : x)
        if (row.size() != x[0].size() || !finiteVec(row)) return false;
    return true;
}
bool specOk(const KernelSpec21& s) {
    return s.lengthScale > 0 && s.signalVar > 0 && s.period > 0 && s.alpha > 0 &&
           std::isfinite(s.lengthScale) && std::isfinite(s.signalVar);
}

// Lower Cholesky with escalating jitter; false if still not PD.
bool cholesky(Matrix21 a, Matrix21& l) {
    const int n = int(a.size());
    for (double jitter : {0.0, 1e-10, 1e-8, 1e-6, 1e-4}) {
        l.assign(n, Vec21(n, 0.0));
        bool ok = true;
        for (int i = 0; i < n && ok; ++i) {
            for (int j = 0; j <= i; ++j) {
                double s = a[i][j] + (i == j ? jitter : 0.0);
                for (int k = 0; k < j; ++k) s -= l[i][k] * l[j][k];
                if (i == j) {
                    if (!(s > 0.0)) { ok = false; break; }
                    l[i][j] = std::sqrt(s);
                } else {
                    l[i][j] = s / l[j][j];
                }
            }
        }
        if (ok) return true;
    }
    return false;
}
Vec21 cholSolve(const Matrix21& l, Vec21 b) {
    const int n = int(l.size());
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < i; ++k) b[i] -= l[i][k] * b[k];
        b[i] /= l[i][i];
    }
    for (int i = n - 1; i >= 0; --i) {
        for (int k = i + 1; k < n; ++k) b[i] -= l[k][i] * b[k];
        b[i] /= l[i][i];
    }
    return b;
}
// General linear solve by Gauss elimination with partial pivoting.
bool solveLinear(Matrix21 a, Vec21 b, Vec21& x) {
    const int n = int(a.size());
    if (n == 0 || int(b.size()) != n) return false;
    for (int col = 0; col < n; ++col) {
        int piv = col;
        for (int r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (int r = col + 1; r < n; ++r) {
            double f = a[r][col] / a[col][col];
            for (int c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    x.assign(n, 0.0);
    for (int i = n - 1; i >= 0; --i) {
        double s = b[i];
        for (int c = i + 1; c < n; ++c) s -= a[i][c] * x[c];
        x[i] = s / a[i][i];
    }
    return true;
}
double sigmoid(double z) {
    if (z >= 0) return 1.0 / (1.0 + std::exp(-z));
    double e = std::exp(z);
    return e / (1.0 + e);
}
double normCdf(double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); }
double normPdf(double z) { return std::exp(-0.5 * z * z) / std::sqrt(2.0 * kPi); }

}  // namespace

double kernel21(const Vec21& a, const Vec21& b, const KernelSpec21& spec) {
    if (a.empty() || a.size() != b.size() || !finiteVec(a) || !finiteVec(b) ||
        !specOk(spec))
        return nan21();
    double sq = 0.0, dot = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        sq += (a[i] - b[i]) * (a[i] - b[i]);
        dot += a[i] * b[i];
    }
    double r = std::sqrt(sq);
    double ls = spec.lengthScale;
    switch (spec.kind) {
        case Kernel21::Rbf:
            return spec.signalVar * std::exp(-sq / (2.0 * ls * ls));
        case Kernel21::Matern32: {
            double t = std::sqrt(3.0) * r / ls;
            return spec.signalVar * (1.0 + t) * std::exp(-t);
        }
        case Kernel21::Matern52: {
            double t = std::sqrt(5.0) * r / ls;
            return spec.signalVar * (1.0 + t + t * t / 3.0) * std::exp(-t);
        }
        case Kernel21::Periodic: {
            // Sum of per-dimension sin^2 distances (product form in 1-D).
            double s = 0.0;
            for (std::size_t i = 0; i < a.size(); ++i) {
                double sn = std::sin(kPi * std::abs(a[i] - b[i]) / spec.period);
                s += sn * sn;
            }
            return spec.signalVar * std::exp(-2.0 * s / (ls * ls));
        }
        case Kernel21::RationalQuadratic:
            return spec.signalVar *
                   std::pow(1.0 + sq / (2.0 * spec.alpha * ls * ls),
                            -spec.alpha);
        case Kernel21::Linear:
            return spec.signalVar * dot / (ls * ls);
    }
    return nan21();
}

Matrix21 kernelMatrix21(const Matrix21& x, const Matrix21& z,
                        const KernelSpec21& spec) {
    Matrix21 k(x.size(), Vec21(z.size(), nan21()));
    for (std::size_t i = 0; i < x.size(); ++i)
        for (std::size_t j = 0; j < z.size(); ++j)
            k[i][j] = kernel21(x[i], z[j], spec);
    return k;
}

GpRegression21 fitGp21(const Matrix21& x, const Vec21& y,
                       const KernelSpec21& spec, double noiseVar) {
    GpRegression21 gp;
    if (!validData(x) || y.size() != x.size() || !finiteVec(y) ||
        !specOk(spec) || !(noiseVar >= 0.0))
        return gp;
    const int n = int(x.size());
    gp.x = x; gp.spec = spec; gp.noiseVar = noiseVar;
    gp.yMean = std::accumulate(y.begin(), y.end(), 0.0) / n;
    Matrix21 k = kernelMatrix21(x, x, spec);
    for (int i = 0; i < n; ++i) k[i][i] += noiseVar;
    if (!cholesky(k, gp.chol)) return GpRegression21{};
    Vec21 yc(n);
    for (int i = 0; i < n; ++i) yc[i] = y[i] - gp.yMean;
    gp.alpha = cholSolve(gp.chol, yc);
    double quad = 0.0, logDet = 0.0;
    for (int i = 0; i < n; ++i) {
        quad += yc[i] * gp.alpha[i];
        logDet += std::log(gp.chol[i][i]);
    }
    gp.logMarginal = -0.5 * quad - logDet - 0.5 * n * std::log(2.0 * kPi);
    gp.valid = true;
    return gp;
}

GpPredict21 GpRegression21::predict(const Vec21& xStar) const {
    GpPredict21 p;
    if (!valid || xStar.size() != x[0].size() || !finiteVec(xStar)) return p;
    const int n = int(x.size());
    Vec21 ks(n);
    for (int i = 0; i < n; ++i) ks[i] = kernel21(x[i], xStar, spec);
    double mean = yMean;
    for (int i = 0; i < n; ++i) mean += ks[i] * alpha[i];
    // var = k** - ||L^-1 ks||^2
    Vec21 v = ks;
    for (int i = 0; i < n; ++i) {
        for (int k2 = 0; k2 < i; ++k2) v[i] -= chol[i][k2] * v[k2];
        v[i] /= chol[i][i];
    }
    double var = kernel21(xStar, xStar, spec);
    for (double t : v) var -= t * t;
    p.mean = mean;
    p.var = std::max(var, 0.0);
    p.valid = true;
    return p;
}

std::vector<GpPredict21> GpRegression21::predictBatch(const Matrix21& xs) const {
    std::vector<GpPredict21> out;
    out.reserve(xs.size());
    for (const auto& row : xs) out.push_back(predict(row));
    return out;
}

GpTuneResult21 tuneGp21(const Matrix21& x, const Vec21& y,
                        const std::vector<double>& lengthScales,
                        const std::vector<double>& noiseVars,
                        const KernelSpec21& base) {
    GpTuneResult21 r;
    for (double ls : lengthScales) {
        for (double nv : noiseVars) {
            KernelSpec21 spec = base;
            spec.lengthScale = ls;
            auto gp = fitGp21(x, y, spec, nv);
            if (!gp.valid) continue;
            r.tried++;
            if (!r.valid || gp.logMarginal > r.best.logMarginal) {
                r.best = gp;
                r.valid = true;
            }
        }
    }
    return r;
}

std::string gpJson21(const GpRegression21& gp) {
    return "{\"valid\":" + std::string(gp.valid ? "true" : "false") +
           ",\"n\":" + std::to_string(gp.x.size()) +
           ",\"lengthScale\":" + num(gp.spec.lengthScale) +
           ",\"noiseVar\":" + num(gp.noiseVar) +
           ",\"logMarginal\":" + num(gp.logMarginal) + "}";
}
std::string gpExplain21(const GpRegression21& gp) {
    if (!gp.valid) return "GP regression: invalid.";
    return "Exact GP regression on " + std::to_string(gp.x.size()) +
           " points; posterior variance is model-based preview uncertainty, "
           "not a measured confidence on real audio.";
}

// ---- GP classification ---------------------------------------------------------
GpClassifier21 fitGpClassifier21(const Matrix21& x, const std::vector<int>& y01,
                                 const KernelSpec21& spec) {
    GpClassifier21 c;
    if (!validData(x) || y01.size() != x.size() || !specOk(spec)) return c;
    const int n = int(x.size());
    for (int v : y01)
        if (v != 0 && v != 1) return c;
    Matrix21 k = kernelMatrix21(x, x, spec);
    Vec21 f(n, 0.0);
    Vec21 w(n, 0.25);
    for (int iter = 0; iter < 100; ++iter) {
        Vec21 grad(n), b(n), sqrtW(n);
        for (int i = 0; i < n; ++i) {
            double p = sigmoid(f[i]);
            w[i] = std::max(p * (1.0 - p), 1e-10);
            grad[i] = y01[i] - p;
            b[i] = w[i] * f[i] + grad[i];
            sqrtW[i] = std::sqrt(w[i]);
        }
        // B = I + W^1/2 K W^1/2 ; a = b - W^1/2 B^-1 W^1/2 K b
        Matrix21 bigB(n, Vec21(n));
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                bigB[i][j] = (i == j ? 1.0 : 0.0) + sqrtW[i] * k[i][j] * sqrtW[j];
        Vec21 kb(n, 0.0);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) kb[i] += k[i][j] * b[j];
        Vec21 rhs(n);
        for (int i = 0; i < n; ++i) rhs[i] = sqrtW[i] * kb[i];
        Vec21 sol;
        if (!solveLinear(bigB, rhs, sol)) return GpClassifier21{};
        Vec21 a(n), fNew(n, 0.0);
        for (int i = 0; i < n; ++i) a[i] = b[i] - sqrtW[i] * sol[i];
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) fNew[i] += k[i][j] * a[j];
        double delta = 0.0;
        for (int i = 0; i < n; ++i)
            delta = std::max(delta, std::abs(fNew[i] - f[i]));
        f = fNew;
        if (delta < 1e-9) break;
    }
    for (int i = 0; i < n; ++i) {
        double p = sigmoid(f[i]);
        w[i] = std::max(p * (1.0 - p), 1e-10);
    }
    c.x = x; c.fHat = f; c.wDiag = w; c.spec = spec; c.valid = true;
    return c;
}

double GpClassifier21::predictProb(const Vec21& xStar) const {
    if (!valid || xStar.size() != x[0].size() || !finiteVec(xStar))
        return nan21();
    const int n = int(x.size());
    Matrix21 k = kernelMatrix21(x, x, spec);
    Vec21 ks(n);
    for (int i = 0; i < n; ++i) ks[i] = kernel21(x[i], xStar, spec);
    // alpha = K^-1 fHat (= gradient of log-likelihood at the mode)
    Vec21 alpha;
    Matrix21 kReg = k;
    for (int i = 0; i < n; ++i) kReg[i][i] += 1e-8;
    if (!solveLinear(kReg, fHat, alpha)) return nan21();
    double mu = 0.0;
    for (int i = 0; i < n; ++i) mu += ks[i] * alpha[i];
    // var = k** - ks^T (K + W^-1)^-1 ks
    Matrix21 kw = k;
    for (int i = 0; i < n; ++i) kw[i][i] += 1.0 / wDiag[i];
    Vec21 sol;
    double var = kernel21(xStar, xStar, spec);
    if (solveLinear(kw, ks, sol))
        for (int i = 0; i < n; ++i) var -= ks[i] * sol[i];
    var = std::max(var, 0.0);
    return sigmoid(mu / std::sqrt(1.0 + kPi * var / 8.0));
}

std::string gpClassifierJson21(const GpClassifier21& c) {
    return "{\"valid\":" + std::string(c.valid ? "true" : "false") +
           ",\"n\":" + std::to_string(c.x.size()) + "}";
}
std::string gpClassifierExplain21(const GpClassifier21& c) {
    if (!c.valid) return "GP classifier: invalid.";
    return "Laplace-approximation GP classifier on " +
           std::to_string(c.x.size()) +
           " points; probabilities are approximate (Gaussian posterior "
           "around the mode), preview only.";
}

// ---- Kernel ridge / kernel PCA --------------------------------------------------
KernelRidge21 fitKernelRidge21(const Matrix21& x, const Vec21& y,
                               const KernelSpec21& spec, double lambda) {
    KernelRidge21 r;
    if (!validData(x) || y.size() != x.size() || !finiteVec(y) ||
        !specOk(spec) || !(lambda > 0.0))
        return r;
    const int n = int(x.size());
    r.x = x; r.spec = spec; r.lambda = lambda;
    r.yMean = std::accumulate(y.begin(), y.end(), 0.0) / n;
    Matrix21 k = kernelMatrix21(x, x, spec);
    for (int i = 0; i < n; ++i) k[i][i] += lambda;
    Vec21 yc(n);
    for (int i = 0; i < n; ++i) yc[i] = y[i] - r.yMean;
    Matrix21 l;
    if (!cholesky(k, l)) return KernelRidge21{};
    r.dual = cholSolve(l, yc);
    r.valid = true;
    return r;
}

double KernelRidge21::predict(const Vec21& xStar) const {
    if (!valid || xStar.size() != x[0].size() || !finiteVec(xStar))
        return nan21();
    double s = yMean;
    for (std::size_t i = 0; i < x.size(); ++i)
        s += dual[i] * kernel21(x[i], xStar, spec);
    return s;
}

KernelPca21 fitKernelPca21(const Matrix21& x, const KernelSpec21& spec) {
    KernelPca21 r;
    if (!validData(x) || !specOk(spec)) return r;
    const int n = int(x.size());
    Matrix21 k = kernelMatrix21(x, x, spec);
    r.rowMeans.assign(n, 0.0);
    double grand = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) r.rowMeans[i] += k[i][j];
        r.rowMeans[i] /= n;
        grand += r.rowMeans[i];
    }
    r.grandMean = grand / n;
    Matrix21 kc(n, Vec21(n));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            kc[i][j] = k[i][j] - r.rowMeans[i] - r.rowMeans[j] + r.grandMean;
    // Cyclic Jacobi eigendecomposition of the symmetric centred kernel.
    Matrix21 a = kc, v(n, Vec21(n, 0.0));
    for (int i = 0; i < n; ++i) v[i][i] = 1.0;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j) off += a[i][j] * a[i][j];
        if (off < 1e-24) break;
        for (int p = 0; p < n; ++p) {
            for (int q = p + 1; q < n; ++q) {
                if (std::abs(a[p][q]) < 1e-14) continue;
                double theta = 0.5 * std::atan2(2.0 * a[p][q],
                                                a[q][q] - a[p][p]);
                double c = std::cos(theta), s = std::sin(theta);
                for (int i = 0; i < n; ++i) {
                    double aip = a[i][p], aiq = a[i][q];
                    a[i][p] = c * aip - s * aiq;
                    a[i][q] = s * aip + c * aiq;
                }
                for (int i = 0; i < n; ++i) {
                    double api = a[p][i], aqi = a[q][i];
                    a[p][i] = c * api - s * aqi;
                    a[q][i] = s * api + c * aqi;
                }
                for (int i = 0; i < n; ++i) {
                    double vip = v[i][p], viq = v[i][q];
                    v[i][p] = c * vip - s * viq;
                    v[i][q] = s * vip + c * viq;
                }
            }
        }
    }
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&](int i, int j) { return a[i][i] > a[j][j]; });
    r.x = x; r.spec = spec;
    for (int idx : order) {
        double eval = std::max(a[idx][idx], 0.0);
        r.eigenvalues.push_back(eval);
        Vec21 comp(n, 0.0);
        if (eval > 1e-12)
            for (int i = 0; i < n; ++i) comp[i] = v[i][idx] / std::sqrt(eval);
        r.dualComponents.push_back(comp);
    }
    r.valid = true;
    return r;
}

Vec21 KernelPca21::transform(const Vec21& xStar, int components) const {
    if (!valid || xStar.size() != x[0].size() || !finiteVec(xStar) ||
        components <= 0)
        return {};
    const int n = int(x.size());
    Vec21 ks(n);
    double meanKs = 0.0;
    for (int i = 0; i < n; ++i) {
        ks[i] = kernel21(x[i], xStar, spec);
        meanKs += ks[i];
    }
    meanKs /= n;
    Vec21 centered(n);
    for (int i = 0; i < n; ++i)
        centered[i] = ks[i] - rowMeans[i] - meanKs + grandMean;
    int m = std::min(components, int(dualComponents.size()));
    Vec21 out(m, 0.0);
    for (int c = 0; c < m; ++c)
        for (int i = 0; i < n; ++i) out[c] += dualComponents[c][i] * centered[i];
    return out;
}

std::string kernelPcaJson21(const KernelPca21& k) {
    return "{\"valid\":" + std::string(k.valid ? "true" : "false") +
           ",\"n\":" + std::to_string(k.x.size()) +
           ",\"topEigenvalue\":" +
           (k.eigenvalues.empty() ? "null" : num(k.eigenvalues[0])) + "}";
}
std::string kernelPcaExplain21(const KernelPca21& k) {
    if (!k.valid) return "Kernel PCA: invalid.";
    return "Kernel PCA on " + std::to_string(k.x.size()) +
           " points; nonlinear embedding preview, components are defined "
           "only relative to the training cloud.";
}

// ---- Bayesian optimisation --------------------------------------------------------
double expectedImprovement21(double mu, double sigma, double best, double xi) {
    if (!std::isfinite(mu) || !std::isfinite(best) || sigma < 0.0) return nan21();
    double imp = mu - best - xi;
    if (sigma <= 0.0) return std::max(imp, 0.0);
    double z = imp / sigma;
    return imp * normCdf(z) + sigma * normPdf(z);
}
double probImprovement21(double mu, double sigma, double best, double xi) {
    if (!std::isfinite(mu) || !std::isfinite(best) || sigma < 0.0) return nan21();
    double imp = mu - best - xi;
    if (sigma <= 0.0) return imp > 0.0 ? 1.0 : 0.0;
    return normCdf(imp / sigma);
}
double gpUcb21(double mu, double sigma, double beta) {
    if (!std::isfinite(mu) || sigma < 0.0 || beta < 0.0) return nan21();
    return mu + beta * sigma;
}

BoResult21 bayesianOptimize21(
    const std::function<double(const Vec21&)>& objective,
    const std::vector<std::pair<double, double>>& bounds, int iterations,
    int initPoints, int candidatesPerIter, std::uint64_t seed) {
    BoResult21 r;
    if (!objective || bounds.empty() || iterations < 0 || initPoints <= 0 ||
        candidatesPerIter <= 0)
        return r;
    for (auto& bd : bounds)
        if (!(bd.second > bd.first)) return r;
    const int dim = int(bounds.size());
    Rng rng(seed);
    auto denorm = [&](const Vec21& u) {
        Vec21 x(dim);
        for (int i = 0; i < dim; ++i)
            x[i] = bounds[i].first + u[i] * (bounds[i].second - bounds[i].first);
        return x;
    };
    Matrix21 us;
    Vec21 ys;
    auto evaluate = [&](const Vec21& u) {
        Vec21 x = denorm(u);
        double y = objective(x);
        if (!std::isfinite(y)) return false;
        us.push_back(u);
        ys.push_back(y);
        r.evaluatedX.push_back(x);
        r.evaluatedY.push_back(y);
        double best = *std::max_element(ys.begin(), ys.end());
        r.bestHistory.push_back(best);
        return true;
    };
    // Centre first, then seeded uniform initial design.
    Vec21 centre(dim, 0.5);
    if (!evaluate(centre)) return BoResult21{};
    for (int i = 1; i < initPoints; ++i) {
        Vec21 u(dim);
        for (double& v : u) v = rng.uni();
        if (!evaluate(u)) return BoResult21{};
    }
    KernelSpec21 spec;
    spec.lengthScale = 0.3;
    for (int iter = 0; iter < iterations; ++iter) {
        // Scale signal variance to observed spread for sane EI magnitudes.
        double mean = std::accumulate(ys.begin(), ys.end(), 0.0) / ys.size();
        double var = 0.0;
        for (double y : ys) var += (y - mean) * (y - mean);
        var /= ys.size();
        spec.signalVar = std::max(var, 1e-6);
        auto gp = fitGp21(us, ys, spec, 1e-6 * spec.signalVar + 1e-10);
        if (!gp.valid) break;
        double best = *std::max_element(ys.begin(), ys.end());
        Vec21 bestU;
        double bestEi = -1.0;
        for (int c = 0; c < candidatesPerIter; ++c) {
            Vec21 u(dim);
            for (double& v : u) v = rng.uni();
            auto p = gp.predict(u);
            if (!p.valid) continue;
            double ei = expectedImprovement21(p.mean, std::sqrt(p.var), best);
            if (ei > bestEi) { bestEi = ei; bestU = u; }
        }
        if (bestU.empty() || !evaluate(bestU)) break;
    }
    std::size_t bi = std::size_t(
        std::max_element(ys.begin(), ys.end()) - ys.begin());
    r.bestX = r.evaluatedX[bi];
    r.bestY = ys[bi];
    r.valid = true;
    return r;
}

std::string boJson21(const BoResult21& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"evaluations\":" + std::to_string(r.evaluatedY.size()) +
           ",\"bestY\":" + num(r.bestY) + "}";
}
std::string boExplain21(const BoResult21& r) {
    if (!r.valid) return "Bayesian optimisation: invalid.";
    return "Bayesian optimisation over " +
           std::to_string(r.evaluatedY.size()) +
           " in-process evaluations of a caller objective; preview "
           "simulation only, nothing was tried on a live rig.";
}

}  // namespace lumen::audio21

// LUMEN audio15 — PCA / FastICA / k-means / GMM.
#include "lumen/audio15/ica15.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::audio15 {
namespace {

struct Rng {
    std::uint32_t s;
    explicit Rng(std::uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
    double uniform() {
        s = s * 1664525u + 1013904223u;
        return double(s >> 8) / 16777216.0;
    }
};

bool dimsOk(const Matrix15& d, std::size_t& n, std::size_t& m) {
    n = d.size();
    if (n == 0) return false;
    m = d[0].size();
    if (m == 0) return false;
    for (const auto& row : d) {
        if (row.size() != m) return false;
        for (double v : row)
            if (!std::isfinite(v)) return false;
    }
    return true;
}

// Eigendecomposition of a symmetric matrix by cyclic Jacobi rotations.
// Returns eigenvalues descending; vectors[i] is the unit eigenvector row.
void jacobiEigen(Matrix15 a, std::vector<double>& values, Matrix15& vectors) {
    const std::size_t m = a.size();
    vectors.assign(m, std::vector<double>(m, 0.0));
    for (std::size_t i = 0; i < m; ++i) vectors[i][i] = 1.0;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (std::size_t p = 0; p < m; ++p)
            for (std::size_t q = p + 1; q < m; ++q) off += a[p][q] * a[p][q];
        if (off < 1e-30) break;
        for (std::size_t p = 0; p < m; ++p)
            for (std::size_t q = p + 1; q < m; ++q) {
                if (std::abs(a[p][q]) < 1e-300) continue;
                const double theta =
                    0.5 * std::atan2(2.0 * a[p][q], a[q][q] - a[p][p]);
                const double c = std::cos(theta), s = std::sin(theta);
                for (std::size_t k = 0; k < m; ++k) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (std::size_t k = 0; k < m; ++k) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (std::size_t k = 0; k < m; ++k) {
                    const double vkp = vectors[k][p], vkq = vectors[k][q];
                    vectors[k][p] = c * vkp - s * vkq;
                    vectors[k][q] = s * vkp + c * vkq;
                }
            }
    }
    std::vector<std::size_t> idx(m);
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(),
              [&](std::size_t i, std::size_t j) { return a[i][i] > a[j][j]; });
    values.resize(m);
    Matrix15 rows(m, std::vector<double>(m));
    for (std::size_t i = 0; i < m; ++i) {
        values[i] = a[idx[i]][idx[i]];
        for (std::size_t k = 0; k < m; ++k) rows[i][k] = vectors[k][idx[i]];
        // Deterministic sign: largest-magnitude entry positive.
        std::size_t big = 0;
        for (std::size_t k = 1; k < m; ++k)
            if (std::abs(rows[i][k]) > std::abs(rows[i][big])) big = k;
        if (rows[i][big] < 0)
            for (double& v : rows[i]) v = -v;
    }
    vectors = rows;
}

double dist2(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        s += d * d;
    }
    return s;
}
}  // namespace

PcaResult pca(const Matrix15& data, int components) {
    PcaResult r;
    std::size_t n = 0, m = 0;
    if (!dimsOk(data, n, m) || n < 2) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.mean.assign(m, 0.0);
    for (const auto& row : data)
        for (std::size_t j = 0; j < m; ++j) r.mean[j] += row[j];
    for (double& v : r.mean) v /= double(n);
    Matrix15 cov(m, std::vector<double>(m, 0.0));
    for (const auto& row : data)
        for (std::size_t i = 0; i < m; ++i)
            for (std::size_t j = 0; j < m; ++j)
                cov[i][j] += (row[i] - r.mean[i]) * (row[j] - r.mean[j]);
    for (auto& row : cov)
        for (double& v : row) v /= double(n - 1);
    std::vector<double> values;
    Matrix15 vectors;
    jacobiEigen(cov, values, vectors);
    double total = 0.0;
    for (double v : values) total += std::max(v, 0.0);
    const std::size_t keep =
        components <= 0 ? m
                        : std::min<std::size_t>(m, std::size_t(components));
    r.eigenvalues.assign(values.begin(), values.begin() + keep);
    r.components.assign(vectors.begin(), vectors.begin() + keep);
    r.explainedRatio.resize(keep);
    for (std::size_t i = 0; i < keep; ++i)
        r.explainedRatio[i] =
            total > 0 ? std::max(values[i], 0.0) / total : 0.0;
    r.projected.assign(n, std::vector<double>(keep, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t c = 0; c < keep; ++c)
            for (std::size_t j = 0; j < m; ++j)
                r.projected[i][c] +=
                    (data[i][j] - r.mean[j]) * r.components[c][j];
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"rows\":%zu,\"dims\":%zu,"
                  "\"components\":%zu,\"explained0\":%.6f}",
                  n, m, keep, keep ? r.explainedRatio[0] : 0.0);
    r.diagnosticsJson = buf;
    return r;
}

Matrix15 whiten(const Matrix15& data, double eps) {
    const PcaResult p = pca(data);
    if (!p.valid) return {};
    Matrix15 out = p.projected;
    for (std::size_t c = 0; c < p.eigenvalues.size(); ++c) {
        const double scale = 1.0 / std::sqrt(std::max(p.eigenvalues[c], 0.0) +
                                             std::max(eps, 0.0));
        for (auto& row : out) row[c] *= scale;
    }
    return out;
}

IcaResult fastIca(const Matrix15& data, int components, int maxIter,
                  std::uint32_t seed) {
    IcaResult r;
    std::size_t n = 0, m = 0;
    if (!dimsOk(data, n, m) || n < 8 || components < 1 ||
        std::size_t(components) > m) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t k = std::size_t(components);
    const PcaResult p = pca(data, components);
    if (!p.valid) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.mean = p.mean;
    // Whitened data Z (n x k), unit covariance.
    Matrix15 z = p.projected;
    std::vector<double> invSqrt(k);
    for (std::size_t c = 0; c < k; ++c) {
        invSqrt[c] = 1.0 / std::sqrt(std::max(p.eigenvalues[c], 1e-18));
        for (auto& row : z) row[c] *= invSqrt[c];
    }
    // Symmetric FastICA: W (k x k) rows are unmixing vectors in Z space.
    Rng rng(seed);
    Matrix15 w(k, std::vector<double>(k));
    for (auto& row : w)
        for (double& v : row) v = rng.uniform() * 2.0 - 1.0;
    auto orthogonalize = [&](Matrix15& mat) {
        // mat <- (mat mat^T)^-1/2 mat via Jacobi eigen of mat mat^T.
        Matrix15 gram(k, std::vector<double>(k, 0.0));
        for (std::size_t i = 0; i < k; ++i)
            for (std::size_t j = 0; j < k; ++j)
                for (std::size_t t = 0; t < k; ++t)
                    gram[i][j] += mat[i][t] * mat[j][t];
        std::vector<double> vals;
        Matrix15 vecs;
        jacobiEigen(gram, vals, vecs);
        Matrix15 inv(k, std::vector<double>(k, 0.0));
        for (std::size_t c = 0; c < k; ++c) {
            const double s = 1.0 / std::sqrt(std::max(vals[c], 1e-18));
            for (std::size_t i = 0; i < k; ++i)
                for (std::size_t j = 0; j < k; ++j)
                    inv[i][j] += s * vecs[c][i] * vecs[c][j];
        }
        Matrix15 out(k, std::vector<double>(k, 0.0));
        for (std::size_t i = 0; i < k; ++i)
            for (std::size_t j = 0; j < k; ++j)
                for (std::size_t t = 0; t < k; ++t)
                    out[i][j] += inv[i][t] * mat[t][j];
        mat = out;
    };
    orthogonalize(w);
    maxIter = std::clamp(maxIter, 1, 1000);
    for (int iter = 0; iter < maxIter; ++iter) {
        Matrix15 wNew(k, std::vector<double>(k, 0.0));
        std::vector<double> gPrimeMean(k, 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t c = 0; c < k; ++c) {
                double u = 0.0;
                for (std::size_t j = 0; j < k; ++j) u += w[c][j] * z[i][j];
                const double g = std::tanh(u);
                gPrimeMean[c] += 1.0 - g * g;
                for (std::size_t j = 0; j < k; ++j)
                    wNew[c][j] += z[i][j] * g;
            }
        }
        for (std::size_t c = 0; c < k; ++c)
            for (std::size_t j = 0; j < k; ++j)
                wNew[c][j] = wNew[c][j] / double(n) -
                              (gPrimeMean[c] / double(n)) * w[c][j];
        orthogonalize(wNew);
        double conv = 0.0;
        for (std::size_t c = 0; c < k; ++c) {
            double dot = 0.0;
            for (std::size_t j = 0; j < k; ++j) dot += wNew[c][j] * w[c][j];
            conv = std::max(conv, std::abs(std::abs(dot) - 1.0));
        }
        w = wNew;
        r.iterations = iter + 1;
        r.convergence = conv;
        if (conv < 1e-7) break;
    }
    // Sources S = Z W^T; unmixing in original space; mixing = pinv-ish
    // reconstruction basis V diag(sqrt(lambda)) W^T (m x k).
    r.sources.assign(n, std::vector<double>(k, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t c = 0; c < k; ++c)
            for (std::size_t j = 0; j < k; ++j)
                r.sources[i][c] += z[i][j] * w[c][j];
    r.unmixing.assign(k, std::vector<double>(m, 0.0));
    r.mixing.assign(m, std::vector<double>(k, 0.0));
    for (std::size_t c = 0; c < k; ++c)
        for (std::size_t j = 0; j < k; ++j)
            for (std::size_t d = 0; d < m; ++d) {
                r.unmixing[c][d] += w[c][j] * invSqrt[j] * p.components[j][d];
                r.mixing[d][c] += p.components[j][d] /
                                  invSqrt[j] * w[c][j];
            }
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"rows\":%zu,\"components\":%zu,"
                  "\"iterations\":%d,\"convergence\":%.3g}",
                  n, k, r.iterations, r.convergence);
    r.diagnosticsJson = buf;
    return r;
}

KMeansResult kmeans(const Matrix15& data, int k, int maxIter,
                    std::uint32_t seed) {
    KMeansResult r;
    std::size_t n = 0, m = 0;
    if (!dimsOk(data, n, m) || k < 1 || std::size_t(k) > n) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t kk = std::size_t(k);
    Rng rng(seed);
    // k-means++ seeding.
    r.centroids.clear();
    r.centroids.push_back(
        data[std::size_t(rng.uniform() * double(n)) % n]);
    std::vector<double> d2(n, std::numeric_limits<double>::max());
    while (r.centroids.size() < kk) {
        double total = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            d2[i] = std::min(d2[i], dist2(data[i], r.centroids.back()));
            total += d2[i];
        }
        if (total <= 0.0) {  // all points coincide with centroids
            r.centroids.push_back(data[0]);
            continue;
        }
        double pick = rng.uniform() * total;
        std::size_t chosen = n - 1;
        for (std::size_t i = 0; i < n; ++i) {
            pick -= d2[i];
            if (pick <= 0.0) { chosen = i; break; }
        }
        r.centroids.push_back(data[chosen]);
    }
    r.labels.assign(n, 0);
    maxIter = std::clamp(maxIter, 1, 1000);
    for (int iter = 0; iter < maxIter; ++iter) {
        r.iterations = iter + 1;
        bool changed = false;
        for (std::size_t i = 0; i < n; ++i) {
            std::size_t best = 0;
            double bd = dist2(data[i], r.centroids[0]);
            for (std::size_t c = 1; c < kk; ++c) {
                const double d = dist2(data[i], r.centroids[c]);
                if (d < bd) { bd = d; best = c; }
            }
            if (r.labels[i] != int(best)) changed = true;
            r.labels[i] = int(best);
        }
        Matrix15 sums(kk, std::vector<double>(m, 0.0));
        std::vector<std::size_t> counts(kk, 0);
        for (std::size_t i = 0; i < n; ++i) {
            ++counts[std::size_t(r.labels[i])];
            for (std::size_t j = 0; j < m; ++j)
                sums[std::size_t(r.labels[i])][j] += data[i][j];
        }
        for (std::size_t c = 0; c < kk; ++c) {
            if (counts[c] > 0) {
                for (std::size_t j = 0; j < m; ++j)
                    r.centroids[c][j] = sums[c][j] / double(counts[c]);
            } else {
                // Reseed empty cluster at the worst-explained point.
                std::size_t worst = 0;
                double wd = -1.0;
                for (std::size_t i = 0; i < n; ++i) {
                    const double d =
                        dist2(data[i], r.centroids[std::size_t(r.labels[i])]);
                    if (d > wd) { wd = d; worst = i; }
                }
                r.centroids[c] = data[worst];
                changed = true;
            }
        }
        if (!changed) break;
    }
    r.inertia = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        r.inertia += dist2(data[i], r.centroids[std::size_t(r.labels[i])]);
    // Mean silhouette (exact; rows here are frame-feature sized).
    if (kk > 1 && n > kk) {
        double sum = 0.0;
        std::size_t used = 0;
        const std::size_t step = n > 400 ? n / 400 : 1;
        for (std::size_t i = 0; i < n; i += step) {
            std::vector<double> meanD(kk, 0.0);
            std::vector<std::size_t> cnt(kk, 0);
            for (std::size_t j = 0; j < n; ++j) {
                if (j == i) continue;
                const std::size_t c = std::size_t(r.labels[j]);
                meanD[c] += std::sqrt(dist2(data[i], data[j]));
                ++cnt[c];
            }
            const std::size_t own = std::size_t(r.labels[i]);
            if (cnt[own] == 0) continue;
            const double a = meanD[own] / double(cnt[own]);
            double b = std::numeric_limits<double>::max();
            for (std::size_t c = 0; c < kk; ++c)
                if (c != own && cnt[c] > 0)
                    b = std::min(b, meanD[c] / double(cnt[c]));
            if (std::max(a, b) > 0) {
                sum += (b - a) / std::max(a, b);
                ++used;
            }
        }
        r.meanSilhouette = used ? sum / double(used) : 0.0;
    }
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"k\":%zu,\"inertia\":%.6f,"
                  "\"silhouette\":%.4f,\"iterations\":%d}",
                  kk, r.inertia, r.meanSilhouette, r.iterations);
    r.diagnosticsJson = buf;
    return r;
}

GmmResult gmm(const Matrix15& data, int k, int maxIter, std::uint32_t seed) {
    GmmResult r;
    std::size_t n = 0, m = 0;
    if (!dimsOk(data, n, m) || k < 1 || std::size_t(k) > n) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t kk = std::size_t(k);
    const KMeansResult km = kmeans(data, k, 50, seed);
    if (!km.valid) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.means = km.centroids;
    r.weights.assign(kk, 1.0 / double(kk));
    // Global per-dim variance as the starting point, floored.
    std::vector<double> mean(m, 0.0), var(m, 0.0);
    for (const auto& row : data)
        for (std::size_t j = 0; j < m; ++j) mean[j] += row[j];
    for (double& v : mean) v /= double(n);
    for (const auto& row : data)
        for (std::size_t j = 0; j < m; ++j)
            var[j] += (row[j] - mean[j]) * (row[j] - mean[j]);
    constexpr double kVarFloor = 1e-9;
    for (double& v : var) v = std::max(v / double(n), kVarFloor);
    r.variances.assign(kk, var);
    maxIter = std::clamp(maxIter, 1, 1000);
    Matrix15 resp(n, std::vector<double>(kk, 0.0));
    constexpr double kLog2Pi = 1.8378770664093453;
    for (int iter = 0; iter < maxIter; ++iter) {
        double ll = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            std::vector<double> logp(kk);
            double mx = -std::numeric_limits<double>::infinity();
            for (std::size_t c = 0; c < kk; ++c) {
                double lp = std::log(std::max(r.weights[c], 1e-300));
                for (std::size_t j = 0; j < m; ++j) {
                    const double d = data[i][j] - r.means[c][j];
                    lp += -0.5 * (kLog2Pi + std::log(r.variances[c][j]) +
                                  d * d / r.variances[c][j]);
                }
                logp[c] = lp;
                mx = std::max(mx, lp);
            }
            double denom = 0.0;
            for (std::size_t c = 0; c < kk; ++c) {
                resp[i][c] = std::exp(logp[c] - mx);
                denom += resp[i][c];
            }
            for (std::size_t c = 0; c < kk; ++c) resp[i][c] /= denom;
            ll += mx + std::log(denom);
        }
        r.logLikelihoodHistory.push_back(ll);
        if (r.logLikelihoodHistory.size() > 1) {
            const double prev =
                r.logLikelihoodHistory[r.logLikelihoodHistory.size() - 2];
            if (std::abs(ll - prev) < 1e-9 * (1.0 + std::abs(ll))) break;
        }
        // M step.
        for (std::size_t c = 0; c < kk; ++c) {
            double nc = 0.0;
            for (std::size_t i = 0; i < n; ++i) nc += resp[i][c];
            nc = std::max(nc, 1e-12);
            r.weights[c] = nc / double(n);
            for (std::size_t j = 0; j < m; ++j) {
                double mu = 0.0;
                for (std::size_t i = 0; i < n; ++i) mu += resp[i][c] * data[i][j];
                r.means[c][j] = mu / nc;
                double va = 0.0;
                for (std::size_t i = 0; i < n; ++i) {
                    const double d = data[i][j] - r.means[c][j];
                    va += resp[i][c] * d * d;
                }
                r.variances[c][j] = std::max(va / nc, kVarFloor);
            }
        }
    }
    r.labels.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = 0;
        for (std::size_t c = 1; c < kk; ++c)
            if (resp[i][c] > resp[i][best]) best = c;
        r.labels[i] = int(best);
    }
    r.valid = true;
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"k\":%zu,\"iterations\":%zu,"
                  "\"logLikelihood\":%.4f}",
                  kk, r.logLikelihoodHistory.size(),
                  r.logLikelihoodHistory.empty()
                      ? 0.0
                      : r.logLikelihoodHistory.back());
    r.diagnosticsJson = buf;
    return r;
}

std::string explainPca(const PcaResult& r) {
    if (!r.valid) return "pca: invalid data";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "pca: %zu components, first explains %.1f%% of variance",
                  r.components.size(),
                  r.explainedRatio.empty() ? 0.0 : 100.0 * r.explainedRatio[0]);
    return buf;
}
std::string explainIca(const IcaResult& r) {
    if (!r.valid) return "ica: invalid data";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "fastica: %zu sources in %d iterations (conv %.2g), "
                  "order/sign/scale are arbitrary",
                  r.sources.empty() ? std::size_t{0} : r.sources[0].size(),
                  r.iterations, r.convergence);
    return buf;
}
std::string explainKMeans(const KMeansResult& r) {
    if (!r.valid) return "kmeans: invalid data";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "kmeans: k=%zu inertia %.4f silhouette %.3f",
                  r.centroids.size(), r.inertia, r.meanSilhouette);
    return buf;
}
std::string explainGmm(const GmmResult& r) {
    if (!r.valid) return "gmm: invalid data";
    char buf[256];
    std::snprintf(buf, sizeof buf, "gmm: k=%zu final log-likelihood %.3f",
                  r.weights.size(),
                  r.logLikelihoodHistory.empty()
                      ? 0.0
                      : r.logLikelihoodHistory.back());
    return buf;
}

}  // namespace lumen::audio15

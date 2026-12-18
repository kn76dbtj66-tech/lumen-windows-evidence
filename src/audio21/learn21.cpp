// LUMEN audio21 data-efficient & private learning previews. See learn21.hpp.
#include "lumen/audio21/learn21.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::audio21 {
namespace {

constexpr double kPi = 3.14159265358979323846;
double nan21() { return std::numeric_limits<double>::quiet_NaN(); }
std::string num(double v) {
    char buf[64];
    if (!std::isfinite(v)) return "null";
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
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
    double gauss() {
        double u1 = std::max(uni(), 1e-12), u2 = uni();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
    }
};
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
bool probsOk(const Vec21& p) {
    if (p.empty() || !finiteVec(p)) return false;
    double s = 0.0;
    for (double v : p) {
        if (v < 0.0 || v > 1.0) return false;
        s += v;
    }
    return s > 0.5 && s < 1.5;
}
double sigmoid(double z) {
    if (z >= 0) return 1.0 / (1.0 + std::exp(-z));
    double e = std::exp(z);
    return e / (1.0 + e);
}

}  // namespace

// ---- Label propagation ---------------------------------------------------------
LabelProp21 labelPropagation21(const Matrix21& x,
                               const std::vector<int>& labels, double alpha,
                               double sigma, int maxIter) {
    LabelProp21 r;
    if (!validData(x) || labels.size() != x.size() || alpha < 0.0 ||
        alpha >= 1.0 || maxIter <= 0)
        return r;
    const int n = int(x.size());
    int maxLabel = -1, labelledCount = 0;
    for (int v : labels) {
        if (v < -1) return r;
        if (v >= 0) { maxLabel = std::max(maxLabel, v); labelledCount++; }
    }
    if (labelledCount == 0) return r;
    const int classes = maxLabel + 1;
    // Pairwise squared distances; sigma heuristic below.
    Matrix21 d2(n, Vec21(n, 0.0));
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            double s = 0.0;
            for (std::size_t k = 0; k < x[0].size(); ++k)
                s += (x[i][k] - x[j][k]) * (x[i][k] - x[j][k]);
            d2[i][j] = d2[j][i] = s;
        }
    double sig = sigma;
    if (!(sig > 0.0)) {
        // Heuristic: twice the median nearest-neighbour distance, so the
        // affinity follows local structure instead of global spread
        // (a global median would bridge well-separated clusters).
        std::vector<double> nn;
        for (int i = 0; i < n; ++i) {
            double best = std::numeric_limits<double>::infinity();
            for (int j = 0; j < n; ++j)
                if (i != j && d2[i][j] > 0.0)
                    best = std::min(best, std::sqrt(d2[i][j]));
            if (std::isfinite(best)) nn.push_back(best);
        }
        if (nn.empty()) sig = 1.0;
        else {
            std::sort(nn.begin(), nn.end());
            sig = 2.0 * nn[nn.size() / 2];
            if (!(sig > 0.0)) sig = 1.0;
        }
    }
    // Row-normalised affinity S (self loops excluded).
    Matrix21 sMat(n, Vec21(n, 0.0));
    for (int i = 0; i < n; ++i) {
        double rowSum = 0.0;
        for (int j = 0; j < n; ++j) {
            if (i == j) continue;
            sMat[i][j] = std::exp(-d2[i][j] / (2.0 * sig * sig));
            rowSum += sMat[i][j];
        }
        if (rowSum > 0.0)
            for (int j = 0; j < n; ++j) sMat[i][j] /= rowSum;
    }
    Matrix21 y(n, Vec21(classes, 0.0)), f(n, Vec21(classes, 0.0));
    for (int i = 0; i < n; ++i)
        if (labels[i] >= 0) y[i][labels[i]] = 1.0;
    f = y;
    for (int iter = 1; iter <= maxIter; ++iter) {
        Matrix21 next(n, Vec21(classes, 0.0));
        double maxChange = 0.0;
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < classes; ++c) {
                double s = 0.0;
                for (int j = 0; j < n; ++j) s += sMat[i][j] * f[j][c];
                next[i][c] = alpha * s + (1.0 - alpha) * y[i][c];
                maxChange = std::max(maxChange,
                                     std::abs(next[i][c] - f[i][c]));
            }
        f = std::move(next);
        r.iterations = iter;
        if (maxChange < 1e-10) { r.converged = true; break; }
    }
    r.distributions.resize(n);
    r.labels.resize(n);
    for (int i = 0; i < n; ++i) {
        double sum = std::accumulate(f[i].begin(), f[i].end(), 0.0);
        r.distributions[i].assign(classes, 0.0);
        int best = 0;
        for (int c = 0; c < classes; ++c) {
            r.distributions[i][c] =
                sum > 0.0 ? f[i][c] / sum : 1.0 / classes;
            if (r.distributions[i][c] > r.distributions[i][best]) best = c;
        }
        r.labels[i] = labels[i] >= 0 ? labels[i] : best;
    }
    r.valid = true;
    return r;
}

std::string labelPropJson21(const LabelProp21& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"n\":" + std::to_string(r.labels.size()) +
           ",\"iterations\":" + std::to_string(r.iterations) +
           ",\"converged\":" + (r.converged ? "true" : "false") + "}";
}
std::string labelPropExplain21(const LabelProp21& r) {
    if (!r.valid) return "Label propagation: invalid.";
    return "Label propagation over " + std::to_string(r.labels.size()) +
           " points; pseudo-labels follow graph smoothness and inherit "
           "any bias in the seed labels — preview only.";
}

// ---- Active learning -------------------------------------------------------------
double entropy21(const Vec21& probs) {
    if (!probsOk(probs)) return nan21();
    double s = 0.0;
    for (double p : probs)
        if (p > 0.0) s -= p * std::log(p);
    return s;
}
double margin21(const Vec21& probs) {
    if (!probsOk(probs) || probs.size() < 2) return nan21();
    Vec21 sorted = probs;
    std::sort(sorted.rbegin(), sorted.rend());
    return sorted[0] - sorted[1];
}
double leastConfidence21(const Vec21& probs) {
    if (!probsOk(probs)) return nan21();
    return 1.0 - *std::max_element(probs.begin(), probs.end());
}

std::vector<int> queryActive21(const Matrix21& probs,
                               QueryStrategy21 strategy, int k,
                               const std::vector<bool>& labelled) {
    std::vector<int> out;
    if (probs.empty() || k <= 0) return out;
    if (!labelled.empty() && labelled.size() != probs.size()) return out;
    std::vector<std::pair<double, int>> scored;
    for (std::size_t i = 0; i < probs.size(); ++i) {
        if (!labelled.empty() && labelled[i]) continue;
        double score = 0.0;
        switch (strategy) {
            case QueryStrategy21::LeastConfidence:
                score = leastConfidence21(probs[i]); break;
            case QueryStrategy21::Margin: {
                double m = margin21(probs[i]);
                score = std::isnan(m) ? m : -m;  // smallest margin first
                break;
            }
            case QueryStrategy21::Entropy:
                score = entropy21(probs[i]); break;
        }
        if (std::isnan(score)) continue;
        scored.push_back({score, int(i)});
    }
    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) {
                  if (a.first != b.first) return a.first > b.first;
                  return a.second < b.second;
              });
    for (std::size_t i = 0; i < scored.size() && int(i) < k; ++i)
        out.push_back(scored[i].second);
    return out;
}

Vec21 baldScores21(const std::vector<Matrix21>& ensemble) {
    if (ensemble.empty() || ensemble[0].empty()) return {};
    const std::size_t rows = ensemble[0].size();
    const std::size_t classes = ensemble[0][0].size();
    for (const auto& member : ensemble) {
        if (member.size() != rows) return {};
        for (const auto& row : member)
            if (row.size() != classes || !probsOk(row)) return {};
    }
    Vec21 out(rows, 0.0);
    for (std::size_t i = 0; i < rows; ++i) {
        Vec21 mean(classes, 0.0);
        double meanEnt = 0.0;
        for (const auto& member : ensemble) {
            meanEnt += entropy21(member[i]);
            for (std::size_t c = 0; c < classes; ++c) mean[c] += member[i][c];
        }
        for (double& v : mean) v /= double(ensemble.size());
        meanEnt /= double(ensemble.size());
        out[i] = std::max(entropy21(mean) - meanEnt, 0.0);
    }
    return out;
}

std::string activeJson21(const std::vector<int>& queried,
                         QueryStrategy21 strategy) {
    const char* name = strategy == QueryStrategy21::Entropy ? "entropy"
                       : strategy == QueryStrategy21::Margin ? "margin"
                                                             : "leastConfidence";
    std::string idx = "[";
    for (std::size_t i = 0; i < queried.size(); ++i) {
        if (i) idx += ",";
        idx += std::to_string(queried[i]);
    }
    idx += "]";
    return "{\"strategy\":\"" + std::string(name) + "\",\"queried\":" + idx + "}";
}
std::string activeExplain21(QueryStrategy21 strategy) {
    (void)strategy;
    return "Active-learning query ranks pool points by model uncertainty; "
           "it suggests what a human could label next, it does not label "
           "anything itself.";
}

// ---- Federated averaging -----------------------------------------------------------
double Federated21::predictProb(const Vec21& x) const {
    if (!valid || x.size() != weights.size() || !finiteVec(x)) return nan21();
    double z = bias;
    for (std::size_t i = 0; i < x.size(); ++i) z += weights[i] * x[i];
    return sigmoid(z);
}

Federated21 federatedLogistic21(const std::vector<FederatedClient21>& clients,
                                int rounds, int localEpochs, double lr,
                                double l2) {
    Federated21 r;
    if (clients.empty() || rounds <= 0 || localEpochs <= 0 || !(lr > 0.0) ||
        l2 < 0.0)
        return r;
    int dim = -1;
    std::size_t totalN = 0;
    for (const auto& c : clients) {
        if (!validData(c.x) || c.y01.size() != c.x.size()) return r;
        if (dim < 0) dim = int(c.x[0].size());
        if (int(c.x[0].size()) != dim) return r;
        for (int v : c.y01)
            if (v != 0 && v != 1) return r;
        totalN += c.x.size();
    }
    Vec21 w(dim, 0.0);
    double bias = 0.0;
    for (int round = 0; round < rounds; ++round) {
        std::vector<Vec21> clientW;
        std::vector<double> clientB;
        for (const auto& c : clients) {
            Vec21 lw = w;
            double lb = bias;
            const double n = double(c.x.size());
            for (int epoch = 0; epoch < localEpochs; ++epoch) {
                Vec21 grad(dim, 0.0);
                double gradB = 0.0;
                for (std::size_t i = 0; i < c.x.size(); ++i) {
                    double z = lb;
                    for (int j = 0; j < dim; ++j) z += lw[j] * c.x[i][j];
                    double err = sigmoid(z) - c.y01[i];
                    for (int j = 0; j < dim; ++j) grad[j] += err * c.x[i][j];
                    gradB += err;
                }
                for (int j = 0; j < dim; ++j)
                    lw[j] -= lr * (grad[j] / n + l2 * lw[j]);
                lb -= lr * gradB / n;
            }
            clientW.push_back(lw);
            clientB.push_back(lb);
        }
        // Size-weighted FedAvg.
        Vec21 newW(dim, 0.0);
        double newB = 0.0;
        for (std::size_t c = 0; c < clients.size(); ++c) {
            double weight = double(clients[c].x.size()) / double(totalN);
            for (int j = 0; j < dim; ++j) newW[j] += weight * clientW[c][j];
            newB += weight * clientB[c];
        }
        w = newW;
        bias = newB;
        if (round == rounds - 1) {
            double drift = 0.0;
            for (const auto& cw : clientW) {
                double s = 0.0;
                for (int j = 0; j < dim; ++j) s += (cw[j] - w[j]) * (cw[j] - w[j]);
                drift += std::sqrt(s);
            }
            r.clientDrift = drift / double(clientW.size());
        }
        // Pooled metrics for the round.
        double loss = 0.0;
        int correct = 0;
        for (const auto& c : clients)
            for (std::size_t i = 0; i < c.x.size(); ++i) {
                double z = bias;
                for (int j = 0; j < dim; ++j) z += w[j] * c.x[i][j];
                double p = std::clamp(sigmoid(z), 1e-12, 1.0 - 1e-12);
                loss += -(c.y01[i] ? std::log(p) : std::log(1.0 - p));
                if ((p >= 0.5) == (c.y01[i] == 1)) correct++;
            }
        r.roundLoss.push_back(loss / double(totalN));
        r.roundAccuracy.push_back(double(correct) / double(totalN));
    }
    r.weights = w;
    r.bias = bias;
    r.valid = true;
    return r;
}

std::string federatedJson21(const Federated21& f) {
    return "{\"valid\":" + std::string(f.valid ? "true" : "false") +
           ",\"rounds\":" + std::to_string(f.roundLoss.size()) +
           ",\"finalLoss\":" +
           (f.roundLoss.empty() ? "null" : num(f.roundLoss.back())) +
           ",\"finalAccuracy\":" +
           (f.roundAccuracy.empty() ? "null" : num(f.roundAccuracy.back())) +
           ",\"clientDrift\":" + num(f.clientDrift) + "}";
}
std::string federatedExplain21(const Federated21& f) {
    if (!f.valid) return "Federated averaging: invalid.";
    return "FedAvg simulation over caller partitions (" +
           std::to_string(f.roundLoss.size()) +
           " rounds, client drift " + num(f.clientDrift) +
           "); no transport or secure aggregation exists here — algorithm "
           "preview only.";
}

// ---- Differential privacy ------------------------------------------------------------
double laplaceMechanism21(double value, double sensitivity, double epsilon,
                          std::uint64_t seed) {
    if (!std::isfinite(value) || !(sensitivity >= 0.0) || !(epsilon > 0.0))
        return nan21();
    Rng rng(seed);
    double u = rng.uni() - 0.5;
    double b = sensitivity / epsilon;
    double noise = -b * std::copysign(std::log(1.0 - 2.0 * std::abs(u)), u);
    return value + noise;
}

double gaussianSigma21(double sensitivity, double epsilon, double delta) {
    if (!(sensitivity >= 0.0) || !(epsilon > 0.0) || !(delta > 0.0 && delta < 1.0))
        return nan21();
    return sensitivity * std::sqrt(2.0 * std::log(1.25 / delta)) / epsilon;
}

double gaussianMechanism21(double value, double sensitivity, double epsilon,
                           double delta, std::uint64_t seed) {
    double sigma = gaussianSigma21(sensitivity, epsilon, delta);
    if (!std::isfinite(value) || std::isnan(sigma)) return nan21();
    Rng rng(seed);
    return value + sigma * rng.gauss();
}

double basicComposition21(const Vec21& epsilons) {
    double s = 0.0;
    for (double e : epsilons) {
        if (!(e >= 0.0) || !std::isfinite(e)) return nan21();
        s += e;
    }
    return s;
}

double rdpGaussian21(double alpha, double sigma, double sensitivity) {
    if (!(alpha > 1.0) || !(sigma > 0.0) || !(sensitivity >= 0.0))
        return nan21();
    return alpha * sensitivity * sensitivity / (2.0 * sigma * sigma);
}

double rdpToEpsilon21(double rdp, double alpha, double delta) {
    if (!(rdp >= 0.0) || !(alpha > 1.0) || !(delta > 0.0 && delta < 1.0))
        return nan21();
    return rdp + std::log(1.0 / delta) / (alpha - 1.0);
}

Vec21 clipGradient21(const Vec21& grad, double maxNorm) {
    if (grad.empty() || !finiteVec(grad) || !(maxNorm > 0.0)) return {};
    double norm = 0.0;
    for (double v : grad) norm += v * v;
    norm = std::sqrt(norm);
    if (norm <= maxNorm) return grad;
    Vec21 out = grad;
    for (double& v : out) v *= maxNorm / norm;
    return out;
}

Vec21 addGaussianNoise21(const Vec21& v, double sigma, std::uint64_t seed) {
    if (v.empty() || !finiteVec(v) || !(sigma >= 0.0)) return {};
    Rng rng(seed);
    Vec21 out = v;
    for (double& x : out) x += sigma * rng.gauss();
    return out;
}

std::string dpJson21(double epsilon, double delta, double sensitivity) {
    return "{\"epsilon\":" + num(epsilon) + ",\"delta\":" + num(delta) +
           ",\"sensitivity\":" + num(sensitivity) +
           ",\"gaussianSigma\":" +
           num(gaussianSigma21(sensitivity, epsilon, delta)) + "}";
}
std::string dpExplain21(double epsilon, double delta, double sensitivity) {
    return "DP mechanism maths at epsilon=" + num(epsilon) +
           ", delta=" + num(delta) + ", sensitivity=" + num(sensitivity) +
           (epsilon >= 1.0
                ? " (classic Gaussian calibration is proven for epsilon<1; "
                  "treat the sigma as indicative in this regime)"
                : "") +
           "; this describes the mechanism, it does not certify privacy "
           "for any real dataset.";
}

}  // namespace lumen::audio21

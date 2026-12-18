// LUMEN audio14 — DTW / HMM / Kalman implementation.
#include "lumen/audio14/align14.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::audio14 {
namespace {
constexpr double INF = std::numeric_limits<double>::infinity();
double frameDist(const std::vector<double>& a, const std::vector<double>& b) {
    std::size_t n = std::min(a.size(), b.size());
    double ss = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double d = a[i] - b[i];
        ss += d * d;
    }
    return std::sqrt(ss);
}
double logSumExp(const std::vector<double>& v) {
    double mx = -INF;
    for (double x : v) mx = std::max(mx, x);
    if (!std::isfinite(mx)) return -INF;
    double s = 0;
    for (double x : v) s += std::exp(x - mx);
    return mx + std::log(s);
}
bool hmmShapesOk(const HmmModel& m) {
    int S = m.states(), M = m.symbols();
    if (S <= 0 || M <= 0 || int(m.A.size()) != S || int(m.B.size()) != S)
        return false;
    for (const auto& row : m.A)
        if (int(row.size()) != S) return false;
    for (const auto& row : m.B)
        if (int(row.size()) != M) return false;
    auto bad = [](double v) { return !std::isfinite(v) || v < 0; };
    for (double v : m.pi) if (bad(v)) return false;
    for (const auto& row : m.A) for (double v : row) if (bad(v)) return false;
    for (const auto& row : m.B) for (double v : row) if (bad(v)) return false;
    return true;
}
bool obsOk(const HmmModel& m, const std::vector<int>& obs) {
    if (obs.empty() || !hmmShapesOk(m)) return false;
    for (int o : obs)
        if (o < 0 || o >= m.symbols()) return false;
    return true;
}
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.6g", std::isfinite(v) ? v : 0.0);
    return b;
}
}  // namespace

DtwResult dtw(const std::vector<std::vector<double>>& a,
              const std::vector<std::vector<double>>& b, int bandRadius) {
    DtwResult r;
    const std::size_t n = a.size(), m = b.size();
    if (n == 0 || m == 0) return r;
    std::vector<std::vector<double>> D(n, std::vector<double>(m, INF));
    std::vector<std::vector<int>> back(n, std::vector<int>(m, -1));
    auto allowed = [&](std::size_t i, std::size_t j) {
        return bandRadius < 0 ||
               std::abs(int(i) - int(j)) <= bandRadius;
    };
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < m; ++j) {
            if (!allowed(i, j)) continue;
            double cost = frameDist(a[i], b[j]);
            if (i == 0 && j == 0) {
                D[i][j] = cost;
                continue;
            }
            double best = INF;
            int which = -1;
            const std::pair<int, int> preds[3] = {{-1, -1}, {-1, 0}, {0, -1}};
            for (int p = 0; p < 3; ++p) {
                int pi = int(i) + preds[p].first;
                int pj = int(j) + preds[p].second;
                if (pi < 0 || pj < 0) continue;
                if (D[std::size_t(pi)][std::size_t(pj)] < best) {
                    best = D[std::size_t(pi)][std::size_t(pj)];
                    which = p;
                }
            }
            if (std::isfinite(best)) {
                D[i][j] = best + cost;
                back[i][j] = which;
            }
        }
    }
    if (!std::isfinite(D[n - 1][m - 1])) return r;
    r.totalCost = D[n - 1][m - 1];
    std::size_t i = n - 1, j = m - 1;
    while (true) {
        r.path.push_back({i, j});
        if (i == 0 && j == 0) break;
        int p = back[i][j];
        if (p == 0) { --i; --j; }
        else if (p == 1) { --i; }
        else if (p == 2) { --j; }
        else return DtwResult{};  // unreachable by construction
    }
    std::reverse(r.path.begin(), r.path.end());
    r.normalizedCost = r.totalCost / double(r.path.size());
    r.valid = true;
    return r;
}

DtwResult dtw1d(std::span<const double> a, std::span<const double> b,
                int bandRadius) {
    std::vector<std::vector<double>> A, B;
    A.reserve(a.size()); B.reserve(b.size());
    for (double v : a) A.push_back({v});
    for (double v : b) B.push_back({v});
    return dtw(A, B, bandRadius);
}

DtwResult subsequenceDtw(const std::vector<std::vector<double>>& a,
                         const std::vector<std::vector<double>>& b) {
    DtwResult r;
    const std::size_t n = a.size(), m = b.size();
    if (n == 0 || m == 0 || n > m) return r;
    std::vector<std::vector<double>> D(n, std::vector<double>(m, INF));
    std::vector<std::vector<int>> back(n, std::vector<int>(m, -1));
    for (std::size_t j = 0; j < m; ++j)
        D[0][j] = frameDist(a[0], b[j]);  // open begin in b
    for (std::size_t i = 1; i < n; ++i) {
        for (std::size_t j = 0; j < m; ++j) {
            double cost = frameDist(a[i], b[j]);
            double best = INF;
            int which = -1;
            const std::pair<int, int> preds[3] = {{-1, -1}, {-1, 0}, {0, -1}};
            for (int p = 0; p < 3; ++p) {
                int pi = int(i) + preds[p].first;
                int pj = int(j) + preds[p].second;
                if (pi < 0 || pj < 0) continue;
                if (D[std::size_t(pi)][std::size_t(pj)] < best) {
                    best = D[std::size_t(pi)][std::size_t(pj)];
                    which = p;
                }
            }
            if (std::isfinite(best)) {
                D[i][j] = best + cost;
                back[i][j] = which;
            }
        }
    }
    std::size_t endJ = 0;
    for (std::size_t j = 1; j < m; ++j)
        if (D[n - 1][j] < D[n - 1][endJ]) endJ = j;
    if (!std::isfinite(D[n - 1][endJ])) return r;
    r.totalCost = D[n - 1][endJ];
    std::size_t i = n - 1, j = endJ;
    while (true) {
        r.path.push_back({i, j});
        if (i == 0) break;
        int p = back[i][j];
        if (p == 0) { --i; --j; }
        else if (p == 1) { --i; }
        else if (p == 2) { --j; }
        else return DtwResult{};
    }
    std::reverse(r.path.begin(), r.path.end());
    r.normalizedCost = r.totalCost / double(r.path.size());
    r.valid = true;
    return r;
}

// ---- HMM -----------------------------------------------------------------

bool hmmNormalize(HmmModel& m, double floorProb) {
    if (!hmmShapesOk(m)) return false;
    auto normRow = [&](std::vector<double>& row) {
        double s = 0;
        for (double& v : row) {
            v = std::max(v, floorProb);
            s += v;
        }
        for (double& v : row) v /= s;
    };
    normRow(m.pi);
    for (auto& row : m.A) normRow(row);
    for (auto& row : m.B) normRow(row);
    return true;
}

double hmmLogLikelihood(const HmmModel& m, const std::vector<int>& obs) {
    if (!obsOk(m, obs)) return -INF;
    const int S = m.states();
    auto lg = [](double p) { return p > 0 ? std::log(p) : -INF; };
    std::vector<double> alpha(static_cast<std::size_t>(S)), next(static_cast<std::size_t>(S));
    for (int s = 0; s < S; ++s)
        alpha[std::size_t(s)] = lg(m.pi[std::size_t(s)]) +
            lg(m.B[std::size_t(s)][std::size_t(obs[0])]);
    std::vector<double> terms(static_cast<std::size_t>(S));
    for (std::size_t t = 1; t < obs.size(); ++t) {
        for (int s = 0; s < S; ++s) {
            for (int p = 0; p < S; ++p)
                terms[std::size_t(p)] = alpha[std::size_t(p)] +
                    lg(m.A[std::size_t(p)][std::size_t(s)]);
            next[std::size_t(s)] = logSumExp(terms) +
                lg(m.B[std::size_t(s)][std::size_t(obs[t])]);
        }
        alpha = next;
    }
    return logSumExp(alpha);
}

std::vector<int> hmmViterbi(const HmmModel& m, const std::vector<int>& obs) {
    if (!obsOk(m, obs)) return {};
    const int S = m.states();
    const std::size_t T = obs.size();
    auto lg = [](double p) { return p > 0 ? std::log(p) : -INF; };
    std::vector<std::vector<double>> delta(T, std::vector<double>(std::size_t(S)));
    std::vector<std::vector<int>> psi(T, std::vector<int>(std::size_t(S), -1));
    for (int s = 0; s < S; ++s)
        delta[0][std::size_t(s)] = lg(m.pi[std::size_t(s)]) +
            lg(m.B[std::size_t(s)][std::size_t(obs[0])]);
    for (std::size_t t = 1; t < T; ++t) {
        for (int s = 0; s < S; ++s) {
            double best = -INF;
            int arg = 0;
            for (int p = 0; p < S; ++p) {
                double v = delta[t - 1][std::size_t(p)] +
                           lg(m.A[std::size_t(p)][std::size_t(s)]);
                if (v > best) { best = v; arg = p; }
            }
            delta[t][std::size_t(s)] = best +
                lg(m.B[std::size_t(s)][std::size_t(obs[t])]);
            psi[t][std::size_t(s)] = arg;
        }
    }
    std::vector<int> path(T);
    int last = 0;
    for (int s = 1; s < S; ++s)
        if (delta[T - 1][std::size_t(s)] > delta[T - 1][std::size_t(last)])
            last = s;
    for (std::size_t t = T; t-- > 0;) {
        path[t] = last;
        last = psi[t][std::size_t(last)];
        if (last < 0) last = 0;
    }
    return path;
}

BaumWelchResult baumWelch(const HmmModel& init, const std::vector<int>& obs,
                          int iterations) {
    BaumWelchResult r;
    if (!obsOk(init, obs)) return r;
    HmmModel m = init;
    if (!hmmNormalize(m)) return r;
    iterations = std::clamp(iterations, 1, 1000);
    const int S = m.states(), M = m.symbols();
    const std::size_t T = obs.size();
    r.logLikelihood.push_back(hmmLogLikelihood(m, obs));
    std::vector<std::vector<double>> alpha(T, std::vector<double>(std::size_t(S))),
        beta(T, std::vector<double>(std::size_t(S))),
        gamma(T, std::vector<double>(std::size_t(S)));
    std::vector<double> scale(T);
    for (int it = 0; it < iterations; ++it) {
        // Scaled forward.
        double s0 = 0;
        for (int s = 0; s < S; ++s) {
            alpha[0][std::size_t(s)] = m.pi[std::size_t(s)] *
                m.B[std::size_t(s)][std::size_t(obs[0])];
            s0 += alpha[0][std::size_t(s)];
        }
        scale[0] = s0 > 0 ? 1.0 / s0 : 0.0;
        for (int s = 0; s < S; ++s) alpha[0][std::size_t(s)] *= scale[0];
        for (std::size_t t = 1; t < T; ++t) {
            double sum = 0;
            for (int s = 0; s < S; ++s) {
                double acc = 0;
                for (int p = 0; p < S; ++p)
                    acc += alpha[t - 1][std::size_t(p)] *
                           m.A[std::size_t(p)][std::size_t(s)];
                alpha[t][std::size_t(s)] = acc *
                    m.B[std::size_t(s)][std::size_t(obs[t])];
                sum += alpha[t][std::size_t(s)];
            }
            scale[t] = sum > 0 ? 1.0 / sum : 0.0;
            for (int s = 0; s < S; ++s) alpha[t][std::size_t(s)] *= scale[t];
        }
        // Scaled backward (same scales).
        for (int s = 0; s < S; ++s) beta[T - 1][std::size_t(s)] = scale[T - 1];
        for (std::size_t t = T - 1; t-- > 0;) {
            for (int s = 0; s < S; ++s) {
                double acc = 0;
                for (int n = 0; n < S; ++n)
                    acc += m.A[std::size_t(s)][std::size_t(n)] *
                           m.B[std::size_t(n)][std::size_t(obs[t + 1])] *
                           beta[t + 1][std::size_t(n)];
                beta[t][std::size_t(s)] = acc * scale[t];
            }
        }
        for (std::size_t t = 0; t < T; ++t) {
            double sum = 0;
            for (int s = 0; s < S; ++s) {
                gamma[t][std::size_t(s)] =
                    alpha[t][std::size_t(s)] * beta[t][std::size_t(s)];
                sum += gamma[t][std::size_t(s)];
            }
            if (sum > 0)
                for (int s = 0; s < S; ++s) gamma[t][std::size_t(s)] /= sum;
        }
        // Re-estimate.
        HmmModel next = m;
        for (int s = 0; s < S; ++s) next.pi[std::size_t(s)] = gamma[0][std::size_t(s)];
        // Expected transition counts, xi normalised per time step
        // (the shared forward/backward scale cancels in the ratio).
        std::vector<std::vector<double>> xiSum(
            std::size_t(S), std::vector<double>(std::size_t(S), 0.0));
        for (std::size_t t = 0; t + 1 < T; ++t) {
            double tot = 0;
            std::vector<std::vector<double>> xi(
                std::size_t(S), std::vector<double>(std::size_t(S), 0.0));
            for (int a = 0; a < S; ++a)
                for (int b = 0; b < S; ++b) {
                    xi[std::size_t(a)][std::size_t(b)] =
                        alpha[t][std::size_t(a)] *
                        m.A[std::size_t(a)][std::size_t(b)] *
                        m.B[std::size_t(b)][std::size_t(obs[t + 1])] *
                        beta[t + 1][std::size_t(b)];
                    tot += xi[std::size_t(a)][std::size_t(b)];
                }
            if (tot > 0)
                for (int a = 0; a < S; ++a)
                    for (int b = 0; b < S; ++b)
                        xiSum[std::size_t(a)][std::size_t(b)] +=
                            xi[std::size_t(a)][std::size_t(b)] / tot;
        }
        for (int a = 0; a < S; ++a) {
            double denomA = 0;
            for (int b = 0; b < S; ++b) denomA += xiSum[std::size_t(a)][std::size_t(b)];
            for (int b = 0; b < S; ++b)
                next.A[std::size_t(a)][std::size_t(b)] =
                    denomA > 0 ? xiSum[std::size_t(a)][std::size_t(b)] / denomA
                               : m.A[std::size_t(a)][std::size_t(b)];
            double denomB = 0;
            for (std::size_t t = 0; t < T; ++t)
                denomB += gamma[t][std::size_t(a)];
            for (int sym = 0; sym < M; ++sym) {
                double numB = 0;
                for (std::size_t t = 0; t < T; ++t)
                    if (obs[t] == sym) numB += gamma[t][std::size_t(a)];
                next.B[std::size_t(a)][std::size_t(sym)] =
                    denomB > 0 ? numB / denomB
                               : m.B[std::size_t(a)][std::size_t(sym)];
            }
        }
        if (!hmmNormalize(next)) break;
        m = next;
        r.logLikelihood.push_back(hmmLogLikelihood(m, obs));
    }
    r.model = m;
    r.valid = true;
    return r;
}

std::vector<int> smoothLabels(
    const std::vector<std::vector<double>>& emissionScores,
    double stayBonus) {
    if (emissionScores.empty() || emissionScores[0].empty()) return {};
    const std::size_t T = emissionScores.size();
    const std::size_t L = emissionScores[0].size();
    for (const auto& row : emissionScores)
        if (row.size() != L) return {};
    std::vector<std::vector<double>> delta = emissionScores;
    std::vector<std::vector<int>> psi(T, std::vector<int>(L, -1));
    for (std::size_t t = 1; t < T; ++t) {
        for (std::size_t s = 0; s < L; ++s) {
            double best = -INF;
            int arg = 0;
            for (std::size_t p = 0; p < L; ++p) {
                double v = delta[t - 1][p] + (p == s ? stayBonus : 0.0);
                if (v > best) { best = v; arg = int(p); }
            }
            delta[t][s] = best + emissionScores[t][s];
            psi[t][s] = arg;
        }
    }
    std::vector<int> path(T);
    std::size_t last = 0;
    for (std::size_t s = 1; s < L; ++s)
        if (delta[T - 1][s] > delta[T - 1][last]) last = s;
    for (std::size_t t = T; t-- > 0;) {
        path[t] = int(last);
        int p = psi[t][last];
        if (p >= 0) last = std::size_t(p);
    }
    return path;
}

// ---- Kalman --------------------------------------------------------------

void Kalman1D::predict(double dt, double processNoise) {
    dt = std::max(dt, 0.0);
    pos_ += vel_ * dt;
    double q = std::max(processNoise, 0.0);
    double dt2 = dt * dt;
    double np00 = p_[0][0] + 2 * dt * p_[0][1] + dt2 * p_[1][1] +
                  q * dt2 * dt2 / 4.0;
    double np01 = p_[0][1] + dt * p_[1][1] + q * dt2 * dt / 2.0;
    double np11 = p_[1][1] + q * dt2;
    p_[0][0] = np00; p_[0][1] = np01; p_[1][0] = np01; p_[1][1] = np11;
}

bool Kalman1D::update(double z, double measurementNoise, double gateSigma) {
    double r = std::max(measurementNoise, 1e-12);
    double s = p_[0][0] + r;
    double innov = z - pos_;
    if (gateSigma > 0 && std::abs(innov) > gateSigma * std::sqrt(s))
        return false;
    double k0 = p_[0][0] / s, k1 = p_[1][0] / s;
    pos_ += k0 * innov;
    vel_ += k1 * innov;
    double np00 = (1 - k0) * p_[0][0];
    double np01 = (1 - k0) * p_[0][1];
    double np10 = p_[1][0] - k1 * p_[0][0];
    double np11 = p_[1][1] - k1 * p_[0][1];
    p_[0][0] = np00; p_[0][1] = 0.5 * (np01 + np10);
    p_[1][0] = p_[0][1]; p_[1][1] = np11;
    return true;
}

std::vector<double> kalmanSmooth(std::span<const double> observations,
                                 double dt, double processNoise,
                                 double measurementNoise) {
    const std::size_t T = observations.size();
    std::vector<double> out(T, 0.0);
    if (T == 0) return out;
    struct State { double x[2]; double P[2][2]; };
    std::vector<State> filt(T), pred(T);
    Kalman1D kf(observations[0], 0.0, measurementNoise, 1.0);
    auto snapshot = [&](State& s) {
        s.x[0] = kf.position(); s.x[1] = kf.velocity();
        // Covariance is re-derived below via a parallel recursion; store
        // only what the smoother needs from the filter object.
        s.P[0][0] = kf.positionVariance(); s.P[0][1] = 0; s.P[1][0] = 0;
        s.P[1][1] = 1.0;
    };
    // Parallel exact covariance recursion (mirrors Kalman1D).
    double P[2][2] = {{measurementNoise, 0}, {0, 1.0}};
    auto predictCov = [&](double Pc[2][2]) {
        double q = std::max(processNoise, 0.0), d = std::max(dt, 0.0);
        double np00 = Pc[0][0] + 2 * d * Pc[0][1] + d * d * Pc[1][1] +
                      q * d * d * d * d / 4.0;
        double np01 = Pc[0][1] + d * Pc[1][1] + q * d * d * d / 2.0;
        double np11 = Pc[1][1] + q * d * d;
        Pc[0][0] = np00; Pc[0][1] = np01; Pc[1][0] = np01; Pc[1][1] = np11;
    };
    snapshot(filt[0]);
    filt[0].P[0][0] = P[0][0]; filt[0].P[0][1] = P[0][1];
    filt[0].P[1][0] = P[1][0]; filt[0].P[1][1] = P[1][1];
    pred[0] = filt[0];
    for (std::size_t t = 1; t < T; ++t) {
        kf.predict(dt, processNoise);
        predictCov(P);
        pred[t].x[0] = kf.position(); pred[t].x[1] = kf.velocity();
        pred[t].P[0][0] = P[0][0]; pred[t].P[0][1] = P[0][1];
        pred[t].P[1][0] = P[1][0]; pred[t].P[1][1] = P[1][1];
        kf.update(observations[t], measurementNoise, 0.0);  // no gating
        double r = std::max(measurementNoise, 1e-12);
        double s = P[0][0] + r;
        double k0 = P[0][0] / s, k1 = P[1][0] / s;
        double np00 = (1 - k0) * P[0][0], np01 = (1 - k0) * P[0][1];
        double np10 = P[1][0] - k1 * P[0][0], np11 = P[1][1] - k1 * P[0][1];
        P[0][0] = np00; P[0][1] = 0.5 * (np01 + np10);
        P[1][0] = P[0][1]; P[1][1] = np11;
        filt[t].x[0] = kf.position(); filt[t].x[1] = kf.velocity();
        filt[t].P[0][0] = P[0][0]; filt[t].P[0][1] = P[0][1];
        filt[t].P[1][0] = P[1][0]; filt[t].P[1][1] = P[1][1];
    }
    // RTS backward pass.
    std::vector<State> smooth = filt;
    double d = std::max(dt, 0.0);
    for (std::size_t t = T - 1; t-- > 0;) {
        // G = P_filt[t] F^T P_pred[t+1]^-1, F = [[1,d],[0,1]]
        double A[2][2] = {{filt[t].P[0][0] + d * filt[t].P[0][1],
                           filt[t].P[0][1]},
                          {filt[t].P[1][0] + d * filt[t].P[1][1],
                           filt[t].P[1][1]}};
        double Pp[2][2] = {{pred[t + 1].P[0][0], pred[t + 1].P[0][1]},
                           {pred[t + 1].P[1][0], pred[t + 1].P[1][1]}};
        double det = Pp[0][0] * Pp[1][1] - Pp[0][1] * Pp[1][0];
        if (std::abs(det) < 1e-300) continue;
        double inv[2][2] = {{Pp[1][1] / det, -Pp[0][1] / det},
                            {-Pp[1][0] / det, Pp[0][0] / det}};
        double G[2][2];
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                G[i][j] = A[i][0] * inv[0][j] + A[i][1] * inv[1][j];
        double dx0 = smooth[t + 1].x[0] - pred[t + 1].x[0];
        double dx1 = smooth[t + 1].x[1] - pred[t + 1].x[1];
        smooth[t].x[0] = filt[t].x[0] + G[0][0] * dx0 + G[0][1] * dx1;
        smooth[t].x[1] = filt[t].x[1] + G[1][0] * dx0 + G[1][1] * dx1;
    }
    for (std::size_t t = 0; t < T; ++t) out[t] = smooth[t].x[0];
    return out;
}

std::string dtwToJson(const DtwResult& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"totalCost\":" + num(r.totalCost) +
           ",\"normalizedCost\":" + num(r.normalizedCost) +
           ",\"pathLength\":" + std::to_string(r.path.size()) + "}";
}
std::string hmmToJson(const HmmModel& m, double logLikelihood) {
    return "{\"states\":" + std::to_string(m.states()) +
           ",\"symbols\":" + std::to_string(m.symbols()) +
           ",\"logLikelihood\":" + num(logLikelihood) + "}";
}
std::string explainAlign(const DtwResult& d, const std::vector<int>& path) {
    char b[384];
    std::snprintf(b, sizeof b,
        "DTW %s: normalised cost %.3f over %zu path step(s); decoded "
        "sequence length %zu. Alignment is a suggestion, not a cue.",
        d.valid ? "aligned" : "failed", d.normalizedCost, d.path.size(),
        path.size());
    return b;
}

}  // namespace lumen::audio14

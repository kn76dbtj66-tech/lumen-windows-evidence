// LUMEN audio20 — causal inference implementation.
#include "lumen/audio20/causal20.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::audio20 {
namespace {
using Mat = std::vector<std::vector<double>>;
bool solveLinear(Mat A, std::vector<double> b, std::vector<double>& x) {
    const int n = int(b.size());
    if (n == 0 || int(A.size()) != n) return false;
    for (int c = 0; c < n; ++c) {
        int piv = c;
        for (int r = c + 1; r < n; ++r)
            if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
        if (std::abs(A[piv][c]) < 1e-14) return false;
        std::swap(A[piv], A[c]);
        std::swap(b[piv], b[c]);
        for (int r = c + 1; r < n; ++r) {
            double f = A[r][c] / A[c][c];
            for (int k = c; k < n; ++k) A[r][k] -= f * A[c][k];
            b[r] -= f * b[c];
        }
    }
    x.assign(n, 0.0);
    for (int r = n - 1; r >= 0; --r) {
        double s = b[r];
        for (int k = r + 1; k < n; ++k) s -= A[r][k] * x[k];
        x[r] = s / A[r][r];
    }
    return true;
}
bool invert(const Mat& A, Mat& inv) {
    const int n = int(A.size());
    inv.assign(n, std::vector<double>(n, 0.0));
    for (int c = 0; c < n; ++c) {
        std::vector<double> e(n, 0.0), x;
        e[c] = 1.0;
        if (!solveLinear(A, e, x)) return false;
        for (int r = 0; r < n; ++r) inv[r][c] = x[r];
    }
    return true;
}
Mat transpose(const Mat& A) {
    if (A.empty()) return {};
    Mat T(A[0].size(), std::vector<double>(A.size()));
    for (std::size_t i = 0; i < A.size(); ++i)
        for (std::size_t j = 0; j < A[i].size(); ++j) T[j][i] = A[i][j];
    return T;
}
Mat mul(const Mat& A, const Mat& B) {
    if (A.empty() || B.empty() || A[0].size() != B.size()) return {};
    Mat C(A.size(), std::vector<double>(B[0].size(), 0.0));
    for (std::size_t i = 0; i < A.size(); ++i)
        for (std::size_t k = 0; k < B.size(); ++k)
            for (std::size_t j = 0; j < B[0].size(); ++j)
                C[i][j] += A[i][k] * B[k][j];
    return C;
}
std::vector<double> mulVec(const Mat& A, const std::vector<double>& x) {
    std::vector<double> y(A.size(), 0.0);
    for (std::size_t i = 0; i < A.size(); ++i)
        for (std::size_t j = 0; j < x.size() && j < A[i].size(); ++j)
            y[i] += A[i][j] * x[j];
    return y;
}
// OLS with intercept added by caller design; ridge for stability.
// Returns coefficients; optionally (X'X)^-1 and residual variance.
bool ols(const Mat& X, const std::vector<double>& y,
         std::vector<double>& beta, Mat* xtxInv = nullptr,
         double* residVar = nullptr, double ridge = 1e-8) {
    if (X.empty() || X.size() != y.size() || X[0].empty()) return false;
    Mat Xt = transpose(X);
    Mat XtX = mul(Xt, X);
    for (std::size_t i = 0; i < XtX.size(); ++i) XtX[i][i] += ridge;
    std::vector<double> Xty = mulVec(Xt, y);
    if (!solveLinear(XtX, Xty, beta)) return false;
    if (xtxInv && !invert(XtX, *xtxInv)) return false;
    if (residVar) {
        double ss = 0.0;
        for (std::size_t i = 0; i < X.size(); ++i) {
            double fit = 0.0;
            for (std::size_t j = 0; j < beta.size(); ++j) fit += X[i][j] * beta[j];
            ss += (y[i] - fit) * (y[i] - fit);
        }
        int dof = int(X.size()) - int(beta.size());
        *residVar = dof > 0 ? ss / dof : ss / X.size();
    }
    return true;
}
Mat withIntercept(const Covariates20& X) {
    Mat D(X.size());
    for (std::size_t i = 0; i < X.size(); ++i) {
        D[i].push_back(1.0);
        D[i].insert(D[i].end(), X[i].begin(), X[i].end());
    }
    return D;
}
double mean(const std::vector<double>& v) {
    if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
    return std::accumulate(v.begin(), v.end(), 0.0) / v.size();
}
double variance(const std::vector<double>& v) {  // sample
    if (v.size() < 2) return 0.0;
    double m = mean(v), s = 0.0;
    for (double x : v) s += (x - m) * (x - m);
    return s / (v.size() - 1);
}
Effect20 makeEffect(double est, double se, int nt, int nc,
                    const std::string& method) {
    Effect20 e;
    e.valid = std::isfinite(est);
    e.estimate = est;
    e.standardError = std::isfinite(se) ? se : 0.0;
    e.ciLow = est - 1.959963984540054 * e.standardError;
    e.ciHigh = est + 1.959963984540054 * e.standardError;
    e.nTreated = nt;
    e.nControl = nc;
    e.method = method;
    return e;
}
bool checkYT(const std::vector<double>& y, const std::vector<int>& t,
             int& nt, int& nc) {
    nt = nc = 0;
    if (y.empty() || y.size() != t.size()) return false;
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (!std::isfinite(y[i])) return false;
        if (t[i]) ++nt; else ++nc;
    }
    return nt > 0 && nc > 0;
}
std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
double sigmoid(double x) {
    return x >= 0 ? 1.0 / (1.0 + std::exp(-x))
                  : std::exp(x) / (1.0 + std::exp(x));
}
}  // namespace

// ---- Propensity ----------------------------------------------------------
Propensity20 fitPropensity20(const Covariates20& X,
                             const std::vector<int>& treat) {
    Propensity20 p;
    const std::size_t n = X.size();
    if (n == 0 || treat.size() != n) return p;
    const std::size_t dim = X[0].size();
    for (auto& row : X)
        if (row.size() != dim) return p;
    int nt = 0;
    for (int t : treat) nt += t ? 1 : 0;
    if (nt == 0 || nt == int(n)) return p;
    Mat D = withIntercept(X);
    const std::size_t k = dim + 1;
    std::vector<double> beta(k, 0.0);
    const double ridge = 1e-4;
    for (int iter = 0; iter < 100; ++iter) {
        std::vector<double> grad(k, 0.0);
        Mat H(k, std::vector<double>(k, 0.0));
        for (std::size_t i = 0; i < n; ++i) {
            double eta = 0.0;
            for (std::size_t j = 0; j < k; ++j) eta += D[i][j] * beta[j];
            double pr = sigmoid(eta);
            double w = std::max(pr * (1 - pr), 1e-9);
            double resid = (treat[i] ? 1.0 : 0.0) - pr;
            for (std::size_t a = 0; a < k; ++a) {
                grad[a] += D[i][a] * resid;
                for (std::size_t b = 0; b < k; ++b)
                    H[a][b] += w * D[i][a] * D[i][b];
            }
        }
        for (std::size_t a = 1; a < k; ++a) {  // don't penalise intercept
            grad[a] -= ridge * beta[a];
            H[a][a] += ridge;
        }
        std::vector<double> step;
        if (!solveLinear(H, grad, step)) return p;
        double mx = 0.0;
        for (std::size_t a = 0; a < k; ++a) {
            beta[a] += step[a];
            mx = std::max(mx, std::abs(step[a]));
        }
        if (mx < 1e-10) break;
    }
    p.coefficients = beta;
    p.scores.assign(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        double eta = 0.0;
        for (std::size_t j = 0; j < k; ++j) eta += D[i][j] * beta[j];
        p.scores[i] = sigmoid(eta);
    }
    // AUC by Mann-Whitney with tie correction.
    double wins = 0.0;
    long pairs = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (treat[i])
            for (std::size_t j = 0; j < n; ++j)
                if (!treat[j]) {
                    wins += p.scores[i] > p.scores[j]
                                ? 1.0
                                : (p.scores[i] == p.scores[j] ? 0.5 : 0.0);
                    ++pairs;
                }
    p.auc = pairs ? wins / pairs : 0.5;
    p.minTreated = p.minControl = 1.0;
    p.maxTreated = p.maxControl = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (treat[i]) {
            p.minTreated = std::min(p.minTreated, p.scores[i]);
            p.maxTreated = std::max(p.maxTreated, p.scores[i]);
        } else {
            p.minControl = std::min(p.minControl, p.scores[i]);
            p.maxControl = std::max(p.maxControl, p.scores[i]);
        }
    }
    double lo = std::max(p.minTreated, p.minControl);
    double hi = std::min(p.maxTreated, p.maxControl);
    int inside = 0;
    for (double s : p.scores)
        if (s >= lo && s <= hi) ++inside;
    p.overlapFraction = double(inside) / n;
    p.valid = true;
    return p;
}

std::vector<double> standardisedMeanDiffs20(
    const Covariates20& X, const std::vector<int>& treat,
    const std::vector<double>& scores) {
    std::vector<double> out;
    if (X.empty() || treat.size() != X.size()) return out;
    const std::size_t dim = X[0].size();
    const bool weighted = scores.size() == X.size();
    out.assign(dim, 0.0);
    for (std::size_t j = 0; j < dim; ++j) {
        double sw1 = 0, sw0 = 0, m1 = 0, m0 = 0;
        for (std::size_t i = 0; i < X.size(); ++i) {
            double w = 1.0;
            if (weighted) {
                double e = std::clamp(scores[i], 0.01, 0.99);
                w = treat[i] ? 1.0 / e : 1.0 / (1.0 - e);
            }
            if (treat[i]) { sw1 += w; m1 += w * X[i][j]; }
            else { sw0 += w; m0 += w * X[i][j]; }
        }
        if (sw1 == 0 || sw0 == 0) continue;
        m1 /= sw1; m0 /= sw0;
        double v1 = 0, v0 = 0;
        for (std::size_t i = 0; i < X.size(); ++i) {
            double w = 1.0;
            if (weighted) {
                double e = std::clamp(scores[i], 0.01, 0.99);
                w = treat[i] ? 1.0 / e : 1.0 / (1.0 - e);
            }
            if (treat[i]) v1 += w * (X[i][j] - m1) * (X[i][j] - m1);
            else v0 += w * (X[i][j] - m0) * (X[i][j] - m0);
        }
        v1 /= sw1; v0 /= sw0;
        double pooled = std::sqrt(0.5 * (v1 + v0));
        out[j] = pooled > 0 ? (m1 - m0) / pooled : 0.0;
    }
    return out;
}

// ---- ATE estimators ------------------------------------------------------
Effect20 naiveEffect20(const std::vector<double>& y,
                       const std::vector<int>& treat) {
    int nt, nc;
    if (!checkYT(y, treat, nt, nc)) return {};
    std::vector<double> yt, yc;
    for (std::size_t i = 0; i < y.size(); ++i)
        (treat[i] ? yt : yc).push_back(y[i]);
    double se = std::sqrt(variance(yt) / nt + variance(yc) / nc);
    return makeEffect(mean(yt) - mean(yc), se, nt, nc, "naive");
}

Effect20 ipwAte20(const std::vector<double>& y, const std::vector<int>& treat,
                  const std::vector<double>& scores, double clip) {
    int nt, nc;
    if (!checkYT(y, treat, nt, nc) || scores.size() != y.size()) return {};
    clip = std::clamp(clip, 1e-6, 0.49);
    double num1 = 0, den1 = 0, num0 = 0, den0 = 0;
    std::vector<double> psi(y.size());
    for (std::size_t i = 0; i < y.size(); ++i) {
        double e = std::clamp(scores[i], clip, 1 - clip);
        if (treat[i]) { num1 += y[i] / e; den1 += 1.0 / e; psi[i] = y[i] / e; }
        else { num0 += y[i] / (1 - e); den0 += 1.0 / (1 - e); psi[i] = -y[i] / (1 - e); }
    }
    double est = num1 / den1 - num0 / den0;  // Hajek
    // Conservative SE from the Horvitz-Thompson pseudo-outcomes.
    double se = std::sqrt(variance(psi) / y.size());
    return makeEffect(est, se, nt, nc, "ipw-hajek");
}

Matching20 matchingAtt20(const std::vector<double>& y,
                         const std::vector<int>& treat,
                         const std::vector<double>& scores, double caliper) {
    Matching20 m;
    int nt, nc;
    if (!checkYT(y, treat, nt, nc) || scores.size() != y.size()) return m;
    std::vector<double> diffs;
    double distSum = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (!treat[i]) continue;
        int best = -1;
        double bestD = std::numeric_limits<double>::infinity();
        for (std::size_t j = 0; j < y.size(); ++j) {
            if (treat[j]) continue;
            double d = std::abs(scores[i] - scores[j]);
            if (d < bestD) { bestD = d; best = int(j); }
        }
        if (best < 0 || (caliper > 0 && bestD > caliper)) continue;
        diffs.push_back(y[i] - y[best]);
        distSum += bestD;
        m.maxDistance = std::max(m.maxDistance, bestD);
    }
    m.matched = int(diffs.size());
    if (diffs.empty()) return m;
    m.meanDistance = distSum / diffs.size();
    double se = std::sqrt(variance(diffs) / diffs.size());
    m.effect = makeEffect(mean(diffs), se, nt, nc, "matching-att");
    return m;
}

Effect20 aipwAte20(const std::vector<double>& y, const std::vector<int>& treat,
                   const Covariates20& X, const std::vector<double>& scores,
                   double clip) {
    int nt, nc;
    if (!checkYT(y, treat, nt, nc) || X.size() != y.size() ||
        scores.size() != y.size())
        return {};
    clip = std::clamp(clip, 1e-6, 0.49);
    Mat D = withIntercept(X);
    auto fitArm = [&](int arm) {
        Mat Xa;
        std::vector<double> ya;
        for (std::size_t i = 0; i < y.size(); ++i)
            if ((treat[i] ? 1 : 0) == arm) { Xa.push_back(D[i]); ya.push_back(y[i]); }
        std::vector<double> beta;
        if (Xa.size() <= D[0].size() || !ols(Xa, ya, beta, nullptr, nullptr, 1e-6))
            beta.assign(D[0].size(), 0.0), beta[0] = mean(ya);
        return beta;
    };
    auto b1 = fitArm(1), b0 = fitArm(0);
    std::vector<double> psi(y.size());
    for (std::size_t i = 0; i < y.size(); ++i) {
        double mu1 = 0, mu0 = 0;
        for (std::size_t j = 0; j < D[i].size(); ++j) {
            mu1 += D[i][j] * b1[j];
            mu0 += D[i][j] * b0[j];
        }
        double e = std::clamp(scores[i], clip, 1 - clip);
        psi[i] = mu1 - mu0 +
                 (treat[i] ? (y[i] - mu1) / e : -(y[i] - mu0) / (1 - e));
    }
    double se = std::sqrt(variance(psi) / y.size());
    return makeEffect(mean(psi), se, nt, nc, "aipw");
}

// ---- DiD -----------------------------------------------------------------
Effect20 diffInDiff20(const std::vector<double>& treatPre,
                      const std::vector<double>& treatPost,
                      const std::vector<double>& controlPre,
                      const std::vector<double>& controlPost) {
    if (treatPre.empty() || treatPost.empty() || controlPre.empty() ||
        controlPost.empty())
        return {};
    double est = (mean(treatPost) - mean(treatPre)) -
                 (mean(controlPost) - mean(controlPre));
    double se = std::sqrt(variance(treatPre) / treatPre.size() +
                          variance(treatPost) / treatPost.size() +
                          variance(controlPre) / controlPre.size() +
                          variance(controlPost) / controlPost.size());
    return makeEffect(est, se, int(treatPost.size()),
                      int(controlPost.size()), "diff-in-diff");
}
double preTrendSlopeDiff20(const std::vector<double>& treatMeans,
                           const std::vector<double>& controlMeans) {
    std::size_t n = std::min(treatMeans.size(), controlMeans.size());
    if (n < 2) return std::numeric_limits<double>::quiet_NaN();
    auto slope = [&](const std::vector<double>& v) {
        double mt = (n - 1) / 2.0, mv = 0.0;
        for (std::size_t i = 0; i < n; ++i) mv += v[i];
        mv /= n;
        double num = 0, den = 0;
        for (std::size_t i = 0; i < n; ++i) {
            num += (i - mt) * (v[i] - mv);
            den += (i - mt) * (i - mt);
        }
        return den > 0 ? num / den : 0.0;
    };
    return slope(treatMeans) - slope(controlMeans);
}

// ---- RDD -----------------------------------------------------------------
Rdd20 regressionDiscontinuity20(const std::vector<double>& running,
                                const std::vector<double>& y, double cutoff,
                                double bandwidth) {
    Rdd20 r;
    if (running.empty() || running.size() != y.size() || !(bandwidth > 0))
        return r;
    Mat Xl, Xr;
    std::vector<double> yl, yr;
    for (std::size_t i = 0; i < y.size(); ++i) {
        double d = running[i] - cutoff;
        if (std::abs(d) > bandwidth) continue;
        if (d < 0) { Xl.push_back({1.0, d}); yl.push_back(y[i]); }
        else { Xr.push_back({1.0, d}); yr.push_back(y[i]); }
    }
    r.nLeft = int(yl.size());
    r.nRight = int(yr.size());
    if (yl.size() < 3 || yr.size() < 3) return r;
    std::vector<double> bl, br;
    Mat invL, invR;
    double varL = 0, varR = 0;
    if (!ols(Xl, yl, bl, &invL, &varL) || !ols(Xr, yr, br, &invR, &varR))
        return r;
    r.slopeLeft = bl[1];
    r.slopeRight = br[1];
    double se = std::sqrt(std::max(varL * invL[0][0] + varR * invR[0][0], 0.0));
    r.effect = makeEffect(br[0] - bl[0], se, r.nRight, r.nLeft, "rdd");
    return r;
}

// ---- IV ------------------------------------------------------------------
Iv20 instrumentalVariable20(const std::vector<double>& y,
                            const std::vector<double>& endogenous,
                            const std::vector<double>& instrument,
                            const Covariates20& covariates) {
    Iv20 v;
    const std::size_t n = y.size();
    if (n < 10 || endogenous.size() != n || instrument.size() != n) return v;
    if (!covariates.empty() && covariates.size() != n) return v;
    Mat X(n), Z(n);
    for (std::size_t i = 0; i < n; ++i) {
        X[i] = {1.0, endogenous[i]};
        Z[i] = {1.0, instrument[i]};
        if (!covariates.empty()) {
            X[i].insert(X[i].end(), covariates[i].begin(), covariates[i].end());
            Z[i].insert(Z[i].end(), covariates[i].begin(), covariates[i].end());
        }
    }
    // First stage + reduced form.
    std::vector<double> fs, rf;
    Mat fsInv;
    double fsVar = 0;
    if (!ols(Z, endogenous, fs, &fsInv, &fsVar) || !ols(Z, y, rf)) return v;
    v.firstStageCoef = fs[1];
    v.reducedFormCoef = rf[1];
    double fsSe = std::sqrt(std::max(fsVar * fsInv[1][1], 0.0));
    v.firstStageF = fsSe > 0 ? (fs[1] / fsSe) * (fs[1] / fsSe) : 0.0;
    v.weakInstrument = v.firstStageF < 10.0;
    // Wald for binary instrument.
    bool binary = true;
    for (double z : instrument)
        if (z != 0.0 && z != 1.0) binary = false;
    v.waldRatio = std::numeric_limits<double>::quiet_NaN();
    if (binary) {
        std::vector<double> y1, y0, d1, d0;
        for (std::size_t i = 0; i < n; ++i) {
            (instrument[i] ? y1 : y0).push_back(y[i]);
            (instrument[i] ? d1 : d0).push_back(endogenous[i]);
        }
        double denom = mean(d1) - mean(d0);
        if (std::abs(denom) > 1e-12)
            v.waldRatio = (mean(y1) - mean(y0)) / denom;
    }
    // 2SLS: beta = (X'Pz X)^-1 X'Pz y, Pz = Z(Z'Z)^-1 Z'.
    Mat Zt = transpose(Z);
    Mat ZtZinv;
    if (!invert(mul(Zt, Z), ZtZinv)) return v;
    Mat PzX = mul(Z, mul(ZtZinv, mul(Zt, X)));       // n x k
    Mat XtPzX = mul(transpose(X), PzX);
    Mat XtPzXinv;
    if (!invert(XtPzX, XtPzXinv)) return v;
    std::vector<double> PzY = mulVec(Z, mulVec(mul(ZtZinv, Zt), y));
    std::vector<double> rhs = mulVec(transpose(X), PzY);
    std::vector<double> beta = mulVec(XtPzXinv, rhs);
    double ss = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        double fit = 0.0;
        for (std::size_t j = 0; j < beta.size(); ++j) fit += X[i][j] * beta[j];
        ss += (y[i] - fit) * (y[i] - fit);
    }
    double sigma2 = ss / std::max<std::size_t>(n - beta.size(), 1);
    v.estimate = beta[1];
    v.standardError = std::sqrt(std::max(sigma2 * XtPzXinv[1][1], 0.0));
    v.valid = std::isfinite(v.estimate);
    return v;
}

// ---- Synthetic control ---------------------------------------------------
SyntheticControl20 syntheticControl20(
    const std::vector<double>& treated,
    const std::vector<std::vector<double>>& donors, int prePeriods) {
    SyntheticControl20 s;
    const int T = int(treated.size());
    const int D = int(donors.size());
    if (T < 2 || D == 0 || prePeriods < 1 || prePeriods >= T) return s;
    for (auto& d : donors)
        if (int(d.size()) != T) return s;
    // A[t][d] pre-period design; projected gradient on the simplex.
    double fro = 0.0;
    for (int t = 0; t < prePeriods; ++t)
        for (int d = 0; d < D; ++d) fro += donors[d][t] * donors[d][t];
    double step = fro > 0 ? 1.0 / (2.0 * fro) : 0.0;
    std::vector<double> w(D, 1.0 / D);
    auto projectSimplex = [](std::vector<double> v) {
        std::vector<double> u = v;
        std::sort(u.begin(), u.end(), std::greater<>());
        double css = 0.0, theta = 0.0;
        for (int i = 0; i < int(u.size()); ++i) {
            css += u[i];
            double t = (css - 1.0) / (i + 1);
            if (u[i] - t > 0) theta = t;
        }
        for (double& x : v) x = std::max(x - theta, 0.0);
        return v;
    };
    for (int iter = 0; iter < 5000; ++iter) {
        std::vector<double> grad(D, 0.0);
        for (int t = 0; t < prePeriods; ++t) {
            double fit = 0.0;
            for (int d = 0; d < D; ++d) fit += w[d] * donors[d][t];
            double resid = fit - treated[t];
            for (int d = 0; d < D; ++d) grad[d] += 2.0 * donors[d][t] * resid;
        }
        std::vector<double> nw(D);
        double delta = 0.0;
        for (int d = 0; d < D; ++d) nw[d] = w[d] - step * grad[d];
        nw = projectSimplex(nw);
        for (int d = 0; d < D; ++d) delta = std::max(delta, std::abs(nw[d] - w[d]));
        w = nw;
        if (delta < 1e-12) break;
    }
    s.weights = w;
    s.gap.assign(T, 0.0);
    double preSs = 0, postSs = 0, postSum = 0;
    for (int t = 0; t < T; ++t) {
        double fit = 0.0;
        for (int d = 0; d < D; ++d) fit += w[d] * donors[d][t];
        s.gap[t] = treated[t] - fit;
        if (t < prePeriods) preSs += s.gap[t] * s.gap[t];
        else { postSs += s.gap[t] * s.gap[t]; postSum += s.gap[t]; }
    }
    s.preRmspe = std::sqrt(preSs / prePeriods);
    s.postRmspe = std::sqrt(postSs / (T - prePeriods));
    s.rmspeRatio = s.preRmspe > 1e-12 ? s.postRmspe / s.preRmspe
                                      : (s.postRmspe > 0 ? 1e6 : 0.0);
    s.meanPostGap = postSum / (T - prePeriods);
    s.valid = true;
    return s;
}

// ---- JSON / explain ------------------------------------------------------
std::string effectJson20(const Effect20& e) {
    return "{\"valid\":" + std::string(e.valid ? "true" : "false") +
           ",\"method\":\"" + e.method + "\"" +
           ",\"estimate\":" + fmt("%.6g", e.estimate) +
           ",\"standardError\":" + fmt("%.6g", e.standardError) +
           ",\"ciLow\":" + fmt("%.6g", e.ciLow) +
           ",\"ciHigh\":" + fmt("%.6g", e.ciHigh) +
           ",\"nTreated\":" + std::to_string(e.nTreated) +
           ",\"nControl\":" + std::to_string(e.nControl) + "}";
}
std::string effectExplain20(const Effect20& e) {
    if (!e.valid) return "Causal effect (" + e.method + "): not estimable.";
    return "Causal effect via " + e.method + ": " + fmt("%.4g", e.estimate) +
           " (95% CI " + fmt("%.4g", e.ciLow) + " to " +
           fmt("%.4g", e.ciHigh) +
           ") under its identifying assumptions; preview only.";
}
std::string propensityJson20(const Propensity20& p) {
    return "{\"valid\":" + std::string(p.valid ? "true" : "false") +
           ",\"auc\":" + fmt("%.6g", p.auc) +
           ",\"overlapFraction\":" + fmt("%.6g", p.overlapFraction) + "}";
}
std::string propensityExplain20(const Propensity20& p) {
    if (!p.valid) return "Propensity model: not estimable.";
    return "Propensity AUC " + fmt("%.3g", p.auc) + ", common-support share " +
           fmt("%.3g", p.overlapFraction) +
           " (AUC near 0.5 = little observed confounding).";
}
std::string ivJson20(const Iv20& v) {
    return "{\"valid\":" + std::string(v.valid ? "true" : "false") +
           ",\"estimate\":" + fmt("%.6g", v.estimate) +
           ",\"standardError\":" + fmt("%.6g", v.standardError) +
           ",\"firstStageF\":" + fmt("%.6g", v.firstStageF) +
           ",\"weakInstrument\":" +
           std::string(v.weakInstrument ? "true" : "false") + "}";
}
std::string ivExplain20(const Iv20& v) {
    if (!v.valid) return "IV/2SLS: not estimable.";
    return "2SLS estimate " + fmt("%.4g", v.estimate) + " (SE " +
           fmt("%.4g", v.standardError) + "), first-stage F " +
           fmt("%.4g", v.firstStageF) +
           (v.weakInstrument ? " — weak instrument warning." : ".");
}
std::string syntheticControlJson20(const SyntheticControl20& s) {
    std::string out = "{\"valid\":" + std::string(s.valid ? "true" : "false") +
                      ",\"preRmspe\":" + fmt("%.6g", s.preRmspe) +
                      ",\"postRmspe\":" + fmt("%.6g", s.postRmspe) +
                      ",\"rmspeRatio\":" + fmt("%.6g", s.rmspeRatio) +
                      ",\"meanPostGap\":" + fmt("%.6g", s.meanPostGap) +
                      ",\"weights\":[";
    for (std::size_t i = 0; i < s.weights.size(); ++i) {
        if (i) out += ",";
        out += fmt("%.6g", s.weights[i]);
    }
    return out + "]}";
}
std::string syntheticControlExplain20(const SyntheticControl20& s) {
    if (!s.valid) return "Synthetic control: not estimable.";
    return "Synthetic control mean post gap " + fmt("%.4g", s.meanPostGap) +
           ", RMSPE ratio " + fmt("%.4g", s.rmspeRatio) +
           " (pre-fit RMSPE " + fmt("%.4g", s.preRmspe) + "); preview only.";
}

}  // namespace lumen::audio20

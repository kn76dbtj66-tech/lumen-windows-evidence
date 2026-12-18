// LUMEN audio20 — bandits + tabular RL implementation.
#include "lumen/audio20/rl20.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::audio20 {
namespace {
bool solveLinear(std::vector<std::vector<double>> A, std::vector<double> b,
                 std::vector<double>& x) {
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
std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
}  // namespace

// ---- UCB -----------------------------------------------------------------
void UcbBandit20::reset(int arms) {
    counts.assign(std::max(arms, 0), 0);
    means.assign(std::max(arms, 0), 0.0);
    total = 0;
}
std::vector<double> UcbBandit20::scores(double alpha) const {
    std::vector<double> s(counts.size(),
                          std::numeric_limits<double>::infinity());
    if (total == 0) return s;
    const double lt = std::log(double(total));
    for (std::size_t i = 0; i < counts.size(); ++i)
        if (counts[i] > 0)
            s[i] = means[i] + alpha * std::sqrt(lt / counts[i]);
    return s;
}
int UcbBandit20::select(double alpha) const {
    if (counts.empty()) return -1;
    auto s = scores(alpha);
    return int(std::max_element(s.begin(), s.end()) - s.begin());
}
void UcbBandit20::update(int arm, double reward) {
    if (arm < 0 || arm >= arms() || !std::isfinite(reward)) return;
    ++counts[arm];
    ++total;
    means[arm] += (reward - means[arm]) / counts[arm];
}
int UcbBandit20::bestArm() const {
    int best = -1;
    for (int i = 0; i < arms(); ++i)
        if (counts[i] > 0 && (best < 0 || means[i] > means[best])) best = i;
    return best;
}

// ---- Epsilon-greedy ------------------------------------------------------
void EpsilonGreedy20::reset(int arms, double eps, std::uint32_t seed) {
    counts.assign(std::max(arms, 0), 0);
    means.assign(std::max(arms, 0), 0.0);
    epsilon = std::clamp(eps, 0.0, 1.0);
    rng.seed(seed);
}
int EpsilonGreedy20::select() {
    if (counts.empty()) return -1;
    for (int i = 0; i < int(counts.size()); ++i)
        if (counts[i] == 0) return i;
    std::uniform_real_distribution<double> u(0.0, 1.0);
    if (u(rng) < epsilon) {
        std::uniform_int_distribution<int> d(0, int(counts.size()) - 1);
        return d(rng);
    }
    return bestArm();
}
void EpsilonGreedy20::update(int arm, double reward) {
    if (arm < 0 || arm >= int(counts.size()) || !std::isfinite(reward)) return;
    ++counts[arm];
    means[arm] += (reward - means[arm]) / counts[arm];
}
int EpsilonGreedy20::bestArm() const {
    int best = -1;
    for (int i = 0; i < int(counts.size()); ++i)
        if (counts[i] > 0 && (best < 0 || means[i] > means[best])) best = i;
    return best;
}

// ---- Thompson ------------------------------------------------------------
void ThompsonBeta20::reset(int arms, std::uint32_t seed) {
    alpha.assign(std::max(arms, 0), 1.0);
    beta.assign(std::max(arms, 0), 1.0);
    rng.seed(seed);
}
int ThompsonBeta20::select() {
    if (alpha.empty()) return -1;
    int best = 0;
    double bestDraw = -1.0;
    for (int i = 0; i < int(alpha.size()); ++i) {
        std::gamma_distribution<double> ga(alpha[i], 1.0), gb(beta[i], 1.0);
        double x = ga(rng), y = gb(rng);
        double draw = (x + y > 0) ? x / (x + y) : 0.5;
        if (draw > bestDraw) { bestDraw = draw; best = i; }
    }
    return best;
}
void ThompsonBeta20::update(int arm, double reward01) {
    if (arm < 0 || arm >= int(alpha.size()) || !std::isfinite(reward01)) return;
    double r = std::clamp(reward01, 0.0, 1.0);
    alpha[arm] += r;
    beta[arm] += 1.0 - r;
}
std::vector<double> ThompsonBeta20::posteriorMeans() const {
    std::vector<double> m(alpha.size());
    for (std::size_t i = 0; i < alpha.size(); ++i)
        m[i] = alpha[i] / (alpha[i] + beta[i]);
    return m;
}
int ThompsonBeta20::bestArm() const {
    if (alpha.empty()) return -1;
    auto m = posteriorMeans();
    return int(std::max_element(m.begin(), m.end()) - m.begin());
}

// ---- LinUCB --------------------------------------------------------------
void LinUcb20::reset(int arms_, int dim_, double lambda_) {
    arms = std::max(arms_, 0);
    dim = std::max(dim_, 0);
    lambda = std::max(lambda_, 1e-9);
    A.assign(arms, std::vector<double>(dim * dim, 0.0));
    b.assign(arms, std::vector<double>(dim, 0.0));
    counts.assign(arms, 0);
    for (int a = 0; a < arms; ++a)
        for (int i = 0; i < dim; ++i) A[a][i * dim + i] = lambda;
}
std::vector<double> LinUcb20::theta(int arm) const {
    std::vector<double> t(dim, 0.0);
    if (arm < 0 || arm >= arms) return t;
    std::vector<std::vector<double>> m(dim, std::vector<double>(dim));
    for (int i = 0; i < dim; ++i)
        for (int j = 0; j < dim; ++j) m[i][j] = A[arm][i * dim + j];
    solveLinear(m, b[arm], t);
    return t;
}
std::vector<double> LinUcb20::scores(const std::vector<double>& x,
                                      double alpha) const {
    std::vector<double> s(arms, -std::numeric_limits<double>::infinity());
    if (int(x.size()) != dim) return s;
    for (int a = 0; a < arms; ++a) {
        auto th = theta(a);
        std::vector<std::vector<double>> m(dim, std::vector<double>(dim));
        for (int i = 0; i < dim; ++i)
            for (int j = 0; j < dim; ++j) m[i][j] = A[a][i * dim + j];
        std::vector<double> y(dim, 0.0);
        solveLinear(m, x, y);  // A^-1 x
        double mean = 0.0, quad = 0.0;
        for (int i = 0; i < dim; ++i) { mean += th[i] * x[i]; quad += x[i] * y[i]; }
        s[a] = mean + alpha * std::sqrt(std::max(quad, 0.0));
    }
    return s;
}
int LinUcb20::select(const std::vector<double>& x, double alpha) const {
    if (arms == 0) return -1;
    auto s = scores(x, alpha);
    return int(std::max_element(s.begin(), s.end()) - s.begin());
}
void LinUcb20::update(int arm, const std::vector<double>& x, double reward) {
    if (arm < 0 || arm >= arms || int(x.size()) != dim ||
        !std::isfinite(reward))
        return;
    for (int i = 0; i < dim; ++i) {
        for (int j = 0; j < dim; ++j) A[arm][i * dim + j] += x[i] * x[j];
        b[arm][i] += reward * x[i];
    }
    ++counts[arm];
}

// ---- Policies / regret ---------------------------------------------------
std::vector<double> softmaxPolicy20(const std::vector<double>& q,
                                    double temperature) {
    std::vector<double> p(q.size(), 0.0);
    if (q.empty()) return p;
    if (!(temperature > 0)) {  // greedy limit
        p[std::max_element(q.begin(), q.end()) - q.begin()] = 1.0;
        return p;
    }
    double mx = *std::max_element(q.begin(), q.end());
    double sum = 0.0;
    for (std::size_t i = 0; i < q.size(); ++i) {
        p[i] = std::exp((q[i] - mx) / temperature);
        sum += p[i];
    }
    for (double& v : p) v /= sum;
    return p;
}
double policyEntropy20(const std::vector<double>& probs) {
    double h = 0.0;
    for (double p : probs)
        if (p > 0) h -= p * std::log(p);
    return h;
}
double cumulativeRegret20(const std::vector<int>& chosen,
                          const std::vector<double>& trueMeans) {
    if (trueMeans.empty()) return 0.0;
    double best = *std::max_element(trueMeans.begin(), trueMeans.end());
    double r = 0.0;
    for (int c : chosen)
        if (c >= 0 && c < int(trueMeans.size())) r += best - trueMeans[c];
    return r;
}

// ---- MDP -----------------------------------------------------------------
bool Mdp20::valid() const {
    if (states <= 0 || actions <= 0) return false;
    if (int(P.size()) != states || int(R.size()) != states) return false;
    for (int s = 0; s < states; ++s) {
        if (int(P[s].size()) != actions || int(R[s].size()) != actions)
            return false;
        for (int a = 0; a < actions; ++a) {
            if (int(P[s][a].size()) != states) return false;
            double sum = 0.0;
            for (double p : P[s][a]) {
                if (!(p >= 0.0) || !std::isfinite(p)) return false;
                sum += p;
            }
            if (std::abs(sum - 1.0) > 1e-6) return false;
        }
    }
    return true;
}
namespace {
bool isTerminal(const Mdp20& m, int s) {
    return s < int(m.terminal.size()) && m.terminal[s];
}
std::vector<std::vector<double>> qFromV(const Mdp20& m,
                                        const std::vector<double>& V,
                                        double gamma) {
    std::vector<std::vector<double>> Q(m.states,
                                       std::vector<double>(m.actions, 0.0));
    for (int s = 0; s < m.states; ++s) {
        if (isTerminal(m, s)) continue;
        for (int a = 0; a < m.actions; ++a) {
            double q = m.R[s][a];
            for (int s2 = 0; s2 < m.states; ++s2)
                if (!isTerminal(m, s2)) q += gamma * m.P[s][a][s2] * V[s2];
            Q[s][a] = q;
        }
    }
    return Q;
}
}  // namespace

ValueIteration20 valueIteration20(const Mdp20& mdp, double gamma, double tol,
                                  int maxIter) {
    ValueIteration20 r;
    if (!mdp.valid() || gamma < 0.0 || gamma > 1.0) return r;
    r.V.assign(mdp.states, 0.0);
    for (int it = 0; it < maxIter; ++it) {
        auto Q = qFromV(mdp, r.V, gamma);
        double delta = 0.0;
        for (int s = 0; s < mdp.states; ++s) {
            double nv = isTerminal(mdp, s)
                            ? 0.0
                            : *std::max_element(Q[s].begin(), Q[s].end());
            delta = std::max(delta, std::abs(nv - r.V[s]));
            r.V[s] = nv;
        }
        r.iterations = it + 1;
        r.bellmanResidual = delta;
        if (delta < tol) break;
    }
    r.Q = qFromV(mdp, r.V, gamma);
    r.policy = greedyPolicy20(mdp, r.V, gamma);
    // True residual of the returned V.
    double res = 0.0;
    for (int s = 0; s < mdp.states; ++s) {
        double nv = isTerminal(mdp, s)
                        ? 0.0
                        : *std::max_element(r.Q[s].begin(), r.Q[s].end());
        res = std::max(res, std::abs(nv - r.V[s]));
    }
    r.bellmanResidual = res;
    r.valid = true;
    return r;
}
std::vector<double> policyEvaluation20(const Mdp20& mdp,
                                       const std::vector<int>& policy,
                                       double gamma, double tol) {
    std::vector<double> V;
    if (!mdp.valid() || int(policy.size()) != mdp.states) return V;
    V.assign(mdp.states, 0.0);
    for (int it = 0; it < 1000000; ++it) {
        double delta = 0.0;
        std::vector<double> nv = V;
        for (int s = 0; s < mdp.states; ++s) {
            if (isTerminal(mdp, s)) { nv[s] = 0.0; continue; }
            int a = std::clamp(policy[s], 0, mdp.actions - 1);
            double v = mdp.R[s][a];
            for (int s2 = 0; s2 < mdp.states; ++s2)
                if (!isTerminal(mdp, s2)) v += gamma * mdp.P[s][a][s2] * V[s2];
            nv[s] = v;
            delta = std::max(delta, std::abs(v - V[s]));
        }
        V = nv;
        if (delta < tol) break;
    }
    return V;
}
std::vector<double> policyEvaluationExact20(const Mdp20& mdp,
                                            const std::vector<int>& policy,
                                            double gamma) {
    std::vector<double> V;
    if (!mdp.valid() || int(policy.size()) != mdp.states) return V;
    const int n = mdp.states;
    std::vector<std::vector<double>> A(n, std::vector<double>(n, 0.0));
    std::vector<double> b(n, 0.0);
    for (int s = 0; s < n; ++s) {
        A[s][s] = 1.0;
        if (isTerminal(mdp, s)) continue;
        int a = std::clamp(policy[s], 0, mdp.actions - 1);
        b[s] = mdp.R[s][a];
        for (int s2 = 0; s2 < n; ++s2)
            if (!isTerminal(mdp, s2)) A[s][s2] -= gamma * mdp.P[s][a][s2];
    }
    if (!solveLinear(A, b, V)) return {};
    return V;
}
std::vector<int> greedyPolicy20(const Mdp20& mdp, const std::vector<double>& V,
                                double gamma) {
    std::vector<int> pol;
    if (!mdp.valid() || int(V.size()) != mdp.states) return pol;
    auto Q = qFromV(mdp, V, gamma);
    pol.assign(mdp.states, 0);
    for (int s = 0; s < mdp.states; ++s)
        pol[s] = int(std::max_element(Q[s].begin(), Q[s].end()) - Q[s].begin());
    return pol;
}
Mdp20 makeChainMdp20(int n, double slip, double stepCost) {
    Mdp20 m;
    if (n < 2) return m;
    m.states = n;
    m.actions = 2;  // 0 left, 1 right
    m.P.assign(n, std::vector<std::vector<double>>(
                      2, std::vector<double>(n, 0.0)));
    m.R.assign(n, std::vector<double>(2, -stepCost));
    m.terminal.assign(n, 0);
    m.terminal[n - 1] = 1;
    slip = std::clamp(slip, 0.0, 1.0);
    for (int s = 0; s < n - 1; ++s)
        for (int a = 0; a < 2; ++a)
            for (int taken = 0; taken < 2; ++taken) {
                double p = (taken == a) ? 1.0 - slip : slip;
                int s2 = std::clamp(s + (taken == 1 ? 1 : -1), 0, n - 1);
                m.P[s][a][s2] += p;
                if (s2 == n - 1) m.R[s][a] += p * 1.0;
            }
    for (int a = 0; a < 2; ++a) { m.P[n - 1][a][n - 1] = 1.0; m.R[n - 1][a] = 0; }
    return m;
}
Mdp20 makeGridMdp20(int width, int height, int goal,
                    const std::vector<int>& walls, double slip,
                    double stepCost) {
    Mdp20 m;
    if (width <= 0 || height <= 0) return m;
    const int n = width * height;
    if (goal < 0 || goal >= n) return m;
    std::vector<char> wall(n, 0);
    for (int w : walls)
        if (w >= 0 && w < n && w != goal) wall[w] = 1;
    m.states = n;
    m.actions = 4;  // up right down left
    m.P.assign(n, std::vector<std::vector<double>>(
                      4, std::vector<double>(n, 0.0)));
    m.R.assign(n, std::vector<double>(4, -stepCost));
    m.terminal.assign(n, 0);
    m.terminal[goal] = 1;
    slip = std::clamp(slip, 0.0, 1.0);
    const int dx[4] = {0, 1, 0, -1}, dy[4] = {-1, 0, 1, 0};
    for (int s = 0; s < n; ++s) {
        if (s == goal || wall[s]) {
            for (int a = 0; a < 4; ++a) { m.P[s][a][s] = 1.0; m.R[s][a] = 0; }
            continue;
        }
        int x = s % width, y = s / width;
        for (int a = 0; a < 4; ++a)
            for (int taken = 0; taken < 4; ++taken) {
                double p = (taken == a) ? 1.0 - slip : slip / 3.0;
                int nx = x + dx[taken], ny = y + dy[taken];
                int s2 = s;
                if (nx >= 0 && nx < width && ny >= 0 && ny < height &&
                    !wall[ny * width + nx])
                    s2 = ny * width + nx;
                m.P[s][a][s2] += p;
                if (s2 == goal) m.R[s][a] += p;
            }
    }
    return m;
}

// ---- Tabular agent -------------------------------------------------------
void TabularAgent20::reset(int s, int a, std::uint32_t seed) {
    states = std::max(s, 0);
    actions = std::max(a, 0);
    Q.assign(states, std::vector<double>(actions, 0.0));
    traces.assign(states, std::vector<double>(actions, 0.0));
    rng.seed(seed);
}
int TabularAgent20::greedyAction(int state) const {
    if (state < 0 || state >= states || actions == 0) return -1;
    return int(std::max_element(Q[state].begin(), Q[state].end()) -
               Q[state].begin());
}
int TabularAgent20::epsilonAction(int state, double epsilon) {
    if (actions == 0) return -1;
    std::uniform_real_distribution<double> u(0.0, 1.0);
    if (u(rng) < std::clamp(epsilon, 0.0, 1.0)) {
        std::uniform_int_distribution<int> d(0, actions - 1);
        return d(rng);
    }
    return greedyAction(state);
}
std::vector<int> TabularAgent20::greedyPolicy() const {
    std::vector<int> p(states);
    for (int s = 0; s < states; ++s) p[s] = greedyAction(s);
    return p;
}
double TabularAgent20::maxQ(int state) const {
    if (state < 0 || state >= states || actions == 0) return 0.0;
    return *std::max_element(Q[state].begin(), Q[state].end());
}
double TabularAgent20::qUpdate(int s, int a, double r, int s2, bool done,
                               double alpha, double gamma) {
    if (s < 0 || s >= states || a < 0 || a >= actions) return 0.0;
    double target = r + (done ? 0.0 : gamma * maxQ(s2));
    double td = target - Q[s][a];
    Q[s][a] += alpha * td;
    return td;
}
double TabularAgent20::sarsaUpdate(int s, int a, double r, int s2, int a2,
                                   bool done, double alpha, double gamma) {
    if (s < 0 || s >= states || a < 0 || a >= actions) return 0.0;
    double next = (done || s2 < 0 || s2 >= states || a2 < 0 || a2 >= actions)
                      ? 0.0
                      : Q[s2][a2];
    double td = r + gamma * next - Q[s][a];
    Q[s][a] += alpha * td;
    return td;
}
void TabularAgent20::clearTraces() {
    for (auto& row : traces) std::fill(row.begin(), row.end(), 0.0);
}
double TabularAgent20::qLambdaUpdate(int s, int a, double r, int s2, bool done,
                                     double alpha, double gamma, double lambda,
                                     bool exploratory) {
    if (s < 0 || s >= states || a < 0 || a >= actions) return 0.0;
    double td = r + (done ? 0.0 : gamma * maxQ(s2)) - Q[s][a];
    traces[s][a] += 1.0;
    for (int i = 0; i < states; ++i)
        for (int j = 0; j < actions; ++j)
            if (traces[i][j] != 0.0) Q[i][j] += alpha * td * traces[i][j];
    if (done || exploratory)
        clearTraces();
    else
        for (auto& row : traces)
            for (double& e : row) e *= gamma * lambda;
    return td;
}

// ---- JSON / explain ------------------------------------------------------
std::string banditJson20(const UcbBandit20& b) {
    std::string s = "{\"arms\":" + std::to_string(b.arms()) +
                    ",\"total\":" + std::to_string(b.total) +
                    ",\"bestArm\":" + std::to_string(b.bestArm()) +
                    ",\"means\":[";
    for (int i = 0; i < b.arms(); ++i) {
        if (i) s += ",";
        s += fmt("%.6g", b.means[i]);
    }
    return s + "]}";
}
std::string banditExplain20(const UcbBandit20& b) {
    if (b.arms() == 0) return "UCB bandit with no arms.";
    return "UCB bandit: " + std::to_string(b.total) + " pulls over " +
           std::to_string(b.arms()) + " arms; best empirical arm " +
           std::to_string(b.bestArm()) + " (preview suggestion only).";
}
std::string valueIterationJson20(const ValueIteration20& v) {
    std::string s = "{\"valid\":" + std::string(v.valid ? "true" : "false") +
                    ",\"iterations\":" + std::to_string(v.iterations) +
                    ",\"bellmanResidual\":" + fmt("%.3g", v.bellmanResidual) +
                    ",\"V\":[";
    for (std::size_t i = 0; i < v.V.size(); ++i) {
        if (i) s += ",";
        s += fmt("%.6g", v.V[i]);
    }
    return s + "]}";
}
std::string valueIterationExplain20(const ValueIteration20& v) {
    if (!v.valid) return "Value iteration: invalid MDP.";
    return "Value iteration converged in " + std::to_string(v.iterations) +
           " sweeps, Bellman residual " + fmt("%.3g", v.bellmanResidual) +
           "; greedy policy is a preview suggestion.";
}

}  // namespace lumen::audio20

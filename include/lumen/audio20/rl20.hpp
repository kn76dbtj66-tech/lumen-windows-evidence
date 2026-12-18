// LUMEN audio20 — multi-armed bandits and tabular reinforcement learning.
// UCB1 / epsilon-greedy / Thompson sampling / LinUCB contextual bandits,
// finite MDP value iteration + policy evaluation, Q-learning / SARSA /
// Q(lambda) with eligibility traces, softmax policies. Preview-only:
// learned policies are suggestions, never actuated. No capture, no output.
#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace lumen::audio20 {

// ---- Bandits -------------------------------------------------------------
struct UcbBandit20 {
    std::vector<int> counts;
    std::vector<double> means;
    int total = 0;
    explicit UcbBandit20(int arms = 0) { reset(arms); }
    void reset(int arms);
    int arms() const { return int(counts.size()); }
    // Untried arms first (lowest index); then mean + alpha*sqrt(ln t / n).
    int select(double alpha = 1.4142135623730951) const;
    std::vector<double> scores(double alpha = 1.4142135623730951) const;
    void update(int arm, double reward);
    int bestArm() const;  // highest empirical mean, -1 if none tried
};

struct EpsilonGreedy20 {
    std::vector<int> counts;
    std::vector<double> means;
    double epsilon = 0.1;
    std::mt19937 rng{1};
    EpsilonGreedy20() = default;
    EpsilonGreedy20(int arms, double eps, std::uint32_t seed) { reset(arms, eps, seed); }
    void reset(int arms, double eps, std::uint32_t seed);
    int select();  // explores uniformly with prob epsilon (untried first)
    void update(int arm, double reward);
    int bestArm() const;
};

struct ThompsonBeta20 {
    std::vector<double> alpha;  // Beta posterior shapes per arm
    std::vector<double> beta;
    std::mt19937 rng{1};
    ThompsonBeta20() = default;
    ThompsonBeta20(int arms, std::uint32_t seed) { reset(arms, seed); }
    void reset(int arms, std::uint32_t seed);
    int select();                       // argmax of Beta draws
    void update(int arm, double reward01);  // fractional rewards allowed
    std::vector<double> posteriorMeans() const;
    int bestArm() const;
};

// Disjoint LinUCB: per-arm ridge regression A theta = b, score =
// theta.x + alpha * sqrt(x^T A^-1 x).
struct LinUcb20 {
    int arms = 0, dim = 0;
    double lambda = 1.0;  // ridge prior precision
    std::vector<std::vector<double>> A;  // per arm, dim*dim row-major
    std::vector<std::vector<double>> b;  // per arm, dim
    std::vector<int> counts;
    LinUcb20() = default;
    LinUcb20(int arms_, int dim_, double lambda_ = 1.0) { reset(arms_, dim_, lambda_); }
    void reset(int arms_, int dim_, double lambda_ = 1.0);
    std::vector<double> theta(int arm) const;
    std::vector<double> scores(const std::vector<double>& x, double alpha = 1.0) const;
    int select(const std::vector<double>& x, double alpha = 1.0) const;
    void update(int arm, const std::vector<double>& x, double reward);
};

// Softmax (Boltzmann) policy over action values.
std::vector<double> softmaxPolicy20(const std::vector<double>& q, double temperature);
double policyEntropy20(const std::vector<double>& probs);  // nats

// Cumulative regret of an arm sequence against known true means.
double cumulativeRegret20(const std::vector<int>& chosen,
                          const std::vector<double>& trueMeans);

// ---- Finite MDP ----------------------------------------------------------
// P[s][a][s'], R[s][a] expected immediate reward.
struct Mdp20 {
    int states = 0, actions = 0;
    std::vector<std::vector<std::vector<double>>> P;
    std::vector<std::vector<double>> R;
    std::vector<char> terminal;
    bool valid() const;
};

struct ValueIteration20 {
    bool valid = false;
    std::vector<double> V;
    std::vector<std::vector<double>> Q;
    std::vector<int> policy;
    int iterations = 0;
    double bellmanResidual = 0.0;
};
ValueIteration20 valueIteration20(const Mdp20& mdp, double gamma = 0.95,
                                  double tol = 1e-10, int maxIter = 100000);
// Iterative evaluation of a fixed deterministic policy.
std::vector<double> policyEvaluation20(const Mdp20& mdp,
                                       const std::vector<int>& policy,
                                       double gamma = 0.95, double tol = 1e-10);
// Exact policy evaluation by solving (I - gamma P_pi) V = R_pi.
std::vector<double> policyEvaluationExact20(const Mdp20& mdp,
                                            const std::vector<int>& policy,
                                            double gamma = 0.95);
// Greedy policy w.r.t. V (ties -> lowest action).
std::vector<int> greedyPolicy20(const Mdp20& mdp, const std::vector<double>& V,
                                double gamma = 0.95);
// Chain MDP: states 0..n-1, actions {left,right}, slip prob of opposite
// move, reward 1 for entering the last state (terminal), step cost.
Mdp20 makeChainMdp20(int n, double slip = 0.0, double stepCost = 0.0);
// Grid MDP: actions {up,right,down,left}, walls stay in place, slip spreads
// to the other actions uniformly, goal terminal with reward 1.
Mdp20 makeGridMdp20(int width, int height, int goal,
                    const std::vector<int>& walls = {}, double slip = 0.0,
                    double stepCost = 0.0);

// ---- Tabular TD control --------------------------------------------------
struct TabularAgent20 {
    int states = 0, actions = 0;
    std::vector<std::vector<double>> Q;
    std::vector<std::vector<double>> traces;  // for Q(lambda)
    std::mt19937 rng{1};
    TabularAgent20() = default;
    TabularAgent20(int s, int a, std::uint32_t seed = 1) { reset(s, a, seed); }
    void reset(int s, int a, std::uint32_t seed = 1);
    int greedyAction(int state) const;
    int epsilonAction(int state, double epsilon);
    std::vector<int> greedyPolicy() const;
    double maxQ(int state) const;
    // One-step updates; return the TD error.
    double qUpdate(int s, int a, double r, int s2, bool done,
                   double alpha, double gamma);
    double sarsaUpdate(int s, int a, double r, int s2, int a2, bool done,
                       double alpha, double gamma);
    // Watkins Q(lambda): accumulating traces, reset on exploratory action
    // (caller passes exploratory flag) or episode end.
    double qLambdaUpdate(int s, int a, double r, int s2, bool done,
                         double alpha, double gamma, double lambda,
                         bool exploratory = false);
    void clearTraces();
};

std::string banditJson20(const UcbBandit20& b);
std::string banditExplain20(const UcbBandit20& b);
std::string valueIterationJson20(const ValueIteration20& v);
std::string valueIterationExplain20(const ValueIteration20& v);

}  // namespace lumen::audio20

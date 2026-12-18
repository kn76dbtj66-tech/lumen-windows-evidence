// LUMEN audio20 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio20/*.cpp
//       tests/audio20/main.cpp -o /tmp/audio20_tests
#include "lumen/audio20/audio20.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <unordered_set>
#include <vector>
using namespace lumen::audio20;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 20261217;
static double uni() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 16777216.0;
}
static double gauss() {
    double u1 = std::max(uni(), 1e-12), u2 = uni();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2 * PI * u2);
}
static bool hasIntent(const Session20Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int SR = 48000;

    // ---- Bandits -----------------------------------------------------------
    {
        UcbBandit20 b(3);
        CHECK(b.select() == 0, "ucb untried first");
        b.update(0, 1.0);
        CHECK(b.select() == 1, "ucb untried second");
        b.update(1, 0.0);
        CHECK(b.select() == 2, "ucb untried third");
        b.update(2, 0.0);
        CHECK(b.bestArm() == 0 && b.total == 3, "ucb best/total");
        CHECK(near(b.means[0], 1.0, 1e-12), "ucb mean");
        auto sc = b.scores(1.0);
        CHECK(near(sc[0], 1.0 + std::sqrt(std::log(3.0)), 1e-12),
              "ucb score formula");
        b.update(9, 1.0);
        CHECK(b.total == 3, "ucb ignores bad arm");
        CHECK(UcbBandit20(0).select() == -1, "ucb empty");
        CHECK(banditJson20(b).find("bestArm") != std::string::npos, "ucb json");
        CHECK(!banditExplain20(b).empty(), "ucb explain");

        // Simulation: UCB concentrates on the best arm, regret sublinear.
        std::vector<double> truth{0.9, 0.5, 0.1};
        UcbBandit20 sim(3);
        std::vector<int> chosen;
        for (int t = 0; t < 3000; ++t) {
            int a = sim.select();
            chosen.push_back(a);
            sim.update(a, uni() < truth[a] ? 1.0 : 0.0);
        }
        CHECK(sim.counts[0] > 2500, "ucb concentrates on best");
        CHECK(sim.bestArm() == 0, "ucb sim best");
        double regret = cumulativeRegret20(chosen, truth);
        CHECK(regret > 0 && regret < 300, "ucb regret sublinear");
        CHECK(near(cumulativeRegret20({0, 1, 2}, truth), 1.2, 1e-12),
              "regret exact");
        CHECK(cumulativeRegret20({}, truth) == 0, "regret empty");
    }
    {
        EpsilonGreedy20 g(3, 0.0, 1);
        CHECK(g.select() == 0, "eps untried");
        g.update(0, 0.2); g.update(1, 0.9); g.update(2, 0.1);
        bool allBest = true;
        for (int i = 0; i < 50; ++i) allBest &= g.select() == 1;
        CHECK(allBest, "eps=0 greedy");
        EpsilonGreedy20 e1(4, 1.0, 7), e2(4, 1.0, 7);
        for (int i = 0; i < 4; ++i) { e1.update(i, 0.5); e2.update(i, 0.5); }
        bool same = true;
        std::unordered_set<int> seen;
        for (int i = 0; i < 100; ++i) {
            int a = e1.select();
            seen.insert(a);
            same &= a == e2.select();
        }
        CHECK(same, "eps seeded determinism");
        CHECK(seen.size() == 4, "eps=1 explores all");
    }
    {
        ThompsonBeta20 th(2, 3);
        th.update(0, 1.0); th.update(0, 1.0); th.update(1, 0.0);
        auto pm = th.posteriorMeans();
        CHECK(near(pm[0], 3.0 / 4.0, 1e-12), "thompson posterior mean");
        CHECK(near(pm[1], 1.0 / 3.0, 1e-12), "thompson posterior mean 2");
        CHECK(th.bestArm() == 0, "thompson best");
        th.update(0, 5.0);  // clamped to 1
        CHECK(near(th.alpha[0], 4.0, 1e-12), "thompson reward clamp");
        std::vector<double> truth{0.8, 0.3};
        ThompsonBeta20 sim(2, 11);
        int pulls0 = 0;
        for (int t = 0; t < 1000; ++t) {
            int a = sim.select();
            if (a == 0) ++pulls0;
            sim.update(a, uni() < truth[a] ? 1.0 : 0.0);
        }
        CHECK(pulls0 > 800, "thompson concentrates");
        ThompsonBeta20 d1(3, 5), d2(3, 5);
        bool same = true;
        for (int i = 0; i < 50; ++i) same &= d1.select() == d2.select();
        CHECK(same, "thompson determinism");
    }
    {
        // LinUCB: arm0 pays x0, arm1 pays -x0.
        LinUcb20 lin(2, 2, 1.0);
        for (int t = 0; t < 400; ++t) {
            std::vector<double> x{gauss(), gauss() * 0.1};
            int a = lin.select(x, 0.5);
            lin.update(a, x, a == 0 ? x[0] : -x[0]);
        }
        CHECK(lin.select({1.0, 0.0}, 0.1) == 0, "linucb picks arm0 for +x");
        CHECK(lin.select({-1.0, 0.0}, 0.1) == 1, "linucb picks arm1 for -x");
        auto th0 = lin.theta(0);
        CHECK(th0[0] > 0.5, "linucb theta sign");
        auto sc = lin.scores({1.0, 0.0}, 0.0);
        CHECK(sc[0] > sc[1], "linucb mean scores order");
        // Exploration bonus shrinks with data.
        LinUcb20 fresh(1, 2, 1.0);
        double bonusFresh = fresh.scores({1.0, 0.0}, 1.0)[0];
        for (int i = 0; i < 100; ++i) fresh.update(0, {1.0, 0.0}, 0.0);
        double bonusLater = fresh.scores({1.0, 0.0}, 1.0)[0];
        CHECK(bonusFresh > bonusLater && bonusLater > 0,
              "linucb bonus shrinks");
    }
    {
        auto p = softmaxPolicy20({1, 2, 3}, 1.0);
        CHECK(near(std::accumulate(p.begin(), p.end(), 0.0), 1.0, 1e-12),
              "softmax sums to 1");
        CHECK(p[2] > p[1] && p[1] > p[0], "softmax order");
        auto greedy = softmaxPolicy20({1, 5, 3}, 0.0);
        CHECK(greedy[1] == 1.0, "softmax greedy limit");
        auto uniP = softmaxPolicy20({2, 2, 2, 2}, 0.7);
        CHECK(near(policyEntropy20(uniP), std::log(4.0), 1e-12),
              "entropy uniform");
        CHECK(near(policyEntropy20(greedy), 0.0, 1e-12),
              "entropy deterministic");
        auto hot = softmaxPolicy20({0, 1}, 100.0);
        auto cold = softmaxPolicy20({0, 1}, 0.01);
        CHECK(policyEntropy20(hot) > policyEntropy20(cold),
              "entropy vs temperature");
    }

    // ---- MDP / TD ----------------------------------------------------------
    {
        auto chain = makeChainMdp20(5, 0.0);
        CHECK(chain.valid(), "chain valid");
        auto vi = valueIteration20(chain, 0.9);
        CHECK(vi.valid, "vi valid");
        CHECK(near(vi.V[4], 0.0, 1e-12), "vi terminal V");
        CHECK(near(vi.V[3], 1.0, 1e-9), "vi V adjacent");
        CHECK(near(vi.V[2], 0.9, 1e-9), "vi V discounted");
        CHECK(near(vi.V[0], 0.9 * 0.9 * 0.9, 1e-9), "vi V start");
        bool right = true;
        for (int s = 0; s < 4; ++s) right &= vi.policy[s] == 1;
        CHECK(right, "vi policy right");
        CHECK(vi.bellmanResidual < 1e-9, "vi residual");
        auto vExact = policyEvaluationExact20(chain, vi.policy, 0.9);
        auto vIter = policyEvaluation20(chain, vi.policy, 0.9);
        CHECK(near(vExact[0], vi.V[0], 1e-9), "exact eval = optimal V");
        CHECK(near(vIter[0], vExact[0], 1e-8), "iterative eval agrees");
        std::vector<int> leftPolicy(5, 0);
        auto vLeft = policyEvaluationExact20(chain, leftPolicy, 0.9);
        CHECK(vLeft[0] < vi.V[0] - 0.5, "optimal beats left policy");
        CHECK(greedyPolicy20(chain, vi.V, 0.9) == vi.policy,
              "greedy policy consistent");
        auto slippery = makeChainMdp20(6, 0.2, 0.01);
        auto viS = valueIteration20(slippery, 0.95);
        CHECK(viS.valid && viS.V[0] < viS.V[2] && viS.V[2] < viS.V[4],
              "slippery V monotone");
        CHECK(valueIterationJson20(vi).find("bellmanResidual") !=
                  std::string::npos, "vi json");
        CHECK(!valueIterationExplain20(vi).empty(), "vi explain");
        Mdp20 bad;
        CHECK(!bad.valid() && !valueIteration20(bad).valid, "invalid mdp");
    }
    {
        auto grid = makeGridMdp20(3, 3, 8, {4}, 0.0);
        CHECK(grid.valid(), "grid valid");
        auto vi = valueIteration20(grid, 0.95);
        CHECK(near(vi.V[8], 0.0, 1e-12), "grid goal V");
        CHECK(near(vi.V[7], 1.0, 1e-9), "grid adjacent V");
        // Follow greedy policy deterministically from 0: reaches goal.
        int s = 0, steps = 0;
        while (s != 8 && steps < 20) {
            int a = vi.policy[s];
            int ns = s;
            double best = -1;
            for (int s2 = 0; s2 < 9; ++s2)
                if (grid.P[s][a][s2] > best) { best = grid.P[s][a][s2]; ns = s2; }
            s = ns;
            ++steps;
        }
        CHECK(s == 8 && steps == 4, "grid greedy path length");
        auto slipGrid = makeGridMdp20(4, 4, 15, {5, 6, 9}, 0.1, 0.01);
        auto vi2 = valueIteration20(slipGrid, 0.95);
        CHECK(vi2.valid && vi2.V[0] > 0 && vi2.V[0] < 1, "slip grid V sane");
    }
    {
        // Q-learning on the 5-chain.
        TabularAgent20 agent(5, 2, 1);
        for (int ep = 0; ep < 3000; ++ep) {
            int s = 0;
            double eps = std::max(0.02, 0.5 * std::exp(-ep / 500.0));
            for (int step = 0; step < 50 && s != 4; ++step) {
                int a = agent.epsilonAction(s, eps);
                int s2 = std::clamp(s + (a == 1 ? 1 : -1), 0, 4);
                double r = s2 == 4 ? 1.0 : 0.0;
                agent.qUpdate(s, a, r, s2, s2 == 4, 0.2, 0.9);
                s = s2;
            }
        }
        bool right = true;
        for (int s = 0; s < 4; ++s) right &= agent.greedyAction(s) == 1;
        CHECK(right, "q-learning policy");
        CHECK(agent.Q[3][1] > 0.8, "q-learning Q near goal");
        CHECK(agent.Q[0][1] > agent.Q[0][0], "q-learning Q order");
    }
    {
        TabularAgent20 agent(5, 2, 2);
        for (int ep = 0; ep < 3000; ++ep) {
            int s = 0;
            double eps = std::max(0.02, 0.5 * std::exp(-ep / 500.0));
            int a = agent.epsilonAction(s, eps);
            for (int step = 0; step < 50 && s != 4; ++step) {
                int s2 = std::clamp(s + (a == 1 ? 1 : -1), 0, 4);
                double r = s2 == 4 ? 1.0 : 0.0;
                int a2 = agent.epsilonAction(s2, eps);
                agent.sarsaUpdate(s, a, r, s2, a2, s2 == 4, 0.2, 0.9);
                s = s2;
                a = a2;
            }
        }
        CHECK(agent.greedyAction(3) == 1 && agent.greedyAction(2) == 1,
              "sarsa policy");
        // Manual TD checks.
        TabularAgent20 m(2, 2, 1);
        double td = m.qUpdate(0, 1, 1.0, 1, true, 0.5, 0.9);
        CHECK(near(td, 1.0, 1e-12) && near(m.Q[0][1], 0.5, 1e-12),
              "q update manual");
        double td2 = m.sarsaUpdate(0, 0, 0.0, 0, 1, false, 1.0, 1.0);
        CHECK(near(td2, 0.5, 1e-12) && near(m.Q[0][0], 0.5, 1e-12),
              "sarsa update manual");
        // Q(lambda): traces propagate credit to earlier state-action.
        TabularAgent20 lam(3, 1, 1);
        lam.qLambdaUpdate(0, 0, 0.0, 1, false, 0.5, 1.0, 0.8);
        CHECK(near(lam.traces[0][0], 0.8, 1e-12), "trace decays");
        lam.qLambdaUpdate(1, 0, 1.0, 2, true, 0.5, 1.0, 0.8);
        CHECK(lam.Q[0][0] > 0.1, "trace credit assignment");
        CHECK(lam.Q[1][0] > lam.Q[0][0], "trace nearer gets more");
        CHECK(lam.traces[0][0] == 0.0, "traces cleared at episode end");
    }

    // ---- Recommender -------------------------------------------------------
    {
        // Low-rank ground truth + biases, 70/30 split.
        const int U = 30, I = 40, K = 3;
        std::vector<std::vector<double>> Pt(U, std::vector<double>(K)),
            Qt(I, std::vector<double>(K));
        std::vector<double> ub(U), ib(I);
        for (auto& row : Pt) for (double& v : row) v = gauss() * 0.7;
        for (auto& row : Qt) for (double& v : row) v = gauss() * 0.7;
        for (double& v : ub) v = gauss() * 0.3;
        for (double& v : ib) v = gauss() * 0.3;
        std::vector<Rating20> train, test;
        for (int u = 0; u < U; ++u)
            for (int i = 0; i < I; ++i) {
                double r = 3.5 + ub[u] + ib[i];
                for (int k = 0; k < K; ++k) r += Pt[u][k] * Qt[i][k];
                r += gauss() * 0.05;
                (uni() < 0.7 ? train : test).push_back({u, i, r});
            }
        auto mf = trainAls20(train, U, I, 4, 0.05, 40, 1);
        CHECK(mf.valid, "als valid");
        CHECK(mf.trainRmseHistory.size() == 40, "als history length");
        CHECK(mf.trainRmseHistory.back() < mf.trainRmseHistory.front(),
              "als rmse decreases");
        double testRmse = mf.rmse(test);
        CHECK(testRmse < 0.35, "als test rmse");
        auto pop = trainPopularity20(train, I);
        double popSe = 0;
        for (auto& r : test) popSe += (r.rating - pop.score[r.item]) *
                                      (r.rating - pop.score[r.item]);
        CHECK(testRmse < std::sqrt(popSe / test.size()),
              "als beats popularity");
        CHECK(mf.mae(test) <= testRmse + 1e-12, "mae <= rmse");
        std::unordered_set<int> seen;
        for (auto& r : train)
            if (r.user == 0) seen.insert(r.item);
        auto rec = mf.recommend(0, 5, seen);
        CHECK(rec.size() == 5, "als recommend size");
        bool unseen = true;
        for (int i : rec) unseen &= !seen.count(i);
        CHECK(unseen, "als recommend excludes seen");
        bool sorted = true;
        for (std::size_t i = 1; i < rec.size(); ++i)
            sorted &= mf.predict(0, rec[i - 1]) >= mf.predict(0, rec[i]);
        CHECK(sorted, "als recommend sorted");
        CHECK(near(mf.predict(999, 0), mf.mu + mf.itemBias[0], 1e-12),
              "als cold user");
        CHECK(near(mf.predict(0, 999), mf.mu + mf.userBias[0], 1e-12),
              "als cold item");
        CHECK(!trainAls20({}, 3, 3).valid, "als empty invalid");
        CHECK(mfJson20(mf).find("trainRmse") != std::string::npos, "mf json");
        CHECK(!mfExplain20(mf).empty(), "mf explain");
    }
    {
        // BPR: 3 taste clusters over 30 items.
        std::vector<Rating20> pos;
        for (int u = 0; u < 30; ++u) {
            int cluster = u % 3;
            for (int j = 0; j < 7; ++j)
                pos.push_back({u, cluster * 10 + (u + j) % 10, 1.0});
        }
        auto bpr = trainBpr20(pos, 30, 30, 8, 0.05, 1e-4, 80, 1);
        CHECK(bpr.valid, "bpr valid");
        CHECK(bpr.trainAuc > 0.8, "bpr auc");
        std::unordered_set<int> seen;
        for (auto& r : pos)
            if (r.user == 0) seen.insert(r.item);
        auto rec = bpr.recommend(0, 3, seen);
        int inCluster = 0;
        for (int i : rec)
            if (i < 10) ++inCluster;
        CHECK(inCluster >= 2, "bpr recommends own cluster");
        CHECK(bpr.score(0, 1) > bpr.score(0, 25) || bpr.score(0, 2) > bpr.score(0, 25),
              "bpr score order");
        CHECK(!trainBpr20({}, 3, 3).valid, "bpr empty invalid");
        CHECK(bprJson20(bpr).find("trainAuc") != std::string::npos, "bpr json");
        CHECK(!bprExplain20(bpr).empty(), "bpr explain");
    }
    {
        // Item-item: items 0,1 move together, item 2 opposite.
        std::vector<Rating20> ratings;
        for (int u = 0; u < 40; ++u) {
            double taste = gauss();
            ratings.push_back({u, 0, 3 + taste + gauss() * 0.1});
            ratings.push_back({u, 1, 3 + taste + gauss() * 0.1});
            ratings.push_back({u, 2, 3 - taste + gauss() * 0.1});
            ratings.push_back({u, 3, 3 + gauss() * 0.5});
        }
        auto cf = trainItemItem20(ratings, 41, 4);  // user 40 rates nothing yet
        CHECK(cf.valid, "itemcf valid");
        CHECK(cf.sim[0][1] > 0.3, "itemcf positive sim");
        CHECK(cf.sim[0][2] < -0.3, "itemcf negative sim");
        CHECK(near(cf.sim[0][1], cf.sim[1][0], 1e-12), "itemcf sim symmetric");
        CHECK(cf.similarItems(0, 1)[0] == 1, "itemcf nearest item");
        // A user who loved item 0 should get a high prediction for item 1.
        std::vector<Rating20> r2 = ratings;
        r2.push_back({40, 0, 5.0});
        r2.push_back({40, 2, 1.0});
        auto cf2 = trainItemItem20(r2, 41, 4);
        CHECK(cf2.predict(40, 1) > cf2.predict(40, 3),
              "itemcf prediction order");
        auto rec = cf2.recommend(40, 2);
        CHECK(rec.size() == 2 && rec[0] == 1, "itemcf recommend");
        CHECK(!trainItemItem20({}, 3, 3).valid, "itemcf empty invalid");
    }
    {
        // Popularity shrinkage: one 5-star vs many 4.8 with low global mean.
        std::vector<Rating20> ratings{{0, 0, 5.0}};
        for (int u = 0; u < 20; ++u) ratings.push_back({u, 1, 4.8});
        for (int u = 0; u < 40; ++u) ratings.push_back({u, 2, 1.0});
        auto pop = trainPopularity20(ratings, 3, 10.0);
        CHECK(pop.valid && pop.score[1] > pop.score[0],
              "popularity shrinkage");
        CHECK(pop.recommend(1, {})[0] == 1, "popularity recommend");
        CHECK(pop.recommend(1, {1})[0] == 0, "popularity excludes seen");
    }
    {
        std::vector<int> ranked{5, 3, 9, 1, 7};
        std::unordered_set<int> rel{3, 7, 11};
        CHECK(near(precisionAtK20(ranked, rel, 2), 0.5, 1e-12), "precision@2");
        CHECK(near(recallAtK20(ranked, rel, 5), 2.0 / 3.0, 1e-12), "recall@5");
        CHECK(hitRateAtK20(ranked, rel, 1) == 0, "hit@1 miss");
        CHECK(hitRateAtK20(ranked, rel, 2) == 1, "hit@2");
        std::vector<double> gains(12, 0.0);
        gains[3] = 3; gains[7] = 2; gains[11] = 1;
        CHECK(near(ndcgAtK20({3, 7, 11}, gains, 3), 1.0, 1e-12),
              "ndcg perfect");
        CHECK(ndcgAtK20({11, 7, 3}, gains, 3) < 0.85, "ndcg reversed worse");
        CHECK(ndcgAtK20(ranked, gains, 5) > 0 &&
                  ndcgAtK20(ranked, gains, 5) <= 1,
              "ndcg range");
        // AP: hits at ranks 2 and 5 -> (1/2 + 2/5)/3
        CHECK(near(averagePrecision20(ranked, rel), (0.5 + 0.4) / 3, 1e-12),
              "average precision exact");
        CHECK(near(catalogueCoverage20({{1, 2}, {2, 3}}, 6), 0.5, 1e-12),
              "coverage exact");
        std::vector<double> popularity{0.5, 0.01, 0.25};
        CHECK(novelty20({1}, popularity) > novelty20({0}, popularity),
              "novelty rarer is higher");
        CHECK(near(novelty20({0}, popularity), 1.0, 1e-12), "novelty exact");
    }

    // ---- Deep sequence -----------------------------------------------------
    {
        Matrix20 A{{1, 2}, {3, 4}}, B{{5, 6}, {7, 8}};
        auto C = matMul20(A, B);
        CHECK(C[0][0] == 19 && C[1][1] == 50, "matmul exact");
        CHECK(transpose20(A)[0][1] == 3, "transpose exact");
        CHECK(matMul20(A, Matrix20{{1, 2, 3}}).empty(), "matmul shape guard");
        auto sm = softmax20({1, 1, 1});
        CHECK(near(sm[0], 1.0 / 3.0, 1e-12), "softmax uniform");
        CHECK(near(gelu20(0), 0.0, 1e-12), "gelu 0");
        CHECK(near(gelu20(5), 5.0, 1e-5), "gelu large");
        CHECK(gelu20(-5) > -0.01 && gelu20(-5) < 0, "gelu negative tail");
        auto ln = layerNorm20({{1, 2, 3, 4}, {10, 10, 10, 10}});
        double m = std::accumulate(ln[0].begin(), ln[0].end(), 0.0) / 4;
        double var = 0;
        for (double v : ln[0]) var += v * v;
        CHECK(near(m, 0.0, 1e-12) && near(var / 4, 1.0, 1e-4),
              "layernorm moments");
        CHECK(near(ln[1][0], 0.0, 1e-12), "layernorm constant row");
        auto pe = positionalEncoding20(4, 4);
        CHECK(near(pe[0][0], 0, 1e-12) && near(pe[0][1], 1, 1e-12) &&
                  near(pe[0][2], 0, 1e-12) && near(pe[0][3], 1, 1e-12),
              "positional encoding origin");
        CHECK(near(pe[1][0], std::sin(1.0), 1e-12), "positional encoding sin");
        auto w1 = xavier20(4, 4, 9), w2 = xavier20(4, 4, 9);
        CHECK(w1 == w2, "xavier determinism");
    }
    {
        Matrix20 I{{1, 0}, {0, 1}};
        auto att = scaledDotAttention20(I, I, I);
        CHECK(att.valid, "attention valid");
        CHECK(near(att.weights[0][0] + att.weights[0][1], 1.0, 1e-12),
              "attention rows sum");
        CHECK(att.weights[0][0] > 0.6, "attention self focus");
        CHECK(att.output[0][0] > att.output[0][1], "attention output order");
        Matrix20 X{{1, 0}, {0, 1}, {1, 1}};
        auto causal = scaledDotAttention20(X, X, X, true);
        CHECK(near(causal.weights[0][0], 1.0, 1e-12) &&
                  causal.weights[0][1] == 0 && causal.weights[0][2] == 0,
              "causal first row");
        CHECK(causal.weights[1][2] == 0, "causal mask upper");
        CHECK(!scaledDotAttention20(X, Matrix20{{1,0,0},{0,1,0}}, I).valid,
              "attention shape guard");
        CHECK(attentionJson20(att).find("maxWeight") != std::string::npos,
              "attention json");
        CHECK(!attentionExplain20(att).empty(), "attention explain");
    }
    {
        auto mh = initMultiHead20(8, 2, 1);
        CHECK(mh.valid, "multihead init");
        CHECK(!initMultiHead20(8, 3, 1).valid, "multihead divisibility");
        Matrix20 X(5, std::vector<double>(8));
        for (auto& row : X) for (double& v : row) v = gauss();
        auto out = mh.forward(X, true);
        CHECK(out.valid && out.output.size() == 5 &&
                  out.output[0].size() == 8,
              "multihead shape");
        CHECK(out.weights[0][4] < 1e-12, "multihead causal weights");
        double rowSum = std::accumulate(out.weights[3].begin(),
                                        out.weights[3].end(), 0.0);
        CHECK(near(rowSum, 1.0, 1e-9), "multihead weights sum");
    }
    {
        auto block = initTransformerBlock20(8, 2, 16, 1);
        CHECK(block.valid, "transformer init");
        Matrix20 X(6, std::vector<double>(8));
        for (auto& row : X) for (double& v : row) v = gauss();
        auto Y = block.forward(X, true);
        CHECK(Y.size() == 6 && Y[0].size() == 8, "transformer shape");
        bool finite = true;
        for (auto& row : Y) for (double v : row) finite &= std::isfinite(v);
        CHECK(finite, "transformer finite");
        // Causality: changing the last token must not change earlier outputs.
        Matrix20 X2 = X;
        for (double& v : X2[5]) v += 10.0;
        auto Y2 = block.forward(X2, true);
        double maxDiffEarly = 0;
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 8; ++j)
                maxDiffEarly = std::max(maxDiffEarly,
                                        std::abs(Y[i][j] - Y2[i][j]));
        CHECK(maxDiffEarly < 1e-9, "transformer causal invariance");
        double diffLast = std::abs(Y[5][0] - Y2[5][0]);
        CHECK(diffLast > 1e-6, "transformer last token changes");
        auto block2 = initTransformerBlock20(8, 2, 16, 1);
        CHECK(block2.forward(X, true) == Y, "transformer determinism");
        CHECK(block.forward(Matrix20{{1, 2}}).empty(),
              "transformer shape guard");
    }
    {
        Matrix20 X{{0, 0}, {2, 0}, {0, 0}};
        auto pool = attentionPool20(X, {1, 0});
        CHECK(pool.valid && pool.focusIndex == 1, "attention pool focus");
        double sum = std::accumulate(pool.weights.begin(),
                                     pool.weights.end(), 0.0);
        CHECK(near(sum, 1.0, 1e-12), "attention pool weights sum");
        CHECK(pool.pooled[0] > 0.5, "attention pool pooled value");
        auto uniform = attentionPool20(X, {0, 0});
        CHECK(near(uniform.entropy, std::log(3.0), 1e-12),
              "attention pool uniform entropy");
        CHECK(pool.entropy < uniform.entropy, "attention pool entropy order");
    }
    {
        auto gru = initGru20(3, 4, 1);
        CHECK(gru.valid, "gru init");
        auto h0 = gru.step({0, 0, 0}, {0, 0, 0, 0});
        bool zero = true;
        for (double v : h0) zero &= near(v, 0.0, 1e-15);
        CHECK(zero, "gru zero fixed point");
        Matrix20 X(20, std::vector<double>(3));
        for (auto& row : X) for (double& v : row) v = gauss();
        auto H = gru.sequence(X);
        CHECK(H.size() == 20 && H[0].size() == 4, "gru sequence shape");
        bool bounded = true;
        for (auto& row : H) for (double v : row) bounded &= std::abs(v) <= 1.0;
        CHECK(bounded, "gru hidden bounded");
        CHECK(gru.step({1, 2}, {0, 0, 0, 0}).empty(), "gru shape guard");
        auto lstm = initLstm20(3, 4, 1);
        CHECK(lstm.valid && near(lstm.bf[0], 1.0, 1e-12),
              "lstm forget bias");
        auto Hl = lstm.sequence(X);
        CHECK(Hl.size() == 20 && Hl[0].size() == 4, "lstm sequence shape");
        bool boundedL = true;
        for (auto& row : Hl) for (double v : row) boundedL &= std::abs(v) <= 1.0;
        CHECK(boundedL, "lstm hidden bounded");
        auto lstmZero = lstm.sequence(Matrix20(5, std::vector<double>(3, 0.0)));
        CHECK(near(lstmZero.back()[0], 0.0, 1e-15), "lstm zero fixed point");
        // Long memory: constant input settles (successive states converge).
        Matrix20 constX(60, std::vector<double>{0.5, -0.5, 0.25});
        auto Hc = gru.sequence(constX);
        double drift = std::abs(Hc[59][0] - Hc[58][0]);
        CHECK(drift < 0.05, "gru settles on constant input");
    }
    {
        Conv1d20 conv;
        conv.valid = true;
        conv.inChannels = 1; conv.outChannels = 1; conv.kernel = 3;
        conv.dilation = 1;
        conv.weights = {{{0.0, 1.0, 0.0}}};  // identity (centre tap)
        conv.bias = {0.0};
        std::vector<std::vector<double>> x{{1, -2, 3, -4}};
        auto y = conv.forward(x, true, false);
        CHECK(y[0] == x[0], "conv identity");
        auto yr = conv.forward(x, true, true);
        CHECK(yr[0][1] == 0 && yr[0][2] == 3, "conv relu");
        auto yv = conv.forward(x, false, false);
        CHECK(yv[0].size() == 2, "conv valid padding size");
        conv.dilation = 2;
        conv.weights = {{{1.0, 0.0, 0.0}}};  // tap 0, 2 steps back with pad 2
        std::vector<std::vector<double>> impulse{{0, 0, 1, 0, 0, 0, 0}};
        auto yd = conv.forward(impulse, true, false);
        CHECK(yd[0][4] == 1.0, "conv dilation offset");
        double total = std::accumulate(yd[0].begin(), yd[0].end(), 0.0);
        CHECK(near(total, 1.0, 1e-12), "conv dilation preserves impulse");
        auto pooled = maxPool1d20({{1, 5, 2, 4, 3, 0}}, 2);
        CHECK(pooled[0] == std::vector<double>({5, 4, 3}), "maxpool exact");
        auto gap = globalAveragePool20({{1, 2, 3}, {2, 2}});
        CHECK(near(gap[0], 2.0, 1e-12) && near(gap[1], 2.0, 1e-12),
              "global average pool");
        CHECK(receptiveField20(3, 1, 3) == 15, "receptive field wavenet");
        CHECK(receptiveField20(3, 1, 1) == 3, "receptive field single");
        auto init = initConv1d20(2, 4, 3, 2, 1);
        CHECK(init.valid && init.forward({{1, 2, 3}, {4, 5, 6}}).size() == 4,
              "conv init forward");
    }
    {
        // Data on a 2-D manifold embedded in 4-D.
        Matrix20 X;
        for (int i = 0; i < 200; ++i) {
            double a = uni() * 2 - 1, b = uni() * 2 - 1;
            X.push_back({a, b, (a + b) / 2, (a - b) / 2});
        }
        auto ae = trainAutoencoder20(X, 8, 2, 400, 0.01, 1);
        CHECK(ae.valid, "autoencoder valid");
        CHECK(ae.finalMse < ae.initialMse / 5, "autoencoder learns");
        CHECK(ae.finalMse < 0.02, "autoencoder low mse");
        CHECK(ae.encode(X[0]).size() == 2, "autoencoder latent dim");
        CHECK(ae.reconstruct(X[0]).size() == 4, "autoencoder reconstruct dim");
        auto per = ae.perSampleMse(X);
        double meanPer = std::accumulate(per.begin(), per.end(), 0.0) / per.size();
        CHECK(near(meanPer, ae.finalMse, 1e-12), "autoencoder per-sample mean");
        std::vector<double> outlier{3, -3, 3, -3};
        double outMse = ae.perSampleMse({outlier})[0];
        CHECK(outMse > 10 * ae.finalMse, "autoencoder anomaly score");
        CHECK(!trainAutoencoder20({}, 4, 2).valid, "autoencoder empty invalid");
        CHECK(autoencoderJson20(ae).find("finalMse") != std::string::npos,
              "autoencoder json");
        CHECK(!autoencoderExplain20(ae).empty(), "autoencoder explain");
    }

    // ---- Causal ------------------------------------------------------------
    {
        // Confounded DGP: x -> treat, x -> y, true effect 2.
        const int n = 2000;
        std::vector<double> y(n);
        std::vector<int> treat(n);
        Covariates20 X(n, std::vector<double>(1));
        for (int i = 0; i < n; ++i) {
            double x = gauss();
            double p = 1.0 / (1.0 + std::exp(-x));
            treat[i] = uni() < p ? 1 : 0;
            X[i][0] = x;
            y[i] = 2.0 * treat[i] + 3.0 * x + gauss() * 0.5;
        }
        auto naive = naiveEffect20(y, treat);
        CHECK(naive.valid && naive.estimate > 2.8, "naive biased upward");
        auto prop = fitPropensity20(X, treat);
        CHECK(prop.valid, "propensity valid");
        CHECK(prop.auc > 0.65, "propensity auc detects confounding");
        CHECK(prop.coefficients[1] > 0.5, "propensity coef sign/size");
        CHECK(prop.overlapFraction > 0.9, "propensity overlap");
        auto smdBefore = standardisedMeanDiffs20(X, treat);
        auto smdAfter = standardisedMeanDiffs20(X, treat, prop.scores);
        CHECK(std::abs(smdBefore[0]) > 0.5, "smd before large");
        CHECK(std::abs(smdAfter[0]) < std::abs(smdBefore[0]) / 3,
              "smd improves after weighting");
        auto ipw = ipwAte20(y, treat, prop.scores);
        CHECK(ipw.valid && near(ipw.estimate, 2.0, 0.35), "ipw recovers effect");
        auto aipw = aipwAte20(y, treat, X, prop.scores);
        CHECK(aipw.valid && near(aipw.estimate, 2.0, 0.25),
              "aipw recovers effect");
        CHECK(aipw.ciLow < aipw.estimate && aipw.estimate < aipw.ciHigh &&
                  aipw.ciHigh - aipw.ciLow < 0.25,
              "aipw ci sane width");
        CHECK(aipw.standardError > 0 && aipw.standardError < 0.2,
              "aipw se sane");
        auto match = matchingAtt20(y, treat, prop.scores);
        CHECK(match.effect.valid && near(match.effect.estimate, 2.0, 0.4),
              "matching recovers effect");
        CHECK(match.matched == match.effect.nTreated, "matching all matched");
        CHECK(match.meanDistance < 0.05, "matching close pairs");
        auto matchCal = matchingAtt20(y, treat, prop.scores, 0.001);
        CHECK(matchCal.matched < match.matched, "caliper drops matches");
        CHECK(effectJson20(aipw).find("aipw") != std::string::npos,
              "effect json");
        CHECK(!effectExplain20(aipw).empty(), "effect explain");
        CHECK(propensityJson20(prop).find("auc") != std::string::npos,
              "propensity json");
        CHECK(!propensityExplain20(prop).empty(), "propensity explain");
        CHECK(!naiveEffect20({}, {}).valid, "naive empty invalid");
        CHECK(!fitPropensity20(X, std::vector<int>(n, 1)).valid,
              "propensity one-arm invalid");
    }
    {
        // Randomised: propensity AUC ~0.5, naive unbiased.
        const int n = 1000;
        std::vector<double> y(n);
        std::vector<int> treat(n);
        Covariates20 X(n, std::vector<double>(1));
        for (int i = 0; i < n; ++i) {
            X[i][0] = gauss();
            treat[i] = uni() < 0.5 ? 1 : 0;
            y[i] = 1.0 * treat[i] + 2.0 * X[i][0] + gauss() * 0.5;
        }
        auto prop = fitPropensity20(X, treat);
        CHECK(prop.auc > 0.4 && prop.auc < 0.6, "randomised auc ~0.5");
        auto naive = naiveEffect20(y, treat);
        CHECK(near(naive.estimate, 1.0, 0.35), "randomised naive unbiased");
    }
    {
        auto did = diffInDiff20({10, 10, 10}, {14, 14, 14}, {8, 8, 8},
                                {9, 9, 9});
        CHECK(did.valid && near(did.estimate, 3.0, 1e-12), "did exact");
        std::vector<double> tp, tpost, cp, cpost;
        for (int i = 0; i < 200; ++i) {
            tp.push_back(10 + gauss());
            tpost.push_back(15 + gauss());
            cp.push_back(8 + gauss());
            cpost.push_back(10 + gauss());
        }
        auto did2 = diffInDiff20(tp, tpost, cp, cpost);
        CHECK(near(did2.estimate, 3.0, 0.4), "did noisy");
        CHECK(did2.ciLow < 3.0 && did2.ciHigh > 3.0, "did ci covers");
        CHECK(near(preTrendSlopeDiff20({1, 2, 3}, {5, 6, 7}), 0.0, 1e-12),
              "pretrend parallel");
        CHECK(near(preTrendSlopeDiff20({1, 3, 5}, {5, 6, 7}), 1.0, 1e-12),
              "pretrend diverging");
        CHECK(!diffInDiff20({}, {1}, {1}, {1}).valid, "did empty invalid");
    }
    {
        std::vector<double> run, y;
        for (int i = 0; i < 800; ++i) {
            double x = uni() * 2 - 1;
            run.push_back(x);
            y.push_back(1 + 0.5 * x + (x >= 0 ? 2.0 : 0.0) + gauss() * 0.2);
        }
        auto rdd = regressionDiscontinuity20(run, y, 0.0, 0.5);
        CHECK(rdd.effect.valid && near(rdd.effect.estimate, 2.0, 0.3),
              "rdd jump recovered");
        CHECK(near(rdd.slopeLeft, 0.5, 0.3) && near(rdd.slopeRight, 0.5, 0.3),
              "rdd slopes");
        CHECK(rdd.nLeft > 100 && rdd.nRight > 100, "rdd counts");
        auto narrow = regressionDiscontinuity20(run, y, 0.0, 0.1);
        CHECK(narrow.nLeft < rdd.nLeft, "rdd bandwidth counts");
        CHECK(!regressionDiscontinuity20(run, y, 0.0, 0.0).effect.valid,
              "rdd bad bandwidth");
    }
    {
        // IV: z -> d, u confounds d and y, true effect 1.5.
        const int n = 2000;
        std::vector<double> y(n), d(n), z(n);
        for (int i = 0; i < n; ++i) {
            z[i] = gauss();
            double u = gauss();
            d[i] = z[i] + u;
            y[i] = 1.5 * d[i] + 2.0 * u + gauss() * 0.5;
        }
        auto iv = instrumentalVariable20(y, d, z);
        CHECK(iv.valid, "iv valid");
        CHECK(near(iv.estimate, 1.5, 0.2), "iv recovers effect");
        CHECK(iv.firstStageF > 100, "iv strong first stage");
        CHECK(!iv.weakInstrument, "iv not weak");
        CHECK(near(iv.firstStageCoef, 1.0, 0.15), "iv first stage coef");
        CHECK(near(iv.reducedFormCoef, 1.5, 0.2), "iv reduced form");
        CHECK(std::isnan(iv.waldRatio), "iv wald nan for continuous z");
        // Weak instrument.
        std::vector<double> zw(n);
        for (int i = 0; i < n; ++i) zw[i] = gauss() * 0.01;
        auto ivWeak = instrumentalVariable20(y, d, zw);
        CHECK(ivWeak.weakInstrument, "iv weak flagged");
        // Binary instrument Wald.
        std::vector<double> yb(n), db(n), zb(n);
        for (int i = 0; i < n; ++i) {
            zb[i] = uni() < 0.5 ? 1.0 : 0.0;
            double u = gauss();
            db[i] = (uni() < (zb[i] ? 0.8 : 0.2)) ? 1.0 : 0.0;
            yb[i] = 3.0 * db[i] + u + gauss() * 0.3;
        }
        auto ivb = instrumentalVariable20(yb, db, zb);
        CHECK(ivb.valid && near(ivb.waldRatio, 3.0, 0.5), "wald ratio");
        CHECK(near(ivb.estimate, ivb.waldRatio, 0.05),
              "2sls equals wald binary");
        CHECK(ivJson20(iv).find("firstStageF") != std::string::npos, "iv json");
        CHECK(!ivExplain20(iv).empty(), "iv explain");
        CHECK(!instrumentalVariable20({1, 2}, {1, 2}, {1, 2}).valid,
              "iv too small invalid");
    }
    {
        // Synthetic control: treated = 0.6 d0 + 0.4 d1 pre, +5 post.
        const int T = 30, pre = 20;
        std::vector<std::vector<double>> donors(4, std::vector<double>(T));
        for (int d = 0; d < 4; ++d) {
            double level = 10 + 5 * d, phase = d * 1.3;
            for (int t = 0; t < T; ++t)
                donors[d][t] = level + 2 * std::sin(0.3 * t + phase) +
                               0.05 * t * (d + 1) + gauss() * 0.05;
        }
        std::vector<double> treated(T);
        for (int t = 0; t < T; ++t)
            treated[t] = 0.6 * donors[0][t] + 0.4 * donors[1][t] +
                         (t >= pre ? 5.0 : 0.0) + gauss() * 0.05;
        auto sc = syntheticControl20(treated, donors, pre);
        CHECK(sc.valid, "synth valid");
        double wsum = std::accumulate(sc.weights.begin(), sc.weights.end(), 0.0);
        CHECK(near(wsum, 1.0, 1e-9), "synth weights sum to 1");
        bool nonneg = true;
        for (double w : sc.weights) nonneg &= w >= 0;
        CHECK(nonneg, "synth weights nonneg");
        CHECK(sc.weights[0] > 0.4 && sc.weights[1] > 0.2,
              "synth weights recover donors");
        CHECK(near(sc.meanPostGap, 5.0, 0.5), "synth post gap");
        CHECK(sc.preRmspe < 0.3, "synth pre fit good");
        CHECK(sc.rmspeRatio > 5, "synth rmspe ratio large");
        CHECK(sc.gap.size() == std::size_t(T), "synth gap length");
        CHECK(syntheticControlJson20(sc).find("rmspeRatio") !=
                  std::string::npos, "synth json");
        CHECK(!syntheticControlExplain20(sc).empty(), "synth explain");
        CHECK(!syntheticControl20(treated, donors, T).valid,
              "synth bad pre invalid");
    }

    // ---- Session -----------------------------------------------------------
    {
        Session20 session(SR);
        std::vector<float> silence(SR, 0.0f);
        auto r = session.analyze(silence);
        CHECK(r.valid, "session silence valid");
        CHECK(hasIntent(r, "hold-safe"), "session silence hold-safe");
        CHECK(r.recommendedPreset >= 0 && r.recommendedPreset < 4,
              "session preset range");
        auto shortR = session.analyze(std::span<const float>(silence.data(), 100));
        CHECK(!shortR.valid && hasIntent(shortR, "hold-safe"),
              "session short hold-safe");
        auto emptyR = session.analyze({});
        CHECK(!emptyR.valid && hasIntent(emptyR, "hold-safe"),
              "session empty hold-safe");
        CHECK(!session.explain(emptyR).empty(), "session explain invalid");
    }
    {
        Session20 session(SR);
        std::vector<float> tone(SR * 2);
        for (int i = 0; i < SR * 2; ++i)
            tone[i] = 0.5f * std::sin(2 * PI * 440 * i / SR);
        auto r = session.analyze(tone);
        CHECK(r.valid, "session tone valid");
        CHECK(r.frameDb.size() == std::size_t(2 * SR / 512),
              "session frame count");
        CHECK(near(r.peak, 0.5, 0.01), "session peak");
        CHECK(r.attention.valid, "session attention valid");
        double wsum = std::accumulate(r.attention.weights.begin(),
                                      r.attention.weights.end(), 0.0);
        CHECK(near(wsum, 1.0, 1e-9), "session attention weights sum");
        CHECK(r.attention.focusIndex >= 0 &&
                  r.attention.focusIndex < int(r.frameDb.size()),
              "session attention focus range");
        CHECK(r.gruFinalNorm > 0, "session gru norm");
        CHECK(r.convEnergy >= 0, "session conv energy");
        CHECK(r.autoencoder.valid &&
                  r.autoencoder.finalMse <= r.autoencoder.initialMse + 1e-9,
              "session autoencoder improves");
        CHECK(r.anomalyFrame >= 0, "session anomaly frame");
        bool means01 = true;
        for (double m : r.presetPosteriorMeans)
            means01 &= m > 0 && m < 1;
        CHECK(means01 && r.presetPosteriorMeans.size() == 4,
              "session bandit means");
        CHECK(r.mfRecommendations.size() == 4, "session mf recommendations");
        CHECK(r.diagnosticsJson.find("loudEffectAipw") != std::string::npos,
              "session diagnostics json");
        CHECK(!session.explain(r).empty(), "session explain");
        bool preview = true;
        for (auto& i : r.intents) preview &= i.previewOnly;
        CHECK(preview && !r.intents.empty(), "session intents preview-only");
    }
    {
        // Quiet then loud pulses: causal contrast exists, bandit sees pulse.
        Session20 session(SR);
        std::vector<float> sig(SR * 2, 0.0f);
        for (int i = 0; i < SR * 2; ++i) {
            double t = double(i) / SR;
            double amp = (std::fmod(t, 0.5) < 0.25) ? 0.6 : 0.01;
            sig[i] = float(amp * std::sin(2 * PI * 220 * i / SR));
        }
        auto r = session.analyze(sig);
        CHECK(r.valid, "session pulses valid");
        CHECK(r.loudPropensity.valid, "session propensity valid");
        CHECK(r.loudEffectNaive.valid && r.loudEffectIpw.valid &&
                  r.loudEffectAipw.valid,
              "session causal effects valid");
        CHECK(r.loudEffectNaive.nTreated > 0 &&
                  r.loudEffectNaive.nControl > 0,
              "session causal arms populated");
        CHECK(hasIntent(r, "bandit-preset"), "session bandit intent");
        // 4 s cap.
        std::vector<float> longSig(SR * 10, 0.1f);
        auto rl = session.analyze(longSig);
        CHECK(rl.samples == std::size_t(SR * 4), "session 4s cap");
        // Clipping.
        std::vector<float> clip(SR);
        for (int i = 0; i < SR; ++i)
            clip[i] = std::sin(2 * PI * 440 * i / SR) > 0 ? 1.0f : -1.0f;
        auto rc = session.analyze(clip);
        CHECK(hasIntent(rc, "clipping-risk"), "session clipping intent");
    }

    const double secs = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
    std::printf("audio20: %d passed, %d failed (%.2fs)\n", g_pass, g_fail,
                secs);
    return g_fail == 0 ? 0 : 1;
}

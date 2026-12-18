// LUMEN audio16 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio16/*.cpp
//       tests/audio16/main.cpp -o /tmp/audio16_tests
#include "lumen/audio16/audio16.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numeric>
#include <vector>
using namespace lumen::audio16;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 1357911;
static double uni() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 16777216.0;
}
static double gauss() {
    double u1 = std::max(uni(), 1e-12), u2 = uni();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2 * PI * u2);
}
static bool hasIntent(const Session16Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}
static double mse(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) s += (a[i] - b[i]) * (a[i] - b[i]);
    return a.empty() ? 0 : s / double(a.size());
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();

    // ---- Kalman 1D --------------------------------------------------------
    {
        std::vector<double> y(200, 2.0);
        auto r = kalman1d(y, 0.0, 1.0, 0.0, 1.0);
        CHECK(r.valid, "kalman valid");
        CHECK(near(r.filtered.back(), 2.0, 0.02), "kalman converges to DC");
        CHECK(near(r.gains[0], 0.5, 1e-12), "kalman first gain");
        CHECK(r.gains[10] < r.gains[1], "kalman gain decays q=0");
        CHECK(near(r.variances.back(), 1.0 / 201.0, 1e-9),
              "kalman posterior var 1/(n+1)");
        CHECK(!kalman1d({}, 0.1, 1.0).valid, "kalman empty invalid");
        CHECK(!kalman1d(y, 0.1, 0.0).valid, "kalman r=0 invalid");
        CHECK(!kalman1d(y, -1.0, 1.0).valid, "kalman q<0 invalid");
        // Random walk + noise: filter beats raw, true params win likelihood.
        std::vector<double> truth, obs;
        double state = 0;
        for (int i = 0; i < 500; ++i) {
            state += 0.1 * gauss();
            truth.push_back(state);
            obs.push_back(state + 0.5 * gauss());
        }
        auto good = kalman1d(obs, 0.01, 0.25, 0.0, 1.0);
        auto stiff = kalman1d(obs, 1e-8, 0.25, 0.0, 1.0);
        CHECK(mse(good.filtered, truth) < mse(obs, truth),
              "kalman MSE beats raw observations");
        CHECK(good.logLikelihood > stiff.logLikelihood,
              "kalman likelihood prefers true process var");
        CHECK(good.innovationRms > 0.3 && good.innovationRms < 0.9,
              "kalman innovation RMS sane");
        CHECK(explainKalman(good).find("kalman16") != std::string::npos,
              "kalman explain");
        CHECK(good.diagnosticsJson.find("\"valid\":true") != std::string::npos,
              "kalman json");
    }
    // ---- RTS smoother -----------------------------------------------------
    {
        std::vector<double> truth, obs;
        double state = 0;
        for (int i = 0; i < 400; ++i) {
            state += 0.1 * gauss();
            truth.push_back(state);
            obs.push_back(state + 0.5 * gauss());
        }
        auto f = kalman1d(obs, 0.01, 0.25, 0.0, 1.0);
        auto s = rtsSmoother(obs, 0.01, 0.25, 0.0, 1.0);
        CHECK(s.valid && s.smoothed.size() == obs.size(), "rts valid");
        bool varOk = true;
        for (std::size_t i = 0; i < obs.size(); ++i)
            if (s.variances[i] > f.variances[i] + 1e-12) varOk = false;
        CHECK(varOk, "rts variance <= filtered variance everywhere");
        CHECK(near(s.smoothed.back(), f.filtered.back(), 1e-12),
              "rts last = filtered last");
        CHECK(mse(s.smoothed, truth) < mse(f.filtered, truth),
              "rts MSE beats filtered MSE");
        CHECK(!rtsSmoother({}, 0.1, 1.0).valid, "rts empty invalid");
        auto one = rtsSmoother(std::vector<double>{3.0}, 0.1, 1.0, 0.0, 1.0);
        CHECK(one.valid && near(one.smoothed[0], 1.5, 1e-12), "rts n=1");
    }
    // ---- Constant-velocity Kalman -----------------------------------------
    {
        std::vector<double> y;
        for (int i = 0; i < 200; ++i) y.push_back(3.0 + 2.0 * i * 0.1);
        auto r = kalmanConstantVelocity(y, 0.1, 1e-6, 1e-8);
        CHECK(r.valid, "cv kalman valid");
        CHECK(near(r.velocity.back(), 2.0, 1e-3), "cv recovers velocity");
        CHECK(near(r.position.back(), y.back(), 1e-3), "cv recovers position");
        std::vector<double> noisy;
        for (int i = 0; i < 300; ++i)
            noisy.push_back(-1.0 + 0.7 * i * 0.05 + 0.2 * gauss());
        auto rn = kalmanConstantVelocity(noisy, 0.05, 0.01, 0.04);
        CHECK(near(rn.velocity.back(), 0.7, 0.15), "cv noisy velocity");
        CHECK(rn.posVariance.back() < 0.04, "cv pos var below meas var");
        CHECK(!kalmanConstantVelocity(y, 0.0, 1.0, 1.0).valid,
              "cv dt=0 invalid");
    }
    // ---- Holt --------------------------------------------------------------
    {
        std::vector<double> y;
        for (int i = 0; i < 50; ++i) y.push_back(1.0 + 0.3 * i);
        auto r = holtLinear(y, 0.5, 0.5, 5);
        CHECK(r.valid && near(r.trend, 0.3, 1e-6), "holt exact trend");
        CHECK(near(r.forecast[4], 1.0 + 0.3 * 54, 1e-4), "holt forecast");
        CHECK(r.sse < 1e-12, "holt exact line sse ~0");
        std::vector<double> noisy;
        for (int i = 0; i < 100; ++i) noisy.push_back(0.05 * i + gauss());
        auto opt = holtOptimize(noisy, 10);
        auto fixed = holtLinear(noisy, 0.3, 0.1, 10);
        CHECK(opt.valid && opt.sse <= fixed.sse + 1e-9,
              "holt optimize beats fixed params");
        CHECK(opt.alpha > 0 && opt.alpha <= 0.95 && opt.beta >= 0 &&
                  opt.beta <= 0.95,
              "holt optimize params in grid");
        CHECK(opt.forecast.size() == 10, "holt horizon");
        CHECK(!holtLinear(std::vector<double>{1.0}, 0.5, 0.5).valid, "holt n=1 invalid");
        CHECK(!holtLinear(y, 0.0, 0.5).valid, "holt alpha=0 invalid");
    }
    // ---- CUSUM --------------------------------------------------------------
    {
        std::vector<double> step;
        for (int i = 0; i < 50; ++i) step.push_back(0.05 * gauss());
        for (int i = 0; i < 50; ++i) step.push_back(2.0 + 0.05 * gauss());
        auto r = cusumDetect(step);
        CHECK(r.valid && !r.changepoints.empty(), "cusum finds step");
        CHECK(r.changepoints[0] >= 48 && r.changepoints[0] <= 54,
              "cusum step location near 50");
        std::vector<double> flat(100, 1.5);
        auto rf = cusumDetect(flat);
        CHECK(rf.valid && rf.changepoints.empty(), "cusum flat none");
        std::vector<double> noise;
        for (int i = 0; i < 200; ++i) noise.push_back(gauss());
        auto rn = cusumDetect(noise);
        CHECK(rn.changepoints.size() <= 2, "cusum noise few false alarms");
        std::vector<double> down;
        for (int i = 0; i < 50; ++i) down.push_back(3.0 + 0.05 * gauss());
        for (int i = 0; i < 50; ++i) down.push_back(0.05 * gauss());
        auto rd = cusumDetect(down);
        CHECK(!rd.changepoints.empty() && rd.changepoints[0] >= 48 &&
                  rd.changepoints[0] <= 54,
              "cusum downward step");
        CHECK(r.maxStatistic > 2.0, "cusum max statistic exceeds threshold");
        CHECK(explainCusum(r).find("cusum16") != std::string::npos,
              "cusum explain");
        CHECK(!cusumDetect(std::vector<double>{1, 2}).valid, "cusum too short invalid");
    }

    // ---- Robust basics -------------------------------------------------------
    {
        std::vector<double> v = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        CHECK(near(quantile16(v, 0.25), 3.25, 1e-12), "quantile type7 q1");
        CHECK(near(median16(v), 5.5, 1e-12), "median even");
        CHECK(near(quantile16(v, 0.0), 1.0, 1e-12) &&
                  near(quantile16(v, 1.0), 10.0, 1e-12),
              "quantile extremes");
        CHECK(near(mad16(v), 2.5, 1e-12), "mad known");
        std::vector<double> out = {1, 2, 3, 4, 5, 1000};
        CHECK(trimmedMean16(out, 0.2) < 10.0, "trimmed mean resists outlier");
        CHECK(winsorizedMean16(out, 0.2) < 100.0,
              "winsorized mean resists outlier");
        CHECK(near(trimmedMean16(v, 0.0), 5.5, 1e-12), "trimmed p=0 = mean");
        CHECK(median16({}) == 0.0, "median empty 0");
    }
    // ---- Robust lines ---------------------------------------------------------
    {
        std::vector<double> x, y;
        for (int i = 0; i < 40; ++i) {
            x.push_back(i);
            y.push_back(2.0 * i + 1.0 + 0.1 * gauss());
        }
        y[5] += 80;   // gross outliers
        y[23] -= 70;
        y[31] += 90;
        auto ts = theilSen(x, y);
        CHECK(ts.valid && near(ts.slope, 2.0, 0.05), "theil-sen slope robust");
        CHECK(near(ts.intercept, 1.0, 1.0), "theil-sen intercept robust");
        auto hu = huberRegression(x, y);
        CHECK(hu.valid && near(hu.slope, 2.0, 0.1), "huber slope robust");
        auto ra = ransacLine(x, y, 1.0, 500, 42);
        CHECK(ra.valid && near(ra.slope, 2.0, 0.05), "ransac slope robust");
        CHECK(ra.inliers >= 35, "ransac inlier count");
        // OLS comparison would be far off (sanity that test is hard).
        auto ra2 = ransacLine(x, y, 1.0, 500, 42);
        CHECK(ra.slope == ra2.slope, "ransac deterministic");
        std::vector<double> ex, ey;
        for (int i = 0; i < 10; ++i) { ex.push_back(i); ey.push_back(-3.0 * i + 7); }
        auto exact = theilSen(ex, ey);
        CHECK(near(exact.slope, -3.0, 1e-12) &&
                  near(exact.intercept, 7.0, 1e-12),
              "theil-sen exact line");
        CHECK(near(exact.r2, 1.0, 1e-12), "exact line r2=1");
        CHECK(!theilSen(std::vector<double>{1, 1}, std::vector<double>{2, 3}).valid, "theil-sen constant x invalid");
        CHECK(explainRobustLine(ts).find("theil-sen") != std::string::npos,
              "robust explain");
    }
    // ---- Correlations ----------------------------------------------------------
    {
        std::vector<double> x = {1, 2, 3, 4, 5}, y = {2, 4, 6, 8, 10};
        CHECK(near(pearson16(x, y), 1.0, 1e-12), "pearson perfect");
        std::vector<double> yr = {10, 8, 6, 4, 2};
        CHECK(near(pearson16(x, yr), -1.0, 1e-12), "pearson perfect neg");
        std::vector<double> mono = {1, 4, 9, 16, 25};
        CHECK(near(spearman16(x, mono), 1.0, 1e-12), "spearman monotone");
        CHECK(pearson16(x, mono) < 0.99, "pearson nonlinear < 1");
        CHECK(near(kendallTauB16(x, yr), -1.0, 1e-12), "kendall reversed");
        std::vector<double> tx = {1, 1, 2}, ty = {1, 2, 3};
        CHECK(near(kendallTauB16(tx, ty), 2.0 / std::sqrt(6.0), 1e-12),
              "kendall tau-b ties");
        std::vector<double> flat(5, 1.0);
        CHECK(pearson16(x, flat) == 0.0, "pearson constant 0");
    }
    // ---- Bootstrap / permutation ------------------------------------------------
    {
        std::vector<double> y;
        for (int i = 0; i < 100; ++i) y.push_back(5.0 + 2.0 * gauss());
        auto b = bootstrapMeanCi(y, 2000, 777);
        CHECK(b.valid && b.ciLow < 5.0 && b.ciHigh > 5.0,
              "bootstrap CI covers true mean");
        CHECK(b.ciHigh - b.ciLow > 0.4 && b.ciHigh - b.ciLow < 1.4,
              "bootstrap CI width sane");
        CHECK(near(b.standardError, 0.2, 0.06), "bootstrap SE ~ sd/sqrt(n)");
        auto b2 = bootstrapMeanCi(y, 2000, 777);
        CHECK(b.ciLow == b2.ciLow && b.ciHigh == b2.ciHigh,
              "bootstrap deterministic");
        std::vector<double> a, c;
        for (int i = 0; i < 30; ++i) { a.push_back(gauss()); c.push_back(gauss()); }
        auto same = permutationTest(a, c, 2000, 99);
        CHECK(same.valid && same.pValue > 0.01, "permutation same dist ns");
        std::vector<double> hi;
        for (int i = 0; i < 30; ++i) hi.push_back(3.0 + gauss());
        auto diff = permutationTest(hi, c, 2000, 99);
        CHECK(diff.pValue < 0.01, "permutation separated significant");
        CHECK(near(diff.observedDiff,
                   std::accumulate(hi.begin(), hi.end(), 0.0) / 30 -
                       std::accumulate(c.begin(), c.end(), 0.0) / 30,
                   1e-12),
              "permutation observed diff");
        CHECK(!bootstrapMeanCi(std::vector<double>{1.0}).valid, "bootstrap n=1 invalid");
        CHECK(!permutationTest({}, c).valid, "permutation empty invalid");
    }

    // ---- Markov ------------------------------------------------------------------
    {
        std::vector<int> alt;
        for (int i = 0; i < 100; ++i) alt.push_back(i % 2);
        auto r = markovFromSequence(alt, 2);
        CHECK(r.valid && near(r.stationary[0], 0.5, 1e-9) &&
                  near(r.stationary[1], 0.5, 1e-9),
              "markov alternating stationary (periodic ok)");
        CHECK(near(r.entropyRateBits, 0.0, 1e-12),
              "markov deterministic entropy 0");
        CHECK(near(r.transition[0][1], 1.0, 1e-12) &&
                  near(r.counts[0][1], 50.0, 1e-12),
              "markov counts/transition");
        auto known = markovAnalyze({{0.9, 0.1}, {0.5, 0.5}});
        CHECK(near(known.stationary[0], 0.5 / 0.6, 1e-9),
              "markov known stationary");
        CHECK(near(known.meanReturn[0], 1.2, 1e-9), "markov mean return");
        const double h = -(0.5 / 0.6) * (0.9 * std::log2(0.9) +
                                          0.1 * std::log2(0.1)) -
                         (0.1 / 0.6) * (0.5 * std::log2(0.5) +
                                        0.5 * std::log2(0.5));
        CHECK(near(known.entropyRateBits, h, 1e-9), "markov entropy rate");
        auto uni3 = markovAnalyze({{1, 1, 1}, {1, 1, 1}, {1, 1, 1}});
        CHECK(near(uni3.entropyRateBits, std::log2(3.0), 1e-9),
              "markov uniform entropy log2(3)");
        auto smooth = markovFromSequence(std::vector<int>{0, 0, 0, 0}, 3, 0.5);
        double rowSum = 0;
        for (double v : smooth.transition[1]) rowSum += v;
        CHECK(smooth.valid && near(rowSum, 1.0, 1e-12),
              "markov smoothing unseen state row");
        CHECK(!markovFromSequence(std::vector<int>{0, 5}, 2).valid, "markov bad label");
        CHECK(explainMarkov(known).find("markov16") != std::string::npos,
              "markov explain");
    }
    // ---- PageRank ------------------------------------------------------------------
    {
        auto cycle = pageRank({{0, 1, 0}, {0, 0, 1}, {1, 0, 0}});
        CHECK(cycle.valid && near(cycle.rank[0], 1.0 / 3, 1e-9) &&
                  near(cycle.rank[1], 1.0 / 3, 1e-9),
              "pagerank cycle equal");
        // Star: leaves point to centre 0, centre points to leaves.
        auto star = pageRank({{0, 1, 1, 1}, {1, 0, 0, 0},
                              {1, 0, 0, 0}, {1, 0, 0, 0}});
        CHECK(star.rank[0] > star.rank[1], "pagerank centre highest");
        double sum = std::accumulate(star.rank.begin(), star.rank.end(), 0.0);
        CHECK(near(sum, 1.0, 1e-9), "pagerank sums to 1");
        auto dangling = pageRank({{0, 1}, {0, 0}});
        double dsum = std::accumulate(dangling.rank.begin(),
                                      dangling.rank.end(), 0.0);
        CHECK(dangling.valid && near(dsum, 1.0, 1e-9) &&
                  dangling.rank[1] > dangling.rank[0],
              "pagerank dangling node");
        CHECK(!pageRank({{0, 1}}, 0.85).valid, "pagerank non-square invalid");
    }
    // ---- Dijkstra / MST --------------------------------------------------------------
    {
        Matrix16 w = {{0, 1, 4, 0}, {1, 0, 2, 5}, {4, 2, 0, 1}, {0, 5, 1, 0}};
        auto d = dijkstra(w, 0);
        CHECK(d.valid && near(d.distance[3], 4.0, 1e-12), "dijkstra distance");
        auto path = dijkstraPath(d, 3);
        CHECK(path == std::vector<int>({0, 1, 2, 3}), "dijkstra path");
        Matrix16 disc = {{0, 1, 0}, {1, 0, 0}, {0, 0, 0}};
        auto dd = dijkstra(disc, 0);
        CHECK(std::isinf(dd.distance[2]) && dijkstraPath(dd, 2).empty(),
              "dijkstra unreachable");
        CHECK(dijkstraPath(d, 0) == std::vector<int>({0}), "dijkstra self path");
        auto mst = kruskalMst(w);
        CHECK(mst.valid && mst.edges.size() == 3 &&
                  near(mst.totalWeight, 4.0, 1e-12) && mst.components == 1,
              "kruskal known MST weight 1+2+1");
        auto mstDisc = kruskalMst(disc);
        CHECK(mstDisc.edges.size() == 1 && mstDisc.components == 2,
              "kruskal forest components");
        CHECK(!dijkstra(w, 9).valid, "dijkstra bad source");
    }
    // ---- Laplacian ---------------------------------------------------------------------
    {
        Matrix16 path = {{0, 1, 0}, {1, 0, 1}, {0, 1, 0}};
        auto lp = graphLaplacian(path);
        CHECK(lp.valid && near(lp.eigenvalues[0], 0.0, 1e-9) &&
                  near(lp.eigenvalues[1], 1.0, 1e-9) &&
                  near(lp.eigenvalues[2], 3.0, 1e-9),
              "laplacian P3 spectrum 0,1,3");
        CHECK(lp.components == 1 && near(lp.fiedlerValue, 1.0, 1e-9),
              "laplacian fiedler");
        double fsum = std::accumulate(lp.fiedlerVector.begin(),
                                      lp.fiedlerVector.end(), 0.0);
        double fnorm = 0;
        for (double v : lp.fiedlerVector) fnorm += v * v;
        CHECK(near(fsum, 0.0, 1e-9) && near(fnorm, 1.0, 1e-9),
              "fiedler vector orthogonal to ones, unit norm");
        Matrix16 k4(4, std::vector<double>(4, 1.0));
        for (int i = 0; i < 4; ++i) k4[i][i] = 0;
        auto lk = graphLaplacian(k4);
        CHECK(near(lk.fiedlerValue, 4.0, 1e-8) &&
                  near(lk.eigenvalues[3], 4.0, 1e-8),
              "laplacian K4 spectrum 0,4,4,4");
        Matrix16 two = {{0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 1}, {0, 0, 1, 0}};
        auto lt = graphLaplacian(two);
        CHECK(lt.components == 2 && near(lt.fiedlerValue, 0.0, 1e-9),
              "laplacian disconnected components");
    }

    // ---- Projections ----------------------------------------------------------------------
    {
        auto p = projectSimplex(std::vector<double>{0.2, 0.2, 0.2}, 1.0);
        CHECK(near(p[0], 1.0 / 3, 1e-12) && near(p[2], 1.0 / 3, 1e-12),
              "simplex projection uniform");
        auto p2 = projectSimplex(std::vector<double>{2, -1, 0.5}, 1.0);
        CHECK(near(p2[0], 1.0, 1e-12) && p2[1] == 0 && p2[2] == 0,
              "simplex projection corner");
        std::vector<double> rnd;
        for (int i = 0; i < 20; ++i) rnd.push_back(gauss());
        auto pr = projectSimplex(rnd, 2.5);
        double s = std::accumulate(pr.begin(), pr.end(), 0.0);
        bool nonneg = true;
        for (double v : pr) if (v < 0) nonneg = false;
        CHECK(near(s, 2.5, 1e-9) && nonneg, "simplex projection sum/nonneg");
        auto pr2 = projectSimplex(pr, 2.5);
        CHECK(mse(pr, pr2) < 1e-24, "simplex projection idempotent");
        auto bx = projectBox(std::vector<double>{-5, 0.5, 9}, 0.0, 1.0);
        CHECK(bx[0] == 0 && bx[1] == 0.5 && bx[2] == 1, "box projection");
    }
    // ---- Lasso / NNLS ------------------------------------------------------------------------
    {
        Matrix16 ident = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        auto l = lassoFista(ident, std::vector<double>{3, -0.1, 0.5}, 0.2);
        CHECK(l.valid && near(l.coefficients[0], 2.8, 1e-6) &&
                  near(l.coefficients[1], 0.0, 1e-9) &&
                  near(l.coefficients[2], 0.3, 1e-6),
              "lasso identity = soft threshold");
        auto l0 = lassoFista(ident, std::vector<double>{3, -0.1, 0.5}, 0.0);
        CHECK(near(l0.coefficients[1], -0.1, 1e-6) && l0.residualNorm < 1e-6,
              "lasso lambda=0 recovers LS");
        auto lbig = lassoFista(ident, std::vector<double>{3, -0.1, 0.5}, 10.0);
        CHECK(near(lbig.coefficients[0], 0.0, 1e-12), "lasso huge lambda zero");
        // Sparse recovery: b = A x_true with 2 of 8 active.
        Matrix16 a(40, std::vector<double>(8));
        for (auto& row : a) for (double& v : row) v = gauss();
        std::vector<double> xt = {0, 2, 0, 0, -1.5, 0, 0, 0};
        std::vector<double> b(40, 0.0);
        for (int i = 0; i < 40; ++i)
            for (int j = 0; j < 8; ++j) b[i] += a[i][j] * xt[j];
        auto ls = lassoFista(a, b, 0.05, 3000);
        CHECK(ls.valid && near(ls.coefficients[1], 2.0, 0.15) &&
                  near(ls.coefficients[4], -1.5, 0.15),
              "lasso sparse recovery actives");
        CHECK(std::abs(ls.coefficients[0]) < 0.1 &&
                  std::abs(ls.coefficients[7]) < 0.1,
              "lasso sparse recovery zeros");
        auto nn = nnls(ident, std::vector<double>{1, -2, 3});
        CHECK(nn.valid && near(nn.coefficients[0], 1, 1e-9) &&
                  nn.coefficients[1] == 0 && near(nn.coefficients[2], 3, 1e-9) &&
                  near(nn.residualNorm, 2.0, 1e-9),
              "nnls identity clips negatives");
        // KKT check on a random problem.
        Matrix16 a2(30, std::vector<double>(6));
        for (auto& row : a2) for (double& v : row) v = gauss();
        std::vector<double> b2(30);
        for (double& v : b2) v = gauss();
        auto nn2 = nnls(a2, b2);
        bool kkt = nn2.valid;
        for (int j = 0; j < 6; ++j) {
            double grad = 0;
            for (int i = 0; i < 30; ++i) {
                double ax = 0;
                for (int k = 0; k < 6; ++k) ax += a2[i][k] * nn2.coefficients[k];
                grad += a2[i][j] * (ax - b2[i]);
            }
            if (nn2.coefficients[j] < -1e-12 || grad < -1e-6 ||
                std::abs(nn2.coefficients[j] * grad) > 1e-6)
                kkt = false;
        }
        CHECK(kkt, "nnls KKT conditions");
        CHECK(!nnls({}, {}).valid && !lassoFista({}, {}, 1).valid,
              "lasso/nnls empty invalid");
    }
    // ---- Isotonic --------------------------------------------------------------------------------
    {
        auto iso = isotonicRegression(std::vector<double>{1, 3, 2, 4});
        CHECK(iso.valid && near(iso.fitted[1], 2.5, 1e-12) &&
                  near(iso.fitted[2], 2.5, 1e-12) && iso.blocks == 3,
              "isotonic PAVA pooling");
        auto mono = isotonicRegression(std::vector<double>{1, 2, 3, 4});
        CHECK(mono.blocks == 4 && near(mono.sse, 0.0, 1e-12),
              "isotonic monotone unchanged");
        auto dec = isotonicRegression(std::vector<double>{4, 1, 3}, {}, false);
        CHECK(dec.fitted[0] >= dec.fitted[1] && dec.fitted[1] >= dec.fitted[2],
              "isotonic decreasing");
        std::vector<double> noisy;
        for (int i = 0; i < 100; ++i) noisy.push_back(0.1 * i + gauss());
        auto fit = isotonicRegression(noisy);
        bool nondec = true;
        for (std::size_t i = 1; i < fit.fitted.size(); ++i)
            if (fit.fitted[i] < fit.fitted[i - 1] - 1e-12) nondec = false;
        const double mean = std::accumulate(noisy.begin(), noisy.end(), 0.0) / 100;
        double constSse = 0;
        for (double v : noisy) constSse += (v - mean) * (v - mean);
        CHECK(nondec && fit.sse < constSse, "isotonic monotone, beats constant");
        auto w = isotonicRegression(std::vector<double>{0, 10},
                                    std::vector<double>{3, 1}, false);
        CHECK(near(w.fitted[0], 2.5, 1e-12), "isotonic weighted pool");
        CHECK(!isotonicRegression({}).valid, "isotonic empty invalid");
    }
    // ---- Water filling ------------------------------------------------------------------------------
    {
        auto eq = waterFilling(std::vector<double>{1, 1, 1, 1}, 4.0);
        CHECK(eq.valid && near(eq.allocation[0], 1.0, 1e-9) &&
                  near(eq.used, 4.0, 1e-9),
              "waterfilling equal gains equal split");
        auto capped = waterFilling(std::vector<double>{10, 1, 1}, 3.0,
                                   std::vector<double>{0.5, 10, 10});
        CHECK(near(capped.allocation[0], 0.5, 1e-9) &&
                  near(capped.used, 3.0, 1e-9),
              "waterfilling cap respected, budget used");
        auto skewed = waterFilling(std::vector<double>{100, 1}, 2.0);
        CHECK(skewed.allocation[0] > skewed.allocation[1],
              "waterfilling higher gain more allocation");
        // KKT: marginal utility g/(1+g x) equal on interior channels.
        auto kkt = waterFilling(std::vector<double>{5, 2, 1, 0.5}, 3.0);
        double m0 = 5.0 / (1 + 5 * kkt.allocation[0]);
        bool kktOk = true;
        const double gains[4] = {5, 2, 1, 0.5};
        for (int i = 0; i < 4; ++i)
            if (kkt.allocation[i] > 1e-9 &&
                !near(gains[i] / (1 + gains[i] * kkt.allocation[i]), m0, 1e-6))
                kktOk = false;
        CHECK(kktOk, "waterfilling KKT equal marginal utility");
        double eqObj = 0;
        for (double g : gains) eqObj += std::log1p(g * 0.75);
        CHECK(kkt.objective >= eqObj - 1e-12,
              "waterfilling objective beats equal split");
        auto zero = waterFilling(std::vector<double>{0, 1}, 1.0);
        CHECK(zero.allocation[0] == 0 && near(zero.allocation[1], 1.0, 1e-9),
              "waterfilling zero gain gets nothing");
        auto sat = waterFilling(std::vector<double>{1, 1}, 100.0,
                                std::vector<double>{1, 2});
        CHECK(near(sat.used, 3.0, 1e-12), "waterfilling saturated caps");
        CHECK(explainWaterFilling(eq).find("waterfilling16") !=
                  std::string::npos,
              "waterfilling explain");
        CHECK(!waterFilling({}, 1.0).valid, "waterfilling empty invalid");
    }
    // ---- Nelder-Mead / golden --------------------------------------------------------------------------
    {
        auto quad = nelderMead(
            [](const std::vector<double>& x) {
                return (x[0] - 1) * (x[0] - 1) + 4 * (x[1] + 2) * (x[1] + 2);
            },
            std::vector<double>{0, 0}, 0.5, 2000, 1e-10);
        CHECK(quad.valid && near(quad.x[0], 1.0, 1e-5) &&
                  near(quad.x[1], -2.0, 1e-5) && quad.value < 1e-9,
              "nelder-mead quadratic minimum");
        auto rosen = nelderMead(
            [](const std::vector<double>& x) {
                const double a = 1 - x[0], b = x[1] - x[0] * x[0];
                return a * a + 100 * b * b;
            },
            std::vector<double>{-1, 1}, 0.5, 5000, 1e-10);
        CHECK(rosen.valid && near(rosen.x[0], 1.0, 1e-3) &&
                  near(rosen.x[1], 1.0, 1e-3) && rosen.value < 1e-6,
              "nelder-mead Rosenbrock minimum");
        auto g = goldenSectionMin([](double x) { return (x - 2) * (x - 2) + 1; },
                                  0.0, 5.0);
        CHECK(g.valid && near(g.x, 2.0, 1e-7) && near(g.value, 1.0, 1e-9),
              "golden section quadratic");
        auto gs = goldenSectionMin([](double x) { return std::sin(x); },
                                   3.0, 6.0);
        CHECK(near(gs.x, 1.5 * PI, 1e-6) && near(gs.value, -1.0, 1e-9),
              "golden section sine minimum");
        CHECK(!goldenSectionMin([](double x) { return x; }, 2.0, 1.0).valid,
              "golden bad interval invalid");
    }

    // ---- Session ------------------------------------------------------------------------------------------
    {
        const int sr = 44100;
        Session16 session(sr);
        auto empty = session.analyze({});
        CHECK(!empty.valid && hasIntent(empty, "hold-safe"),
              "session empty hold-safe");
        std::vector<float> silence(sr, 0.0f);
        auto sil = session.analyze(silence);
        CHECK(sil.valid && hasIntent(sil, "hold-safe"), "session silence");
        CHECK(sil.intents.front().kind == "hold-safe",
              "session hold-safe ranked first");
        // Rising amplitude: trend + level-rising.
        std::vector<float> rising(sr * 2);
        for (std::size_t i = 0; i < rising.size(); ++i) {
            const double amp = 0.02 + 0.6 * double(i) / rising.size();
            rising[i] = float(amp * std::sin(2 * PI * 220 * double(i) / sr));
        }
        auto rise = session.analyze(rising);
        CHECK(rise.valid && rise.trendDbPerSec > 1.5, "session rising trend");
        CHECK(hasIntent(rise, "level-rising"), "session level-rising intent");
        CHECK(rise.smoothedDb.size() == rise.frameDb.size() &&
                  !rise.frameDb.empty(),
              "session smoothed frames");
        CHECK(rise.allocation.valid && rise.allocation.used <= 8.0 + 1e-9,
              "session allocation within budget");
        bool capsOk = true;
        for (double v : rise.allocation.allocation)
            if (v < 0 || v > 2.0 + 1e-12) capsOk = false;
        CHECK(capsOk && rise.allocation.allocation.size() == 8,
              "session allocation caps");
        CHECK(rise.allocation.allocation[7] >= rise.allocation.allocation[0],
              "session allocation favours louder segment");
        double statSum = std::accumulate(rise.dynamics.stationary.begin(),
                                         rise.dynamics.stationary.end(), 0.0);
        CHECK(rise.dynamics.valid && near(statSum, 1.0, 1e-9),
              "session dynamics stationary sums to 1");
        // Step amplitude: section change.
        std::vector<float> step(sr * 2);
        for (std::size_t i = 0; i < step.size(); ++i) {
            const double amp = i < step.size() / 2 ? 0.03 : 0.6;
            step[i] = float(amp * std::sin(2 * PI * 330 * double(i) / sr));
        }
        auto st = session.analyze(step);
        CHECK(!st.changepointSec.empty(), "session step changepoint");
        CHECK(st.changepointSec[0] > 0.7 && st.changepointSec[0] < 1.4,
              "session changepoint near 1 s");
        CHECK(hasIntent(st, "section-change"), "session section-change intent");
        // Clipping + steady tone.
        std::vector<float> clip(sr);
        for (std::size_t i = 0; i < clip.size(); ++i)
            clip[i] = float(std::sin(2 * PI * 440 * double(i) / sr));
        auto cl = session.analyze(clip);
        CHECK(hasIntent(cl, "clipping-risk"), "session clipping intent");
        CHECK(session.explain(rise).find("session16") != std::string::npos,
              "session explain");
        CHECK(rise.diagnosticsJson.find("\"valid\":true") != std::string::npos,
              "session json");
        bool preview = true;
        for (const auto& i : rise.intents) if (!i.previewOnly) preview = false;
        CHECK(preview, "session intents preview-only");
    }

    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
    std::printf("audio16: %d passed, %d failed (%.1f ms)\n", g_pass, g_fail, ms);
    return g_fail ? 1 : 0;
}

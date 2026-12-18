// LUMEN audio21 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio21/*.cpp
//       tests/audio21/main.cpp -o /tmp/audio21_tests
#include "lumen/audio21/audio21.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <set>
#include <vector>
using namespace lumen::audio21;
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
static bool hasIntent(const Session21Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();

    // ---- VAE ---------------------------------------------------------------
    {
        CHECK(near(klGaussian21({0, 0}, {0, 0}), 0.0, 1e-12), "kl zero");
        CHECK(near(klGaussian21({1.0}, {0.0}), 0.5, 1e-12), "kl mu");
        CHECK(near(klGaussian21({0.0}, {std::log(4.0)}),
                   -0.5 * (1 + std::log(4.0) - 4), 1e-12), "kl var");
        CHECK(std::isnan(klGaussian21({0}, {0, 0})), "kl mismatch nan");
        CHECK(klGaussian21({0.3, -0.7}, {0.2, -0.4}) > 0, "kl positive");

        // 1-D manifold embedded in 3-D.
        Matrix21 data;
        for (int i = 0; i < 80; ++i) {
            double a = -2.0 + 4.0 * i / 79.0;
            data.push_back({a, 0.5 * a, std::sin(a)});
        }
        auto vae = trainVae21(data, 1, 12, 400, 0.01, 0.1, 7);
        CHECK(vae.valid, "vae valid");
        CHECK(vae.lossHistory.size() == 400, "vae history size");
        CHECK(vae.reconHistory.back() < vae.reconHistory.front(),
              "vae recon decreases");
        CHECK(vae.reconHistory.back() < 0.1, "vae recon small on manifold");
        CHECK(vae.lossHistory.back() < vae.lossHistory.front(),
              "vae loss decreases");
        CHECK(vae.klHistory.back() >= 0, "vae kl nonnegative");
        auto enc = vae.encode(data[40]);
        CHECK(enc.valid && enc.mu.size() == 1 && enc.logVar.size() == 1,
              "vae encode shape");
        CHECK(vae.decode(enc.mu).size() == 3, "vae decode shape");
        CHECK(vae.reconstruct(data[40]).size() == 3, "vae reconstruct shape");
        CHECK(vae.reconMse(data[40]) < 0.1, "vae point recon");
        CHECK(vae.kl(data[40]) >= 0, "vae point kl");
        auto prior = vae.samplePrior(3);
        CHECK(prior.size() == 3, "vae prior sample shape");
        bool finite = true;
        for (double v : prior) finite &= std::isfinite(v);
        CHECK(finite, "vae prior finite");
        CHECK(vae.samplePrior(3) == prior, "vae prior deterministic");
        CHECK(vae.samplePosterior(data[0], 5).size() == 3, "vae posterior");
        CHECK(!vae.encode({1, 2}).valid, "vae encode bad dim");
        CHECK(std::isnan(vae.reconMse({1, 2})), "vae recon bad dim nan");
        CHECK(vaeJson21(vae).find("finalKl") != std::string::npos, "vae json");
        CHECK(!vaeExplain21(vae).empty(), "vae explain");
        CHECK(!trainVae21({}, 1).valid, "vae empty invalid");
        CHECK(!trainVae21({{1, 2}, {3}}, 1).valid, "vae ragged invalid");
    }

    // ---- Diffusion -----------------------------------------------------------
    {
        auto lin = linearSchedule21(100);
        CHECK(lin.valid && lin.steps() == 100, "linear schedule");
        CHECK(near(lin.betas.front(), 1e-4, 1e-12), "linear beta start");
        CHECK(near(lin.betas.back(), 0.02, 1e-12), "linear beta end");
        bool decreasing = true;
        for (int i = 1; i < 100; ++i)
            decreasing &= lin.alphaBars[i] < lin.alphaBars[i - 1];
        CHECK(decreasing, "alphaBar decreasing");
        CHECK(lin.alphaBars.back() > 0.2 && lin.alphaBars.back() < 0.6,
              "alphaBar final range");
        CHECK(logSnr21(lin, 0) > logSnr21(lin, 99), "logSnr decreasing");
        CHECK(std::isnan(logSnr21(lin, 100)), "logSnr oob nan");
        auto cosSch = cosineSchedule21(100);
        CHECK(cosSch.valid, "cosine schedule valid");
        CHECK(cosSch.alphaBars.back() < 0.01, "cosine alphaBar -> 0");
        CHECK(!linearSchedule21(0).valid, "schedule zero invalid");

        Vec21 x0{1.0, -2.0}, eps{0.5, 0.25};
        auto xt = qSample21(x0, 10, eps, lin);
        double ab = lin.alphaBars[10];
        CHECK(near(xt[0], std::sqrt(ab) + std::sqrt(1 - ab) * 0.5, 1e-12),
              "qSample formula");
        auto back = predictX0FromEps21(xt, 10, eps, lin);
        CHECK(near(back[0], x0[0], 1e-9) && near(back[1], x0[1], 1e-9),
              "predictX0 inverts qSample");
        CHECK(diffusionPosteriorMean21(xt, x0, 0, lin) == x0,
              "posterior mean t0");
        CHECK(diffusionPosteriorVar21(0, lin) == 0.0, "posterior var t0");
        double pv = diffusionPosteriorVar21(10, lin);
        CHECK(pv > 0 && pv < lin.betas[10], "posterior var range");
        auto pm = diffusionPosteriorMean21(xt, x0, 10, lin);
        CHECK(pm.size() == 2 && std::isfinite(pm[0]), "posterior mean finite");
        auto ddim0 = ddimStep21(xt, 10, -1, eps, lin);
        CHECK(near(ddim0[0], x0[0], 1e-9), "ddim to -1 gives x0");
        auto ddim5 = ddimStep21(xt, 10, 5, eps, lin);
        double ab5 = lin.alphaBars[5];
        CHECK(near(ddim5[0], std::sqrt(ab5) * x0[0] +
                                 std::sqrt(1 - ab5) * eps[0], 1e-9),
              "ddim step formula");
        CHECK(ddimStep21(xt, 5, 10, eps, lin).empty(), "ddim backwards empty");
        CHECK(qSample21(x0, 10, {1.0}, lin).empty(), "qSample mismatch empty");
        CHECK(diffusionJson21(lin).find("steps") != std::string::npos,
              "diffusion json");
        CHECK(!diffusionExplain21(lin).empty(), "diffusion explain");

        // Exact mixture score / Langevin.
        auto single = makeMixture21({1.0}, {{0.0, 0.0}}, {{1.0, 4.0}});
        CHECK(single.valid, "mixture valid");
        auto sc0 = mixtureScore21(single, {0, 0});
        CHECK(near(sc0[0], 0, 1e-12) && near(sc0[1], 0, 1e-12),
              "score zero at mean");
        auto sc1 = mixtureScore21(single, {1.0, 2.0});
        CHECK(near(sc1[0], -1.0, 1e-12) && near(sc1[1], -0.5, 1e-12),
              "score gaussian formula");
        CHECK(mixtureLogDensity21(single, {0, 0}) >
                  mixtureLogDensity21(single, {3, 0}),
              "logdensity peak");
        CHECK(near(mixtureLogDensity21(single, {0, 0}),
                   -std::log(2 * PI) - 0.5 * std::log(4.0), 1e-9),
              "logdensity exact");
        CHECK(!makeMixture21({1.0}, {{0.0}}, {{-1.0}}).valid,
              "mixture bad var invalid");
        auto bimodal = makeMixture21({0.5, 0.5}, {{-2.0}, {2.0}},
                                     {{0.25}, {0.25}});
        int nearMode = 0, posMode = 0;
        for (int i = 0; i < 60; ++i) {
            auto s = langevinSample21(bimodal, {0.0}, 300, 0.05,
                                      std::uint64_t(100 + i));
            if (std::abs(s[0]) > 1.0) nearMode++;
            if (s[0] > 1.0) posMode++;
        }
        CHECK(nearMode > 50, "langevin finds modes");
        CHECK(posMode > 15 && posMode < 45, "langevin both modes");
        CHECK(langevinSample21(bimodal, {0.0}, 10, 0.05, 9) ==
                  langevinSample21(bimodal, {0.0}, 10, 0.05, 9),
              "langevin deterministic");
        CHECK(langevinSample21(bimodal, {0, 0}, 10, 0.05).empty(),
              "langevin bad dim empty");
    }

    // ---- Flow + VQ -------------------------------------------------------------
    {
        auto flow = makeFlow21(3, 4, 11);
        CHECK(flow.valid && flow.nllHistory.empty(), "flow untrained init");
        Vec21 x{0.4, -1.2, 2.0};
        auto fw = flow.forward(x);
        CHECK(fw.valid && fw.y.size() == 3, "flow forward");
        auto inv = flow.inverse(fw.y);
        CHECK(near(inv[0], x[0], 1e-9) && near(inv[1], x[1], 1e-9) &&
                  near(inv[2], x[2], 1e-9), "flow roundtrip");
        CHECK(std::isfinite(flow.logDensity(x)), "flow logdensity finite");
        CHECK(flow.sample(4).size() == 3, "flow sample shape");
        CHECK(flow.sample(4) == flow.sample(4), "flow sample deterministic");
        CHECK(!makeFlow21(1).valid, "flow dim1 invalid");
        CHECK(std::isnan(flow.logDensity({1, 2})), "flow bad dim nan");

        // Change-of-variables check against a numeric Jacobian (dim 2).
        auto flow2 = makeFlow21(2, 3, 5);
        Vec21 p{0.3, -0.7};
        double h = 1e-6;
        auto fx1 = flow2.forward({p[0] + h, p[1]}).y;
        auto fx0 = flow2.forward({p[0] - h, p[1]}).y;
        auto fy1 = flow2.forward({p[0], p[1] + h}).y;
        auto fy0 = flow2.forward({p[0], p[1] - h}).y;
        double j00 = (fx1[0] - fx0[0]) / (2 * h);
        double j10 = (fx1[1] - fx0[1]) / (2 * h);
        double j01 = (fy1[0] - fy0[0]) / (2 * h);
        double j11 = (fy1[1] - fy0[1]) / (2 * h);
        double det = j00 * j11 - j01 * j10;
        CHECK(near(std::log(std::abs(det)), flow2.forward(p).logDet, 1e-4),
              "flow logdet matches numeric jacobian");

        // Train on correlated data: NLL must improve.
        Matrix21 corr;
        for (int i = 0; i < 120; ++i) {
            double a = gauss();
            corr.push_back({a, 0.8 * a + 0.3 * gauss()});
        }
        auto trained = trainFlow21(corr, 4, 120, 0.02, 3);
        CHECK(trained.valid, "flow trained valid");
        CHECK(trained.nllHistory.size() == 120, "flow history");
        CHECK(trained.nllHistory.back() < trained.nllHistory.front() - 0.05,
              "flow nll improves");
        CHECK(flowJson21(trained).find("finalNll") != std::string::npos,
              "flow json");
        CHECK(!flowExplain21(trained).empty(), "flow explain");

        // VQ on three clusters.
        Matrix21 pts;
        std::vector<Vec21> centers{{-3, 0}, {0, 3}, {3, 0}};
        for (auto& c : centers)
            for (int i = 0; i < 40; ++i)
                pts.push_back({c[0] + 0.1 * gauss(), c[1] + 0.1 * gauss()});
        auto vq = vectorQuantize21(pts, 3, 100, 9);
        CHECK(vq.valid && vq.codebook.size() == 3, "vq valid");
        CHECK(vq.distortion < 0.05, "vq distortion small");
        CHECK(vq.perplexity > 2.7 && vq.perplexity <= 3.0, "vq perplexity");
        int usageSum = std::accumulate(vq.usage.begin(), vq.usage.end(), 0);
        CHECK(usageSum == 120, "vq usage sum");
        CHECK(vq.assignments.size() == 120 && vq.quantized.size() == 120,
              "vq shapes");
        bool quantOk = true;
        for (std::size_t i = 0; i < pts.size(); ++i)
            quantOk &= vq.quantized[i] == vq.codebook[vq.assignments[i]];
        CHECK(quantOk, "vq quantized = codebook[assignment]");
        CHECK(near(vq.commitmentLoss, vq.distortion, 1e-12),
              "vq commitment = distortion");
        int enc = vqEncode21(vq.codebook, {-3.0, 0.0});
        CHECK(enc >= 0 && near(vq.codebook[enc][0], -3.0, 0.2),
              "vq encode nearest centre");
        CHECK(vqEncode21(vq.codebook, {1, 2, 3}) == -1, "vq encode bad dim");
        CHECK(!vectorQuantize21(pts, 200).valid, "vq k>n invalid");
        CHECK(vqJson21(vq).find("perplexity") != std::string::npos, "vq json");
        CHECK(!vqExplain21(vq).empty(), "vq explain");
    }

    // ---- Kernels + GP ------------------------------------------------------------
    {
        KernelSpec21 rbf;
        rbf.lengthScale = 0.5; rbf.signalVar = 2.0;
        CHECK(near(kernel21({1, 2}, {1, 2}, rbf), 2.0, 1e-12), "rbf self");
        CHECK(near(kernel21({0.0}, {1.0}, rbf),
                   kernel21({1.0}, {0.0}, rbf), 1e-12), "kernel symmetric");
        CHECK(kernel21({0.0}, {0.1}, rbf) > kernel21({0.0}, {2.0}, rbf),
              "rbf decays");
        KernelSpec21 m32; m32.kind = Kernel21::Matern32;
        KernelSpec21 m52; m52.kind = Kernel21::Matern52;
        CHECK(near(kernel21({0.0}, {0.0}, m32), 1.0, 1e-12), "matern32 self");
        CHECK(near(kernel21({0.0}, {0.0}, m52), 1.0, 1e-12), "matern52 self");
        CHECK(kernel21({0.0}, {1.0}, m32) > 0 &&
                  kernel21({0.0}, {1.0}, m32) < 1, "matern32 range");
        KernelSpec21 per; per.kind = Kernel21::Periodic; per.period = 2.0;
        per.lengthScale = 1.0;
        CHECK(near(kernel21({0.0}, {2.0}, per), 1.0, 1e-9),
              "periodic full period");
        CHECK(kernel21({0.0}, {1.0}, per) < 0.2, "periodic half period low");
        KernelSpec21 rq; rq.kind = Kernel21::RationalQuadratic; rq.alpha = 1.0;
        CHECK(near(kernel21({0.0}, {0.0}, rq), 1.0, 1e-12), "rq self");
        CHECK(kernel21({0.0}, {3.0}, rq) > kernel21({0.0}, {3.0}, rbf) / 2,
              "rq heavier tail");
        KernelSpec21 lin; lin.kind = Kernel21::Linear; lin.signalVar = 1.0;
        CHECK(near(kernel21({1, 2}, {3, 4}, lin), 11.0, 1e-12), "linear dot");
        CHECK(std::isnan(kernel21({1}, {1, 2}, rbf)), "kernel mismatch nan");
        auto km = kernelMatrix21({{0.0}, {1.0}}, {{0.0}, {1.0}, {2.0}}, rbf);
        CHECK(km.size() == 2 && km[0].size() == 3, "kernel matrix shape");

        Matrix21 xs;
        Vec21 ys;
        for (int i = 0; i <= 20; ++i) {
            double x = i / 20.0 * 2 * PI;
            xs.push_back({x});
            ys.push_back(std::sin(x));
        }
        KernelSpec21 spec; spec.lengthScale = 1.0; spec.signalVar = 1.0;
        auto gp = fitGp21(xs, ys, spec, 1e-6);
        CHECK(gp.valid, "gp valid");
        auto atTrain = gp.predict(xs[5]);
        CHECK(near(atTrain.mean, ys[5], 0.02), "gp interpolates train");
        CHECK(atTrain.var < 0.01, "gp var small at train");
        auto far = gp.predict({20.0});
        CHECK(far.var > 0.9, "gp var large far away");
        CHECK(near(far.mean, gp.yMean, 0.05), "gp mean reverts far away");
        auto mid = gp.predict({(xs[5][0] + xs[6][0]) / 2});
        CHECK(near(mid.mean, std::sin((xs[5][0] + xs[6][0]) / 2), 0.05),
              "gp interpolates between points");
        CHECK(std::isfinite(gp.logMarginal), "gp log marginal finite");
        CHECK(gp.predictBatch(xs).size() == xs.size(), "gp batch");
        CHECK(!gp.predict({1, 2}).valid, "gp bad dim");
        CHECK(!fitGp21(xs, {1, 2}, spec).valid, "gp size mismatch invalid");
        auto tuned = tuneGp21(xs, ys, {0.2, 0.5, 1.0, 2.0},
                              {1e-6, 1e-3, 0.1}, spec);
        CHECK(tuned.valid && tuned.tried == 12, "gp tune tried grid");
        CHECK(tuned.best.logMarginal >= gp.logMarginal - 1e-9,
              "gp tune at least as good");
        CHECK(gpJson21(gp).find("logMarginal") != std::string::npos, "gp json");
        CHECK(!gpExplain21(gp).empty(), "gp explain");

        // GP classification on two clusters.
        Matrix21 cx;
        std::vector<int> cy;
        for (int i = 0; i < 25; ++i) {
            cx.push_back({-1.5 + 0.3 * gauss(), 0.3 * gauss()});
            cy.push_back(0);
            cx.push_back({1.5 + 0.3 * gauss(), 0.3 * gauss()});
            cy.push_back(1);
        }
        KernelSpec21 cspec; cspec.lengthScale = 1.0;
        auto clf = fitGpClassifier21(cx, cy, cspec);
        CHECK(clf.valid, "gp clf valid");
        CHECK(clf.predictProb({1.5, 0}) > 0.8, "gp clf positive cluster");
        CHECK(clf.predictProb({-1.5, 0}) < 0.2, "gp clf negative cluster");
        double pMid = clf.predictProb({0, 0});
        CHECK(pMid > 0.3 && pMid < 0.7, "gp clf midpoint uncertain");
        CHECK(std::isnan(clf.predictProb({1})), "gp clf bad dim nan");
        CHECK(!fitGpClassifier21(cx, std::vector<int>(cx.size(), 2)).valid,
              "gp clf bad labels invalid");
        CHECK(!gpClassifierJson21(clf).empty(), "gp clf json");
        CHECK(!gpClassifierExplain21(clf).empty(), "gp clf explain");

        // Kernel ridge + kernel PCA.
        auto krr = fitKernelRidge21(xs, ys, spec, 1e-4);
        CHECK(krr.valid, "krr valid");
        CHECK(near(krr.predict(xs[7]), ys[7], 0.05), "krr fits train");
        CHECK(std::isnan(krr.predict({1, 2})), "krr bad dim nan");
        Matrix21 cloud;
        for (int i = 0; i < 60; ++i) {
            double a = gauss();
            cloud.push_back({a, 0.9 * a + 0.2 * gauss()});
        }
        KernelSpec21 pspec; pspec.lengthScale = 1.5;
        auto kpca = fitKernelPca21(cloud, pspec);
        CHECK(kpca.valid, "kpca valid");
        bool sortedDesc = true, nonneg = true;
        for (std::size_t i = 1; i < kpca.eigenvalues.size(); ++i)
            sortedDesc &= kpca.eigenvalues[i] <= kpca.eigenvalues[i - 1] + 1e-9;
        for (double e : kpca.eigenvalues) nonneg &= e >= 0;
        CHECK(sortedDesc, "kpca eigenvalues sorted");
        CHECK(nonneg, "kpca eigenvalues nonnegative");
        CHECK(kpca.eigenvalues[0] > kpca.eigenvalues[5], "kpca top dominates");
        auto proj = kpca.transform(cloud[0], 3);
        CHECK(proj.size() == 3, "kpca transform shape");
        // Score variance of component 0 across training set >> component 5.
        double m0 = 0, m5 = 0;
        std::vector<double> s0, s5;
        for (auto& row : cloud) {
            auto t = kpca.transform(row, 6);
            s0.push_back(t[0]); s5.push_back(t[5]);
            m0 += t[0]; m5 += t[5];
        }
        m0 /= cloud.size(); m5 /= cloud.size();
        double v0 = 0, v5 = 0;
        for (std::size_t i = 0; i < cloud.size(); ++i) {
            v0 += (s0[i] - m0) * (s0[i] - m0);
            v5 += (s5[i] - m5) * (s5[i] - m5);
        }
        CHECK(v0 > v5, "kpca score variance ordering");
        CHECK(kpca.transform({1}, 2).empty(), "kpca bad dim empty");
        CHECK(!kernelPcaJson21(kpca).empty(), "kpca json");
        CHECK(!kernelPcaExplain21(kpca).empty(), "kpca explain");
    }

    // ---- Bayesian optimisation -----------------------------------------------------
    {
        CHECK(near(expectedImprovement21(1.0, 0.0, 0.5), 0.5, 1e-12),
              "ei deterministic");
        CHECK(near(expectedImprovement21(0.0, 0.0, 0.5), 0.0, 1e-12),
              "ei deterministic zero");
        CHECK(expectedImprovement21(0.5, 1.0, 0.5) > 0.3, "ei with sigma");
        CHECK(expectedImprovement21(0.5, 2.0, 0.5) >
                  expectedImprovement21(0.5, 0.5, 0.5), "ei grows with sigma");
        CHECK(near(probImprovement21(0.5, 1.0, 0.5), 0.5, 1e-9), "pi half");
        CHECK(near(probImprovement21(1.0, 0.0, 0.5), 1.0, 1e-12), "pi det");
        CHECK(near(gpUcb21(1.0, 0.5, 2.0), 2.0, 1e-12), "ucb formula");
        CHECK(std::isnan(expectedImprovement21(0, -1, 0)), "ei bad sigma nan");

        auto objective = [](const Vec21& x) {
            return -((x[0] - 0.3) * (x[0] - 0.3) +
                     (x[1] + 0.2) * (x[1] + 0.2));
        };
        auto bo = bayesianOptimize21(objective, {{-1, 1}, {-1, 1}}, 25, 5,
                                     512, 42);
        CHECK(bo.valid, "bo valid");
        CHECK(bo.evaluatedY.size() == 30, "bo evaluation count");
        CHECK(bo.bestY > -0.01, "bo finds optimum value");
        CHECK(std::abs(bo.bestX[0] - 0.3) < 0.15 &&
                  std::abs(bo.bestX[1] + 0.2) < 0.15, "bo optimum location");
        bool mono = true;
        for (std::size_t i = 1; i < bo.bestHistory.size(); ++i)
            mono &= bo.bestHistory[i] >= bo.bestHistory[i - 1];
        CHECK(mono, "bo incumbent monotone");
        CHECK(near(bo.bestHistory.back(), bo.bestY, 1e-12), "bo history best");
        CHECK(!bayesianOptimize21(objective, {{1, -1}}).valid,
              "bo bad bounds invalid");
        CHECK(boJson21(bo).find("bestY") != std::string::npos, "bo json");
        CHECK(!boExplain21(bo).empty(), "bo explain");
    }

    // ---- Graphical models ------------------------------------------------------------
    {
        auto f = makeFactor21({0, 1}, {2, 3}, {1, 2, 3, 4, 5, 6});
        CHECK(f.valid, "factor valid");
        CHECK(near(factorValue21(f, {1, 2}), 6.0, 1e-12), "factor value");
        CHECK(near(factorSum21(f), 21.0, 1e-12), "factor sum");
        CHECK(!makeFactor21({0}, {2}, {1, 2, 3}).valid, "factor bad table");
        CHECK(!makeFactor21({0}, {2}, {1, -1}).valid, "factor negative");
        auto marg = marginalizeFactor21(f, {0});
        CHECK(marg.vars.size() == 1 && near(marg.table[0], 6, 1e-12) &&
                  near(marg.table[1], 15, 1e-12), "factor marginalize");
        auto red = reduceFactor21(f, {{1, 2}});
        CHECK(red.vars.size() == 1 && near(red.table[0], 3, 1e-12) &&
                  near(red.table[1], 6, 1e-12), "factor reduce");
        auto norm = normalizeFactor21(f);
        CHECK(near(factorSum21(norm), 1.0, 1e-12), "factor normalize");
        auto prod = multiplyFactors21(f, makeFactor21({1}, {3}, {1, 0.5, 0}));
        CHECK(prod.valid && near(factorValue21(prod, {0, 1}), 1.0, 1e-12),
              "factor multiply");
        CHECK(std::isnan(factorValue21(f, {5, 0})), "factor value oob nan");

        // Chain A -> B -> C with known CPTs; compare VE against brute force.
        auto bn = makeBayesianNetwork21(
            {2, 2, 2}, {{}, {0}, {1}},
            {{0.7, 0.3}, {0.9, 0.1, 0.2, 0.8}, {0.8, 0.2, 0.1, 0.9}});
        CHECK(bn.valid, "bn valid");
        auto infC = infer21(bn, {2});
        // P(C=1) = sum over A,B by hand:
        double pB1 = 0.7 * 0.1 + 0.3 * 0.8;
        double pC1 = (1 - pB1) * 0.2 + pB1 * 0.9;
        CHECK(infC.valid && near(infC.marginal.table[1], pC1, 1e-9),
              "ve marginal chain");
        CHECK(near(infC.logPartition, 0.0, 1e-9), "bn log partition zero");
        auto infA = infer21(bn, {0}, {{2, 1}});
        double pA1C1 = 0.3 * (0.2 * 0.2 + 0.8 * 0.9);
        CHECK(near(infA.marginal.table[1], pA1C1 / pC1, 1e-9),
              "ve posterior given evidence");
        CHECK(near(infA.logPartition, std::log(pC1), 1e-9),
              "ve log partition evidence");
        auto infAB = infer21(bn, {1, 0});
        CHECK(infAB.marginal.vars == std::vector<int>({1, 0}),
              "ve query order preserved");
        CHECK(near(factorSum21(infAB.marginal), 1.0, 1e-9),
              "ve joint normalized");
        CHECK(!infer21(bn, {0}, {{0, 1}}).valid, "ve query in evidence");
        CHECK(!infer21(bn, {7}).valid, "ve bad var invalid");
        auto map = mapInference21(bn);
        CHECK(map.valid && map.assignment == std::vector<int>({0, 0, 0}),
              "map assignment chain");
        CHECK(near(map.logJoint, std::log(0.7 * 0.9 * 0.8), 1e-9),
              "map log joint");
        auto mapEv = mapInference21(bn, {{2, 1}});
        CHECK(mapEv.valid && mapEv.assignment[2] == 1, "map honours evidence");
        CHECK(inferenceJson21(infC).find("logPartition") != std::string::npos,
              "inference json");
        CHECK(!inferenceExplain21(infC).empty(), "inference explain");
        CHECK(!makeBayesianNetwork21({2}, {{}}, {{0.5, 0.5, 0.5}}).valid,
              "bn bad cpt invalid");

        // BP exactness on a chain vs variable elimination.
        PairwiseMrf21 chain;
        chain.cards = {2, 2, 2};
        chain.logUnary = {{0.0, 0.4}, {0.0, -0.2}, {0.0, 0.1}};
        chain.edges = {{0, 1, {0.8, -0.8, -0.8, 0.8}},
                       {1, 2, {0.5, -0.5, -0.5, 0.5}}};
        chain.valid = true;
        auto bp = beliefPropagation21(chain);
        CHECK(bp.valid && bp.converged, "bp chain converged");
        GraphicalModel21 gm;
        gm.cards = {2, 2, 2};
        gm.factors = {
            makeFactor21({0}, {2}, {1.0, std::exp(0.4)}),
            makeFactor21({1}, {2}, {1.0, std::exp(-0.2)}),
            makeFactor21({2}, {2}, {1.0, std::exp(0.1)}),
            makeFactor21({0, 1}, {2, 2},
                         {std::exp(0.8), std::exp(-0.8), std::exp(-0.8),
                          std::exp(0.8)}),
            makeFactor21({1, 2}, {2, 2},
                         {std::exp(0.5), std::exp(-0.5), std::exp(-0.5),
                          std::exp(0.5)})};
        gm.valid = true;
        for (int v = 0; v < 3; ++v) {
            auto exact = infer21(gm, {v});
            CHECK(near(bp.beliefs[v][1], exact.marginal.table[1], 1e-6),
                  "bp exact on tree");
            CHECK(near(bp.beliefs[v][0] + bp.beliefs[v][1], 1.0, 1e-9),
                  "bp beliefs normalized");
        }
        // Ising symmetry / field response / Gibbs agreement.
        auto ising0 = makeIsing21(3, 3, 0.7, 0.0);
        auto bp0 = beliefPropagation21(ising0);
        CHECK(bp0.valid, "ising bp valid");
        CHECK(near(bp0.beliefs[4][1], 0.5, 1e-6), "ising symmetric belief");
        auto isingH = makeIsing21(3, 3, 0.7, 0.5);
        auto bpH = beliefPropagation21(isingH);
        CHECK(bpH.beliefs[4][1] > 0.6, "ising field raises belief");
        auto gibbs = gibbsSample21(isingH, 6000, 500, 13);
        CHECK(gibbs.valid && gibbs.sweeps == 6000, "gibbs valid");
        CHECK(near(gibbs.marginals[4][1], bpH.beliefs[4][1], 0.1),
              "gibbs agrees with bp approx");
        CHECK(gibbs.lastAssignment.size() == 9, "gibbs assignment shape");
        CHECK(!makeIsing21(0, 3, 0.5).valid, "ising bad grid invalid");
        CHECK(bpJson21(bpH).find("converged") != std::string::npos, "bp json");
        CHECK(!bpExplain21(bpH).empty(), "bp explain");

        // Chow-Liu: vars 0,1 identical; 2 independent; 3 = NOT 0.
        std::vector<std::vector<int>> cat;
        for (int i = 0; i < 400; ++i) {
            int a = i % 2;
            int noise = int(uni() * 2);
            cat.push_back({a, a, noise, 1 - a});
        }
        auto cl = chowLiu21(cat, {2, 2, 2, 2});
        CHECK(cl.valid && cl.edges.size() == 3, "chow-liu tree edges");
        CHECK(near(cl.mutualInfo[0][1], std::log(2.0), 1e-9),
              "chow-liu mi identical vars");
        CHECK(cl.mutualInfo[0][2] < 0.05, "chow-liu mi independent small");
        // Two log(2) edges join {0,1,3}; the independent var adds ~0.
        CHECK(cl.totalMutualInfo > 1.3 && cl.totalMutualInfo < 1.6,
              "chow-liu total mi");
        std::set<std::pair<int, int>> edgeSet;
        for (auto& e : cl.edges)
            edgeSet.insert({std::min(e.first, e.second),
                            std::max(e.first, e.second)});
        CHECK(edgeSet.count({0, 1}) || edgeSet.count({0, 3}) ||
                  edgeSet.count({1, 3}),
              "chow-liu picks dependent edges");
        CHECK(!chowLiu21({{0, 5}}, {2, 2}).valid, "chow-liu bad value");
        CHECK(chowLiuJson21(cl).find("totalMutualInfo") != std::string::npos,
              "chow-liu json");
        CHECK(!chowLiuExplain21(cl).empty(), "chow-liu explain");
    }

    // ---- Label propagation / active learning --------------------------------------
    {
        Matrix21 pts;
        std::vector<int> labels;
        for (int i = 0; i < 30; ++i) {
            pts.push_back({-2 + 0.3 * gauss(), 0.3 * gauss()});
            labels.push_back(i == 0 ? 0 : -1);
        }
        for (int i = 0; i < 30; ++i) {
            pts.push_back({2 + 0.3 * gauss(), 0.3 * gauss()});
            labels.push_back(i == 0 ? 1 : -1);
        }
        auto lp = labelPropagation21(pts, labels, 0.8, 0.0, 500);
        CHECK(lp.valid, "labelprop valid");
        int correct = 0;
        for (int i = 0; i < 60; ++i)
            if (lp.labels[i] == (i < 30 ? 0 : 1)) correct++;
        CHECK(correct >= 58, "labelprop recovers clusters");
        CHECK(lp.labels[0] == 0 && lp.labels[30] == 1, "labelprop seeds kept");
        double rowSum = lp.distributions[10][0] + lp.distributions[10][1];
        CHECK(near(rowSum, 1.0, 1e-9), "labelprop distributions normalized");
        CHECK(lp.distributions[10][0] > 0.9, "labelprop confident in cluster");
        CHECK(!labelPropagation21(pts, std::vector<int>(60, -1)).valid,
              "labelprop no seeds invalid");
        CHECK(labelPropJson21(lp).find("converged") != std::string::npos,
              "labelprop json");
        CHECK(!labelPropExplain21(lp).empty(), "labelprop explain");

        CHECK(near(entropy21({0.5, 0.5}), std::log(2.0), 1e-12),
              "entropy uniform");
        CHECK(near(entropy21({1.0, 0.0}), 0.0, 1e-12), "entropy certain");
        CHECK(near(margin21({0.7, 0.2, 0.1}), 0.5, 1e-12), "margin formula");
        CHECK(near(leastConfidence21({0.7, 0.3}), 0.3, 1e-12), "lc formula");
        CHECK(std::isnan(entropy21({2.0, 0.0})), "entropy bad probs nan");
        Matrix21 pool{{0.99, 0.01}, {0.5, 0.5}, {0.8, 0.2}, {0.55, 0.45}};
        auto qEnt = queryActive21(pool, QueryStrategy21::Entropy, 2);
        CHECK(qEnt.size() == 2 && qEnt[0] == 1 && qEnt[1] == 3,
              "active entropy order");
        auto qMargin = queryActive21(pool, QueryStrategy21::Margin, 1);
        CHECK(qMargin[0] == 1, "active margin picks smallest");
        auto qLc = queryActive21(pool, QueryStrategy21::LeastConfidence, 4);
        CHECK(qLc[0] == 1 && qLc[3] == 0, "active lc order");
        std::vector<bool> labelled{false, true, false, false};
        auto qSkip = queryActive21(pool, QueryStrategy21::Entropy, 1, labelled);
        CHECK(qSkip[0] == 3, "active skips labelled");
        CHECK(queryActive21(pool, QueryStrategy21::Entropy, 0).empty(),
              "active k0 empty");
        // BALD: disagreement scores > agreement.
        std::vector<Matrix21> ens = {
            {{0.9, 0.1}, {0.9, 0.1}},
            {{0.1, 0.9}, {0.9, 0.1}},
            {{0.9, 0.1}, {0.9, 0.1}}};
        auto bald = baldScores21(ens);
        CHECK(bald.size() == 2, "bald shape");
        CHECK(bald[0] > 0.1, "bald disagreement positive");
        CHECK(near(bald[1], 0.0, 1e-12), "bald agreement zero");
        CHECK(baldScores21({}).empty(), "bald empty invalid");
        CHECK(activeJson21(qEnt, QueryStrategy21::Entropy)
                      .find("entropy") != std::string::npos, "active json");
        CHECK(!activeExplain21(QueryStrategy21::Margin).empty(),
              "active explain");
    }

    // ---- Federated + DP --------------------------------------------------------------
    {
        std::vector<FederatedClient21> clients(3);
        for (int c = 0; c < 3; ++c) {
            double offset = 0.4 * c;  // non-IID shift per client
            for (int i = 0; i < 40; ++i) {
                int y = i % 2;
                double centre = y ? 1.5 : -1.5;
                clients[c].x.push_back({centre + offset + 0.4 * gauss(),
                                        0.4 * gauss()});
                clients[c].y01.push_back(y);
            }
        }
        auto fed = federatedLogistic21(clients, 15, 5, 0.2, 1e-4);
        CHECK(fed.valid, "fedavg valid");
        CHECK(fed.roundLoss.size() == 15, "fedavg rounds");
        CHECK(fed.roundLoss.back() < fed.roundLoss.front(),
              "fedavg loss decreases");
        CHECK(fed.roundAccuracy.back() > 0.9, "fedavg accuracy high");
        CHECK(fed.predictProb({2.0, 0}) > 0.8, "fedavg predict positive");
        CHECK(fed.predictProb({-2.0, 0}) < 0.2, "fedavg predict negative");
        CHECK(fed.clientDrift >= 0, "fedavg drift nonnegative");
        CHECK(std::isnan(fed.predictProb({1})), "fedavg bad dim nan");
        CHECK(!federatedLogistic21({}).valid, "fedavg no clients invalid");
        CHECK(federatedJson21(fed).find("clientDrift") != std::string::npos,
              "fedavg json");
        CHECK(!federatedExplain21(fed).empty(), "fedavg explain");

        CHECK(laplaceMechanism21(5.0, 1.0, 1.0, 7) ==
                  laplaceMechanism21(5.0, 1.0, 1.0, 7), "laplace deterministic");
        CHECK(near(laplaceMechanism21(5.0, 0.0, 1.0, 7), 5.0, 1e-12),
              "laplace zero sensitivity");
        double noiseSmallEps = 0, noiseLargeEps = 0;
        for (int i = 0; i < 200; ++i) {
            noiseSmallEps += std::abs(
                laplaceMechanism21(0.0, 1.0, 0.1, std::uint64_t(i)) );
            noiseLargeEps += std::abs(
                laplaceMechanism21(0.0, 1.0, 10.0, std::uint64_t(i)));
        }
        CHECK(noiseSmallEps > 20 * noiseLargeEps,
              "laplace noise scales with 1/epsilon");
        CHECK(std::isnan(laplaceMechanism21(0, 1, 0.0)), "laplace eps0 nan");
        double sigma = gaussianSigma21(1.0, 0.5, 1e-5);
        CHECK(near(sigma, std::sqrt(2 * std::log(1.25 / 1e-5)) / 0.5, 1e-9),
              "gaussian sigma formula");
        CHECK(gaussianMechanism21(3.0, 1.0, 0.5, 1e-5, 2) ==
                  gaussianMechanism21(3.0, 1.0, 0.5, 1e-5, 2),
              "gaussian mechanism deterministic");
        CHECK(near(basicComposition21({0.1, 0.2, 0.3}), 0.6, 1e-12),
              "basic composition adds");
        CHECK(std::isnan(basicComposition21({-0.1})), "composition negative nan");
        CHECK(near(rdpGaussian21(2.0, 1.0), 1.0, 1e-12), "rdp formula");
        CHECK(rdpGaussian21(2.0, 2.0) < rdpGaussian21(2.0, 1.0),
              "rdp decreases with sigma");
        double epsConv = rdpToEpsilon21(1.0, 2.0, 1e-5);
        CHECK(near(epsConv, 1.0 + std::log(1e5), 1e-9), "rdp conversion");
        auto clipped = clipGradient21({3.0, 4.0}, 2.5);
        double cn = std::sqrt(clipped[0] * clipped[0] +
                              clipped[1] * clipped[1]);
        CHECK(near(cn, 2.5, 1e-12), "clip norm exact");
        CHECK(clipGradient21({0.3, 0.4}, 2.5) == Vec21({0.3, 0.4}),
              "clip no-op under norm");
        CHECK(addGaussianNoise21({1, 2}, 0.0, 3) == Vec21({1, 2}),
              "noise sigma0 identity");
        CHECK(addGaussianNoise21({1, 2}, 0.5, 3) != Vec21({1, 2}),
              "noise applied");
        CHECK(dpJson21(0.5, 1e-5, 1.0).find("gaussianSigma") !=
                  std::string::npos, "dp json");
        CHECK(dpExplain21(2.0, 1e-5, 1.0).find("epsilon<1") !=
                  std::string::npos, "dp explain flags regime");
    }

    // ---- Session -----------------------------------------------------------------------
    {
        const int SR = 8000;
        Session21 sess(SR);
        auto empty = sess.analyze({});
        CHECK(!empty.valid && hasIntent(empty, "hold-safe"), "session empty");
        std::vector<float> tiny(100, 0.5f);
        auto shortR = sess.analyze(tiny);
        CHECK(!shortR.valid && hasIntent(shortR, "hold-safe"), "session short");

        std::vector<float> silence(SR * 2, 0.0f);
        auto sil = sess.analyze(silence);
        CHECK(sil.valid, "session silence valid");
        CHECK(hasIntent(sil, "hold-safe"), "session silence hold-safe");
        CHECK(sil.diagnosticsJson.find("\"vae\"") != std::string::npos,
              "session diagnostics vae");
        CHECK(!sess.explain(sil).empty(), "session explain");

        std::vector<float> tone(SR * 2);
        for (int i = 0; i < SR * 2; ++i)
            tone[i] = float(0.5 * std::sin(2 * PI * 440 * i / SR));
        auto tr = sess.analyze(tone);
        CHECK(tr.valid, "session tone valid");
        CHECK(tr.frameDb.size() == std::size_t(SR * 2 / 512), "session frames");
        CHECK(tr.forecastMeanDb.size() == 4 && tr.forecastVarDb.size() == 4,
              "session forecast shape");
        CHECK(tr.vae.valid && tr.vq.valid && tr.levelGp.valid &&
                  tr.labelProp.valid, "session models valid");
        CHECK(tr.posteriorLoud >= 0 && tr.posteriorLoud <= 1,
              "session posterior range");
        CHECK(tr.loudFraction >= 0 && tr.loudFraction <= 1,
              "session loud fraction range");
        CHECK(tr.queryFrame >= 0 &&
                  tr.queryFrame < int(tr.frameDb.size()),
              "session query frame range");
        CHECK(tr.inspectFrame >= 0, "session inspect frame");
        CHECK(std::abs(tr.dpMeanDb - tr.meanDb) < 2.0,
              "session dp mean close");
        CHECK(!tr.intents.empty(), "session intents nonempty");
        bool allPreview = true;
        for (auto& in : tr.intents) allPreview &= in.previewOnly;
        CHECK(allPreview, "session intents preview only");
        CHECK(tr.dominantToken >= 0 && tr.dominantToken < 4,
              "session dominant token");

        // Rising pulses: quiet then loud bursts.
        std::vector<float> pulses(SR * 3, 0.0f);
        for (int i = 0; i < SR * 3; ++i) {
            double t = double(i) / SR;
            double amp = (int(t * 2) % 2 == 0) ? 0.05 : 0.7;
            amp *= 0.5 + 0.5 * t / 3.0;
            pulses[i] = float(amp * std::sin(2 * PI * 220 * i / SR));
        }
        auto pr = sess.analyze(pulses);
        CHECK(pr.valid, "session pulses valid");
        CHECK(pr.loudFraction > 0.15 && pr.loudFraction < 0.85,
              "session pulses loud fraction mixed");
        CHECK(pr.maxFrameAnomaly >= 0 && pr.anomalyFrame >= 0,
              "session pulses anomaly");
        CHECK(pr.vq.perplexity > 1.0, "session pulses vq spread");

        std::vector<float> square(SR * 2);
        for (int i = 0; i < SR * 2; ++i)
            square[i] = (i / 20) % 2 ? 1.0f : -1.0f;
        auto sr2 = sess.analyze(square);
        CHECK(hasIntent(sr2, "clipping-risk"), "session clipping intent");
        CHECK(near(sr2.peak, 1.0, 1e-6), "session peak");

        std::vector<float> long6(SR * 6, 0.1f);
        auto lr = sess.analyze(long6);
        CHECK(lr.samples == std::size_t(SR * 4), "session 4s cap");
    }

    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::printf("audio21: %d passed, %d failed (%lld ms)\n", g_pass, g_fail,
                (long long)ms);
    return g_fail == 0 ? 0 : 1;
}

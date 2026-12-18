// LUMEN media11 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media11/*.cpp tests/media11/main.cpp -o /tmp/media11_tests
#include "lumen/media11/media11.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace lumen::media11;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Frame gray(int w, int h, int v) {
    return Frame(w, h, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
}
static std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}
static Frame textured(int w, int h, std::uint32_t seed) {
    Frame f(w, h);
    std::uint32_t s = seed;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto v = std::uint8_t((lcg(s) >> 24) & 0xff);
            f.set(x, y, {v, v, v, 255});
        }
    return f;
}
static double meanLuma(const Frame& f) { return channelStats(f).meanLuma; }

static void testEnhance() {
    Frame low(64, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) {
            auto v = std::uint8_t(100 + x / 3); // 100..121, low contrast
            low.set(x, y, {v, v, v, 255});
        }
    auto st = channelStats(low);
    CHECK(st.valid && st.stddevLuma < 10 && st.meanLuma > 105 && st.meanLuma < 116);
    CHECK(!channelStats(Frame{}).valid);

    Frame eq = equalizeHistogram(low);
    CHECK(eq.valid());
    CHECK(channelStats(eq).stddevLuma > st.stddevLuma * 3);
    CHECK(channelStats(eq).minV[0] < 20 && channelStats(eq).maxV[0] > 235);
    Frame flat = gray(16, 16, 128);
    CHECK(equalizeHistogram(flat).at(8, 8)->r == 128); // flat stays flat
    CHECK(equalizeHistogram(low, 0.0).checksum() == low.checksum());
    CHECK(!equalizeHistogram(Frame{}).valid());

    // Local detail in a dark and a bright region: CLAHE boosts the
    // within-region contrast that global equalization would crush.
    Frame local(64, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) {
            int base = x < 32 ? 40 : 200;
            auto v = std::uint8_t(base + ((x + y) % 2 ? 6 : -6));
            local.set(x, y, {v, v, v, 255});
        }
    Frame cl = clahe(local, 4, 2, 64.0);
    CHECK(cl.valid());
    auto halfStd = [](const Frame& f, int x0, int x1) {
        double m = 0, m2 = 0;
        int n = 0;
        for (int y = 0; y < f.height(); ++y)
            for (int x = x0; x < x1; ++x) {
                double v = f.at(x, y)->r;
                m += v; m2 += v * v; ++n;
            }
        m /= n;
        return std::sqrt(std::max(0.0, m2 / n - m * m));
    };
    CHECK(halfStd(cl, 2, 30) > halfStd(local, 2, 30) * 1.8);
    CHECK(halfStd(cl, 34, 62) > halfStd(local, 34, 62) * 1.8);
    // A tight clip limit caps the boost (that is the point of CLAHE).
    Frame clTight = clahe(local, 4, 2, 1.5);
    CHECK(halfStd(clTight, 2, 30) < halfStd(cl, 2, 30));
    CHECK(clahe(low, 4, 2, 2.0, 0.0).checksum() == low.checksum());
    CHECK(clahe(flat, 4, 4).at(8, 8)->r == 128);
    CHECK(!clahe(Frame{}).valid());

    // Histogram matching / colour transfer toward a bright reference.
    Frame dark = gray(32, 32, 40);
    for (int y = 0; y < 32; ++y)
        for (int x = 16; x < 32; ++x) dark.set(x, y, {70, 70, 70, 255});
    Frame bright = gray(32, 32, 180);
    for (int y = 0; y < 32; ++y)
        for (int x = 16; x < 32; ++x) bright.set(x, y, {230, 230, 230, 255});
    Frame matched = matchHistogram(dark, bright);
    CHECK(std::abs(meanLuma(matched) - meanLuma(bright)) <
          std::abs(meanLuma(dark) - meanLuma(bright)) * 0.3);
    Frame transferred = transferColor(dark, bright);
    CHECK(std::abs(meanLuma(transferred) - meanLuma(bright)) < 12);
    CHECK(transferColor(dark, bright, 0.0).checksum() == dark.checksum());
    CHECK(!matchHistogram(dark, Frame{}).valid());

    // White balance: reddish cast on a varied scene.
    Frame cast = textured(48, 32, 7);
    for (auto& p : cast.pixels()) {
        p.r = std::uint8_t(std::min(255, int(p.r * 1.4)));
        p.b = std::uint8_t(p.b * 0.55);
    }
    WhiteBalance wb = suggestGrayWorld(cast);
    CHECK(wb.valid && wb.rGain < 1.0 && wb.bGain > 1.0 && wb.confidence01 > 0);
    Frame corrected = applyWhiteBalance(cast, wb);
    auto cs = channelStats(cast), rs = channelStats(corrected);
    double castBefore = std::abs(cs.mean[0] - cs.mean[2]);
    double castAfter = std::abs(rs.mean[0] - rs.mean[2]);
    CHECK(castAfter < castBefore * 0.4);
    CHECK(applyWhiteBalance(cast, wb, 0.0).checksum() == cast.checksum());
    auto wbRound = WhiteBalance::parse(wb.serialize());
    CHECK(wbRound.has_value() && wbRound->valid);
    CHECK_NEAR(wbRound->rGain, wb.rGain, 1e-5);
    CHECK(!WhiteBalance::parse("nonsense").has_value());
    CHECK(!suggestGrayWorld(Frame{}).valid);

    Frame patch = gray(32, 32, 60);
    patch.fillRect({8, 8, 16, 16}, {200, 210, 240, 255}); // bluish white
    WhiteBalance wp = suggestWhitePatch(patch, 0.05);
    CHECK(wp.valid && wp.rGain > wp.bGain);
    CHECK(!suggestWhitePatch(gray(8, 8, 2)).valid); // no bright patch

    // Guided filter: smooths noise, keeps the step edge.
    Frame step(48, 24);
    std::uint32_t s = 42;
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 48; ++x) {
            int base = x < 24 ? 60 : 200;
            int noise = int((lcg(s) >> 24) & 0x1f) - 16;
            auto v = std::uint8_t(std::clamp(base + noise, 0, 255));
            step.set(x, y, {v, v, v, 255});
        }
    Frame guided = guidedFilter(step, step, 4, 0.01);
    CHECK(guided.valid());
    auto regionStd = [](const Frame& f, int x0, int x1) {
        double m = 0, m2 = 0;
        int n = 0;
        for (int y = 0; y < f.height(); ++y)
            for (int x = x0; x < x1; ++x) {
                double v = f.at(x, y)->r;
                m += v; m2 += v * v; ++n;
            }
        m /= n;
        return std::sqrt(std::max(0.0, m2 / n - m * m));
    };
    CHECK(regionStd(guided, 2, 20) < regionStd(step, 2, 20) * 0.6);
    double edgeJump = double(guided.at(28, 12)->r) - guided.at(19, 12)->r;
    CHECK(edgeJump > 110); // edge largely preserved
    CHECK(!guidedFilter(step, gray(8, 8, 0)).valid());
    Frame detail = guidedDetailEnhance(step, 1.0);
    CHECK(detail.valid() && regionStd(detail, 2, 20) > regionStd(step, 2, 20));
    CHECK(guidedDetailEnhance(step, 0.0).checksum() == step.checksum());

    Frame diffused = anisotropicDiffusion(step, 20, 30.0);
    CHECK(regionStd(diffused, 2, 20) < regionStd(step, 2, 20) * 0.7);
    CHECK(double(diffused.at(28, 12)->r) - diffused.at(19, 12)->r > 110);
    CHECK(anisotropicDiffusion(step, 0).checksum() == step.checksum());

    Frame nlm = nonLocalMeans(step, 2, 1, 14.0);
    CHECK(nlm.valid() && regionStd(nlm, 2, 20) < regionStd(step, 2, 20));

    EnhancementPlan plan = suggestEnhancement(low);
    CHECK(plan.equalizeSuggested && plan.equalizeStrength01 > 0);
    CHECK(plan.confidence01 > 0 && !plan.reason.empty());
    auto planRound = EnhancementPlan::parse(plan.serialize());
    CHECK(planRound.has_value() && planRound->equalizeSuggested);
    CHECK_NEAR(planRound->equalizeStrength01, plan.equalizeStrength01, 1e-3);
    CHECK(!EnhancementPlan::parse("enh1 bogus").has_value());
    CHECK(suggestEnhancement(Frame{}).confidence01 == 0);
}

static void testRetarget() {
    // Flat left half, busy right half: seam should stay in the flat area.
    Frame f(48, 32, {120, 120, 120, 255});
    Frame tex = textured(24, 32, 99);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 24; ++x) f.set(24 + x, y, *tex.at(x, y));
    EnergyMap e = energyMap(f);
    CHECK(e.valid() && e.mean() > 0 && e.max() > e.mean());
    CHECK(e.at(36, 16) > e.at(6, 16));
    CHECK(!energyMap(Frame{}).valid());
    auto prot = protectRectMask(48, 32, {0, 0, 20, 32});
    CHECK(prot.size() == 48u * 32u && prot[0] == 255 && prot[30] == 0);
    EnergyMap ep = energyMap(f, {}, prot);
    CHECK(ep.at(6, 16) > 500); // protect boost dominates

    CarveSeam seam = findCarveSeam(e, true);
    CHECK(seam.valid && seam.pos.size() == 32u);
    for (int x : seam.pos) CHECK(x >= 0 && x < 24); // in flat half
    for (std::size_t i = 1; i < seam.pos.size(); ++i)
        CHECK(std::abs(seam.pos[i] - seam.pos[i - 1]) <= 1);
    CarveSeam seamP = findCarveSeam(ep, true);
    for (int x : seamP.pos) CHECK(x >= 20); // avoids protected strip
    CarveSeam hseam = findCarveSeam(e, false);
    CHECK(hseam.valid && hseam.pos.size() == 48u && !hseam.vertical);
    CHECK(!findCarveSeam(EnergyMap{}).valid);

    Frame narrower = removeSeam(f, seam);
    CHECK(narrower.valid() && narrower.width() == 47 && narrower.height() == 32);
    Frame wider = insertSeam(f, seam);
    CHECK(wider.valid() && wider.width() == 49);
    Frame shorter = removeSeam(f, hseam);
    CHECK(shorter.valid() && shorter.height() == 31);
    Frame taller = insertSeam(f, hseam);
    CHECK(taller.valid() && taller.height() == 33);
    CHECK(!removeSeam(f, CarveSeam{}).valid());
    CHECK(!removeSeam(gray(1, 8, 0), findCarveSeam(energyMap(gray(1, 8, 0)))).valid());

    auto carvedMask = carveMask(prot, 48, 32, seam, false);
    CHECK(carvedMask.size() == 47u * 32u);
    CHECK(carveMask(prot, 48, 32, seam, true).size() == 49u * 32u);
    CHECK(carveMask({}, 48, 32, seam, false).empty());

    // Content-aware shrink keeps the bright subject; grow works too.
    Frame scene(64, 40, {30, 30, 30, 255});
    scene.fillRect({24, 12, 16, 16}, {240, 240, 240, 255});
    auto brightCount = [](const Frame& fr) {
        int n = 0;
        for (Pixel p : fr.pixels()) if (p.r > 200) ++n;
        return n;
    };
    Frame shrunk = contentAwareResize(scene, 40, 40);
    CHECK(shrunk.valid() && shrunk.width() == 40 && shrunk.height() == 40);
    CHECK(brightCount(shrunk) >= brightCount(scene) * 0.85);
    Frame grown = contentAwareResize(scene, 80, 52);
    CHECK(grown.valid() && grown.width() == 80 && grown.height() == 52);
    Frame both = contentAwareResize(scene, 48, 56);
    CHECK(both.valid() && both.width() == 48 && both.height() == 56);
    CHECK(contentAwareResize(scene, 64, 40).checksum() == scene.checksum());
    CHECK(!contentAwareResize(scene, 0, 40).valid());
    CHECK(contentAwareResize(scene, 10000, 40).width() == 256); // 4x clamp
    auto subjectProt = protectRectMask(64, 40, {24, 12, 16, 16});
    Frame shrunkP = contentAwareResize(scene, 40, 32, {}, subjectProt);
    CHECK(shrunkP.valid() && brightCount(shrunkP) >= brightCount(scene) * 0.8);

    Frame heat = renderEnergyMap(e);
    CHECK(heat.valid() && heat.width() == 48);
    CHECK(!renderEnergyMap(EnergyMap{}).valid());
    Frame overlay = renderSeamOverlay(f, seam);
    CHECK(overlay.valid() && overlay.at(seam.pos[5], 5)->r == 255 &&
          overlay.at(seam.pos[5], 5)->g == 64);
    CHECK(!renderSeamOverlay(f, CarveSeam{}).valid());

    RetargetPlan plan = planRetarget(scene, 40, 52);
    CHECK(plan.feasible && plan.removeVertical == 24 && plan.insertHorizontal == 12);
    CHECK(plan.estimatedDistortion01 >= 0 && plan.estimatedDistortion01 <= 1);
    CHECK(!plan.reason.empty());
    CHECK(!planRetarget(scene, 0, 40).feasible);
    CHECK(!planRetarget(scene, 1000, 40).feasible);
    CHECK(planRetarget(scene, 64, 40).estimatedDistortion01 == 0);
}

static void testInpaint() {
    // Horizontal gradient with a punched hole.
    Frame grad(48, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 48; ++x) {
            auto v = std::uint8_t(20 + x * 4);
            grad.set(x, y, {v, v, v, 255});
        }
    HoleMask hole = holeMaskFromRect(48, 32, {18, 10, 12, 12});
    CHECK(hole.valid() && hole.count() == 144u);
    CHECK_NEAR(hole.coverage01(), 144.0 / (48 * 32), 1e-9);
    CHECK(hole.at(20, 15) && !hole.at(2, 2) && !hole.at(-1, 0));
    Frame damaged = grad;
    damaged.fillRect({18, 10, 12, 12}, {0, 0, 0, 255});
    double contBefore = boundaryContinuity(damaged, hole);
    CHECK(contBefore > 20);

    Frame filled = inpaintDiffusion(damaged, hole, 400);
    CHECK(filled.valid());
    CHECK(std::abs(int(filled.at(24, 16)->r) - int(grad.at(24, 16)->r)) < 14);
    CHECK(filled.at(2, 2)->r == grad.at(2, 2)->r); // known pixels untouched
    CHECK(boundaryContinuity(filled, hole) < contBefore * 0.35);

    Frame filledFm = inpaintFastMarching(damaged, hole, 3);
    CHECK(filledFm.valid());
    CHECK(std::abs(int(filledFm.at(24, 16)->r) - int(grad.at(24, 16)->r)) < 22);
    CHECK(boundaryContinuity(filledFm, hole) < contBefore * 0.5);

    HoleMask empty = makeHoleMask(48, 32);
    CHECK(inpaintDiffusion(grad, empty).checksum() == grad.checksum());
    CHECK(inpaintFastMarching(grad, empty).checksum() == grad.checksum());
    HoleMask full = makeHoleMask(48, 32, true);
    CHECK(!inpaintDiffusion(grad, full).valid());
    CHECK(!inpaintDiffusion(grad, makeHoleMask(8, 8)).valid());
    CHECK(boundaryContinuity(grad, empty) == -1);
    HoleMask grown = dilateHoleMask(hole, 2);
    CHECK(grown.count() > hole.count() && grown.at(16, 16));
    CHECK(!dilateHoleMask(HoleMask{}).valid());

    // Poisson clone: constant bright patch into a gradient background
    // should adopt the background level at its border (no hard step),
    // while a naive paste keeps the step.
    Frame dst = grad;
    Frame src = gray(16, 16, 230);
    HoleMask patchMask = holeMaskFromRect(16, 16, {0, 0, 16, 16});
    Frame blended = poissonBlend(src, dst, patchMask, 16, 8,
                                 GradientMode::Normal, 600);
    CHECK(blended.valid());
    CHECK(blended.at(2, 2)->r == dst.at(2, 2)->r); // outside untouched
    double stepNaive = std::abs(230.0 - dst.at(15, 16)->r);
    double stepBlended = std::abs(double(blended.at(16, 16)->r) - dst.at(15, 16)->r);
    CHECK(stepBlended < stepNaive * 0.4);
    Frame blendedMixed = poissonBlend(src, dst, patchMask, 16, 8,
                                      GradientMode::Mixed, 300);
    CHECK(blendedMixed.valid());
    // Partially off-canvas and fully off-canvas placements.
    CHECK(poissonBlend(src, dst, patchMask, -8, -8).valid());
    CHECK(poissonBlend(src, dst, patchMask, 500, 500).checksum() == dst.checksum());
    CHECK(!poissonBlend(src, Frame{}, patchMask, 0, 0).valid());

    // Defect pixels on a flat field; a clean step edge is not a defect.
    Frame flat = gray(32, 24, 120);
    flat.set(10, 10, {255, 255, 255, 255});
    flat.set(20, 15, {0, 0, 0, 255});
    auto defects = detectDefectPixels(flat, 40.0);
    CHECK(defects.size() == 2u);
    bool sawHot = false, sawDead = false;
    for (auto& d : defects) (d.hot ? sawHot : sawDead) = true;
    CHECK(sawHot && sawDead);
    std::size_t repaired = 0;
    Frame fixed = autoRepairDefects(flat, 40.0, &repaired);
    CHECK(repaired == 2u);
    CHECK(fixed.at(10, 10)->r == 120 && fixed.at(20, 15)->r == 120);
    Frame edge(32, 24);
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 32; ++x) {
            auto v = std::uint8_t(x < 16 ? 40 : 210);
            edge.set(x, y, {v, v, v, 255});
        }
    CHECK(detectDefectPixels(edge, 40.0).empty());
    CHECK(repairDefects(flat, {}).checksum() == flat.checksum());
    CHECK(!autoRepairDefects(Frame{}).valid());
}

static Frame shiftedPattern(int w, int h, double dx, double dy) {
    Frame f(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double v = 128 + 70 * std::sin((x - dx) * 0.45) +
                       50 * std::cos((y - dy) * 0.38) +
                       30 * std::sin(((x - dx) + (y - dy)) * 0.21);
            auto g = std::uint8_t(std::clamp(v, 0.0, 255.0));
            f.set(x, y, {g, g, g, 255});
        }
    return f;
}

static void testFlow() {
    Frame prev = shiftedPattern(64, 48, 0, 0);
    Frame cur = shiftedPattern(64, 48, 2.0, 1.0); // moved +2,+1
    FlowField hs = hornSchunckFlow(prev, cur, 200, 0.6);
    CHECK(hs.valid());
    auto hsStats = flowStats(hs);
    CHECK(hsStats.valid && hsStats.meanU > 0.8 && hsStats.meanU < 3.2);
    CHECK(hsStats.meanV > 0.2 && hsStats.meanV < 2.2);
    CHECK(flowWarpError(prev, cur, hs) < flowWarpError(prev, cur, makeFlow(64, 48)));
    CHECK(!hornSchunckFlow(prev, gray(8, 8, 0)).valid());

    auto lk = lucasKanadeFlow(prev, cur, 2);
    CHECK(lk.valid());
    auto lkStats = flowStats(lk.flow);
    CHECK(lkStats.meanU > 0.8 && lkStats.meanU < 3.4);
    double meanConf = 0;
    for (float c : lk.confidence) meanConf += c;
    meanConf /= double(lk.confidence.size());
    CHECK(meanConf > 0.3);
    auto lkFlat = lucasKanadeFlow(gray(32, 32, 100), gray(32, 32, 100), 2);
    CHECK(lkFlat.valid() && flowStats(lkFlat.flow).maxMagnitude < 1e-6);
    CHECK(lkFlat.confidence[16 * 32 + 16] < 0.05); // aperture: no confidence
    CHECK(!lucasKanadeFlow(prev, Frame{}).valid());

    // Block matching on random texture shifted by (+3,-2).
    Frame texA = textured(64, 48, 1234);
    Frame texB(64, 48);
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x)
            texB.set(x, y, *texA.at(std::clamp(x - 3, 0, 63),
                                    std::clamp(y + 2, 0, 47)));
    FlowField bm = blockMatchingFlow(texA, texB, 8, 6);
    CHECK(bm.valid());
    auto dom = dominantMotion(bm);
    CHECK_NEAR(dom.first, 3.0, 0.01);
    CHECK_NEAR(dom.second, -2.0, 0.01);
    CHECK(flowWarpError(texA, texB, bm) < 12.0);
    FlowField residual = compensateGlobalMotion(bm);
    CHECK(flowStats(residual).meanMagnitude < 0.6);
    CHECK(!blockMatchingFlow(texA, gray(8, 8, 0)).valid());

    // Warp with a known constant field moves a blob by that amount.
    Frame blob(40, 30, {0, 0, 0, 255});
    blob.fillRect({10, 10, 6, 6}, {255, 255, 255, 255});
    FlowField shift = makeFlow(40, 30);
    for (auto& u : shift.u) u = 5.0f;
    Frame warped = warpByFlow(blob, shift, 1.0);
    CHECK(warped.valid() && warped.at(18, 13)->r > 200);
    CHECK(warped.at(12, 13)->r < 60);
    CHECK(warpByFlow(blob, shift, 0.0).checksum() == blob.checksum());
    CHECK(!warpByFlow(blob, makeFlow(8, 8)).valid());
    CHECK(flowWarpError(blob, warped, shift) < 1.0);
    CHECK(flowWarpError(blob, gray(8, 8, 0), shift) == -1);

    // Divergence (expansion) and curl (rotation) of analytic fields.
    FlowField expand = makeFlow(32, 32), rotate = makeFlow(32, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            std::size_t i = std::size_t(y) * 32 + x;
            expand.u[i] = float((x - 16) * 0.1);
            expand.v[i] = float((y - 16) * 0.1);
            rotate.u[i] = float(-(y - 16) * 0.1);
            rotate.v[i] = float((x - 16) * 0.1);
        }
    CHECK_NEAR(flowStats(expand).meanDivergence, 0.2, 0.02);
    CHECK(std::abs(flowStats(expand).meanCurl) < 0.02);
    CHECK_NEAR(flowStats(rotate).meanCurl, 0.2, 0.02);
    CHECK(divergenceMap(expand).size() == 32u * 32u);
    CHECK(curlMap(FlowField{}).empty());
    CHECK(!flowStats(FlowField{}).valid);
    auto mm = motionMask(expand, 1.0);
    CHECK(mm.size() == 32u * 32u && mm[0] == 255 && mm[16 * 32 + 16] == 0);
    CHECK(motionMask(FlowField{}).empty());

    // Forward-backward consistency.
    FlowField fwd = makeFlow(24, 24), bwd = makeFlow(24, 24);
    for (std::size_t i = 0; i < fwd.u.size(); ++i) {
        fwd.u[i] = 2.0f; fwd.v[i] = -1.0f;
        bwd.u[i] = -2.0f; bwd.v[i] = 1.0f;
    }
    CHECK_NEAR(forwardBackwardError(fwd, bwd), 0.0, 1e-6);
    auto cm = consistencyMask(fwd, bwd, 0.5);
    CHECK(cm.size() == 24u * 24u && cm[12 * 24 + 12] == 255);
    FlowField wrong = makeFlow(24, 24); // zero backward: inconsistent
    CHECK(forwardBackwardError(fwd, wrong) > 1.5);
    CHECK(forwardBackwardError(fwd, makeFlow(8, 8)) == -1);
    CHECK(consistencyMask(fwd, makeFlow(8, 8)).empty());

    // Overlays: direction colours differ, zero flow is black.
    FlowField right = makeFlow(16, 16), up = makeFlow(16, 16);
    for (auto& u : right.u) u = 4.0f;
    for (auto& v : up.v) v = -4.0f;
    Frame fr = renderFlow(right), fu = renderFlow(up);
    CHECK(fr.valid() && !(fr.at(8, 8)->r == fu.at(8, 8)->r &&
                          fr.at(8, 8)->g == fu.at(8, 8)->g &&
                          fr.at(8, 8)->b == fu.at(8, 8)->b));
    Frame fz = renderFlow(makeFlow(16, 16));
    CHECK(fz.at(8, 8)->r == 0 && fz.at(8, 8)->g == 0 && fz.at(8, 8)->b == 0);
    CHECK(!renderFlow(FlowField{}).valid());
    Frame arrows = renderFlowArrows(prev, hs, 8);
    CHECK(arrows.valid() && arrows.width() == 64);
    CHECK(arrows.checksum() != prev.checksum());
    CHECK(!renderFlowArrows(prev, makeFlow(8, 8)).valid());
    CHECK_NEAR(shift.magnitudeAt(0, 0), 5.0, 1e-9);
    CHECK(shift.at(-3, 0).first == 0);
}

int main() {
    testEnhance();
    testRetarget();
    testInpaint();
    testFlow();
    std::cout << "media11: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}

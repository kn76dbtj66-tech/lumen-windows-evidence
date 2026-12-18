// LUMEN media17 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media17/*.cpp tests/media17/main.cpp -o /tmp/media17_tests
#include "lumen/media17/media17.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>

using namespace lumen::media17;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}

// --------------------------------------------------------------------- FEC
static void testFec() {
    CHECK(kFecMockOnly);
    CHECK(fecMockDisclaimer().find("mock only") != std::string::npos);
    // GF(256) field axioms on samples.
    for (int a : {1, 2, 3, 87, 200, 255}) {
        CHECK(gfMul(std::uint8_t(a), 1) == a);
        CHECK(gfMul(std::uint8_t(a), 0) == 0);
        auto inv = gfInv(std::uint8_t(a));
        CHECK(inv && gfMul(std::uint8_t(a), *inv) == 1);
        CHECK(gfPow(std::uint8_t(a), 0) == 1);
        CHECK(gfPow(std::uint8_t(a), 255) == 1);  // multiplicative order
        auto q = gfDiv(gfMul(std::uint8_t(a), 53), 53);
        CHECK(q && *q == a);
    }
    CHECK(!gfInv(0));
    CHECK(!gfDiv(1, 0));
    CHECK(gfPow(2, -1) == *gfInv(2));

    // Systematic erasure shards: any k of k+m recover.
    std::vector<std::vector<std::uint8_t>> data(6,
                                                std::vector<std::uint8_t>(40));
    std::uint32_t s = 7;
    for (auto& shard : data)
        for (auto& b : shard) b = std::uint8_t(lcg(s) & 0xff);
    auto set = erasureEncode(data, 3);
    CHECK(set && set->valid());
    CHECK(set->shards.size() == 9);
    for (int i = 0; i < 6; ++i) CHECK(set->shards[std::size_t(i)] == data[std::size_t(i)]);
    CHECK_NEAR(set->overheadRatio(), 1.5, 1e-9);
    // Exhaustive: every choice of 3 losses out of 9 recovers.
    std::vector<int> idx(9);
    std::iota(idx.begin(), idx.end(), 0);
    int combos = 0;
    for (int a = 0; a < 9; ++a)
        for (int b = a + 1; b < 9; ++b)
            for (int c = b + 1; c < 9; ++c) {
                std::vector<bool> present(9, true);
                present[std::size_t(a)] = present[std::size_t(b)] =
                    present[std::size_t(c)] = false;
                auto rec = erasureDecode(*set, present);
                CHECK(rec && *rec == data);
                ++combos;
            }
    CHECK(combos == 84);
    // 4 losses: not enough survivors.
    std::vector<bool> tooFew(9, true);
    tooFew[0] = tooFew[1] = tooFew[2] = tooFew[3] = false;
    CHECK(!erasureDecode(*set, tooFew));
    CHECK(!erasureEncode({}, 2));
    CHECK(!erasureEncode(data, 0));
    CHECK(!erasureEncode({{1, 2}, {3}}, 1));  // ragged shards

    // Blob round-trip with padding trim.
    std::vector<std::uint8_t> blob(1000);
    for (auto& b : blob) b = std::uint8_t(lcg(s) & 0xff);
    auto enc = erasureEncodeBlob(blob, 8, 4);
    CHECK(enc && enc->valid());
    std::vector<bool> present(12, true);
    present[0] = present[3] = present[9] = present[11] = false;
    auto dec = erasureDecodeBlob(*enc, present);
    CHECK(dec && *dec == blob);
    CHECK(!erasureEncodeBlob({}, 4, 2));

    // Byte codeword.
    auto cw = rsEncodeBytes({10, 20, 30, 40, 50}, 3);
    CHECK(cw && cw->size() == 8);
    CHECK((*cw)[0] == 10 && (*cw)[4] == 50);  // systematic
    std::vector<bool> p8(8, true);
    p8[1] = p8[4] = p8[7] = false;
    auto recBytes = rsRecoverBytes(*cw, 5, p8);
    CHECK(recBytes && (*recBytes)[1] == 20 && (*recBytes)[4] == 50);

    // Shamir: threshold 3 of 5; any 3 combine, 2 give a wrong secret.
    std::vector<std::uint8_t> secret = {'L', 'U', 'M', 'E', 'N', '-', '1', '7'};
    auto shares = shamirSplit(secret, 3, 5, 42);
    CHECK(shares && shares->size() == 5);
    std::set<int> xs;
    for (auto& sh : *shares) xs.insert(sh.x);
    CHECK(xs.size() == 5 && !xs.count(0));
    for (int a = 0; a < 5; ++a)
        for (int b = a + 1; b < 5; ++b)
            for (int c = b + 1; c < 5; ++c) {
                auto got = shamirCombine(
                    {(*shares)[std::size_t(a)], (*shares)[std::size_t(b)],
                     (*shares)[std::size_t(c)]});
                CHECK(got && *got == secret);
            }
    auto twoShares = shamirCombine({(*shares)[0], (*shares)[1]});
    CHECK(twoShares && *twoShares != secret);  // threshold property
    auto allShares = shamirCombine(*shares);
    CHECK(allShares && *allShares == secret);
    CHECK(!shamirCombine({(*shares)[0], (*shares)[0]}));  // duplicate x
    CHECK(!shamirSplit(secret, 6, 5));
    CHECK(!shamirSplit({}, 2, 3));
    // Deterministic per seed; share serialisation round-trips.
    auto shares2 = shamirSplit(secret, 3, 5, 42);
    CHECK(shares2 && *shares2 == *shares);
    auto parsedShare = ShamirShare::parse((*shares)[2].serialize());
    CHECK(parsedShare && *parsedShare == (*shares)[2]);
    CHECK(!ShamirShare::parse("share17 x=0 y=abcd"));
    CHECK(!ShamirShare::parse("share17 x=1 y=xyz"));

    // Interleaving: round-trip + burst spreading.
    std::vector<std::uint8_t> block(48);
    std::iota(block.begin(), block.end(), 0);
    auto interleaved = interleaveBlock(block, 6, 8);
    CHECK(interleaved.size() == 48 && interleaved != block);
    CHECK(deinterleaveBlock(interleaved, 6, 8) == block);
    CHECK(interleaveBlock(block, 5, 8).empty());
    // A burst of 12 hits at most 2 positions of any original row of 6.
    CHECK(worstRowHitsAfterBurst(6, 8, 12) == 2);
    CHECK(worstRowHitsAfterBurst(6, 8, 6) == 1);
    CHECK(worstRowHitsAfterBurst(6, 8, 48) == 8);

    // Mock channel + reliability maths vs Monte-Carlo.
    ChannelOptions ch;
    ch.lossRate = 0.0;
    auto all = mockChannelSurvivors(10, ch);
    CHECK(all.size() == 10 &&
          std::all_of(all.begin(), all.end(), [](bool v) { return v; }));
    ch.lossRate = 1.0;
    auto none = mockChannelSurvivors(10, ch);
    CHECK(std::none_of(none.begin(), none.end(), [](bool v) { return v; }));
    ch.lossRate = 0.0;
    ch.burstLength = 3;
    auto burst = mockChannelSurvivors(10, ch);
    CHECK(std::count(burst.begin(), burst.end(), false) == 3);
    CHECK(mockChannelSurvivors(0, ch).empty());
    CHECK_NEAR(erasureSuccessProbability(8, 0, 0.0), 1.0, 1e-12);
    CHECK_NEAR(erasureSuccessProbability(8, 4, 1.0), 0.0, 1e-12);
    double exact = erasureSuccessProbability(8, 4, 0.2);
    double mc = simulateErasureTrials(8, 4, 0.2, 20000, 5);
    CHECK(exact > 0.9 && exact < 1.0);
    CHECK_NEAR(mc, exact, 0.02);
    CHECK(erasureSuccessProbability(0, 2, 0.1) == -1);
    // More parity never hurts.
    CHECK(erasureSuccessProbability(8, 6, 0.3) >
          erasureSuccessProbability(8, 2, 0.3));

    auto plan = suggestFecPlan(16, 0.15, 0.999);
    CHECK(plan.validate().empty());
    CHECK(plan.predictedReliability >= 0.999);
    CHECK(erasureSuccessProbability(16, plan.parityShards - 1, 0.15) < 0.999);
    auto parsed = FecPlan::parse(plan.serialize());
    CHECK(parsed && parsed->dataShards == 16 &&
          parsed->parityShards == plan.parityShards);
    CHECK(!FecPlan::parse("media17-fec-plan/1 k=0 m=2 loss=0.1 target=0.9"));
    CHECK(suggestFecPlan(16, 0.0).parityShards == 1);
}

// ----------------------------------------------------------------- saliency
static Frame popOutScene(int w, int h) {
    // Uniform grey field with one bright red disc off-centre.
    Frame f(w, h, {110, 110, 110, 255});
    int cx = w * 3 / 4, cy = h / 4, r = std::min(w, h) / 8;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r)
                f.set(x, y, {240, 30, 30, 255});
    return f;
}

static void testSaliency() {
    Frame scene = popOutScene(128, 96);
    auto cs = centreSurroundSaliency(scene);
    CHECK(cs.valid() && cs.width == 128 && cs.height == 96);
    auto peak = cs.peak();
    // Peak sits on/near the disc (centre 96,24 radius 12).
    CHECK(std::hypot(peak.first - 96, peak.second - 24) < 20);
    CHECK(cs.at(96, 24) > cs.at(8, 88) + 0.3);
    CHECK(cs.coverageAbove(0.5) < 0.3);  // saliency is sparse
    auto centroid = cs.centroid();
    CHECK(centroid.first > 64);  // mass pulled toward the disc

    auto sr = spectralResidualSaliency(scene);
    CHECK(sr.valid());
    CHECK(sr.at(96, 24) > sr.at(8, 88));
    auto srPeak = sr.peak();
    CHECK(std::hypot(srPeak.first - 96, srPeak.second - 24) < 32);

    // Flat frame: no strong peak anywhere.
    Frame flat(64, 64, {128, 128, 128, 255});
    auto flatMap = centreSurroundSaliency(flat);
    CHECK(flatMap.valid() && flatMap.coverageAbove(0.9) < 0.05);
    CHECK(!spectralResidualSaliency(Frame()).valid());
    CHECK(!centreSurroundSaliency(Frame()).valid());

    auto combined = combineSaliency({cs, sr}, {0.6, 0.4});
    CHECK(combined.valid());
    double discMax = 0;
    for (int y = 12; y < 36; ++y)
        for (int x = 84; x < 108; ++x)
            discMax = std::max(discMax, combined.at(x, y));
    CHECK(discMax > 0.7);  // centre-surround peaks on the disc rim
    CHECK(!combineSaliency({cs, sr}, {1.0}).valid());
    CHECK(!combineSaliency({cs}, {-1.0}).valid());

    auto biased = applyCentreBias(cs, 0.35);
    CHECK(biased.valid());
    // Centre bias can only demote the far corner relative to centre.
    CHECK(biased.at(2, 2) <= cs.at(2, 2) + 1e-9 || biased.peak() != cs.peak());

    // Fixations: first on the disc, inhibition spreads the rest out.
    auto fix = predictFixations(cs, 5, 16);
    CHECK(fix.size() == 5);
    CHECK(std::hypot(fix[0].x - 96, fix[0].y - 24) < 20);
    for (std::size_t i = 1; i < fix.size(); ++i)
        CHECK(std::hypot(fix[i].x - fix[0].x, fix[i].y - fix[0].y) > 8);
    for (std::size_t i = 1; i < fix.size(); ++i)
        CHECK(fix[i].score <= fix[i - 1].score + 1e-9);
    CHECK(predictFixations(cs, 0).empty());

    // Metrics: fixations on the disc score well; corner fixations badly.
    std::vector<std::pair<int, int>> onDisc = {{96, 24}, {92, 20}, {100, 28}};
    std::vector<std::pair<int, int>> inCorner = {{2, 90}, {6, 92}, {2, 86}};
    CHECK(saliencyAuc(cs, onDisc) > 0.9);
    CHECK(saliencyAuc(cs, inCorner) < 0.5);
    CHECK(saliencyNss(cs, onDisc) > 1.0);
    CHECK(saliencyNss(cs, inCorner) < saliencyNss(cs, onDisc));
    CHECK(saliencyAuc(cs, {}) == -1);
    CHECK(saliencyAuc(cs, {{9999, 0}}) == -1);
    CHECK_NEAR(saliencyCorrelation(cs, cs), 1.0, 1e-9);
    CHECK(saliencyCorrelation(cs, sr) > 0);
    CHECK_NEAR(saliencyKlDivergence(cs, cs), 0.0, 1e-9);
    CHECK(saliencyKlDivergence(cs, sr) > 0);
    CHECK_NEAR(saliencySimilarity(cs, cs), 1.0, 1e-9);
    CHECK(saliencySimilarity(cs, sr) > 0 && saliencySimilarity(cs, sr) < 1);
    CHECK(cs.entropyBits() > 0 &&
          cs.entropyBits() < std::log2(128.0 * 96.0));

    auto overlay = saliencyOverlay(scene, cs, 0.6);
    CHECK(overlay.valid() && overlay.width() == 128);
    CHECK(*overlay.at(96, 24) != *scene.at(96, 24));
    CHECK(!saliencyOverlay(scene, sr, 0.5).valid() == false);  // same size ok
    SaliencyMap wrong;
    wrong.width = 4; wrong.height = 4; wrong.values.assign(16, 0.5);
    CHECK(!saliencyOverlay(scene, wrong).valid());

    auto plan = suggestSaliencyPlan(scene);
    CHECK(plan.validate().empty());
    CHECK(plan.frameEntropyBits > 0);
    auto parsed = SaliencyPlan::parse(plan.serialize());
    CHECK(parsed && parsed->method == plan.method &&
          parsed->fixationCount == plan.fixationCount);
    CHECK(!SaliencyPlan::parse("media17-saliency-plan/1 method=nope fixations=3"));
    CHECK(saliencyMethodFromString(toString(SaliencyMethod::Combined)) ==
          SaliencyMethod::Combined);
    // Busy noise frame gets the busy treatment.
    Frame noise(96, 96);
    std::uint32_t s = 3;
    for (auto& p : noise.pixels())
        p = {std::uint8_t(lcg(s) & 0xff), std::uint8_t(lcg(s) & 0xff),
             std::uint8_t(lcg(s) & 0xff), 255};
    auto busyPlan = suggestSaliencyPlan(noise);
    CHECK(busyPlan.method == SaliencyMethod::CentreSurround);
    CHECK(busyPlan.fixationCount > suggestSaliencyPlan(flat).fixationCount);
}

// -------------------------------------------------------------- stereogram
static void testStereogram() {
    CHECK(kStereogramMockOnly);
    CHECK(stereogramMockDisclaimer().find("mock only") != std::string::npos);

    auto disc = makeDepthShape(384, 192, DepthShape::Disc);
    CHECK(disc.valid());
    CHECK_NEAR(disc.at(192, 96), 0.9, 1e-9);
    CHECK_NEAR(disc.at(2, 2), 0.15, 1e-9);
    CHECK(disc.maxDepth() > disc.meanDepth() &&
          disc.meanDepth() > disc.minDepth());
    auto sphere = makeDepthShape(128, 128, DepthShape::Sphere);
    CHECK(sphere.at(64, 64) > sphere.at(64, 40));
    CHECK(sphere.at(64, 40) > sphere.at(2, 2));
    CHECK(!makeDepthShape(2, 2, DepthShape::Disc).valid());
    CHECK(depthShapeFromString(toString(DepthShape::Pyramid)) ==
          DepthShape::Pyramid);
    CHECK(!depthShapeFromString("blob"));
    Frame white(16, 16, {255, 255, 255, 255});
    CHECK_NEAR(depthFromLuminance(white).meanDepth(), 1.0, 1e-9);
    CHECK_NEAR(depthFromLuminance(white, true).meanDepth(), 0.0, 1e-9);

    StereogramOptions o;
    o.eyeSeparationPx = 96;
    o.depthFactor = 0.35;
    CHECK(o.validate().empty());
    CHECK(o.periodForDepth(0) == 96);
    CHECK(o.periodForDepth(1) == 62);  // 96 * 0.65 = 62.4
    CHECK_NEAR(o.depthForPeriod(96), 0.0, 1e-9);
    CHECK_NEAR(o.depthForPeriod(o.periodForDepth(0.9)), 0.9, 0.02);
    StereogramOptions bad = o;
    bad.depthFactor = 2;
    CHECK(!bad.validate().empty());

    auto sirds = generateAutostereogram(disc, o);
    CHECK(sirds.valid() && sirds.width() == 384);
    // Deterministic per seed, different seed -> different dots.
    CHECK(generateAutostereogram(disc, o).checksum() == sirds.checksum());
    StereogramOptions o2 = o;
    o2.seed = 99;
    CHECK(generateAutostereogram(disc, o2).checksum() != sirds.checksum());
    // Background region repeats with the background period exactly.
    int bgPeriod = o.periodForDepth(0.15);
    auto bgShift = estimateLocalShift(sirds, {200, 8, 170, 40}, 40, 110);
    CHECK(bgShift.valid && bgShift.shiftPx == bgPeriod);
    CHECK(bgShift.meanAbsDiff < 1e-9);
    CHECK(bgShift.confidence > 0.5);
    // Disc interior repeats with the shorter near period: depth recovered.
    int discPeriod = o.periodForDepth(0.9);
    auto discShift =
        estimateLocalShift(sirds, {150, 76, 170, 40}, 40, 110);
    CHECK(discShift.valid && discShift.shiftPx == discPeriod);
    CHECK(discShift.shiftPx < bgShift.shiftPx);
    CHECK_NEAR(o.depthForPeriod(discShift.shiftPx), 0.9, 0.02);
    CHECK(!estimateLocalShift(sirds, {0, 0, 10, 10}, 40, 110).valid);
    CHECK(!generateAutostereogram(disc, bad).valid());
    DepthMap narrow = makeDepthShape(64, 64, DepthShape::Disc);
    CHECK(!generateAutostereogram(narrow, o).valid());  // width <= eye sep

    // Wallpaper style: pattern strip repeats.
    Frame pattern(96, 48);  // one full eye-separation wide
    std::uint32_t s = 11;
    for (auto& p : pattern.pixels()) {
        auto v = std::uint8_t(lcg(s) & 0xff);
        p = {v, std::uint8_t(255 - v), 128, 255};
    }
    DepthMap flatDepth;
    flatDepth.width = 384;
    flatDepth.height = 96;
    flatDepth.depth.assign(384 * 96, 0.0);
    auto wallpaper = generateAutostereogram(flatDepth, o, &pattern);
    CHECK(wallpaper.valid());
    auto flatShift = estimateLocalShift(wallpaper, {120, 10, 200, 60}, 40, 140);
    CHECK(flatShift.valid && flatShift.shiftPx == 96);
    CHECK(flatShift.meanAbsDiff < 1e-9);

    // Lenticular: 720dpi / 40lpi = 18 px per lens; 3 views -> 6px strips.
    LenticularOptions lo;
    CHECK(lo.validate().empty());
    CHECK_NEAR(lo.pixelsPerLens(), 18.0, 1e-9);
    CHECK_NEAR(lo.lensPitchMm(), 0.635, 1e-9);
    CHECK_NEAR(lo.stripWidthPx(3), 6.0, 1e-9);
    CHECK(lo.viewAngleDeg(3) > 0 && lo.viewAngleDeg(6) < lo.viewAngleDeg(3));
    CHECK_NEAR(lo.crosstalk(3), 0.0, 1e-12);
    LenticularOptions mis = lo;
    mis.misalignmentPx = 3;
    CHECK_NEAR(mis.crosstalk(3), 0.5, 1e-9);
    mis.misalignmentPx = 60;
    CHECK_NEAR(mis.crosstalk(3), 1.0, 1e-12);
    LenticularOptions badLo = lo;
    badLo.lensesPerInch = 0;
    CHECK(!badLo.validate().empty());

    std::vector<Frame> views = {Frame(180, 60, {255, 0, 0, 255}),
                                Frame(180, 60, {0, 255, 0, 255}),
                                Frame(180, 60, {0, 0, 255, 255})};
    auto interlaced = interlaceLenticular(views, lo);
    CHECK(interlaced.valid());
    // Column ownership cycles every 6 px within each 18px lens.
    CHECK(interlaced.at(0, 0)->r == 255);
    CHECK(interlaced.at(6, 0)->g == 255);
    CHECK(interlaced.at(12, 0)->b == 255);
    CHECK(interlaced.at(18, 0)->r == 255);
    for (int v = 0; v < 3; ++v) {
        auto back = deinterlaceLenticular(interlaced, v, 3, lo);
        CHECK(back.valid());
        // Solid-colour views reconstruct exactly.
        CHECK(back.checksum() == views[std::size_t(v)].checksum());
    }
    CHECK(!interlaceLenticular({}, lo).valid());
    CHECK(!deinterlaceLenticular(interlaced, 3, 3, lo).valid());

    auto plan = suggestStereogramPlan(disc, 3);
    CHECK(plan.validate().empty());
    CHECK(plan.eyeSeparationPx == 48);  // 384/8
    CHECK(plan.predictedCrosstalk > 0 && plan.predictedCrosstalk < 1);
    auto parsed = StereogramPlan::parse(plan.serialize());
    CHECK(parsed && parsed->eyeSeparationPx == plan.eyeSeparationPx &&
          parsed->lenticularViews == 3);
    CHECK(!StereogramPlan::parse("media17-stereogram-plan/1 eyeSep=4"));
}

// ------------------------------------------------------------------- splat
static void testSplat() {
    Splat2D s;
    s.x = 50; s.y = 40; s.scaleX = 10; s.scaleY = 4; s.opacity = 0.9;
    CHECK(s.validate().empty());
    CHECK_NEAR(s.area(), 3.14159265358979 * 40, 1e-6);
    CHECK_NEAR(s.mahalanobis2(50, 40), 0.0, 1e-12);
    CHECK_NEAR(s.mahalanobis2(60, 40), 1.0, 1e-9);   // 1 sigma along x
    CHECK_NEAR(s.mahalanobis2(50, 44), 1.0, 1e-9);   // 1 sigma along y
    CHECK_NEAR(s.weightAt(50, 40), 0.9, 1e-12);
    CHECK(s.weightAt(50 + 31, 40) == 0);              // beyond 3 sigma
    // Anisotropy: same pixel distance weighs more along the long axis.
    CHECK(s.weightAt(58, 40) > s.weightAt(50, 48));
    Splat2D rotated = s;
    rotated.rotationDeg = 90;
    CHECK(rotated.weightAt(50, 48) > rotated.weightAt(58, 40));
    auto bounds = s.bounds(100, 80);
    CHECK(bounds.x <= 50 && bounds.x + bounds.w > 50);
    CHECK(bounds.w > bounds.h);
    Splat2D badSplat = s;
    badSplat.scaleX = -1;
    CHECK(!badSplat.validate().empty());

    // Render: centre takes the splat colour, corners stay background.
    SplatScene scene;
    scene.width = 100; scene.height = 80;
    scene.background = {0, 0, 0, 255};
    Splat2D red = s;
    red.r = 1; red.g = 0; red.b = 0; red.opacity = 1;
    scene.splats = {red};
    CHECK(scene.valid());
    auto rendered = renderSplats(scene);
    CHECK(rendered.valid());
    CHECK(rendered.at(50, 40)->r == 255);
    CHECK(rendered.at(0, 0)->r == 0);
    CHECK(rendered.at(56, 40)->r > rendered.at(50, 46)->r);
    // Painter order: later splat wins at the overlap.
    Splat2D blue = red;
    blue.r = 0; blue.b = 1;
    scene.splats.push_back(blue);
    auto over = renderSplats(scene);
    CHECK(over.at(50, 40)->b == 255 && over.at(50, 40)->r == 0);
    CHECK_NEAR(scene.meanOpacity(), 1.0, 1e-12);
    CHECK(scene.estimatedBytes() == 32 + 2 * 36);
    CHECK(!renderSplats(SplatScene()).valid());

    // Tile binning accounting.
    auto bin = binSplats(scene, 16);
    CHECK(bin.valid && bin.tilesX == 7 && bin.tilesY == 5);
    CHECK(bin.maxPerTile == 2);  // both splats share their tiles
    CHECK(bin.totalTouches > 0 && bin.meanPerTile() > 0);
    CHECK(!binSplats(scene, 0).valid);

    // Serialisation round-trip.
    auto parsedScene = SplatScene::parse(scene.serialize());
    CHECK(parsedScene && parsedScene->splats.size() == 2);
    CHECK_NEAR(parsedScene->splats[0].x, 50.0, 1e-4);
    CHECK(renderSplats(*parsedScene).checksum() == over.checksum());
    CHECK(!SplatScene::parse("media17-splats/1 w=10 h=10 count=1\n"));
    CHECK(!SplatScene::parse("nope"));

    // Pruning.
    SplatScene messy = scene;
    messy.splats[0].opacity = 0.05;
    CHECK(pruneSplats(messy, 0.1).splats.size() == 1);
    CHECK(pruneSplats(messy, 0.0, 10.0).splats.empty());  // area ceiling

    // Fit: gradient + disc target; splitting + EM must beat the grid seed.
    Frame target(96, 72);
    for (int y = 0; y < 72; ++y)
        for (int x = 0; x < 96; ++x) {
            std::uint8_t r = std::uint8_t(40 + x * 180 / 96);
            std::uint8_t g = std::uint8_t(40 + y * 180 / 72);
            Pixel p{r, g, 90, 255};
            if ((x - 64) * (x - 64) + (y - 24) * (y - 24) < 15 * 15)
                p = {240, 220, 40, 255};
            target.set(x, y, p);
        }
    SplatFitOptions fo;
    fo.splatCount = 160;
    fo.iterations = 30;
    auto fit = fitSplats(target, fo);
    CHECK(fit.ok);
    CHECK(int(fit.scene.splats.size()) == 160);
    CHECK(fit.splitsPerformed > 0);
    CHECK(fit.finalMse < fit.initialMse * 0.6);
    CHECK(fit.finalPsnrDb > 18);
    CHECK_NEAR(splatSceneMse(target, fit.scene), fit.finalMse, 1e-12);
    // Deterministic.
    auto fit2 = fitSplats(target, fo);
    CHECK(fit2.finalMse == fit.finalMse);
    // More splats fit better.
    SplatFitOptions foSmall = fo;
    foSmall.splatCount = 24;
    auto fitSmall = fitSplats(target, foSmall);
    CHECK(fitSmall.ok && fitSmall.finalMse > fit.finalMse);
    // Flat target fits almost exactly.
    Frame flatTarget(48, 48, {77, 150, 200, 255});
    auto fitFlat = fitSplats(flatTarget, fo);
    CHECK(fitFlat.ok && fitFlat.finalMse < 1e-4);
    CHECK(!fitSplats(Frame(), fo).ok);
    SplatFitOptions badFo = fo;
    badFo.splatCount = 0;
    CHECK(!fitSplats(target, badFo).ok);
    CHECK(splatSceneMse(target, SplatScene()) == -1);

    auto plan = suggestSplatPlan(target);
    CHECK(plan.validate().empty());
    CHECK(plan.splatCount >= 32);
    CHECK(plan.estimatedBytes == 32 + std::size_t(plan.splatCount) * 36);
    auto parsedPlan = SplatPlan::parse(plan.serialize());
    CHECK(parsedPlan && parsedPlan->splatCount == plan.splatCount);
    CHECK(!SplatPlan::parse("media17-splat-plan/1 count=0"));
    // Detailed noise needs more splats than a flat frame of same size.
    Frame noise(96, 72);
    std::uint32_t seed = 9;
    for (auto& p : noise.pixels())
        p = {std::uint8_t(lcg(seed) & 0xff), std::uint8_t(lcg(seed) & 0xff),
             std::uint8_t(lcg(seed) & 0xff), 255};
    CHECK(suggestSplatPlan(noise).splatCount >
          suggestSplatPlan(Frame(96, 72, {10, 10, 10, 255})).splatCount);
}

int main() {
    testFec();
    testSaliency();
    testStereogram();
    testSplat();
    std::cout << "media17: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

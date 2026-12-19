// LUMEN media8 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media8/*.cpp tests/media8/main.cpp -o /tmp/media8_tests
#include "lumen/media8/media8.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>

using namespace lumen::media8;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Frame grayFrame(int w, int h, int v) {
    return Frame(w, h, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
}
static Frame noisyFrame(int base, double sigma, unsigned seed) {
    Frame f = grayFrame(64, 64, base);
    std::mt19937 rng(seed);
    std::normal_distribution<double> dist(0, sigma);
    for (auto& p : f.pixels()) {
        int v = std::clamp(int(std::lround(base + dist(rng))), 0, 255);
        p = {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255};
    }
    return f;
}
static double meanLuma(const Frame& f) { return f.stats().avgLuminance * 255; }

static void testRestoration() {
    CHECK(toString(DenoiseMode::Bilateral) == "bilateral");
    CHECK(denoiseModeFromString("median") == DenoiseMode::Median3);
    CHECK(!denoiseModeFromString("magic").has_value());
    CHECK(deinterlaceModeFromString("motion") == DeinterlaceMode::MotionAdaptive);

    // Noise estimation: flat = 0, sigma 10 recovered roughly.
    CHECK_NEAR(estimateNoiseSigma(grayFrame(32, 32, 128)), 0, 1e-9);
    double est = estimateNoiseSigma(noisyFrame(128, 10, 42));
    CHECK(est > 6 && est < 15);
    CHECK(estimateNoiseSigma(Frame()) == 0);

    // Median kills salt-and-pepper, keeps mean.
    Frame sp = grayFrame(32, 32, 100);
    for (int i = 0; i < 100; ++i) sp.pixels()[std::size_t(i * 10 % 1024)] = {255, 255, 255, 255};
    Frame med = medianDenoise(sp);
    CHECK(med.valid() && meanLuma(med) < 105);
    CHECK(!medianDenoise(Frame()).valid());

    // Bilateral smooths noise but preserves a hard edge.
    Frame edge(64, 32);
    edge.fillRect({0, 0, 32, 32}, {30, 30, 30, 255});
    edge.fillRect({32, 0, 32, 32}, {220, 220, 220, 255});
    std::mt19937 rng(7);
    std::normal_distribution<double> dist(0, 8);
    for (auto& p : edge.pixels()) {
        int v = std::clamp(int(p.r + std::lround(dist(rng))), 0, 255);
        p = {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255};
    }
    Frame bil = bilateralDenoise(edge, 1.5, 25);
    CHECK(estimateNoiseSigma(bil) < estimateNoiseSigma(edge) * 0.7);
    CHECK(bil.at(30, 16)->r < 80);    // edge not smeared across
    CHECK(bil.at(34, 16)->r > 170);

    // Temporal: static noise averages down; moving pixel is not ghosted.
    Frame cur = noisyFrame(120, 12, 1);
    Frame tmp = temporalDenoise(noisyFrame(120, 12, 2), cur,
                                noisyFrame(120, 12, 3), 1.0);
    CHECK(estimateNoiseSigma(tmp) < estimateNoiseSigma(cur));
    Frame still = grayFrame(16, 16, 50), moved = grayFrame(16, 16, 50);
    moved.set(8, 8, {250, 250, 250, 255});
    Frame tg = temporalDenoise(still, moved, still, 1.0, 24);
    CHECK(tg.at(8, 8)->r == 250);  // motion gate kept the bright pixel
    CHECK(!temporalDenoise(still, cur, still, 0.5).valid());

    // Blockiness: 8px constant blocks score high; deblock reduces boundary step.
    Frame blocks(64, 64);
    for (int by = 0; by < 8; ++by)
        for (int bx = 0; bx < 8; ++bx) {
            int v = 60 + ((bx + by) % 2) * 80;
            blocks.fillRect({bx * 8, by * 8, 8, 8},
                            {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
        }
    CHECK(blockinessScore(blocks) > 0.5);
    CHECK(blockinessScore(grayFrame(64, 64, 90)) == 0);
    Frame deblocked = deblock(blocks, 8, 1.0);
    int stepBefore = std::abs(blocks.at(8, 4)->r - blocks.at(7, 4)->r);
    int stepAfter = std::abs(deblocked.at(8, 4)->r - deblocked.at(7, 4)->r);
    CHECK(stepAfter < stepBefore);
    CHECK(!deblock(blocks, 1).valid());

    // Banding: slow staircase gradient scores > smooth/noisy; deband dithers.
    Frame stairs(128, 16);
    for (int x = 0; x < 128; ++x) {
        int v = 100 + x / 8;
        for (int y = 0; y < 16; ++y)
            stairs.set(x, y, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
    }
    CHECK(bandingScore(stairs) > 0.2);
    Frame debanded = deband(stairs, 1.0, 1.0);
    CHECK(debanded.valid());
    CHECK_NEAR(meanLuma(debanded), meanLuma(stairs), 3);

    // Detail + unsharp: sharpening increases detail of a soft edge.
    Frame soft(32, 32);
    for (int x = 0; x < 32; ++x) {
        int v = std::clamp(40 + x * 6, 0, 255);
        for (int y = 0; y < 32; ++y)
            soft.set(x, y, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
    }
    CHECK(detailScore(soft) > 0);
    CHECK(detailScore(grayFrame(32, 32, 7)) == 0);
    Frame sharp = unsharpMask(soft, 1.5, 1);
    CHECK(detailScore(sharp) >= detailScore(soft));

    // Deinterlace: weave identity, bob fills odd lines from neighbours,
    // motion-adaptive keeps static woven lines.
    Frame inter(16, 16);
    for (int y = 0; y < 16; ++y) {
        int v = (y % 2 == 0) ? 200 : 20;
        for (int x = 0; x < 16; ++x)
            inter.set(x, y, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
    }
    CHECK(deinterlace(inter, DeinterlaceMode::Weave).checksum() == inter.checksum());
    Frame bob = deinterlace(inter, DeinterlaceMode::Bob, true);
    CHECK(bob.at(4, 2)->r == 200);   // kept line untouched
    CHECK(bob.at(4, 3)->r == 200);   // interpolated from kept neighbours
    Frame bobBottom = deinterlace(inter, DeinterlaceMode::Bob, false);
    CHECK(bobBottom.at(4, 3)->r == 20);
    Frame maStatic = deinterlace(inter, DeinterlaceMode::MotionAdaptive, true, &inter);
    CHECK(maStatic.checksum() == inter.checksum());  // nothing moved
    Frame prevDiff = grayFrame(16, 16, 200);
    Frame maMoving = deinterlace(inter, DeinterlaceMode::MotionAdaptive, true, &prevDiff);
    CHECK(maMoving.at(4, 3)->r == 200);  // moved: bobbed

    // Stabilisation: smoothing damps jitter, corrections invert, crop grows.
    std::vector<CameraPoint> path;
    for (int i = 0; i < 21; ++i)
        path.push_back({i * 0.04, (i % 2 ? 6.0 : -6.0), 0, 0});
    auto smoothed = smoothCameraPath(path, 5, 1.0);
    CHECK(smoothed.size() == path.size());
    CHECK(std::abs(smoothed[10].xPx) < 6);
    auto identity = smoothCameraPath(path, 1, 1.0);
    CHECK_NEAR(identity[3].xPx, path[3].xPx, 1e-9);
    auto corr = stabilizationCorrections(path, smoothed);
    CHECK_NEAR(corr[10].xPx, smoothed[10].xPx - path[10].xPx, 1e-9);
    CropBudget crop = stabilizationCrop(corr, 1920, 1080);
    CHECK(crop.scale > 1.0 && crop.cropXPx > 0 && crop.feasible);
    CropBudget none = stabilizationCrop({}, 1920, 1080);
    CHECK(none.scale == 1.0 && none.feasible);
    CropBudget huge = stabilizationCrop({{0, 900, 0, 0}}, 1920, 1080, 1.1);
    CHECK(!huge.feasible);
    Frame shifted = translateFrame(grayFrame(16, 16, 80), 4, 0);
    CHECK(shifted.at(0, 8)->r == 0);    // exposed fill
    CHECK(shifted.at(10, 8)->r == 80);
    CHECK(translateFrame(grayFrame(16, 16, 80), 0, 0).checksum() ==
          grayFrame(16, 16, 80).checksum());

    // Suggest-only plan + serialization round-trip.
    RestorationPlan plan = suggestRestoration(noisyFrame(128, 16, 9));
    CHECK(plan.denoise == DenoiseMode::Median3);
    CHECK(plan.confidence01 > 0 && plan.confidence01 <= 1);
    CHECK(plan.reason.find("suggest-only") != std::string::npos);
    auto parsed = RestorationPlan::parse(plan.serialize());
    CHECK(parsed.has_value());
    CHECK(parsed->denoise == plan.denoise);
    CHECK_NEAR(parsed->confidence01, plan.confidence01, 1e-3);
    CHECK(!RestorationPlan::parse("denoise=magic").has_value());
    CHECK(suggestRestoration(grayFrame(32, 32, 100)).denoise == DenoiseMode::None);
    CHECK(suggestRestoration(Frame()).confidence01 == 0);
}

static void testImmersive() {
    CHECK(stereoLayoutFromString("sbs") == StereoLayout::SideBySide);
    CHECK(toString(CubeFace::Top) == "top");

    // Equirect: yaw gradient wraps; centre/poles sample as expected.
    Frame eq(360, 180);
    for (int x = 0; x < 360; ++x) {
        int v = std::min(x, 360 - x);  // 0 at seam, 180 at centre
        for (int y = 0; y < 180; ++y)
            eq.set(x, y, {std::uint8_t(v % 256), std::uint8_t(y), 0, 255});
    }
    CHECK_NEAR(equirectSample(eq, 0, 0).r, 180, 2);    // u=0.5 -> x~180
    CHECK_NEAR(equirectSample(eq, -180, 0).r, 0, 2);
    CHECK_NEAR(equirectSample(eq, 180, 0).r, 0, 2);    // wrap
    CHECK(equirectSample(eq, 0, 90).g < 3);             // zenith row
    CHECK(equirectSample(eq, 0, -90).g > 176);

    // Viewport looking at a bright spot centred at yaw 0.
    Frame scene = grayFrame(360, 180, 20);
    scene.fillRect({170, 80, 20, 20}, {255, 255, 255, 255});
    Frame vp = renderViewport(scene, 64, 64, {0, 0, 60});
    CHECK(vp.valid() && vp.at(32, 32)->r > 200);
    CHECK(vp.at(2, 2)->r < 60);
    Frame vpAway = renderViewport(scene, 64, 64, {180, 0, 60});
    CHECK(vpAway.at(32, 32)->r < 60);
    // Right side of viewport sees yaw>0 content: spot at yaw +30.
    Frame sceneR = grayFrame(360, 180, 20);
    sceneR.fillRect({200, 80, 20, 20}, {255, 255, 255, 255});  // u~0.58 yaw~30
    Frame vpR = renderViewport(sceneR, 64, 64, {0, 0, 90});
    CHECK(vpR.at(52, 32)->r > vpR.at(12, 32)->r);
    CHECK(!renderViewport(scene, 64, 64, {0, 0, 190}).valid());
    CHECK(!(Viewport{0, 120, 90}.validate().empty()));

    // Cubemap faces + strip.
    CHECK(cubemapFace(scene, CubeFace::Front, 32).at(16, 16)->r > 200);
    CHECK(cubemapFace(scene, CubeFace::Back, 32).at(16, 16)->r < 60);
    Frame strip = cubemapStrip(scene, 32);
    CHECK(strip.width() == 192 && strip.height() == 32);

    // Fisheye round trip keeps the centre colour; corners outside cone black.
    Frame fish = equirectToFisheye(scene, 128, 180);
    CHECK(fish.at(64, 64)->r > 200);
    CHECK(fish.at(1, 1)->r == 0);
    Frame back = fisheyeToEquirect(fish, 360, 180, 180);
    CHECK(back.at(180, 90)->r > 150);
    CHECK(back.at(0, 90)->r < 60);  // behind camera: outside 180 cone

    // Stereo pack/unpack round-trips; anaglyph mixes channels.
    Frame left(16, 8, {200, 10, 10, 255}), right(16, 8, {10, 20, 220, 255});
    Frame sbs = packStereo(left, right, StereoLayout::SideBySide);
    CHECK(sbs.width() == 32 && sbs.height() == 8);
    auto un = unpackStereo(sbs, StereoLayout::SideBySide);
    CHECK(un.first.checksum() == left.checksum());
    CHECK(un.second.checksum() == right.checksum());
    Frame tab = packStereo(left, right, StereoLayout::TopBottom);
    CHECK(tab.width() == 16 && tab.height() == 16);
    auto unTab = unpackStereo(tab, StereoLayout::TopBottom);
    CHECK(unTab.second.checksum() == right.checksum());
    Frame ana = packStereo(left, right, StereoLayout::Anaglyph);
    CHECK(ana.at(0, 0)->r == 200 && ana.at(0, 0)->g == 20 && ana.at(0, 0)->b == 220);
    CHECK(!unpackStereo(ana, StereoLayout::Anaglyph).first.valid());
    CHECK(!packStereo(left, Frame(8, 8), StereoLayout::SideBySide).valid());

    // Convergence shift moves eyes oppositely.
    Frame dot = grayFrame(32, 16, 0);
    dot.set(16, 8, {255, 255, 255, 255});
    auto shifted = shiftStereo(dot, dot, 4);
    CHECK(shifted.first.at(18, 8)->r > 200);
    CHECK(shifted.second.at(14, 8)->r > 200);

    // Depth synthesis: flat depth = no disparity; near plane shifts.
    auto flat = depthToStereo(dot, grayFrame(32, 16, 128), 8);
    CHECK_NEAR(flat.first.at(16, 8)->r, 255, 40);
    Frame nearDepth = grayFrame(32, 16, 255);
    auto nearPair = depthToStereo(dot, nearDepth, 8);
    CHECK(nearPair.first.at(18, 8)->r > nearPair.first.at(16, 8)->r);
    CHECK(!depthToStereo(dot, Frame(4, 4), 8).first.valid());

    // Disparity estimation recovers a +5 shift.
    Frame base(64, 32, {0, 0, 0, 255});
    base.fillRect({20, 10, 10, 12}, {255, 255, 255, 255});
    Frame shiftedR = translateFrame(base, 5, 0);
    auto disp = estimateDisparity(base, shiftedR, 16);
    CHECK(disp.shiftPx == 5);
    CHECK(disp.confidence01 > 0.8);
    CHECK(estimateDisparity(base, base, 16).shiftPx == 0);

    // Suggest-only layout choice.
    CHECK(suggestStereoLayout(960, 1080, 1920, 1080, false).layout ==
          StereoLayout::SideBySide);
    CHECK(suggestStereoLayout(1920, 540, 1920, 1080, false).layout ==
          StereoLayout::TopBottom);
    CHECK(suggestStereoLayout(1920, 1080, 1920, 1080, true).layout ==
          StereoLayout::Anaglyph);
    CHECK(suggestStereoLayout(0, 0, 0, 0, false).confidence01 == 0);
}

static void testAnalysis() {
    Frame black = grayFrame(32, 32, 0), white = grayFrame(32, 32, 255);
    auto hist = lumaHistogram(black, 32);
    CHECK(hist.size() == 32 && hist[0] == 1.0);
    CHECK(lumaHistogram(Frame()).empty());
    CHECK_NEAR(meanAbsDifference(black, white), 255, 1e-9);
    CHECK(meanAbsDifference(black, Frame(4, 4)) == -1);
    CHECK_NEAR(histogramDistance(black, black), 0, 1e-9);
    CHECK_NEAR(histogramDistance(black, white), 1, 1e-9);

    // Scene cuts: 10 dark frames, 10 bright, 10 mid.
    std::vector<Frame> seq;
    for (int i = 0; i < 10; ++i) seq.push_back(grayFrame(32, 32, 20));
    for (int i = 0; i < 10; ++i) seq.push_back(grayFrame(32, 32, 230));
    for (int i = 0; i < 10; ++i) seq.push_back(grayFrame(32, 32, 120));
    auto scores = sceneScores(seq);
    CHECK(scores.size() == 29);
    CHECK(scores[9] > 0.5 && scores[0] == 0);
    auto cuts = detectSceneCuts(seq, 0.35, 5);
    CHECK(cuts.size() == 2);
    CHECK(cuts[0].frameIndex == 10 && cuts[1].frameIndex == 20);
    auto scenes = segmentScenes(seq, cuts);
    CHECK(scenes.size() == 3);
    CHECK(scenes[1].start == 10 && scenes[1].end == 20);
    CHECK(detectSceneCuts({black}).empty());
    CHECK(segmentScenes({}, {}).empty());

    // Keyframes: distinct sharp frames preferred, minGap honoured, sorted.
    std::vector<Frame> frames;
    for (int i = 0; i < 20; ++i) {
        Frame f = grayFrame(32, 32, 30 + i * 10);
        if (i % 5 == 0) f.fillRect({8, 8, 16, 16}, {255, 255, 255, 255});
        frames.push_back(f);
    }
    auto keys = selectKeyframes(frames, 4, 3);
    CHECK(keys.size() == 4);
    CHECK(std::is_sorted(keys.begin(), keys.end()));
    for (std::size_t i = 1; i < keys.size(); ++i) CHECK(keys[i] - keys[i-1] >= 3);
    CHECK(selectKeyframes(frames, 0).empty());

    // Perceptual hash: identical = 0, inverted gradient far, duplicates cluster.
    Frame gradL(64, 64), gradR(64, 64);
    for (int x = 0; x < 64; ++x)
        for (int y = 0; y < 64; ++y) {
            int v = x * 4;
            gradL.set(x, y, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
            gradR.set(x, y, {std::uint8_t(255 - v), std::uint8_t(255 - v),
                             std::uint8_t(255 - v), 255});
        }
    CHECK(hammingDistance(perceptualHash(gradL), perceptualHash(gradL)) == 0);
    CHECK(hammingDistance(perceptualHash(gradL), perceptualHash(gradR)) > 40);
    auto clusters = clusterDuplicates({gradL, gradR, gradL, gradR}, 6);
    CHECK(clusters.size() == 2);
    CHECK(clusters[0] == std::vector<std::size_t>({0, 2}));
    auto fp1 = sequenceFingerprint({gradL, gradR});
    CHECK(fp1 == sequenceFingerprint({gradL, gradR}));
    CHECK(fp1 != sequenceFingerprint({gradR, gradL}));  // order matters
    CHECK(fingerprintHex(fp1).size() == 16);

    // Quality metrics.
    CHECK(psnrDb(black, black) > 100);
    CHECK(psnrDb(black, white) < 1);
    CHECK(psnrDb(black, Frame(4, 4)) == -1);
    CHECK_NEAR(ssimLite(gradL, gradL), 1, 1e-9);
    CHECK(ssimLite(gradL, gradR) < 0.5);
    CHECK(ssimLite(black, Frame(4, 4)) == -2);
    Frame slightlyNoisy = noisyFrame(128, 3, 5);
    CHECK(psnrDb(grayFrame(64, 64, 128), slightlyNoisy) > 30);

    // Contact sheet plan + render.
    ContactSheet sheet = planContactSheet(12, 16.0 / 9, 640, 160, 4);
    CHECK(sheet.cols == 3 && sheet.rows == 4);
    CHECK(sheet.cells.size() == 12);
    CHECK(sheet.sheetW <= 640);
    CHECK(sheet.cells[1].x == 164);
    Frame rendered = renderContactSheet({white, black}, sheet);
    CHECK(rendered.width() == sheet.sheetW);
    CHECK(rendered.at(sheet.cells[0].x + 5, sheet.cells[0].y + 5)->r == 255);
    CHECK(planContactSheet(0, 1, 640, 160).cells.empty());

    // Thumbnail timestamps inset and ordered.
    auto ts = thumbnailTimestamps(100, 5, 0.02);
    CHECK(ts.size() == 5);
    CHECK_NEAR(ts.front(), 2, 1e-9);
    CHECK_NEAR(ts.back(), 98, 1e-9);
    CHECK_NEAR(thumbnailTimestamps(100, 1)[0], 50, 1e-9);
    CHECK(thumbnailTimestamps(0, 5).empty());
}

static void testProvenance() {
    // Known vectors.
    CHECK(sha256Hex(std::string("")) ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex(std::string("abc")) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256Hex(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(crc32(std::string("123456789")) == 0xcbf43926u);
    CHECK(crc32(std::string("")) == 0);

    // Manifest build/serialize/parse/verify, incl. tamper + missing + extra.
    std::map<std::string, std::vector<std::uint8_t>> files{
        {"b/clip.mov", {1, 2, 3}}, {"a.txt", {'h', 'i'}}};
    Manifest m = buildManifest("show-2026", files);
    CHECK(m.entries.size() == 2 && m.entries[0].path == "a.txt");  // sorted
    CHECK(m.totalBytes() == 5);
    CHECK(m.find("b/clip.mov") != nullptr && m.find("nope") == nullptr);
    auto parsed = Manifest::parse(m.serialize());
    CHECK(parsed.has_value() && *parsed == m);
    CHECK(verifyManifest(m, files).clean());
    auto tampered = files;
    tampered["a.txt"] = {'h', 'o'};
    tampered.erase("b/clip.mov");
    tampered["extra.bin"] = {9};
    FixityReport rep = verifyManifest(m, tampered);
    CHECK(!rep.clean());
    CHECK(rep.mismatched == std::vector<std::string>{"a.txt"});
    CHECK(rep.missing == std::vector<std::string>{"b/clip.mov"});
    CHECK(rep.extra == std::vector<std::string>{"extra.bin"});
    CHECK(!Manifest::parse("garbage").has_value());
    Manifest bad = m;
    bad.entries[0].path = "has\ttab";
    CHECK(bad.serialize().empty());

    // Sidecar escaping + merge conflicts.
    Sidecar side{{"title", "Show = Live\nNight"}, {"codec", "hap"}};
    auto sideParsed = parseSidecar(serializeSidecar(side));
    CHECK(sideParsed.has_value() && *sideParsed == side);
    CHECK(!parseSidecar("noequals").has_value());
    CHECK(!parseSidecar("a=1\na=2\n").has_value());
    auto merge = mergeSidecars(side, {{"codec", "dxv"}, {"title", side["title"]}});
    CHECK(merge.merged["codec"] == "dxv");
    CHECK(merge.conflicts == std::vector<std::string>{"codec"});

    // Version graph: branch, ancestors, common ancestor, cycle/missing flags.
    VersionGraph g;
    CHECK(g.add({"v1", "", "first"}));
    CHECK(g.add({"v2", "v1", "edit"}));
    CHECK(g.add({"v3", "v2", "grade"}));
    CHECK(g.add({"v2b", "v1", "alt"}));
    CHECK(!g.add({"v2", "v1", "dup"}));
    CHECK(g.validate().empty());
    CHECK(g.ancestors("v3") == std::vector<std::string>({"v2", "v1"}));
    CHECK(g.isAncestor("v1", "v3") && !g.isAncestor("v3", "v1"));
    CHECK(g.commonAncestor("v3", "v2b") == std::optional<std::string>("v1"));
    CHECK(g.commonAncestor("v3", "v3") == std::optional<std::string>("v3"));
    CHECK(!g.commonAncestor("v3", "nope").has_value());
    CHECK(g.children("v1").size() == 2);
    CHECK(g.roots() == std::vector<std::string>{"v1"});
    auto gParsed = VersionGraph::parse(g.serialize());
    CHECK(gParsed.has_value() && gParsed->size() == 4);
    VersionGraph broken;
    broken.add({"a", "b", ""});
    broken.add({"b", "a", ""});
    broken.add({"c", "ghost", ""});
    CHECK(broken.validate().size() >= 2);
    CHECK(broken.ancestors("a").size() <= 2);  // cycle-safe

    // Review notes: add/resolve/range/CSV/serialize/approval gate.
    ReviewNotes notes;
    CHECK(notes.add({"n1", 12.5, "Antonio", "flash too \"hard\", fix", Severity::Major, false}));
    CHECK(notes.add({"n2", 3.0, "Claudio", "nice", Severity::Note, false}));
    CHECK(!notes.add({"n1", 1, "x", "dup", Severity::Note, false}));
    CHECK(!notes.add({"n3", -1, "x", "neg", Severity::Note, false}));
    CHECK(notes.inRange(0, 10).size() == 1);
    CHECK(notes.openCount(Severity::Major) == 1);
    std::string csv = notes.exportCsv();
    CHECK(csv.find("\"\"hard\"\"") != std::string::npos);  // RFC-4180 quoting
    CHECK(csv.find("n2") < csv.find("n1"));                // time order
    auto notesParsed = ReviewNotes::parse(notes.serialize());
    CHECK(notesParsed.has_value() && notesParsed->size() == 2);
    CHECK(notesParsed->inRange(12, 13)[0].text == "flash too \"hard\", fix");
    ApprovalGate gate = evaluateApproval(notes, {"Antonio"}, {"Antonio"});
    CHECK(!gate.approved && gate.blockers.size() == 1);
    CHECK(notes.resolve("n1"));
    CHECK(!notes.resolve("nope"));
    gate = evaluateApproval(notes, {"Antonio", "Claudio"}, {"Antonio"});
    CHECK(!gate.approved);
    gate = evaluateApproval(notes, {"Antonio"}, {"Antonio", "Antonio"});
    CHECK(gate.approved && gate.blockers.empty());
    CHECK(notes.remove("n2") && notes.size() == 1);
    CHECK(severityFromString("blocker") == Severity::Blocker);

    // Retention: legal hold wins; obsolete migrates; old+verified = review.
    AssetInfo held; held.legalHold = true; held.lastAccessDaysAgo = 5000;
    held.formatObsolete = true;
    CHECK(suggestRetention(held).action == RetentionAction::Keep);
    AssetInfo obsolete; obsolete.formatObsolete = true;
    CHECK(suggestRetention(obsolete).action == RetentionAction::MigrateFormat);
    AssetInfo old; old.lastAccessDaysAgo = 900; old.hasVerifiedCopy = true;
    CHECK(suggestRetention(old).action == RetentionAction::DeleteReview);
    AssetInfo oldNoCopy; oldNoCopy.lastAccessDaysAgo = 900;
    CHECK(suggestRetention(oldNoCopy).action == RetentionAction::ArchiveReview);
    AssetInfo fresh; fresh.lastAccessDaysAgo = 2;
    auto advice = suggestRetention(fresh);
    CHECK(advice.action == RetentionAction::Keep);
    CHECK(advice.reason.find("suggest-only") != std::string::npos);
    CHECK(toString(RetentionAction::MigrateFormat) == "migrate-format");
}

int main() {
    testRestoration();
    testImmersive();
    testAnalysis();
    testProvenance();
    std::cout << "media8: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

// LUMEN media4 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media2/*.cpp src/media4/*.cpp tests/media4/main.cpp
//        -o /tmp/media4_tests && /tmp/media4_tests
#include "lumen/media4/media4.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace lumen::media4;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static MediaTimeline sampleTimeline() {
    MediaTimeline tl("show");
    tl.addTrack({"v1", "Base", TrackKind::Video});
    tl.addTrack({"v2", "Overlay", TrackKind::Overlay});
    Clip a; a.id = "a"; a.assetId = "intro"; a.trackId = "v1";
    a.startSec = 0; a.durationSec = 10; a.sourceDurationSec = 10;
    tl.addClip(a);
    Clip b; b.id = "b"; b.assetId = "loop"; b.trackId = "v1";
    b.startSec = 10; b.durationSec = 10; b.sourceDurationSec = 4;
    b.loop = true; b.fadeInSec = 2;
    tl.addClip(b);
    Clip c; c.id = "c"; c.assetId = "logo"; c.trackId = "v2";
    c.startSec = 5; c.durationSec = 10; c.opacity = 0.8;
    tl.addClip(c);
    tl.clearHistory();
    return tl;
}

static void testTimelineBasics() {
    auto tl = sampleTimeline();
    CHECK(tl.tracks().size() == 2);
    CHECK(tl.clips().size() == 3);
    CHECK_NEAR(tl.durationSec(), 20, 1e-9);
    // Overlap rejected by default, allowed on request.
    Clip x; x.id = "x"; x.assetId = "y"; x.trackId = "v1";
    x.startSec = 5; x.durationSec = 2;
    std::string err;
    CHECK(!tl.addClip(x, OverlapPolicy::Reject, &err));
    CHECK(!err.empty());
    CHECK(tl.addClip(x, OverlapPolicy::Allow));
    CHECK(tl.removeClip("x"));
    // TrimExisting shrinks neighbours.
    Clip y; y.id = "y"; y.assetId = "z"; y.trackId = "v1";
    y.startSec = 8; y.durationSec = 4;
    CHECK(tl.addClip(y, OverlapPolicy::TrimExisting));
    CHECK_NEAR(tl.clip("a")->durationSec, 8, 1e-9);
    CHECK_NEAR(tl.clip("b")->startSec, 12, 1e-9);
    CHECK(tl.undo());
    CHECK_NEAR(tl.clip("a")->durationSec, 10, 1e-9);
    CHECK(tl.redo());
    CHECK_NEAR(tl.clip("a")->durationSec, 8, 1e-9);
    CHECK(tl.undo());
    // Locked track rejects edits.
    MediaTimeline tl2;
    Track locked{"t", "Locked", TrackKind::Video, true};
    CHECK(tl2.addTrack(locked));
    Clip c; c.id = "c"; c.assetId = "a"; c.trackId = "t"; c.durationSec = 1;
    CHECK(!tl2.addClip(c));
    CHECK(!tl.addTrack({"v1", "dup"}));
    CHECK(!tl.addClip(Clip{}));
}

static void testTimelineEvaluate() {
    auto tl = sampleTimeline();
    auto at7 = tl.evaluate(7);
    CHECK(at7.size() == 2);               // a (v1) + c (v2)
    CHECK(at7[0].trackId == "v1" && at7[1].trackId == "v2"); // bottom-to-top
    CHECK_NEAR(at7[1].opacity, 0.8, 1e-9);
    auto at11 = tl.evaluate(11);          // b fading in (1s of 2s) + c
    CHECK(at11.size() == 2);
    CHECK_NEAR(at11[0].opacity, 0.5, 1e-9);
    CHECK_NEAR(at11[0].sourceSec, 1, 1e-9);
    // Looping source wraps: b at t=19 -> local 9 -> 9 mod 4 = 1.
    auto at19 = tl.evaluate(19);
    CHECK(at19.size() == 1);
    CHECK_NEAR(at19[0].sourceSec, 1, 1e-9);
    CHECK(tl.evaluate(25).empty());
    CHECK(tl.explainAt(7).find("intro") != std::string::npos);
    CHECK(tl.explainAt(25).find("nothing") != std::string::npos);
    // Speed: 2x clip shows source twice as fast.
    CHECK(tl.setClipSpeed("a", 2.0));     // duration halves to 5
    CHECK_NEAR(tl.clip("a")->durationSec, 5, 1e-9);
    CHECK_NEAR(tl.clip("a")->sourceTimeAt(2), 4, 1e-9);
    CHECK(tl.undo());
}

static void testTimelineEditing() {
    auto tl = sampleTimeline();
    // Split.
    CHECK(tl.splitClip("a", 4, "a2"));
    CHECK_NEAR(tl.clip("a")->durationSec, 4, 1e-9);
    CHECK_NEAR(tl.clip("a2")->startSec, 4, 1e-9);
    CHECK_NEAR(tl.clip("a2")->sourceInSec, 4, 1e-9);
    CHECK(!tl.splitClip("a", 4, "a3"));   // edge, not inside
    CHECK(tl.undo());
    // Roll edit between a and b (slip b first so its head can extend).
    CHECK(tl.slipClip("b", 2));
    CHECK(tl.rollEdit("a", "b", -2));
    CHECK_NEAR(tl.clip("a")->durationSec, 8, 1e-9);
    CHECK_NEAR(tl.clip("b")->startSec, 8, 1e-9);
    CHECK_NEAR(tl.clip("b")->durationSec, 12, 1e-9);
    CHECK(tl.undo()); CHECK(tl.undo());
    // Slide c (no butt neighbours on v2): plain move.
    CHECK(tl.slideClip("c", 2));
    CHECK_NEAR(tl.clip("c")->startSec, 7, 1e-9);
    CHECK(tl.undo());
    // Slip within source limits.
    CHECK(tl.setClipSpeed("a", 1.0, true));
    CHECK(!tl.slipClip("a", 1));          // would run past 10s source
    CHECK(tl.trimTail("a", 2));           // now 8s, room to slip
    CHECK(tl.slipClip("a", 1.5));
    CHECK_NEAR(tl.clip("a")->sourceInSec, 1.5, 1e-9);
    CHECK(tl.undo()); CHECK(tl.undo()); CHECK(tl.undo());
    // Trim head with ripple pulls b earlier.
    CHECK(tl.trimHead("a", 2, true));
    CHECK_NEAR(tl.clip("a")->startSec, 2, 1e-9);
    CHECK_NEAR(tl.clip("b")->startSec, 8, 1e-9);
    CHECK(tl.undo());
    // Ripple delete.
    CHECK(tl.rippleDelete("a"));
    CHECK(tl.clip("a") == nullptr);
    CHECK_NEAR(tl.clip("b")->startSec, 0, 1e-9);
    CHECK(tl.undo());
    // Move to other track with overlap rejection (c occupies 5..15 on v2).
    CHECK(!tl.moveClipToTrack("a", "v2", 6));
    CHECK(tl.moveClipToTrack("a", "v2", 20));
    CHECK(tl.clip("a")->trackId == "v2");
    CHECK(tl.undo());
    // Duplicate.
    CHECK(tl.duplicateClip("c", "c2", 30));
    CHECK(tl.clip("c2") != nullptr);
    CHECK(tl.undo());
}

static void testTimelineKeysMarkers() {
    auto tl = sampleTimeline();
    ClipKey k0; k0.tSec = 0; k0.opacity = 0; k0.scale = 1;
    ClipKey k1; k1.tSec = 10; k1.opacity = 1; k1.scale = 2; k1.offsetX = 0.5;
    CHECK(tl.addKey("c", k0));
    CHECK(tl.addKey("c", k1));
    auto mid = tl.clip("c")->transformAt(10); // local 5 of 10
    CHECK_NEAR(mid.opacity, 0.5, 1e-9);
    CHECK_NEAR(mid.scale, 1.5, 1e-9);
    CHECK_NEAR(mid.offsetX, 0.25, 1e-9);
    // Hold key.
    ClipKey kh; kh.tSec = 2; kh.opacity = 0.25; kh.hold = true;
    CHECK(tl.addKey("c", kh));
    CHECK_NEAR(tl.clip("c")->transformAt(8).opacity, 0.25, 1e-9); // local 3
    CHECK(tl.removeKey("c", 2));
    CHECK(!tl.removeKey("c", 3));
    // Markers + loop region + snap + quantize.
    CHECK(tl.addMarker({"m1", 0, "Intro", MarkerKind::Section, ""}));
    CHECK(tl.addMarker({"m2", 10, "Drop", MarkerKind::Cue, ""}));
    CHECK(tl.addMarker({"li", 10, "", MarkerKind::LoopIn, ""}));
    CHECK(tl.addMarker({"lo", 20, "", MarkerKind::LoopOut, ""}));
    auto loop = tl.loopRegion();
    CHECK(loop && loop->first == 10 && loop->second == 20);
    CHECK(tl.nextMarker(0)->id == "m2");
    CHECK(tl.markersInRange(0, 10).size() == 3);
    CHECK_NEAR(tl.snap(10.1, 0.25), 10, 1e-9);
    CHECK_NEAR(tl.snap(7.2, 0.25, 1.0), 7, 1e-9);
    CHECK_NEAR(tl.snap(7.3, 0.1), 7.3, 1e-9);
    CHECK_NEAR(MediaTimeline::quantize(1.03, 25), 1.04, 1e-9);
    // Gaps / validate / stats.
    auto gaps = tl.gapsOnTrack("v2");     // c is 5..15 only clip
    CHECK(gaps.empty());
    Clip d; d.id = "d"; d.assetId = "x"; d.trackId = "v2";
    d.startSec = 20; d.durationSec = 5;
    CHECK(tl.addClip(d));
    CHECK(tl.gapsOnTrack("v2").size() == 1);
    auto issues = tl.validate();
    bool sawGap = false;
    for (const auto& i : issues) if (i.code == "gap") sawGap = true;
    CHECK(sawGap);
    CHECK(!tl.suggestFixes().empty());
    auto st = tl.stats();
    CHECK(st.clips == 4);
    CHECK(st.coverageSec > 19.9);
}

static void testTimelineSerialize() {
    auto tl = sampleTimeline();
    ClipKey k; k.tSec = 5; k.opacity = 0.5; k.scale = 1.2;
    tl.addKey("c", k);
    tl.addMarker({"m|1", 3, "Cue | one", MarkerKind::Cue, "red"});
    std::string text = tl.serialize();
    std::string err;
    auto back = MediaTimeline::deserialize(text, &err);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->name() == "show");
        CHECK(back->clips().size() == 3);
        CHECK(back->clip("c")->keys.size() == 1);
        CHECK(back->markers().size() == 1);
        CHECK(back->markers()[0].label == "Cue | one");
        CHECK(back->serialize() == text);
        CHECK(!back->canUndo());
    }
    CHECK(!MediaTimeline::deserialize("nonsense", &err));
    CHECK(!err.empty());
}

static void testBlending() {
    Pixel black{0, 0, 0, 255}, white{255, 255, 255, 255};
    Pixel red{255, 0, 0, 255}, gray{128, 128, 128, 255};
    CHECK(blendPixelX(black, white, 1, BlendX::Normal) == white);
    CHECK(blendPixelX(black, white, 0, BlendX::Normal) == black);
    CHECK(blendPixelX(white, red, 1, BlendX::Multiply) == red);
    CHECK(blendPixelX(black, red, 1, BlendX::Screen) == red);
    CHECK(blendPixelX(gray, gray, 1, BlendX::Difference).r == 0);
    CHECK(blendPixelX(gray, white, 1, BlendX::Darken) == gray);
    CHECK(blendPixelX(gray, white, 1, BlendX::Lighten) == white);
    auto half = blendPixelX(black, white, 0.5, BlendX::Normal);
    CHECK(half.r >= 127 && half.r <= 128);
    // Luminosity of white over red -> white-ish; hue keeps dst luma.
    auto lum = blendPixelX(red, white, 1, BlendX::Luminosity);
    CHECK(lum.r > 200 && lum.g > 200);
    CHECK(blendXFromString("soft-light") == BlendX::SoftLight);
    CHECK(!blendXFromString("nope"));
    for (auto m : {BlendX::Overlay, BlendX::SoftLight, BlendX::HardLight,
                   BlendX::Exclusion, BlendX::ColorDodge, BlendX::ColorBurn,
                   BlendX::Hue, BlendX::Saturation, BlendX::Color}) {
        auto p = blendPixelX(gray, red, 1, m);
        CHECK(p.a == 255);
    }
}

static void testAffineKeyMask() {
    auto id = Affine2D::identity();
    CHECK(id.apply(0.3, 0.7) == std::pair(0.3, 0.7));
    auto trs = Affine2D::fromTRS(0.1, 0, 2, 0);
    auto centre = trs.apply(0.5, 0.5);
    CHECK_NEAR(centre.first, 0.6, 1e-9);
    CHECK_NEAR(centre.second, 0.5, 1e-9);
    auto inv = trs.inverse();
    CHECK(inv.has_value());
    auto back = inv->apply(centre.first, centre.second);
    CHECK_NEAR(back.first, 0.5, 1e-9);
    CHECK(!Affine2D::scale(0, 1).inverse().has_value());
    auto rot = Affine2D::rotateDeg(90).apply(1, 0);
    CHECK_NEAR(rot.first, 0, 1e-9);
    CHECK_NEAR(rot.second, 1, 1e-9);

    Frame green(8, 8, {0, 255, 0, 255});
    green.set(4, 4, {255, 0, 0, 255});
    ChromaKey key;
    auto keyed = applyChromaKey(green, key);
    CHECK(keyed.at(0, 0)->a == 0);
    CHECK(keyed.at(4, 4)->a == 255);
    CHECK(keyedOutShare(keyed) > 0.9);

    Frame grad(16, 4);
    for (int x = 0; x < 16; ++x)
        for (int y = 0; y < 4; ++y) {
            auto v = std::uint8_t(x * 17);
            grad.set(x, y, {v, v, v, 255});
        }
    LumaKey lk; lk.low = 0.4; lk.high = 0.6; lk.softness = 0.05;
    auto lumaKeyed = applyLumaKey(grad, lk);
    CHECK(lumaKeyed.at(0, 0)->a == 0);
    CHECK(lumaKeyed.at(8, 0)->a > 200);

    auto mask = makeFeatherMask(32, 32, MaskShapeX::Ellipse, 0.8, 0.8, 0.1);
    CHECK(mask.at(16, 16)->r > 200);
    CHECK(mask.at(0, 0)->r < 55);
    Frame white(32, 32, {255, 255, 255, 255});
    auto masked = applyMaskAlpha(white, mask);
    CHECK(masked.at(16, 16)->a > 200);
    CHECK(masked.at(0, 0)->a < 55);
    auto lin = makeFeatherMask(16, 4, MaskShapeX::LinearGradient);
    CHECK(lin.at(0, 0)->r < lin.at(15, 0)->r);
}

static void testGradeScopes() {
    Frame gray(16, 16, {128, 128, 128, 255});
    LiftGammaGain identity;
    CHECK(identity.isIdentity());
    CHECK(applyLiftGammaGain(gray, identity).at(0, 0)->r == 128);
    LiftGammaGain lift; lift.lift = {0.1, 0.1, 0.1};
    CHECK(applyLiftGammaGain(gray, lift).at(0, 0)->r > 128);
    LiftGammaGain gain; gain.gain = {2, 1, 1};
    auto gained = applyLiftGammaGain(gray, gain);
    CHECK(gained.at(0, 0)->r > gained.at(0, 0)->g);

    Frame red(8, 8, {255, 0, 0, 255});
    HslQualifier q; q.hueCenterDeg = 0; q.hueWidthDeg = 60;
    q.hueShiftDeg = 120; // red -> green
    auto shifted = applyHslQualifier(red, q);
    CHECK(shifted.at(0, 0)->g > 200);
    CHECK(shifted.at(0, 0)->r < 55);
    HslQualifier miss; miss.hueCenterDeg = 240; miss.hueShiftDeg = 120;
    CHECK(applyHslQualifier(red, miss).at(0, 0)->r == 255);

    auto curve = ToneCurve::sCurve(1);
    CHECK(curve.eval(0) == 0 && curve.eval(1) == 1);
    CHECK(curve.eval(0.25) < 0.25);
    CHECK(curve.eval(0.75) > 0.75);
    CHECK(applyToneCurve(gray, ToneCurve::identity()).at(0, 0)->r == 128);
    CHECK(ToneCurve::filmic().eval(1) < 1);

    auto warm = applyQuickGrade(gray, 1, 1, 0);
    CHECK(warm.at(0, 0)->r > warm.at(0, 0)->b);
    auto desat = applyQuickGrade(red, 0, 0, 0);
    CHECK(desat.at(0, 0)->r == desat.at(0, 0)->g);

    auto hist = histogramOf(red);
    CHECK(hist.r[255] == 64);
    CHECK(hist.peak == 64);
    auto stats = scopeStats(red);
    CHECK_NEAR(stats.meanR, 1, 1e-9);
    CHECK(stats.clipWhiteShare == 0); // luma of red ~0.21
    CHECK(!stats.broadcastLegal);     // 255/0 outside 16..235
    auto wf = waveform(red, 8, 8);
    CHECK(wf.size() == 8 && wf[0].size() == 8);
    double peak = 0;
    for (auto& row : wf) for (double v : row) peak = std::max(peak, v);
    CHECK_NEAR(peak, 1, 1e-9);
    auto vs = vectorscope(red, 16);
    CHECK(vs.size() == 16);
    CHECK(isFreezeFrame(red, red));
    CHECK(isSceneCut(red, Frame(8, 8, {0, 255, 255, 255})));
    CHECK(frameDifference(red, red) == 0);
    auto safe = drawSafeAreas(Frame(100, 100, {0, 0, 0, 255}));
    CHECK(safe.stats().nonBlackPixels > 0);
    auto grid = drawGrid(Frame(90, 90, {0, 0, 0, 255}), 3, 3);
    CHECK(grid.at(30, 10)->b > 200);
}

static void testColorScience() {
    Pixel p{200, 100, 50, 255};
    CHECK(convertColorSpace(p, ColorSpace::Srgb, ColorSpace::Srgb) == p);
    auto to2020 = convertColorSpace(p, ColorSpace::Srgb, ColorSpace::Rec2020);
    auto back = convertColorSpace(to2020, ColorSpace::Rec2020,
                                  ColorSpace::Srgb);
    CHECK(std::abs(int(back.r) - 200) <= 6);
    CHECK(std::abs(int(back.g) - 100) <= 6);
    auto white2020 = convertColorSpace({255, 255, 255, 255},
                                       ColorSpace::Srgb, ColorSpace::Rec2020);
    CHECK(white2020.r > 240);
    // PQ/HLG round trips.
    for (double v : {0.0, 0.01, 0.1, 0.5, 1.0}) {
        CHECK_NEAR(pqDecode(pqEncode(v)), v, 1e-6);
        CHECK_NEAR(hlgDecode(hlgEncode(v)), v, 1e-6);
    }
    CHECK(pqEncode(0) < 0.01);
    CHECK_NEAR(pqEncode(1), 1, 1e-6);
    CHECK(tonemapAces(0) == 0);
    CHECK(tonemapAces(10) > 0.9 && tonemapAces(10) <= 1);
    CHECK(tonemapReinhard(1, 4) > 0.4 && tonemapReinhard(1, 4) < 0.6);
    Frame bright(4, 4, {255, 255, 255, 255});
    auto mapped = tonemapFrame(bright, 0.5);
    CHECK(mapped.at(0, 0)->r < 255);
}

static void testComposite() {
    Frame red(16, 16, {255, 0, 0, 255});
    Frame blueHalf(16, 16, {0, 0, 255, 128});
    CompLayer bottom; bottom.frame = red; bottom.name = "red";
    CompLayer top; top.frame = blueHalf; top.name = "blue";
    CompositeStats st;
    auto out = composite(16, 16, {bottom, top}, {0, 0, 0, 255}, &st);
    CHECK(st.layersDrawn == 2);
    auto px = out.at(8, 8).value();
    CHECK(px.r > 100 && px.b > 100); // purple mix
    // Hidden / transparent layers skipped.
    CompLayer hidden = top; hidden.visible = false;
    auto out2 = composite(16, 16, {bottom, hidden}, {0, 0, 0, 255}, &st);
    CHECK(st.layersSkipped == 1);
    CHECK(out2.at(8, 8)->r == 255);
    // Scaled-down layer only covers the centre.
    CompLayer small; small.frame = Frame(16, 16, {0, 255, 0, 255});
    small.transform = Affine2D::fromTRS(0, 0, 0.5, 0);
    auto out3 = composite(16, 16, {bottom, small});
    CHECK(out3.at(8, 8)->g == 255);
    CHECK(out3.at(0, 0)->r == 255);
    // Chroma-keyed layer over background.
    CompLayer keyed;
    keyed.frame = Frame(16, 16, {0, 255, 0, 255});
    keyed.frame.set(8, 8, {255, 255, 255, 255});
    keyed.chromaKey = ChromaKey{};
    auto out4 = composite(16, 16, {bottom, keyed});
    CHECK(out4.at(0, 0)->r == 255);       // green keyed away
    CHECK(out4.at(8, 8)->g == 255);       // white subject kept
    CHECK(composite(0, 0, {}).valid() == false);
}

static void testTranscodeProfiles() {
    CHECK(builtinProfiles().size() >= 10);
    const auto* hap = findProfile("hap");
    CHECK(hap && hap->supportsAlpha && hap->seekFriendly);
    CHECK(findProfile("nope") == nullptr);
    MediaSpec hd; hd.width = 1920; hd.height = 1080; hd.fps = 25;
    hd.durationSec = 60;
    auto estHap = estimateSize(hd, *hap);
    auto estH264 = estimateSize(hd, *findProfile("h264"));
    CHECK(estHap.bitrateMbps > estH264.bitrateMbps);
    CHECK(estHap.bytes > 0);
    CHECK_NEAR(estHap.bytesPerMinute, double(estHap.bytes), 2);
    MediaSpec uhd = hd; uhd.width = 3840; uhd.height = 2160; uhd.fps = 60;
    CHECK(playbackLoad(uhd, *findProfile("av1")) >
          playbackLoad(hd, *hap));
    CHECK(maxSimultaneousStreams(hd, *hap) >= 2);
    // Alpha requirement excludes h264, includes hap.
    RecommendConstraints c; c.needAlpha = true; c.needSeek = true;
    auto recs = recommendProfiles(hd, c);
    CHECK(!recs.empty());
    bool hasHap = false, hasH264 = false;
    for (const auto& r : recs) {
        if (r.profileId == "hap") hasHap = true;
        if (r.profileId == "h264") hasH264 = true;
        CHECK(!r.rationale.empty());
    }
    CHECK(hasHap && !hasH264);
    for (std::size_t i = 1; i < recs.size(); ++i)
        CHECK(recs[i - 1].score >= recs[i].score);
    // Bitrate cap excludes everything huge.
    RecommendConstraints cap; cap.maxBitrateMbps = 1;
    CHECK(recommendProfiles(uhd, cap).empty());
    // Compatibility issues.
    MediaSpec alphaSpec = hd; alphaSpec.hasAlpha = true;
    auto issues = checkCompatibility(alphaSpec, *findProfile("h264"));
    CHECK(!issues.empty() && issues[0].blocking);
    MediaSpec huge = hd; huge.width = 8000;
    bool resIssue = false;
    for (const auto& i : checkCompatibility(huge, *hap))
        if (i.code == "resolution") resIssue = true;
    CHECK(resIssue);
}

static void testConformFpsHdr() {
    MediaSpec src; src.width = 1920; src.height = 1080;
    auto fit = planConform(src, 1080, 1080, ConformMode::FitPad);
    CHECK(fit.outWidth == 1080 && fit.needsPad);
    CHECK(fit.contentWidth == 1080 && fit.contentHeight == 608);
    CHECK(fit.padY > 0);
    auto fill = planConform(src, 1080, 1080, ConformMode::FillCrop);
    CHECK(fill.needsCrop && fill.cropShare > 0.3);
    auto stretch = planConform(src, 1280, 720, ConformMode::Stretch);
    CHECK(!stretch.needsPad && !stretch.needsCrop);
    MediaSpec small; small.width = 640; small.height = 360;
    auto integer = planConform(small, 1920, 1080, ConformMode::IntegerScale);
    CHECK_NEAR(integer.scale, 3, 1e-9);
    auto odd = planConform(src, 1919, 1079, ConformMode::FitPad);
    CHECK(odd.outWidth % 2 == 0 && odd.outHeight % 2 == 0);

    auto exact = planFpsConversion(25, 50);
    CHECK(exact.exact);
    CHECK_NEAR(exact.duplicatedShare, 0.5, 0.01);
    auto film = planFpsConversion(24, 25);
    CHECK(!film.exact);
    CHECK(film.duplicatedShare > 0);
    auto down = planFpsConversion(50, 25);
    CHECK(down.droppedShare > 0.4);
    CHECK(planFpsConversion(0, 25).summary.find("invalid") !=
          std::string::npos);

    HdrMetadata good; good.transfer = "pq"; good.primaries = "rec2020";
    good.maxCll = 800; good.maxFall = 200;
    CHECK(validateHdr(good).empty());
    HdrMetadata bad; bad.transfer = "hlg"; bad.primaries = "rec709";
    bad.maxCll = 2000; bad.maxFall = 3000; bad.masteringMaxNits = 1000;
    CHECK(validateHdr(bad).size() >= 2);

    double gbps = rawSignalGbps(3840, 2160, 60, ChromaSubsampling::S444, 10);
    CHECK(gbps > 14 && gbps < 16);
    CHECK(bitsPerPixelRaw(ChromaSubsampling::S420, 8) == 12);
    auto link = smallestLinkFor(gbps);
    CHECK(link && link->gbps >= gbps * 1.2);
    CHECK(!smallestLinkFor(1000).has_value());
    CHECK(smallestLinkFor(0.5)->gbps == 1.0);
}

static void testTranscodeQueue() {
    TranscodeQueue q;
    TranscodeJob a; a.id = "a"; a.assetId = "intro"; a.profileId = "hap";
    a.src = {1920, 1080, 25, 10, false, false, 8};
    TranscodeJob b = a; b.id = "b"; b.dependsOn = {"a"}; b.priority = 5;
    TranscodeJob c = a; c.id = "c"; c.profileId = "h264";
    std::string err;
    CHECK(q.add(a, &err));
    CHECK(q.add(b));
    CHECK(q.add(c));
    CHECK(!q.add(a));                      // duplicate
    TranscodeJob bad = a; bad.id = "bad"; bad.profileId = "nope";
    CHECK(!q.add(bad, &err));
    TranscodeJob cycle = a; cycle.id = "d"; cycle.dependsOn = {"e"};
    CHECK(q.add(cycle));
    TranscodeJob cycle2 = a; cycle2.id = "e"; cycle2.dependsOn = {"d"};
    CHECK(!q.add(cycle2, &err));           // would close the cycle
    CHECK(q.remove("d"));

    auto forecast = q.forecast(2);
    CHECK(forecast.makespanSec > 0);
    CHECK(forecast.totalOutputBytes > 0);
    CHECK(forecast.schedule.size() == 3);
    double aEnd = 0, bStart = 0;
    for (const auto& s : forecast.schedule) {
        if (s.jobId == "a") aEnd = s.endSec;
        if (s.jobId == "b") bStart = s.startSec;
    }
    CHECK(bStart >= aEnd - 1e-9);          // dependency respected

    // Simulation: run to completion.
    for (int i = 0; i < 200 && !q.allSettled(); ++i) q.tick(1.0, 2);
    CHECK(q.countInState(JobState::Done) == 3);
    CHECK(q.report().find("transcode") != std::string::npos);

    // Failure blocks dependents; retry recovers.
    TranscodeQueue q2;
    q2.add(a); q2.add(b);
    for (int i = 0; i < 200 && !q2.allSettled(); ++i)
        q2.tick(1.0, 1, 1.0, {"a"});
    CHECK(q2.job("a")->state == JobState::Failed);
    CHECK(q2.job("b")->state == JobState::Blocked);
    CHECK(q2.retry("a"));
    CHECK(q2.cancel("b"));
    for (int i = 0; i < 200 && !q2.allSettled(); ++i) q2.tick(1.0, 1);
    CHECK(q2.job("a")->state == JobState::Done);
}

static void testTimecode() {
    Timecode tc{1, 2, 3, 4, TcRate::Fps25};
    CHECK(tc.valid());
    CHECK(tc.format() == "01:02:03:04");
    auto parsed = Timecode::parse("01:02:03:04", TcRate::Fps25);
    CHECK(parsed && *parsed == tc);
    CHECK(!Timecode::parse("01:02:03:25", TcRate::Fps25)); // frame >= fps
    CHECK(!Timecode::parse("junk", TcRate::Fps25));
    CHECK(tc.addFrames(25).format() == "01:02:04:04");
    CHECK(tc.addFrames(-4).format() == "01:02:03:00");
    CHECK(tcDistanceFrames(tc, tc.addFrames(50)) == 50);
    CHECK_NEAR(Timecode({0, 1, 0, 0, TcRate::Fps25}).toSeconds(), 60, 1e-9);
    CHECK(Timecode::fromSeconds(60, TcRate::Fps25).format() == "00:01:00:00");
    // 24h wrap.
    CHECK(Timecode({23, 59, 59, 24, TcRate::Fps25}).addFrames(1).format() ==
          "00:00:00:00");
    // Drop frame: labels 00:01:00;00 and ;01 do not exist at 29.97.
    CHECK(!Timecode({0, 1, 0, 0, TcRate::Fps2997Drop}).valid());
    CHECK(Timecode({0, 1, 0, 2, TcRate::Fps2997Drop}).valid());
    CHECK(Timecode({0, 10, 0, 0, TcRate::Fps2997Drop}).valid());
    // One real hour at 29.97DF = 107892 frames, label 01:00:00;00.
    auto hour = Timecode::fromFrameCount(107892, TcRate::Fps2997Drop);
    CHECK(hour.format() == "01:00:00;00");
    CHECK(hour.toFrameCount() == 107892);
    // Round-trip a spread of frame counts at both drop rates.
    for (auto rate : {TcRate::Fps2997Drop, TcRate::Fps5994Drop,
                      TcRate::Fps24, TcRate::Fps50}) {
        for (std::int64_t f : {0, 1, 100, 1799, 1800, 17982, 107892, 500000}) {
            auto t = Timecode::fromFrameCount(f, rate);
            CHECK(t.valid());
            CHECK(t.toFrameCount() == f);
        }
    }
    CHECK_NEAR(tcFps(TcRate::Fps2997Drop), 29.97, 0.01);
    CHECK(tcIsDrop(TcRate::Fps5994Drop));
}

static void testSyncDistribution() {
    SyncNode node{"n1", "Stage left", 5, 10, 2, 1000, 50};
    CHECK_NEAR(projectedOffsetMs(node, 3600), 5 + 36, 1e-9);
    auto plan = planSync(node, 25);
    CHECK(plan.withinOneFrame);
    CHECK(plan.strategy == "slew");
    CHECK(plan.slewSeconds > 0);
    SyncNode far = node; far.clockOffsetMs = 500;
    CHECK(planSync(far).strategy == "step");
    CHECK(!planSync(far).withinOneFrame);
    SyncNode drifty = node; drifty.driftPpm = 5000;
    CHECK(planSync(drifty).strategy == "resync");
    SyncNode tight = node; tight.clockOffsetMs = 0.2;
    CHECK(planSync(tight).strategy == "none");
    CHECK_NEAR(ensembleSpreadMs({node, far}), 495, 1e-9);
    CHECK(ensembleSpreadMs({node}) == 0);

    ContentPackage pkg;
    pkg.id = "show"; pkg.version = 3;
    pkg.assets = {{"intro", 111, 100'000'000, 10},
                  {"loop", 222, 200'000'000, 5},
                  {"logo", 333, 1'000'000, 1}};
    CHECK(pkg.totalBytes() == 301'000'000);
    NodeContent n1{"n1", 2, {{"intro", 111}, {"loop", 999}, {"old", 1}}};
    auto rep = planReplication(pkg, n1, node);
    CHECK(rep.transfers.size() == 2);      // loop changed, logo missing
    CHECK(rep.transfers[0].assetId == "loop"); // higher priority first
    CHECK(rep.alreadyCurrent.size() == 1);
    CHECK(rep.staleExtra.size() == 1);
    CHECK(rep.etaSec > 0);
    CHECK(!rep.upToDate);
    NodeContent current{"n2", 3,
                        {{"intro", 111}, {"loop", 222}, {"logo", 333}}};
    SyncNode link2{"n2", "Stage right", 1, 0, 1, 1000, 50};
    CHECK(planReplication(pkg, current, link2).upToDate);
    CHECK(verifyNode(pkg, current).empty());
    CHECK(verifyNode(pkg, n1).size() == 2);
    // Storage gate.
    SyncNode tiny = node; tiny.storageFreeGB = 0.01;
    CHECK(!planReplication(pkg, n1, tiny).fitsStorage);
    // Rollback tags reasons.
    ContentPackage prev = pkg; prev.version = 2;
    prev.assets[1].checksum = 999;
    auto rb = planRollback(prev, current, link2);
    CHECK(rb.toVersion == 2);
    CHECK(!rb.transfers.empty() && rb.transfers[0].reason == "rollback");
    // Rollout waves: canary + waves.
    std::vector<NodeContent> nodes;
    std::vector<SyncNode> links;
    for (int i = 0; i < 7; ++i) {
        std::string id = "node" + std::to_string(i);
        nodes.push_back({id, 2, {}});
        links.push_back({id, id, 1, 0, 1, 500, 50});
    }
    auto rollout = planRollout(pkg, nodes, links, 3);
    CHECK(rollout.waves.size() == 3);      // canary + 3 + 3
    CHECK(rollout.waves[0].nodeIds.size() == 1);
    CHECK(rollout.totalTransferBytes == 7 * pkg.totalBytes());
    // Readiness.
    auto notReady = checkReadiness(pkg, nodes, links);
    CHECK(!notReady.ready);
    CHECK(notReady.nodesReady == 0);
    std::vector<NodeContent> readyNodes = {current};
    std::vector<SyncNode> readyLinks = {link2};
    auto ready = checkReadiness(pkg, readyNodes, readyLinks);
    CHECK(ready.ready);
    CHECK(ready.summary.find("GO") != std::string::npos);
    // Sync failure blocks readiness even with correct content.
    SyncNode badClock = link2; badClock.clockOffsetMs = 200;
    auto syncFail = checkReadiness(pkg, readyNodes, {badClock});
    CHECK(!syncFail.ready);
    bool sawSync = false;
    for (const auto& i : syncFail.issues) if (i.code == "sync") sawSync = true;
    CHECK(sawSync);
}

int main() {
    testTimelineBasics();
    testTimelineEvaluate();
    testTimelineEditing();
    testTimelineKeysMarkers();
    testTimelineSerialize();
    testBlending();
    testAffineKeyMask();
    testGradeScopes();
    testColorScience();
    testComposite();
    testTranscodeProfiles();
    testConformFpsHdr();
    testTranscodeQueue();
    testTimecode();
    testSyncDistribution();
    std::cout << "media4 tests: " << g_checks << " checks, "
              << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

// LUMEN media6 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media6/*.cpp tests/media6/main.cpp -o /tmp/media6_tests
#include "lumen/media6/media6.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::media6;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static void testLut() {
    auto id = Lut3D::identity(17);
    CHECK(id.valid() && id.validate().empty());
    CHECK(id.size() == 17);
    CHECK(Lut3D::identity(1).size() == 2);
    CHECK(Lut3D::identity(999).size() == 64);
    auto c = id.apply({0.25, 0.5, 0.75});
    CHECK_NEAR(c.r, 0.25, 1e-9); CHECK_NEAR(c.g, 0.5, 1e-9); CHECK_NEAR(c.b, 0.75, 1e-9);
    // Clamping outside domain.
    CHECK_NEAR(id.apply({2, -1, 0.5}).r, 1, 1e-9);
    CHECK_NEAR(id.apply({2, -1, 0.5}).g, 0, 1e-9);
    CHECK_NEAR(id.stats().maxDeviation, 0, 1e-12);
    CHECK(id.stats().clippedNodes == 0);
    CHECK(!id.set(99, 0, 0, {}));
    CHECK(id.set(0, 0, 0, {0.1, 0, 0}));
    CHECK(id.stats().maxDeviation > 0.09);

    // Generated LUT: saturation 0 -> grey, warm temperature shifts R>B.
    LutParams mono; mono.saturation = 0;
    auto grey = generateLut(9, mono, "mono").apply({1, 0, 0});
    CHECK_NEAR(grey.r, grey.g, 1e-9); CHECK_NEAR(grey.g, grey.b, 1e-9);
    LutParams warm; warm.temperature = 1;
    auto w = applyParams({0.5, 0.5, 0.5}, warm);
    CHECK(w.r > w.b);
    LutParams bad; bad.gamma = 0;
    CHECK(!bad.validate().empty());
    CHECK(LutParams{}.validate().empty());

    // Mix + compose.
    auto a = Lut3D::identity(5);
    LutParams half; half.gain = {0.5, 0.5, 0.5};
    auto b = generateLut(5, half);
    auto mixed = a.mix(b, 0.5);
    CHECK(mixed.has_value());
    CHECK_NEAR(mixed->apply({1, 1, 1}).r, 0.75, 0.02);
    CHECK(!a.mix(Lut3D::identity(4), 0.5).has_value());
    auto composed = b.then(b);  // 0.5 gain twice
    CHECK_NEAR(composed.apply({1, 0, 0}).r, 0.25, 0.02);

    // .cube roundtrip + rejection.
    auto lut = generateLut(4, warm, "warm look");
    auto parsed = Lut3D::parseCube(lut.serializeCube());
    CHECK(parsed.has_value());
    CHECK(parsed->size() == 4 && parsed->title == "warm look");
    CHECK_NEAR(parsed->apply({0.3, 0.6, 0.9}).r,
               lut.apply({0.3, 0.6, 0.9}).r, 1e-5);
    CHECK(!Lut3D::parseCube("LUT_3D_SIZE 2\n1 0 0\n").has_value());
    CHECK(!Lut3D::parseCube("hello world\n").has_value());
    CHECK(!Lut3D::parseCube("LUT_1D_SIZE 2\n0 0 0\n1 1 1\n").has_value());
    auto commented = Lut3D::parseCube(
        "# comment\nLUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n"
        "0 0 1\n1 0 1\n0 1 1\n1 1 1\n");
    CHECK(commented.has_value());
    CHECK_NEAR(commented->apply({1, 1, 1}).b, 1, 1e-9);

    // Pixel/frame application preserves alpha, strength blends.
    lumen::ledvideo::Frame f(4, 2, {200, 100, 50, 128});
    auto changed = b.applyFrame(f);
    CHECK(changed == 8);
    CHECK(f.at(0, 0)->a == 128);
    CHECK(f.at(0, 0)->r < 200);
    CHECK(b.applyFrame(f, 0) == 0);

    // Kelvin gains: warm source is red-heavy, daylight near neutral.
    auto k2700 = kelvinGains(2700), k6500 = kelvinGains(6500);
    CHECK(k2700.r > k2700.b);
    CHECK(k6500.b > k2700.b);
    CHECK_NEAR(std::max({k6500.r, k6500.g, k6500.b}), 1, 1e-9);

    // Gamut: identity, white stays white, saturated 2020 red out of sRGB,
    // fit brings it in; string roundtrips.
    CHECK(convertGamut({0.2, 0.3, 0.4}, Gamut::Srgb, Gamut::Srgb).r == 0.2);
    auto white = convertGamut({1, 1, 1}, Gamut::Rec2020, Gamut::Srgb);
    CHECK_NEAR(white.r, 1, 0.01); CHECK_NEAR(white.g, 1, 0.01); CHECK_NEAR(white.b, 1, 0.01);
    CHECK(!inGamut({1, 0, 0}, Gamut::Rec2020, Gamut::Srgb));
    CHECK(inGamut({0.5, 0.5, 0.5}, Gamut::Rec2020, Gamut::Srgb));
    auto fitted = fitToGamut({1, 0, 0}, Gamut::Rec2020, Gamut::Srgb);
    CHECK(fitted.r <= 1 && fitted.g >= 0 && fitted.b >= 0);
    CHECK(fitted.r > fitted.g);
    for (auto g : {Gamut::Srgb, Gamut::Rec2020, Gamut::DciP3, Gamut::AdobeRgb})
        CHECK(gamutFromString(toString(g)) == g);
    CHECK(!gamutFromString("bogus").has_value());

    // Tone mapping monotonic, bounded, exposure shifts.
    for (auto t : {ToneMap::None, ToneMap::Reinhard, ToneMap::AcesApprox,
                   ToneMap::SoftClip}) {
        CHECK(toneMapScalar(0, t) == 0);
        CHECK(toneMapScalar(0.5, t) < toneMapScalar(2, t));
        CHECK(toneMapScalar(100, t) <= 1);
        CHECK(toneMapFromString(toString(t)) == t);
    }
    CHECK(toneMapRgb({0.5, 0.5, 0.5}, ToneMap::Reinhard, 1).r >
          toneMapRgb({0.5, 0.5, 0.5}, ToneMap::Reinhard, 0).r);

    // Patch fit recovers an approximate inverse gain.
    std::vector<PatchSample> patches;
    for (double v : {0.25, 0.5, 0.75, 1.0})
        patches.push_back({{v * 0.8, v * 0.9, v}, {v, v, v}});
    auto sug = suggestCalibration(patches);
    CHECK(sug.residualAfter < sug.residualBefore);
    CHECK(sug.params.gain.r > 1.1);
    CHECK(sug.confidence > 0 && !sug.rationale.empty());
    CHECK(suggestCalibration({}).confidence == 0);
}

static void testText() {
    TextStyle s; s.fontSizePx = 20;
    CHECK(s.validate().empty());
    CHECK(measureText("WW", s) > measureText("ii", s));
    CHECK(measureText("", s) == 0);
    CHECK_NEAR(measureText("A\nAA", s), measureText("AA", s), 1e-9);
    CHECK(toString(TextAlign::Center) == "center");
    CHECK(textAlignFromString("right") == TextAlign::Right);
    CHECK(!textAlignFromString("x").has_value());

    auto wrapped = wrapText("the quick brown fox jumps", 90, s);
    CHECK(wrapped.size() > 1);
    for (auto& ln : wrapped) CHECK(measureText(ln, s) <= 90 + 1e-9);
    auto hard = wrapText("supercalifragilistic", 60, s);
    CHECK(hard.size() > 1);
    for (auto& ln : hard) CHECK(measureText(ln, s) <= 60 + 1e-9);
    CHECK(wrapText("a\n\nb", 500, s).size() == 3);
    CHECK(wrapText("x", 0, s).empty());

    TextStyle centered = s; centered.align = TextAlign::Center;
    auto lay = layoutText("HI", 200, 100, centered);
    CHECK(lay.lines.size() == 1);
    CHECK(lay.lines[0].x > 50);
    CHECK(!lay.overflow);
    CHECK(layoutText("one two three four five six", 80, 30, s).overflow);

    // Bitmap render writes glyph pixels, respects box + background.
    lumen::ledvideo::Frame f(120, 40, {0, 0, 0, 255});
    TextStyle rs; rs.fontSizePx = 20; rs.color = {255, 0, 0, 255};
    std::size_t wrote = renderText(f, "HI 42", {0, 0, 120, 40}, rs);
    CHECK(wrote > 20);
    bool anyRed = false;
    for (auto& p : f.pixels()) if (p.r == 255 && p.g == 0) anyRed = true;
    CHECK(anyRed);
    lumen::ledvideo::Frame g(30, 30, {0, 0, 0, 255});
    rs.background = {0, 0, 255, 255};
    renderText(g, "A", {5, 5, 10, 10}, rs);
    CHECK(g.at(5, 5)->b == 255 || g.at(5, 5)->r == 255);
    CHECK(g.at(0, 0)->b == 0);  // outside box untouched

    // Templates.
    auto tpl = renderTemplate("{cue} {title} {{literal}}",
                              {{"cue", "Q12"}, {"title", "Intro"}});
    CHECK(tpl.ok && tpl.text == "Q12 Intro {literal}");
    auto miss = renderTemplate("{a}-{b}", {{"a", "1"}});
    CHECK(!miss.ok && miss.text == "1-{b}" && miss.missing.size() == 1);
    CHECK(renderTemplate("{a}-{b}", {{"a", "1"}}, false).text == "1-");
    CHECK(templatePlaceholders("{a} {b} {a} {{c}}").size() == 2);
    CHECK(formatClock(13 * 3600 + 5 * 60) == "13:05");
    CHECK(formatClock(13 * 3600 + 5 * 60, false) == "1:05 PM");
    CHECK(formatClock(0, false) == "12:00 AM");
    CHECK(formatClock(3661, true, true) == "01:01:01");
    CHECK(formatClock(-60) == "23:59");
    CHECK(formatCountdown(65) == "01:05");
    CHECK(formatCountdown(-65) == "-01:05");
    CHECK(formatCountdown(3665, true) == "1:01:05");
    CHECK(formatDuration(125) == "2:05");
    CHECK(formatDuration(3725) == "1:02:05");

    // Ticker geometry: copies tile the viewport, wraps by cycle.
    Ticker tk; tk.text = "HELLO"; tk.style.fontSizePx = 20;
    tk.viewportWidthPx = 300; tk.speedPxPerSec = 100; tk.gapPx = 50;
    CHECK(tk.validate().empty());
    CHECK(tk.cycleWidthPx() > tk.textWidthPx());
    CHECK_NEAR(tk.cycleDurationSec(), tk.cycleWidthPx() / 100, 1e-9);
    auto at0 = tk.copyOffsetsAt(0);
    auto atCycle = tk.copyOffsetsAt(tk.cycleDurationSec());
    CHECK(at0.size() == atCycle.size());
    for (std::size_t i = 0; i < at0.size(); ++i)
        CHECK_NEAR(at0[i], atCycle[i], 1e-6);
    for (double x : tk.copyOffsetsAt(1.7))
        CHECK(x < 300 && x + tk.textWidthPx() > 0);
    Ticker still = tk; still.speedPxPerSec = 0;
    CHECK(std::isinf(still.cycleDurationSec()));

    // Lower third phases.
    LowerThird lt{0.5, 2.0, 0.5};
    CHECK(lt.validate().empty());
    CHECK(lt.stateAt(-1).phase == LowerThirdPhase::Hidden);
    CHECK(lt.stateAt(0.25).phase == LowerThirdPhase::AnimatingIn);
    CHECK_NEAR(lt.stateAt(0.25).progress01, 0.5, 1e-9);
    CHECK(lt.stateAt(1.5).phase == LowerThirdPhase::Holding);
    CHECK(lt.stateAt(1.5).opacity01 == 1 && lt.stateAt(1.5).xOffset01 == 0);
    CHECK(lt.stateAt(2.75).phase == LowerThirdPhase::AnimatingOut);
    CHECK(lt.stateAt(3.0).phase == LowerThirdPhase::Hidden);
    CHECK(toString(LowerThirdPhase::Holding) == "hold");

    // Captions SRT/VTT roundtrip, active lookup, validation, shift/scale.
    std::string srt =
        "1\n00:00:01,000 --> 00:00:03,500\nHello world\n\n"
        "2\n00:00:04,000 --> 00:00:05,000\nSecond line\nmore\n\n";
    auto cues = parseSrt(srt);
    CHECK(cues.has_value() && cues->size() == 2);
    CHECK_NEAR((*cues)[0].startSec, 1, 1e-9);
    CHECK_NEAR((*cues)[0].endSec, 3.5, 1e-9);
    CHECK((*cues)[1].text == "Second line\nmore");
    auto cues2 = parseSrt(serializeSrt(*cues));
    CHECK(cues2.has_value() && *cues2 == *cues);
    CHECK(activeCues(*cues, 2).size() == 1);
    CHECK(activeCues(*cues, 3.5).empty());  // end exclusive
    CHECK(validateCues(*cues).empty());

    std::string vtt =
        "WEBVTT\n\n00:01.000 --> 00:03.000\n<v Anna>Hi there</v>\n\n"
        "00:04.000 --> 00:05.000 align:start\nPlain\n";
    auto vcues = parseVtt(vtt);
    CHECK(vcues.has_value() && vcues->size() == 2);
    CHECK((*vcues)[0].speaker == "Anna" && (*vcues)[0].text == "Hi there");
    auto vcues2 = parseVtt(serializeVtt(*vcues));
    CHECK(vcues2.has_value() && *vcues2 == *vcues);
    CHECK(!parseVtt("not vtt\n").has_value());
    CHECK(!parseSrt("1\nxx --> yy\nHi\n").has_value());

    std::vector<CaptionCue> badCues = {
        {0, 2, "ok", ""}, {1, 3, "overlap", ""}, {5, 5, "zero", ""},
        {6, 6.5, "this is far too much text to read in half a second", ""}};
    auto issues = validateCues(badCues);
    CHECK(issues.size() >= 3);
    auto shifted = shiftCues(*cues, 10);
    CHECK_NEAR(shifted[0].startSec, 11, 1e-9);
    auto scaled = scaleCues(*cues, 2, 1);
    CHECK_NEAR(scaled[0].startSec, 1, 1e-9);
    CHECK_NEAR(scaled[0].endSec, 6, 1e-9);
}

static void testOutputs() {
    DisplayMode hd;  // 1920x1080p60 8-bit RGB
    CHECK(hd.validate().empty());
    CHECK(hd.name() == "1920x1080p60");
    auto timing = estimateTiming(hd);
    CHECK(timing.hTotal == 2080);
    CHECK(timing.vTotal > 1080);
    CHECK(timing.pixelClockMHz > 130 && timing.pixelClockMHz < 160);
    CHECK_NEAR(bitsPerPixel(Chroma6::Rgb444, 8), 24, 1e-9);
    CHECK_NEAR(bitsPerPixel(Chroma6::Ycbcr420, 10), 15, 1e-9);
    CHECK(chroma6FromString(toString(Chroma6::Ycbcr422)) == Chroma6::Ycbcr422);

    // 1080p60 fits HDMI 2.0; 4K120 10-bit needs HDMI 2.1 / DSC on 2.0.
    CHECK(checkLink(hd, LinkKind::Hdmi20).fits);
    DisplayMode uhd120; uhd120.width = 3840; uhd120.height = 2160;
    uhd120.refreshHz = 120; uhd120.bitDepth = 10;
    auto chk = checkLink(uhd120, LinkKind::Hdmi20);
    CHECK(!chk.fits && chk.dscRecommended && !chk.warnings.empty());
    CHECK(checkLink(uhd120, LinkKind::Hdmi21).fits);
    CHECK(linkCapacityGbps(LinkKind::Hdmi21) > linkCapacityGbps(LinkKind::Hdmi20));
    for (auto k : {LinkKind::Hdmi20, LinkKind::Hdmi21, LinkKind::DpHbr2,
                   LinkKind::DpHbr3, LinkKind::DpUhbr10, LinkKind::DpUhbr135})
        CHECK(linkKindFromString(toString(k)) == k);
    auto sug = suggestMode(commonModes(), LinkKind::Hdmi20, 1920, 1080, 60);
    CHECK(sug.has_value() && sug->width >= 1920 && sug->refreshHz >= 60);
    CHECK(checkLink(*sug, LinkKind::Hdmi20).fits);
    CHECK(!suggestMode(commonModes(), LinkKind::Hdmi20, 7680, 4320, 120).has_value());

    // Canvas: two halves cover fully; one half leaves a gap.
    Canvas canvas; canvas.width = 200; canvas.height = 100;
    CanvasSlice left{"l", "out1", {0, 0, 0.5, 1}, {0, 0, 100, 100}, 0, false, false, 0, true};
    CanvasSlice right{"r", "out2", {0.5, 0, 1, 1}, {0, 0, 100, 100}, 0, false, false, 0, true};
    canvas.slices = {left, right};
    CHECK(canvas.validate().empty());
    CHECK_NEAR(canvas.coverage01(), 1, 1e-9);
    CHECK(canvas.gapRects().empty());
    CHECK(canvas.sliceAt(0.25, 0.5)->id == "l");
    CHECK(canvas.outputIds().size() == 2);
    canvas.slices = {left};
    CHECK_NEAR(canvas.coverage01(), 0.5, 1e-9);
    CHECK(canvas.gapRects().size() == 1);
    CHECK(canvas.sliceAt(0.75, 0.5) == nullptr);
    CanvasSlice badSlice = left; badSlice.rotationDeg = 45;
    CHECK(!badSlice.validate().empty());
    Canvas dup; dup.slices = {left, left};
    CHECK(!dup.validate().empty());

    // Feather ramp.
    CanvasSlice feathered = left; feathered.featherPx = 10;
    CHECK(featherWeight(feathered, -1, 50) == 0);
    CHECK(featherWeight(feathered, 50, 50) == 1);
    double edge = featherWeight(feathered, 0, 50);
    CHECK(edge > 0 && edge < 0.2);
    CHECK(featherWeight(left, 0, 0) == 1);

    // Virtual render: left half red, right half blue canvas.
    lumen::ledvideo::Frame src(200, 100, {255, 0, 0, 255});
    src.fillRect({100, 0, 100, 100}, {0, 0, 255, 255});
    canvas.slices = {left, right};
    auto outL = renderOutput(src, canvas, "out1", 100, 100);
    auto outR = renderOutput(src, canvas, "out2", 100, 100);
    CHECK(outL.at(50, 50)->r == 255 && outL.at(50, 50)->b == 0);
    CHECK(outR.at(50, 50)->b == 255 && outR.at(50, 50)->r == 0);
    // Rotation 180 flips the sample.
    CanvasSlice rot = left; rot.rotationDeg = 180; rot.outputId = "rot";
    rot.src = {0, 0, 1, 1}; rot.dst = {0, 0, 200, 100};
    Canvas rc; rc.slices = {rot};
    auto outRot = renderOutput(src, rc, "rot", 200, 100);
    CHECK(outRot.at(10, 50)->b == 255);   // was right side
    CHECK(outRot.at(190, 50)->r == 255);
    // FlipH mirrors.
    CanvasSlice flip = rot; flip.rotationDeg = 0; flip.flipH = true;
    Canvas fc; fc.slices = {flip};
    CHECK(renderOutput(src, fc, "rot", 200, 100).at(10, 50)->b == 255);

    // Pacing: perfect 50fps, then a dropped frame + duplicate.
    std::vector<std::int64_t> ts;
    for (int i = 0; i < 50; ++i) ts.push_back(i * 20000);
    auto rep = analyzePacing(ts, 50);
    CHECK(rep.stable && rep.droppedEstimate == 0);
    CHECK_NEAR(rep.measuredFps, 50, 0.01);
    CHECK_NEAR(rep.jitterStdMs, 0, 1e-9);
    ts.push_back(50 * 20000 + 40000);  // one frame missing
    ts.push_back(50 * 20000 + 41000);  // duplicate-ish
    auto rep2 = analyzePacing(ts, 50);
    CHECK(rep2.droppedEstimate >= 1);
    CHECK(rep2.duplicateEstimate >= 1);
    CHECK(!rep2.stable);
    CHECK(analyzePacing({}, 50).frames == 0);

    CHECK(nextVsyncUs(0, 50) == 0);
    CHECK(nextVsyncUs(1, 50) == 20000);
    CHECK(nextVsyncUs(20000, 50) == 20000);
    CHECK(frameIndexAtUs(45000, 50) == 2);
    auto delays = outputAlignmentDelaysMs({10, 25, 40});
    CHECK(delays.size() == 3 && delays[0] == 30 && delays[1] == 15 && delays[2] == 0);
    CHECK(outputAlignmentDelaysMs({}).empty());
}

static void testAutomation() {
    DaypartRule day{"day", "Day", "playlist:day", 0x1F, 8 * 60, 18 * 60, 0, true, {}, {}};
    DaypartRule night{"night", "Night", "playlist:night", 0x7F, 22 * 60, 6 * 60, 0, true, {}, {}};
    DaypartRule promo{"promo", "Promo", "playlist:promo", 0x7F, 12 * 60, 13 * 60, 10, true, {}, {}};
    CHECK(day.validate().empty() && night.validate().empty());
    CHECK(day.durationMinutes() == 600);
    CHECK(night.overnight() && night.durationMinutes() == 480);
    CHECK(day.covers(0, 9 * 60));        // Monday 09:00
    CHECK(!day.covers(5, 9 * 60));       // Saturday not in mask
    CHECK(night.covers(2, 23 * 60));
    CHECK(night.covers(3, 5 * 60));      // tail of Wednesday's window
    CHECK(!night.covers(3, 12 * 60));
    CHECK(night.minutesSinceStart(3, 5 * 60) == 420);
    DaypartRule full{"full", "Full", "playlist:full", 0x7F, 0, 0, 0, true, {}, {}};
    CHECK(full.fullDay() && full.durationMinutes() == 1440 && full.covers(6, 1439));
    DaypartRule badRule = day; badRule.weekdayMask = 0;
    CHECK(!badRule.validate().empty());

    std::vector<DaypartRule> rules = {day, night, promo};
    auto active = activeRuleAt(rules, 20000, 0, 9 * 60);
    CHECK(active.has_value() && active->rule.id == "day");
    CHECK(active->minutesRemaining == 540);
    CHECK(activeRuleAt(rules, 20000, 0, 12 * 60 + 30)->rule.id == "promo");
    CHECK(!activeRuleAt(rules, 20000, 0, 20 * 60).has_value());
    // Date validity.
    DaypartRule dated = promo; dated.id = "dated";
    dated.validFromDay = 20010; dated.validToDay = 20020;
    CHECK(!activeRuleAt({dated}, 20000, 0, 12 * 60).has_value());
    CHECK(activeRuleAt({dated}, 20015, 0, 12 * 60).has_value());

    auto tr = nextTransition(rules, 20000, 0, 9 * 60);
    CHECK(tr.fromId == "day" && tr.toId == "promo" && tr.inMinutes == 180);
    auto tr2 = nextTransition(rules, 20000, 0, 20 * 60);
    CHECK(tr2.fromId.empty() && tr2.toId == "night" && tr2.inMinutes == 120);
    CHECK(nextTransition({}, 20000, 0, 0).inMinutes == -1);

    // Conflicts: same priority overlap, different content.
    DaypartRule clash{"clash", "Clash", "playlist:other", 0x1F, 10 * 60, 12 * 60, 0, true, {}, {}};
    auto conflicts = scheduleConflicts({day, clash, promo});
    CHECK(!conflicts.empty());
    CHECK(conflicts[0].overlapMinutes == 120);
    CHECK(scheduleConflicts({day, promo}).empty());  // promo outranks

    // Serialize roundtrip.
    auto parsed = parseRules(serializeRules({day, night, dated}));
    CHECK(parsed.has_value() && parsed->size() == 3);
    CHECK((*parsed)[2].validFromDay == 20010);
    CHECK((*parsed)[1] == night);
    CHECK(!parseRules("bogus line\n").has_value());
    CHECK(!parseRules("rule only|three|fields\n").has_value());

    // Interrupt stack: priority, expiry, ack, prune.
    InterruptStack stack;
    CHECK(stack.post({"info", "Doors open", "asset:doors", 10, 0, -1, false}));
    CHECK(stack.post({"emg", "Evacuate", "asset:emg", 1000, 5, 100, false}));
    CHECK(!stack.post({"info", "dup", "", 1, 0, -1, false}));
    CHECK(stack.active(10)->id == "emg");
    CHECK(stack.active(200)->id == "info");   // emergency expired
    CHECK(stack.prune(200) == 1);
    CHECK(stack.acknowledge("info"));
    CHECK(!stack.active(200).has_value());
    CHECK(stack.clear("info") && stack.size() == 0);
    CHECK(!stack.clear("nope"));

    // Triggers: hysteresis + debounce + cooldown, edge-triggered.
    TriggerEngine eng;
    TriggerRule loud{"loud", "audio.rms", TriggerCmp::Above, 0.8, 0, 0.1, 0.5, 5,
                     "preset:chorus", true};
    CHECK(loud.validate().empty());
    CHECK(eng.addRule(loud));
    CHECK(!eng.addRule(loud));  // duplicate id
    CHECK(eng.update("audio.rms", 0.5, 0).empty());
    CHECK(eng.update("audio.rms", 0.9, 1).empty());    // debounce starts
    CHECK(eng.update("audio.rms", 0.9, 1.4).empty());  // not yet
    auto fired = eng.update("audio.rms", 0.95, 1.6);
    CHECK(fired.size() == 1 && fired[0].action == "preset:chorus");
    CHECK(eng.update("audio.rms", 0.95, 2).empty());   // no re-fire
    CHECK(eng.update("audio.rms", 0.75, 3).empty());   // inside hysteresis
    CHECK(eng.update("audio.rms", 0.9, 4).empty());    // still not re-armed
    eng.update("audio.rms", 0.6, 5);                   // re-arm
    CHECK(eng.update("audio.rms", 0.9, 5.5).empty());  // debounce
    CHECK(eng.update("audio.rms", 0.9, 6.1).empty());  // cooldown (fired 1.6+5)
    CHECK(eng.update("audio.rms", 0.9, 6.7).size() == 1);
    CHECK(eng.history().size() == 2);
    CHECK(eng.update("other.source", 99, 10).empty());
    CHECK(eng.removeRule("loud") && eng.ruleCount() == 0);

    TriggerRule band{"band", "sensor.lux", TriggerCmp::InsideBand, 100, 300, 10, 0, 0,
                     "preset:day", true};
    CHECK(band.conditionMet(200) && !band.conditionMet(50));
    CHECK(band.rearmed(80) && !band.rearmed(95));
    CHECK(triggerCmpFromString(toString(TriggerCmp::OutsideBand)) ==
          TriggerCmp::OutsideBand);
    TriggerRule badTrig = band; badTrig.thresholdHigh = 50;
    CHECK(!badTrig.validate().empty());

    // Threshold suggestion from samples.
    std::vector<double> samples;
    for (int i = 0; i <= 100; ++i) samples.push_back(i / 100.0);
    auto sug = suggestThreshold(samples, 0.9);
    CHECK_NEAR(sug.threshold, 0.9, 0.01);
    CHECK(sug.hysteresis > 0 && sug.confidence > 0);
    CHECK(suggestThreshold({}).confidence == 0);
}

int main() {
    testLut();
    testText();
    testOutputs();
    testAutomation();
    std::cout << "media6: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

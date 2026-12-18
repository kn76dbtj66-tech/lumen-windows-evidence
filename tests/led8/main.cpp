// LUMEN led8 tests: sync/latency alignment, accessibility/legibility,
// install schedule. Self-contained harness (no gtest), same style as
// tests/led7.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led8/*.cpp
//        tests/led8/main.cpp -o /tmp/led8_tests
#include "lumen/led8/led8.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led8;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

// -------------------------------------------------------------------- sync
static void testPhase() {
    CHECK_NEAR(framePeriodMs(60.0), 16.6667, 1e-3);
    CHECK(framePeriodMs(0.0) == 0.0);
    CHECK(framePeriodMs(-50.0) == 0.0);
    CHECK_NEAR(phaseInFrameMs(20.0, 60.0), 3.3333, 1e-3);
    CHECK_NEAR(phaseInFrameMs(-1.0, 60.0), 15.6667, 1e-3);  // wraps
    CHECK_NEAR(phaseFraction(20.0, 60.0), 0.2, 1e-9);
    CHECK_NEAR(phaseErrorDeg(1000.0 / 240.0, 60.0), 90.0, 1e-9);
    CHECK_NEAR(phaseErrorDeg(25.0, 60.0), 180.0, 1e-9);   // 1.5 frames
    CHECK_NEAR(phaseErrorDeg(30.0, 60.0), -72.0, 1e-9);   // wraps past 180
    CHECK_NEAR(offsetMsForPhaseDeg(90.0, 60.0), 4.1667, 1e-3);
    CHECK_NEAR(offsetMsForPhaseDeg(phaseErrorDeg(3.0, 50.0), 50.0), 3.0,
               1e-9);
    // Tear: update mid-scan tears, update in the 10% blanking does not.
    CHECK(updateWouldTear(10.0, 50.0, 0.1));    // phase 0.5
    CHECK(!updateWouldTear(19.0, 50.0, 0.1));   // phase 0.95
    CHECK(!updateWouldTear(10.0, 0.0, 0.1));    // invalid fps
    CHECK(!updateWouldTear(10.0, 50.0, 1.0));   // invalid blanking
}

static void testBufferDrift() {
    CHECK(requiredBufferFrames(0.0, 60.0) == 0);
    CHECK(requiredBufferFrames(10.0, 60.0) == 1);
    CHECK(requiredBufferFrames(1000.0 / 60.0, 60.0) == 1);  // exactly 1 frame
    CHECK(requiredBufferFrames(17.0, 60.0) == 2);
    CHECK(requiredBufferFrames(10.0, 60.0, 10.0) == 2);     // + margin
    CHECK(requiredBufferFrames(-1.0, 60.0) == 0);
    CHECK_NEAR(frameQuantizedDelayMs(10.0, 60.0), 16.6667, 1e-3);
    CHECK_NEAR(frameQuantizedDelayMs(17.0, 60.0), 33.3333, 1e-3);
    CHECK(frameQuantizedDelayMs(0.0, 60.0) == 0.0);

    CHECK_NEAR(driftMsOver(50.0, 3600.0), 180.0, 1e-9);
    CHECK_NEAR(driftMsOver(-50.0, 3600.0), -180.0, 1e-9);
    auto resync = resyncIntervalSec(50.0, 2.0);
    CHECK(resync.has_value());
    CHECK_NEAR(*resync, 40.0, 1e-9);
    CHECK(!resyncIntervalSec(0.0, 2.0));      // perfect clock: never
    CHECK(!resyncIntervalSec(50.0, 0.0));
    // Round-trip: drifting for the resync interval hits the budget.
    CHECK_NEAR(std::abs(driftMsOver(37.0, *resyncIntervalSec(37.0, 3.0))),
               3.0, 1e-9);
}

static std::vector<SyncNode> demoNodes() {
    return {SyncNode{"wall-a", 10.0, 25.0, 0.0, 2},
            SyncNode{"wall-b", 30.0, 0.0, 0.0, 0},
            SyncNode{"wall-c", 25.0, 0.0, 0.0, 0}};
}

static void testEvaluateSync() {
    SyncSpec spec;
    spec.fps = 50.0;  // 20 ms frames, clean numbers
    const SyncReport r = evaluateSync(demoNodes(), spec);
    CHECK(!hasErrors(r.issues));
    CHECK_NEAR(r.framePeriodMs, 20.0, 1e-12);
    CHECK(r.fastestId == "wall-a");
    CHECK(r.slowestId == "wall-b");
    CHECK_NEAR(r.rawSkewMs, 20.0, 1e-12);
    CHECK_NEAR(r.alignmentTargetMs, 30.0, 1e-12);
    CHECK_NEAR(r.residualSkewMs, 0.0, 1e-12);
    CHECK(r.allWithinBudget);
    CHECK_NEAR(r.meanLatencyMs, 65.0 / 3.0, 1e-9);
    // wall-a: delay 20, jitter 25 ms needs 2 buffer frames = 40 ms.
    CHECK_NEAR(r.nodes[0].compensationDelayMs, 20.0, 1e-12);
    CHECK(r.nodes[0].requiredBufferFrames == 2);
    CHECK_NEAR(r.nodes[0].bufferLatencyMs, 40.0, 1e-12);
    CHECK_NEAR(r.nodes[0].worstCaseLatencyMs, 70.0, 1e-12);
    CHECK(r.nodes[0].bufferSufficient);
    CHECK(hasCode(r.issues, "sync.jitter_over_frame"));  // 25 > 20 ms
    CHECK_NEAR(r.worstCaseLatencyMs, 70.0, 1e-12);
    CHECK_NEAR(r.nodes[2].compensationDelayMs, 5.0, 1e-12);

    // Frame-quantised delay lines (20 ms step): wall-c overshoots.
    SyncSpec quant = spec;
    quant.compensationStepMs = 20.0;
    const SyncReport q = evaluateSync(demoNodes(), quant);
    CHECK_NEAR(q.nodes[0].compensationDelayMs, 20.0, 1e-12);
    CHECK_NEAR(q.nodes[2].compensationDelayMs, 20.0, 1e-12);
    CHECK_NEAR(q.nodes[2].residualVsTargetMs, 15.0, 1e-12);
    CHECK_NEAR(q.residualSkewMs, 15.0, 1e-12);
    CHECK(!q.allWithinBudget);
    CHECK(hasCode(q.issues, "sync.residual_skew"));

    // Align to the fastest reference: slower nodes cannot be advanced.
    SyncSpec ref = spec;
    ref.referenceId = "wall-a";
    const SyncReport rr = evaluateSync(demoNodes(), ref);
    CHECK_NEAR(rr.alignmentTargetMs, 10.0, 1e-12);
    CHECK_NEAR(rr.nodes[1].residualVsTargetMs, 20.0, 1e-12);
    CHECK(hasCode(rr.issues, "sync.slower_than_reference"));
    CHECK(!rr.allWithinBudget);

    SyncSpec badRef = spec;
    badRef.referenceId = "nope";
    const SyncReport br = evaluateSync(demoNodes(), badRef);
    CHECK(hasCode(br.issues, "sync.unknown_reference"));
    CHECK_NEAR(br.alignmentTargetMs, 30.0, 1e-12);  // fell back to slowest

    // Hardware delay limit clamps compensation.
    SyncSpec limited = spec;
    limited.maxCompensationMs = 12.0;
    const SyncReport lr = evaluateSync(demoNodes(), limited);
    CHECK_NEAR(lr.nodes[0].compensationDelayMs, 12.0, 1e-12);
    CHECK_NEAR(lr.nodes[0].residualVsTargetMs, -8.0, 1e-12);
    CHECK(hasCode(lr.issues, "sync.compensation_over_limit"));

    // Drift over the show + short buffer.
    auto nodes = demoNodes();
    nodes[0].driftPpm = 100.0;   // 100 ppm * 2 h = 720 ms
    nodes[0].bufferFrames = 1;   // needs 2
    const SyncReport dr = evaluateSync(nodes, spec);
    CHECK_NEAR(dr.nodes[0].driftOverShowMs, 720.0, 1e-9);
    CHECK_NEAR(dr.nodes[0].driftFramesOverShow, 36.0, 1e-9);
    CHECK(hasCode(dr.issues, "sync.drift_over_budget"));
    CHECK(hasCode(dr.issues, "sync.buffer_short"));
    CHECK(!dr.nodes[0].bufferSufficient);

    // Invalid input is excluded and reported, never half-planned.
    const SyncReport bad = evaluateSync(
        {SyncNode{"x", 10.0, 0.0, 0.0, 0}, SyncNode{"x", 5.0, 0.0, 0.0, 0},
         SyncNode{"", 5.0, 0.0, 0.0, 0},
         SyncNode{"y", -1.0, 0.0, 0.0, 0}},
        spec);
    CHECK(bad.nodes.size() == 1);
    CHECK(hasCode(bad.issues, "sync.duplicate_id"));
    CHECK(hasCode(bad.issues, "sync.empty_id"));
    CHECK(hasCode(bad.issues, "sync.bad_node"));
    CHECK(hasCode(bad.issues, "sync.single_node"));
    const SyncReport none = evaluateSync({}, spec);
    CHECK(none.nodes.empty());
    CHECK(hasCode(none.issues, "sync.no_nodes"));
    SyncSpec badFps = spec;
    badFps.fps = 0.0;
    CHECK(hasCode(evaluateSync(demoNodes(), badFps).issues, "sync.bad_fps"));
}

static void testJitterChainLipSync() {
    const JitterStats s =
        analyseJitter({1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    CHECK(s.count == 10);
    CHECK_NEAR(s.meanMs, 5.5, 1e-12);
    CHECK_NEAR(s.stdDevMs, std::sqrt(8.25), 1e-9);
    CHECK_NEAR(s.p50Ms, 5.5, 1e-12);
    CHECK_NEAR(s.p95Ms, 9.55, 1e-9);
    CHECK_NEAR(s.p99Ms, 9.91, 1e-9);
    CHECK_NEAR(s.peakToPeakMs, 9.0, 1e-12);
    CHECK(s.outliers == 0);

    std::vector<double> spiky(20, 10.0);
    spiky.push_back(100.0);
    spiky.push_back(std::numeric_limits<double>::quiet_NaN());
    const JitterStats sp = analyseJitter(spiky);
    CHECK(sp.count == 21);
    CHECK(sp.rejected == 1);
    CHECK(sp.outliers == 1);
    CHECK(hasCode(sp.issues, "jitter.outliers"));
    CHECK(hasCode(sp.issues, "jitter.rejected_samples"));
    CHECK(hasCode(analyseJitter({}).issues, "jitter.no_samples"));

    const LatencyChainReport chain = evaluateLatencyChain(
        {{"input", 5.0, 0.0}, {"processor", 0.0, 2.0}, {"wall", 5.0, 0.5}},
        50.0, 50.0);
    CHECK_NEAR(chain.totalMs, 60.0, 1e-12);
    CHECK_NEAR(chain.totalFrames, 3.0, 1e-12);
    CHECK(chain.dominantStage == "processor");
    CHECK_NEAR(chain.dominantShare, 40.0 / 60.0, 1e-9);
    CHECK_NEAR(chain.cumulativeMs[0], 5.0, 1e-12);
    CHECK_NEAR(chain.cumulativeMs[1], 45.0, 1e-12);
    CHECK(!chain.withinBudget);
    CHECK(hasCode(chain.issues, "latency.over_budget"));
    CHECK(evaluateLatencyChain({{"a", 1.0, 0.0}}, 50.0).withinBudget);

    const LipSyncReport lip = evaluateLipSync(80.0, 30.0);
    CHECK_NEAR(lip.offsetMs, 50.0, 1e-12);
    CHECK_NEAR(lip.audioDelayNeededMs, 50.0, 1e-12);
    CHECK_NEAR(lip.residualOffsetMs, 0.0, 1e-12);
    CHECK(lip.withinTolerance);
    const LipSyncReport late = evaluateLipSync(30.0, 80.0);
    CHECK_NEAR(late.audioDelayNeededMs, 0.0, 1e-12);
    CHECK_NEAR(late.residualOffsetMs, -50.0, 1e-12);
    CHECK(!late.withinTolerance);
    CHECK(hasCode(late.issues, "lipsync.audio_late"));
    CHECK(hasCode(evaluateLipSync(-1.0, 0.0).issues, "lipsync.bad_input"));
}

// ------------------------------------------------------------ accessibility
static void testContrast() {
    CHECK_NEAR(srgbToLinear(0.0), 0.0, 1e-12);
    CHECK_NEAR(srgbToLinear(1.0), 1.0, 1e-12);
    CHECK_NEAR(relativeLuminance(Rgb{1, 1, 1}), 1.0, 1e-12);
    CHECK_NEAR(relativeLuminance(Rgb{0, 0, 0}), 0.0, 1e-12);
    CHECK_NEAR(contrastRatio(Rgb{1, 1, 1}, Rgb{0, 0, 0}), 21.0, 1e-9);
    CHECK_NEAR(contrastRatio(Rgb{0, 0, 0}, Rgb{1, 1, 1}), 21.0, 1e-9);
    CHECK_NEAR(contrastRatio(Rgb{0.5, 0.5, 0.5}, Rgb{0, 0, 0}), 5.28, 0.01);
    CHECK_NEAR(contrastRatio(Rgb{0.3, 0.6, 0.9}, Rgb{0.3, 0.6, 0.9}), 1.0,
               1e-12);

    CHECK_NEAR(requiredContrast(ContrastLevel::Aa, false), 4.5, 1e-12);
    CHECK_NEAR(requiredContrast(ContrastLevel::Aa, true), 3.0, 1e-12);
    CHECK_NEAR(requiredContrast(ContrastLevel::Aaa, false), 7.0, 1e-12);
    CHECK_NEAR(requiredContrast(ContrastLevel::Aaa, true), 4.5, 1e-12);
    CHECK(meetsContrast(4.5, ContrastLevel::Aa, false));
    CHECK(!meetsContrast(4.49, ContrastLevel::Aa, false));

    auto lighter = luminanceForContrast(0.0, 4.5, true);
    CHECK(lighter.has_value());
    CHECK_NEAR(*lighter, 0.175, 1e-12);
    auto darker = luminanceForContrast(1.0, 4.5, false);
    CHECK(darker.has_value());
    CHECK_NEAR(*darker, 1.05 / 4.5 - 0.05, 1e-12);
    CHECK(!luminanceForContrast(0.0, 4.5, false));  // cannot go darker
    CHECK(!luminanceForContrast(0.9, 7.0, true));   // cannot go lighter
    CHECK(!luminanceForContrast(0.5, 0.5, true));   // ratio < 1
}

static void testVisionPalette() {
    const Rgb grey{0.4, 0.4, 0.4};
    for (Vision v : {Vision::Normal, Vision::Protanopia,
                     Vision::Deuteranopia, Vision::Tritanopia,
                     Vision::Achromatopsia}) {
        const Rgb s = simulateVision(grey, v);
        CHECK_NEAR(s.r, 0.4, 1e-12);  // greys stay grey
        CHECK_NEAR(s.g, 0.4, 1e-12);
        CHECK_NEAR(s.b, 0.4, 1e-12);
    }
    const Rgb redP = simulateVision(Rgb{1, 0, 0}, Vision::Protanopia);
    CHECK_NEAR(redP.r, 0.567, 1e-12);
    CHECK_NEAR(redP.g, 0.558, 1e-12);
    CHECK_NEAR(redP.b, 0.0, 1e-12);
    const Rgb redA = simulateVision(Rgb{1, 0, 0}, Vision::Achromatopsia);
    CHECK_NEAR(redA.r, 0.299, 1e-12);
    CHECK_NEAR(redA.g, 0.299, 1e-12);
    const Rgb greenD = simulateVision(Rgb{0, 1, 0}, Vision::Deuteranopia);
    CHECK_NEAR(greenD.r, 0.375, 1e-12);
    CHECK_NEAR(greenD.b, 0.300, 1e-12);
    const Rgb blueT = simulateVision(Rgb{0, 0, 1}, Vision::Tritanopia);
    CHECK_NEAR(blueT.g, 0.567, 1e-12);
    CHECK_NEAR(blueT.b, 0.525, 1e-12);

    CHECK_NEAR(colourDistance(Rgb{0, 0, 0}, Rgb{1, 1, 1}), std::sqrt(3.0),
               1e-9);
    CHECK_NEAR(colourDistance(Rgb{0.2, 0.4, 0.6}, Rgb{0.2, 0.4, 0.6}), 0.0,
               1e-12);

    const PaletteReport bw = evaluatePalette(
        {{"black", Rgb{0, 0, 0}}, {"white", Rgb{1, 1, 1}}});
    CHECK(bw.allDistinguishable);
    CHECK(bw.confusablePairs == 0);
    CHECK_NEAR(bw.worstDistance, std::sqrt(3.0), 1e-9);

    // Pure blue vs black collapses under achromatopsia (luma 0.114).
    const PaletteReport blueBlack = evaluatePalette(
        {{"black", Rgb{0, 0, 0}}, {"blue", Rgb{0, 0, 1}}});
    CHECK(!blueBlack.allDistinguishable);
    CHECK(blueBlack.worstVision == Vision::Achromatopsia);
    CHECK(hasCode(blueBlack.issues, "palette.confusable"));

    // Red/green coding is the classic trap: with a strict threshold the
    // pair must be flagged under a red-green deficiency.
    const PaletteReport rg = evaluatePalette(
        {{"red", Rgb{0.85, 0.15, 0.15}}, {"green", Rgb{0.15, 0.85, 0.15}}},
        0.60);
    CHECK(!rg.allDistinguishable);
    CHECK(rg.minDistance.size() == 5);
    // Normal vision separates them far better than deuteranopia does.
    CHECK(rg.minDistance[0] > rg.minDistance[2]);

    const PaletteReport bad = evaluatePalette(
        {{"a", Rgb{2, 0, 0}}, {"a", Rgb{0, 0, 0}}, {"", Rgb{1, 1, 1}}});
    CHECK(hasCode(bad.issues, "palette.bad_colour"));
    CHECK(hasCode(bad.issues, "palette.duplicate_id"));
    CHECK(hasCode(bad.issues, "palette.empty_id"));
    CHECK(hasCode(bad.issues, "palette.too_few"));
}

static void testTextCaptions() {
    CHECK_NEAR(angularSizeArcmin(0.10, 10.0), 34.38, 0.01);
    CHECK_NEAR(requiredCapHeightM(10.0, 15.0), 0.043633, 1e-5);
    CHECK_NEAR(maxViewingDistanceM(0.10, 15.0), 22.918, 0.01);
    // Round-trip: required height at a distance subtends the arcmin.
    CHECK_NEAR(angularSizeArcmin(requiredCapHeightM(17.0, 12.0), 17.0),
               12.0, 1e-9);
    CHECK_NEAR(pixelsForHeight(0.10, 3.9), 25.641, 1e-3);
    CHECK_NEAR(fontPxForCapPx(14.0), 20.0, 1e-12);
    CHECK(angularSizeDeg(0.0, 10.0) == 0.0);
    CHECK(requiredCapHeightM(10.0, 0.0) == 0.0);

    TextSpec spec;  // 10 m, 10 cm cap, 3.9 mm pitch, white on black
    const TextReport ok = evaluateText(spec);
    CHECK(ok.legible);
    CHECK(ok.sizeOk && ok.rasterOk && ok.contrastAa && ok.contrastAaa);
    CHECK_NEAR(ok.contrast, 21.0, 1e-9);

    TextSpec small = spec;
    small.distanceM = 20.0;
    small.capHeightM = 0.02;
    const TextReport sm = evaluateText(small);
    CHECK(!sm.sizeOk);
    CHECK(!sm.legible);
    CHECK(hasCode(sm.issues, "text.too_small"));
    CHECK_NEAR(sm.requiredCapHeightM, 0.08727, 1e-4);

    TextSpec coarse = spec;
    coarse.distanceM = 5.0;
    coarse.capHeightM = 0.05;
    coarse.pixelPitchMm = 10.0;  // cap spans 5 px
    const TextReport co = evaluateText(coarse);
    CHECK(co.sizeOk);
    CHECK(!co.rasterOk);
    CHECK(hasCode(co.issues, "text.raster_coarse"));

    TextSpec washed = spec;
    washed.foreground = Rgb{0.6, 0.6, 0.6};
    washed.background = Rgb{0.5, 0.5, 0.5};
    const TextReport wa = evaluateText(washed);
    CHECK(!wa.contrastAa);
    CHECK(hasCode(wa.issues, "text.low_contrast"));

    CHECK(charactersPerLine(6.0, 0.2) == 54);
    CHECK(linesPerWall(3.0, 0.2) == 12);
    CHECK(charactersPerLine(0.0, 0.2) == 0);

    CHECK(captionCharCount("Hello world") == 10);
    CHECK(captionCharCount("perch\xC3\xA9") == 6);  // UTF-8 code points
    CHECK(captionCharCount("  \t\n") == 0);
    CHECK_NEAR(captionDwellSec(std::string(34, 'x'), 17.0), 2.0, 1e-12);

    const CaptionReport caps = evaluateCaptions({
        {"a", 0.0, 2.0, "1234567890"},              // 5 cps
        {"b", 2.0, 3.0, std::string(30, 'x')},      // 30 cps: too fast
    });
    CHECK(caps.cueCount == 2);
    CHECK_NEAR(caps.worstCharsPerSec, 30.0, 1e-12);
    CHECK(caps.worstCueId == "b");
    CHECK(caps.tooFastCues == 1);
    CHECK_NEAR(caps.compliantFraction, 0.5, 1e-12);
    CHECK(hasCode(caps.issues, "captions.too_fast"));

    const CaptionReport messy = evaluateCaptions({
        {"b", 2.0, 4.0, "second"},
        {"a", 0.0, 3.0, "first"},       // out of order + overlaps b
        {"bad", 5.0, 5.0, "no dwell"},  // excluded
        {"brief", 6.0, 6.4, "hi"},      // below min dwell
    });
    CHECK(messy.cueCount == 3);
    CHECK(messy.overlappingCues == 1);
    CHECK(hasCode(messy.issues, "captions.out_of_order"));
    CHECK(hasCode(messy.issues, "captions.overlap"));
    CHECK(hasCode(messy.issues, "captions.bad_cue"));
    CHECK(hasCode(messy.issues, "captions.too_brief"));

    const RectD safe = safeArea(1920.0, 1080.0, 0.05);
    CHECK_NEAR(safe.x, 96.0, 1e-9);
    CHECK_NEAR(safe.y, 54.0, 1e-9);
    CHECK_NEAR(safe.w, 1728.0, 1e-9);
    CHECK_NEAR(safe.h, 972.0, 1e-9);
    CHECK(rectInside(RectD{100, 60, 500, 200}, safe));
    CHECK(!rectInside(RectD{50, 60, 500, 200}, safe));
    CHECK(safeArea(1920.0, 1080.0, 0.5).w == 0.0);
}

// ----------------------------------------------------------------- schedule
static std::vector<InstallTask> demoTasks() {
    InstallTask a; a.id = "rig";      a.durationHours = 4; a.crew = 2;
    InstallTask b; b.id = "cable";    b.durationHours = 3; b.crew = 2;
    b.predecessors = {"rig"};
    InstallTask c; c.id = "hang";     c.durationHours = 5; c.crew = 3;
    c.predecessors = {"rig"};
    InstallTask d; d.id = "calibrate"; d.durationHours = 2; d.crew = 1;
    d.predecessors = {"cable", "hang"};
    InstallTask e; e.id = "show-ready"; e.milestone = true; e.crew = 0;
    e.predecessors = {"calibrate"};
    return {a, b, c, d, e};
}
static const ScheduledTask* findTask(const ScheduleReport& r,
                                     const std::string& id) {
    for (const auto& t : r.tasks)
        if (t.id == id) return &t;
    return nullptr;
}

static void testSchedule() {
    ScheduleSpec spec;
    spec.crewCapacity = 4;
    const ScheduleReport r = evaluateSchedule(demoTasks(), spec);
    CHECK(!hasErrors(r.issues));
    CHECK(r.feasible);
    CHECK_NEAR(r.projectDurationHours, 11.0, 1e-12);  // rig+hang+calibrate
    CHECK(r.criticalPath.size() == 4);
    CHECK(r.criticalPath[0] == "rig" && r.criticalPath[1] == "hang" &&
          r.criticalPath[2] == "calibrate" &&
          r.criticalPath[3] == "show-ready");
    CHECK_NEAR(r.criticalPathHours, 11.0, 1e-12);

    const ScheduledTask* cable = findTask(r, "cable");
    CHECK(cable != nullptr);
    CHECK_NEAR(cable->earliestStart, 4.0, 1e-12);
    CHECK_NEAR(cable->earliestFinish, 7.0, 1e-12);
    CHECK_NEAR(cable->totalFloat, 2.0, 1e-12);
    CHECK_NEAR(cable->freeFloat, 2.0, 1e-12);
    CHECK(!cable->critical);
    CHECK(cable->nearCritical);  // 2 h float within the 4 h band
    CHECK(findTask(r, "hang")->critical);
    CHECK(findTask(r, "show-ready")->critical);
    CHECK_NEAR(findTask(r, "show-ready")->earliestStart, 11.0, 1e-12);

    // Crew: 2 (0-4), 5 (4-7), 3 (7-9), 1 (9-11).
    CHECK(r.peakCrew == 5);
    CHECK(r.crewProfile.size() == 4);
    CHECK_NEAR(r.totalCrewHours, 31.0, 1e-12);
    CHECK_NEAR(r.overCapacityCrewHours, 3.0, 1e-12);  // (5-4) * 3 h
    CHECK(hasCode(r.issues, "schedule.crew_over_capacity"));

    // Generous deadline: float grows, critical path must not vanish.
    ScheduleSpec slack = spec;
    slack.deadlineHours = 13.0;
    const ScheduleReport sr = evaluateSchedule(demoTasks(), slack);
    CHECK(sr.meetsDeadline);
    CHECK_NEAR(sr.deadlineSlackHours, 2.0, 1e-12);
    CHECK_NEAR(findTask(sr, "cable")->totalFloat, 4.0, 1e-12);
    CHECK(findTask(sr, "hang")->critical);
    // Near-critical is intrinsic (vs earliest finish), like criticality:
    // a generous deadline does not make cable any safer.
    CHECK(findTask(sr, "cable")->nearCritical);
    const auto slip3 = tasksThatCanSlip(sr, 3.0);
    CHECK(slip3.size() == 1 && slip3[0] == "cable");
    CHECK(tasksThatCanSlip(r, 3.0).empty());

    // Missed deadline.
    ScheduleSpec tight = spec;
    tight.deadlineHours = 10.0;
    const ScheduleReport tr = evaluateSchedule(demoTasks(), tight);
    CHECK(!tr.meetsDeadline);
    CHECK(!tr.feasible);
    CHECK_NEAR(tr.deadlineSlackHours, -1.0, 1e-12);
    CHECK_NEAR(findTask(tr, "cable")->totalFloat, 1.0, 1e-12);
    CHECK(hasCode(tr.issues, "schedule.deadline_missed"));
    CHECK(tasksThatCanSlip(tr, 0.0).empty());  // infeasible: no promises
}

static void testPertAndWhatIf() {
    auto tasks = demoTasks();
    tasks[0].optimisticHours = 2;   // rig: expected 4, var (4/6)^2
    tasks[0].mostLikelyHours = 4;
    tasks[0].pessimisticHours = 6;
    tasks[2].optimisticHours = 3;   // hang: expected 6, var (10/6)^2
    tasks[2].mostLikelyHours = 5;
    tasks[2].pessimisticHours = 13;
    CHECK_NEAR(pertExpectedHours(tasks[0]), 4.0, 1e-12);
    CHECK_NEAR(pertExpectedHours(tasks[2]), 6.0, 1e-12);
    CHECK_NEAR(pertVarianceHours2(tasks[2]), 100.0 / 36.0, 1e-9);
    CHECK_NEAR(pertExpectedHours(tasks[1]), 3.0, 1e-12);  // no estimate
    CHECK_NEAR(pertVarianceHours2(tasks[1]), 0.0, 1e-12);

    ScheduleSpec spec;
    spec.deadlineHours = 12.0;
    const ScheduleReport r = evaluateSchedule(tasks, spec);
    CHECK_NEAR(r.projectDurationHours, 11.0, 1e-12);      // planned durations
    CHECK_NEAR(r.pertExpectedFinishHours, 12.0, 1e-12);   // 4+6+2
    CHECK_NEAR(r.pertSigmaHours, std::sqrt(16.0 / 36.0 + 100.0 / 36.0),
               1e-9);
    CHECK(r.hasDeadlineProbability);
    CHECK_NEAR(r.deadlineProbability, 0.5, 1e-9);         // deadline = mean
    spec.deadlineHours = 12.0 + r.pertSigmaHours;         // mean + 1 sigma
    CHECK_NEAR(evaluateSchedule(tasks, spec).deadlineProbability, 0.8413,
               1e-3);

    ScheduleSpec pertMode;
    pertMode.usePertExpected = true;
    CHECK_NEAR(evaluateSchedule(tasks, pertMode).projectDurationHours, 12.0,
               1e-12);

    // What-if: cable slips 2 h (absorbed, becomes critical), then 3 h.
    const DelayImpact slip2 = shiftTaskDuration(demoTasks(), "cable", 2.0);
    CHECK(slip2.found);
    CHECK_NEAR(slip2.deltaHours, 0.0, 1e-12);
    CHECK(slip2.taskBecomesCritical);
    const DelayImpact slip3 = shiftTaskDuration(demoTasks(), "cable", 3.0);
    CHECK_NEAR(slip3.newDurationHours, 12.0, 1e-12);
    CHECK_NEAR(slip3.deltaHours, 1.0, 1e-12);
    // Crashing hang by 2 h: both branches land at 9 h.
    const DelayImpact crash = shiftTaskDuration(demoTasks(), "hang", -2.0);
    CHECK_NEAR(crash.newDurationHours, 9.0, 1e-12);
    CHECK_NEAR(crash.deltaHours, -2.0, 1e-12);
    const DelayImpact unknown = shiftTaskDuration(demoTasks(), "nope", 1.0);
    CHECK(!unknown.found);
    CHECK(hasCode(unknown.issues, "schedule.unknown_task"));
    // Milestones stay zero however hard they are pushed.
    CHECK_NEAR(shiftTaskDuration(demoTasks(), "show-ready", 5.0).deltaHours,
               0.0, 1e-12);
}

static void testScheduleInvalid() {
    InstallTask x; x.id = "x"; x.durationHours = 1; x.predecessors = {"y"};
    InstallTask y; y.id = "y"; y.durationHours = 1; y.predecessors = {"x"};
    InstallTask z; z.id = "z"; z.durationHours = 2;
    const ScheduleReport cyc = evaluateSchedule({x, y, z});
    CHECK(hasCode(cyc.issues, "schedule.cycle"));
    CHECK(cyc.tasks.size() == 1);  // only z is schedulable
    CHECK(cyc.tasks[0].id == "z");
    CHECK(!cyc.feasible);
    CHECK_NEAR(cyc.projectDurationHours, 2.0, 1e-12);

    InstallTask a; a.id = "a"; a.durationHours = 1;
    a.predecessors = {"ghost"};
    InstallTask b; b.id = "b"; b.durationHours = -1;
    InstallTask c; c.id = "c"; c.durationHours = 1;
    c.optimisticHours = 5; c.mostLikelyHours = 3; c.pessimisticHours = 9;
    InstallTask d; d.id = "d"; d.durationHours = 1; d.predecessors = {"d"};
    InstallTask a2; a2.id = "a"; a2.durationHours = 1;
    const ScheduleReport bad = evaluateSchedule({a, b, c, d, a2});
    CHECK(hasCode(bad.issues, "schedule.unknown_predecessor"));
    CHECK(hasCode(bad.issues, "schedule.bad_task"));
    CHECK(hasCode(bad.issues, "schedule.bad_estimate"));
    CHECK(hasCode(bad.issues, "schedule.self_dependency"));
    CHECK(hasCode(bad.issues, "schedule.duplicate_id"));
    CHECK(bad.tasks.empty());
    CHECK(!bad.feasible);
    CHECK(hasCode(evaluateSchedule({}).issues, "schedule.no_tasks"));

    // A task downstream of an excluded task is excluded too.
    InstallTask e; e.id = "e"; e.durationHours = 1; e.predecessors = {"b"};
    const ScheduleReport orphan = evaluateSchedule({b, e});
    CHECK(hasCode(orphan.issues, "schedule.predecessor_excluded"));
    CHECK(orphan.tasks.empty());
}

// ------------------------------------------------------------------- export
static void testExports() {
    SyncSpec spec;
    spec.fps = 50.0;
    const SyncReport sync = evaluateSync(demoNodes(), spec);
    const JitterStats jitter = analyseJitter({1, 2, 3});
    const LatencyChainReport chain =
        evaluateLatencyChain({{"input", 5.0, 0.0}}, 50.0);
    CHECK(contains(syncCsv(sync), "wall-a,10,0,20,30,0,2,40,70"));
    CHECK(contains(syncJson(sync, jitter, chain), "\"rawSkewMs\":20"));
    CHECK(contains(syncReportText(sync, jitter, chain), "planning only"));
    CHECK(contains(explainSync(sync), "wall-b"));

    const PaletteReport palette = evaluatePalette(
        {{"black", Rgb{0, 0, 0}}, {"white", Rgb{1, 1, 1}}});
    const TextReport text = evaluateText(TextSpec{});
    const CaptionReport caps =
        evaluateCaptions({{"a", 0.0, 2.0, "hello"}});
    CHECK(contains(accessibilityCsv(palette, text, caps), "text_legible,yes"));
    CHECK(contains(accessibilityJson(palette, text, caps),
                   "\"allDistinguishable\":true"));
    CHECK(contains(accessibilityReportText(palette, text, caps),
                   "not certification"));
    CHECK(contains(explainAccessibility(palette, text, caps), "legible"));

    const ScheduleReport sched = evaluateSchedule(demoTasks());
    CHECK(contains(scheduleCsv(sched), "cable,3,4,7"));
    CHECK(contains(scheduleJson(sched), "\"projectDurationHours\":11"));
    CHECK(contains(scheduleReportText(sched), "critical path: rig"));
    CHECK(contains(explainSchedule(sched), "rig -> hang"));
    CHECK(contains(explainSchedule(ScheduleReport{}), "No schedulable"));
}

int main() {
    testPhase();
    testBufferDrift();
    testEvaluateSync();
    testJitterChainLipSync();
    testContrast();
    testVisionPalette();
    testTextCaptions();
    testSchedule();
    testPertAndWhatIf();
    testScheduleInvalid();
    testExports();
    std::cout << "led8: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

// LUMEN color2 tests: gamut mapping, calibration depth, gel matching,
// palette generation. Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color2/*.cpp
//        tests/color2/main.cpp -o /tmp/color2_tests
#include "lumen/color2/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::color;
using namespace lumen::color2;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ---------------------------------------------------------------- gamut
static void testGamutGeometry() {
    const GamutPolygon srgb = gamutPolygonForSpace(srgbSpace());
    const GamutPolygon p3 = gamutPolygonForSpace(displayP3Space());
    const GamutPolygon rec = gamutPolygonForSpace(rec2020Space());
    CHECK(srgb.valid() && srgb.vertices.size() == 3);
    CHECK(srgb.area() > 0.10 && srgb.area() < 0.13); // known ~0.112
    CHECK(p3.area() > srgb.area());
    CHECK(rec.area() > p3.area());
    CHECK(srgb.contains({0.3127, 0.3290}));          // D65 inside
    CHECK(!srgb.contains({0.10, 0.80}));             // beyond green
    CHECK_NEAR(srgb.distanceOutside({0.3127, 0.3290}), 0.0, 1e-12);
    CHECK(srgb.distanceOutside({0.10, 0.80}) > 0.05);
    const Xy closest = srgb.closestPoint({0.10, 0.80});
    CHECK(srgb.contains(closest, 1e-9));
    // Coverage: sRGB fully inside P3/Rec2020; P3 covers only part of Rec2020.
    CHECK_NEAR(gamutCoverage(srgb, p3), 1.0, 1e-6);
    CHECK_NEAR(gamutCoverage(srgb, srgb), 1.0, 1e-9);
    CHECK(gamutCoverage(rec, srgb) < 0.65);
    CHECK(gamutCoverage(rec, p3) > gamutCoverage(rec, srgb));
    CHECK_NEAR(gamutOverlapJaccard(srgb, srgb), 1.0, 1e-9);
    CHECK(gamutOverlapJaccard(srgb, rec) < 1.0);
    CHECK_NEAR(polygonIntersectionArea(srgb, p3), srgb.area(), 1e-6);
    // Hull: interior + duplicate points dropped, CCW area positive.
    const GamutPolygon hull = convexHullXy(
        {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0.5, 0.5}, {1, 0}});
    CHECK(hull.vertices.size() == 4);
    CHECK_NEAR(hull.area(), 1.0, 1e-12);
    CHECK(hull.contains({0.5, 0.5}));
    CHECK(!convexHullXy({{0, 0}, {1, 1}}).valid());
    CHECK(!convexHullXy({}).valid());
    // Emitter hull: RGBWAC wider than sRGB, white interior.
    const GamutPolygon led = gamutPolygonForEmitters(EmitterSet::rgbwac());
    CHECK(led.valid() && led.area() > srgb.area());
    CHECK(gamutCoverage(srgb, led) > 0.9);
}

static void testGamutMapping() {
    // Saturated Rec2020 green is out of sRGB gamut.
    const Xyz oog = linearRgbToXyz({0, 1, 0}, rec2020Space());
    CHECK(!xyzInSpaceGamut(oog, srgbSpace()));
    CHECK(xyzInSpaceGamut(srgbToXyz({0.4, 0.5, 0.6}), srgbSpace()));
    for (MapStrategy s : {MapStrategy::Clip, MapStrategy::ChromaCompress,
                          MapStrategy::HuePreserve, MapStrategy::SoftKnee,
                          MapStrategy::LuminanceScale, MapStrategy::MinDeltaE}) {
        const MapResult r = mapXyzToSpace(oog, srgbSpace(), {s});
        CHECK(r.wasOutOfGamut);
        CHECK(xyzInSpaceGamut(r.xyz, srgbSpace(), 1e-6));
        CHECK(r.linear.inGamut(1e-9));
        CHECK(r.deltaE > 0 && std::isfinite(r.deltaE));
        CHECK(r.chromaScale <= 1.001);
        CHECK(std::string(mapStrategyName(s)).size() > 0);
    }
    // HuePreserve keeps LCh hue; Clip generally does not.
    const Lch before = labToLch(xyzToLab(oog));
    const MapResult hp = mapXyzToSpace(oog, srgbSpace(),
                                       {MapStrategy::HuePreserve});
    CHECK(hueDistanceDeg(labToLch(xyzToLab(hp.xyz)).hDeg, before.hDeg) < 2.0);
    // MinDeltaE is at least as good as Clip on this color.
    const MapResult clip = mapXyzToSpace(oog, srgbSpace(), {MapStrategy::Clip});
    const MapResult best = mapXyzToSpace(oog, srgbSpace(),
                                         {MapStrategy::MinDeltaE});
    CHECK(best.deltaE <= clip.deltaE + 1e-9);
    // In-gamut colors pass through untouched (except SoftKnee roll-off).
    const Xyz in = srgbToXyz({0.3, 0.6, 0.2});
    const MapResult pass = mapXyzToSpace(in, srgbSpace(),
                                         {MapStrategy::HuePreserve});
    CHECK(!pass.wasOutOfGamut);
    CHECK_NEAR(pass.deltaE, 0.0, 1e-9);
    CHECK_NEAR(pass.xyz.y, in.y, 1e-12);
    // SoftKnee compresses a saturated in-gamut color above the knee...
    const Xyz saturated = srgbToXyz({1, 0, 0});
    MapOptions kneeOpts; kneeOpts.strategy = MapStrategy::SoftKnee;
    kneeOpts.knee = 0.5;
    const MapResult knee = mapXyzToSpace(saturated, srgbSpace(), kneeOpts);
    CHECK(!knee.wasOutOfGamut);
    CHECK(knee.chromaScale < 1.0);
    CHECK(xyzInSpaceGamut(knee.xyz, srgbSpace(), 1e-6));
    // ...but leaves a muted color alone.
    const MapResult muted = mapXyzToSpace(srgbToXyz({0.5, 0.5, 0.5}),
                                          srgbSpace(), kneeOpts);
    CHECK_NEAR(muted.deltaE, 0.0, 1e-9);
    // Over-bright white: luminance comes down to the cube.
    const MapResult bright = mapXyzToSpace(whiteXyz(WhitePoint::D65) * 2.0,
                                           srgbSpace(),
                                           {MapStrategy::ChromaCompress});
    CHECK(bright.wasOutOfGamut);
    CHECK(bright.linear.maxChannel() <= 1.0 + 1e-9);
    // Non-finite input -> black, flagged.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const MapResult bad = mapXyzToSpace({nan, 0, 0}, srgbSpace());
    CHECK(bad.wasOutOfGamut && bad.xyz.isBlack());
    // Space conversion: P3 red -> sRGB is mapped; sRGB red -> P3 is exact-ish.
    MapResult rep;
    const LinearRgb p3redInSrgb = convertSpace({1, 0, 0}, displayP3Space(),
                                               srgbSpace(),
                                               {MapStrategy::HuePreserve}, &rep);
    CHECK(rep.wasOutOfGamut && p3redInSrgb.inGamut(1e-9));
    const LinearRgb srgbRedInP3 = convertSpace({1, 0, 0}, srgbSpace(),
                                               displayP3Space(), {}, &rep);
    CHECK(!rep.wasOutOfGamut);
    CHECK(srgbRedInP3.r > 0.8 && srgbRedInP3.r < 1.0);
    // Boundary slice: red hue has more chroma than blue at mid lightness.
    CHECK(maxChromaAt(50, 40, srgbSpace()) > 50);
    CHECK(maxChromaAt(50, 40, rec2020Space()) >
          maxChromaAt(50, 40, srgbSpace()));
    CHECK_NEAR(maxChromaAt(0, 40, srgbSpace()), 0.0, 1e-12);
    CHECK_NEAR(maxChromaAt(150, 40, srgbSpace()), 0.0, 1e-12);
    const auto slice = gamutBoundarySlice(60, srgbSpace(), 12);
    CHECK(slice.size() == 12);
    for (const auto& [h, c] : slice) CHECK(c > 0 && h >= 0 && h < 360);
    // Batch stats.
    BatchMapStats stats;
    const auto batch = mapBatch({in, oog, saturated}, srgbSpace(),
                                {MapStrategy::HuePreserve}, &stats);
    CHECK(batch.size() == 3 && stats.total == 3 && stats.outOfGamut == 1);
    CHECK(stats.maxDeltaE >= stats.meanDeltaE && stats.meanDeltaE > 0);
    // Rendering intents: all land in gamut; relative adapts D50 white to D65.
    for (RenderingIntent intent :
         {RenderingIntent::Perceptual, RenderingIntent::RelativeColorimetric,
          RenderingIntent::Saturation, RenderingIntent::AbsoluteColorimetric}) {
        const MapResult r = mapWithIntent(oog, whiteXy(WhitePoint::D50),
                                          srgbSpace(), intent);
        CHECK(xyzInSpaceGamut(r.xyz, srgbSpace(), 1e-6));
        CHECK(std::string(renderingIntentName(intent)).size() > 0);
    }
    const MapResult adapted = mapWithIntent(whiteXyz(WhitePoint::D50),
                                            whiteXy(WhitePoint::D50),
                                            srgbSpace(),
                                            RenderingIntent::RelativeColorimetric);
    CHECK_NEAR(adapted.linear.r, 1.0, 0.01);
    CHECK_NEAR(adapted.linear.b, 1.0, 0.01);
    // Emitter mapping: impossible chromaticity compresses; drives valid.
    const EmitterSet rgb = EmitterSet::rgb();
    const EmitterMapResult em = mapXyzToEmitters(rgb, oog);
    CHECK(em.drives.size() == 3);
    for (double d : em.drives) CHECK(d >= 0 && d <= 1.0);
    const EmitterMapResult easy = mapXyzToEmitters(rgb, srgbToXyz({0.5, 0.4, 0.3}));
    CHECK(easy.deltaE < 3.0);
    const EmitterMapResult black = mapXyzToEmitters(rgb, {0, 0, 0});
    CHECK(black.drives[0] == 0 && black.deltaE == 0);
    const Srgb mappedSrgb = mapXyzToSrgb(oog, {MapStrategy::HuePreserve});
    CHECK(mappedSrgb.g > mappedSrgb.r); // still green-dominant
}

// ---------------------------------------------------------------- calibration
static void testResponseCurves() {
    // Synthetic gamma 2.2 emitter with 1% black leakage.
    std::vector<ResponseSample> samples;
    for (int i = 0; i <= 10; ++i) {
        const double d = i / 10.0;
        samples.push_back({d, 0.01 + 0.99 * std::pow(d, 2.2)});
    }
    const ResponseCurve curve = fitResponseCurve(samples);
    CHECK(curve.valid);
    CHECK_NEAR(curve.gamma, 2.2, 0.05);
    CHECK_NEAR(curve.blackLevel, 0.01, 1e-9);
    CHECK(curve.rmsResidual < 0.005);
    CHECK_NEAR(curve.predict(0), 0.01, 1e-9);
    CHECK_NEAR(curve.predict(1), 1.0, 1e-9);
    // Inverse roundtrip.
    for (double d : {0.1, 0.35, 0.6, 0.9})
        CHECK_NEAR(curve.driveForOutput(curve.predict(d)), d, 0.01);
    CHECK(curve.driveForOutput(0.0) == 0.0);
    CHECK(curve.driveForOutput(5.0) == 1.0);
    // Linearization: drive for 50% output is well above 0.5 (gamma > 1).
    CHECK(curve.driveForOutput(0.5) > 0.65);
    // Analytic-only curve (no LUT) also predicts/inverts.
    const ResponseCurve analytic = fitResponseCurve(samples, false);
    CHECK(analytic.lut.empty());
    CHECK_NEAR(analytic.predict(0.5), 0.01 + 0.99 * std::pow(0.5, 2.2), 0.01);
    CHECK_NEAR(analytic.driveForOutput(analytic.predict(0.7)), 0.7, 0.01);
    // Non-monotonic raw data is forced monotone in the LUT.
    const ResponseCurve noisy = fitResponseCurve(
        {{0, 0}, {0.25, 0.2}, {0.5, 0.15}, {0.75, 0.6}, {1, 1}});
    CHECK(noisy.valid);
    double prev = -1;
    for (int i = 0; i <= 20; ++i) {
        const double v = noisy.predict(i / 20.0);
        CHECK(v >= prev - 1e-12);
        prev = v;
    }
    // Validation reporting.
    CHECK(validateMeasurements(samples).empty());
    const auto issues = validateMeasurements(
        {{0.2, 0.1}, {0.2, 0.1}, {0.5, 0.05}, {1.5, 2.0}});
    CHECK(issues.size() >= 3);
    CHECK(!fitResponseCurve({{0.5, 0.5}}).valid);
    CHECK(!fitResponseCurve({}).valid);
    // CSV roundtrip.
    const std::string csv = responseCurveToCsv(curve, 17);
    CHECK(csv.find("drive,output") == 0);
    const auto parsed = responseCurveFromCsv(csv);
    CHECK(parsed.has_value() && parsed->valid);
    CHECK_NEAR(parsed->predict(0.5), curve.predict(0.5), 0.01);
    CHECK(!responseCurveFromCsv("nonsense\n").has_value());
}

static void testMatrixAndWhiteBalance() {
    // Known matrix applied to primaries, then recovered by the fit.
    Matrix3 known{};
    known.m[0][0] = 1.05; known.m[0][1] = 0.02; known.m[0][2] = -0.01;
    known.m[1][0] = -0.03; known.m[1][1] = 0.97; known.m[1][2] = 0.01;
    known.m[2][0] = 0.00; known.m[2][1] = -0.02; known.m[2][2] = 1.08;
    const std::vector<Xyz> measured = {srgbToXyz({1, 0, 0}), srgbToXyz({0, 1, 0}),
                                       srgbToXyz({0, 0, 1}), srgbToXyz({1, 1, 1}),
                                       srgbToXyz({0.5, 0.25, 0.75})};
    std::vector<Xyz> target;
    for (const Xyz& m : measured) target.push_back(known.mul(m));
    const MatrixCorrection fit = fitMatrixCorrection(measured, target);
    CHECK(fit.valid);
    CHECK(fit.meanDeltaE < 0.01 && fit.maxDeltaE < 0.05);
    CHECK_NEAR(fit.matrix.m[0][0], 1.05, 0.01);
    CHECK_NEAR(fit.apply(measured[3]).y, target[3].y, 0.001);
    CHECK(!fitMatrixCorrection({{1, 0, 0}}, {{1, 0, 0}}).valid);
    MatrixCorrection invalid;
    CHECK(invalid.apply({0.1, 0.2, 0.3}).y == 0.2); // identity when invalid

    // White balance on RGBW: hits 4000K chromaticity at requested Y.
    const EmitterSet rgbw = EmitterSet::rgbw(4000);
    const WhiteBalanceResult wb = solveWhiteBalance(rgbw, 4000, 0.8);
    CHECK(wb.feasible);
    CHECK(wb.deltaUv < 0.002);
    CHECK_NEAR(wb.achievedY, 0.8, 0.008);
    for (double d : wb.drives) CHECK(d >= 0 && d <= 1.0);
    // Power penalty: with an inefficient white emitter, the plain solve
    // still picks it (exact chromaticity) but the penalized solve trades a
    // little chromaticity for clearly lower power.
    EmitterSet hungryWhite = rgbw;
    hungryWhite.emitters[3].powerWatts = 80.0;
    const WhiteBalanceResult plainHungry =
        solveWhiteBalance(hungryWhite, 4000, 0.8);
    const WhiteBalanceResult eco =
        solveWhiteBalance(hungryWhite, 4000, 0.8, 20.0);
    CHECK(eco.deltaUv < 0.01);
    CHECK(eco.powerWatts < plainHungry.powerWatts * 0.8);
    // On the efficient set the penalty must not make things worse.
    const WhiteBalanceResult ecoNormal = solveWhiteBalance(rgbw, 4000, 0.8, 5.0);
    CHECK(ecoNormal.deltaUv < 0.005);
    CHECK(ecoNormal.powerWatts <= wb.powerWatts + 0.5);
    // Impossible luminance reports infeasible instead of lying.
    const WhiteBalanceResult tooBright = solveWhiteBalance(rgbw, 4000, 50.0);
    CHECK(!tooBright.feasible);
    CHECK(tooBright.achievedY < 50.0);
    CHECK(!solveWhiteBalance({}, 4000).feasible);
}

static void testFixtureMatchingAndDrift() {
    const EmitterSet ideal = EmitterSet::rgbw(4000);
    // Two fixtures: one perfect, one with dimmer/redder primaries + gamma.
    std::vector<Xyz> measA, measB;
    for (const auto& e : ideal.emitters) {
        measA.push_back(e.xyzPerUnit);
        measB.push_back(e.xyzPerUnit * 0.85);
    }
    measB[0].x *= 1.08; // red shifted
    std::vector<std::vector<ResponseSample>> curvesB;
    for (std::size_t i = 0; i < ideal.emitters.size(); ++i) {
        std::vector<ResponseSample> s;
        for (int k = 0; k <= 8; ++k) {
            const double d = k / 8.0;
            s.push_back({d, std::pow(d, 1.8)});
        }
        curvesB.push_back(s);
    }
    const FixtureCalibration calA = buildFixtureCalibration("A", ideal, measA);
    const FixtureCalibration calB =
        buildFixtureCalibration("B", ideal, measB, curvesB);
    CHECK(calA.valid && calB.valid);
    CHECK(calB.curves.size() == ideal.emitters.size());
    // Drives for a mid color: gamma fixture needs higher drives than linear.
    const Xyz target = srgbToXyz({0.5, 0.4, 0.3}) * 0.5;
    const auto drivesA = drivesForTarget(calA, target);
    const auto drivesB = drivesForTarget(calB, target);
    CHECK(drivesA.size() == 4 && drivesB.size() == 4);
    double sumA = 0, sumB = 0;
    for (double d : drivesA) sumA += d;
    for (double d : drivesB) sumB += d;
    CHECK(sumB > sumA);
    for (double d : drivesB) CHECK(d >= 0 && d <= 1.0);
    CHECK(drivesForTarget(calA, {0, 0, 0})[0] == 0);
    // Identical fixtures match perfectly; A vs B close after calibration.
    const std::vector<Xyz> tests = {srgbToXyz({0.8, 0.8, 0.8}) * 0.6,
                                    srgbToXyz({0.9, 0.3, 0.2}) * 0.5,
                                    srgbToXyz({0.2, 0.4, 0.9}) * 0.5};
    const FixtureMatchReport same = matchFixtures({calA, calA}, tests);
    CHECK(same.withinTolerance && same.maxPairwiseDeltaE < 0.01);
    const FixtureMatchReport diff = matchFixtures({calA, calB}, tests, 6.0);
    CHECK(diff.fixtureIds.size() == 2);
    CHECK(diff.perFixtureMeanDeltaE.size() == 2);
    CHECK(diff.maxPairwiseDeltaE < 6.0);
    CHECK(diff.summary().find("fixtures") != std::string::npos);
    // Common gamut of RGB and RGBWAC is the smaller (RGB) hull area-ish.
    const GamutPolygon common =
        commonGamut({EmitterSet::rgb(), EmitterSet::rgbwac()});
    CHECK(common.valid());
    CHECK(common.area() <= gamutPolygonForEmitters(EmitterSet::rgb()).area() +
                               1e-9);
    CHECK(!commonGamut({}).valid());

    // Thermal model: warms up exponentially, output sags, settles.
    ThermalModel thermal;
    CHECK_NEAR(thermal.outputFactorAt(0), 1.0, 1e-12);
    CHECK(thermal.outputFactorAt(10) < 1.0);
    CHECK(thermal.outputFactorAt(10) > thermal.steadyStateFactor());
    CHECK_NEAR(thermal.outputFactorAt(10000), thermal.steadyStateFactor(), 1e-6);
    CHECK(thermal.junctionTempAt(10000) > thermal.ambientC + 30);
    // Aging: -1%/1000h -> L90 at 10000 h, L70 at 30000 h.
    CHECK_NEAR(hoursToOutputFraction(-0.01, 0.9), 10000, 1);
    CHECK_NEAR(hoursToOutputFraction(-0.01, 0.7), 30000, 1);
    CHECK(std::isinf(hoursToOutputFraction(0.0, 0.9)));
    // Recalibration advice.
    CalibrationProfile profile;
    profile.valid = true;
    profile.agingRatePer1000h = -0.01;
    profile.measuredAtHours = 0;
    const auto fresh = adviseRecalibration(profile, 0, 25.0, 3.0);
    CHECK(!fresh.due && fresh.hoursUntilDue > 1000);
    const auto old = adviseRecalibration(profile, 20000, 25.0, 3.0);
    CHECK(old.due && old.hoursUntilDue == 0);
    CHECK(old.predictedDeltaE > fresh.predictedDeltaE);
    // Grades.
    CHECK(calibrationGrade(0.5, 1.0) == 'A');
    CHECK(calibrationGrade(0.5, 5.0) == 'B'); // max outlier drops a grade
    CHECK(calibrationGrade(1.5, 2.5) == 'B');
    CHECK(calibrationGrade(3.0, 5.0) == 'C');
    CHECK(calibrationGrade(9.0, 12.0) == 'F');
}

// ---------------------------------------------------------------- gels
static void testGelMatching() {
    // Target = preview of a known gel at 3200K: it should rank first-ish
    // with near-zero deltaE when transmission weight is off.
    const auto deepAmber = findGel("deep-amber");
    CHECK(deepAmber.has_value());
    const Srgb target = deepAmber->previewSrgb(3200);
    GelMatchOptions opts;
    opts.transmissionWeight = 0.0;
    const auto matches = matchGel(target, 5, opts);
    CHECK(matches.size() == 5);
    CHECK(matches[0].deltaE < 1.0);
    CHECK(matches[0].score <= matches[1].score);
    CHECK(!matches[0].describe().empty());
    // Dimmer allowance: a dark version of the gel color still matches well.
    const Srgb darkTarget = Srgb::fromLinear(target.toLinear() * 0.25);
    const auto darkMatches = matchGel(darkTarget, 3, opts);
    CHECK(darkMatches[0].deltaE < 2.0);
    CHECK(darkMatches[0].dimmer < 0.6);
    // Without dimmer (and without ND stacks to darken for free) the same
    // dark target matches worse.
    GelMatchOptions noDim = opts;
    noDim.allowDimmer = false; noDim.allowStacks = false;
    GelMatchOptions dimSingle = opts; dimSingle.allowStacks = false;
    CHECK(matchGel(darkTarget, 1, noDim)[0].deltaE >
          matchGel(darkTarget, 1, dimSingle)[0].deltaE);
    // Singles-only + category restriction.
    GelMatchOptions singles; singles.allowStacks = false;
    singles.onlyCategory = GelCategory::Warm;
    for (const auto& m : matchGel(target, 10, singles)) {
        CHECK(m.gels.size() == 1);
        CHECK(m.gels[0].category == GelCategory::Warm);
    }
    // Stacks can beat singles for a saturated target.
    const Srgb saturated{0.9, 0.1, 0.6};
    GelMatchOptions stackOpts; stackOpts.transmissionWeight = 0.0;
    GelMatchOptions singleOpts = stackOpts; singleOpts.allowStacks = false;
    CHECK(matchGel(saturated, 1, stackOpts)[0].deltaE <=
          matchGel(saturated, 1, singleOpts)[0].deltaE + 1e-9);
    // Transmission floor is respected.
    GelMatchOptions bright; bright.minTransmission = 0.7;
    for (const auto& m : matchGel(target, 10, bright))
        CHECK(m.transmissionY >= 0.7);
    // Chromaticity matching finds the gel by xy alone.
    const auto chroma = matchGelChromaticity(deepAmber->chromaticity(3200), 3);
    CHECK(!chroma.empty());
    CHECK(chroma[0].deltaE < 5.0); // < 0.005 uv
    CHECK(matchGelChromaticity({0, 0}).empty() ||
          matchGelChromaticity({0, 0})[0].deltaE > 100);
    // Required transmittance inverts applyGel.
    const LinearRgb source{0.9, 0.8, 0.7};
    const LinearRgb through = applyGel(source, *deepAmber);
    const LinearRgb req = requiredTransmittance(source, through);
    CHECK_NEAR(req.r, deepAmber->transmittance.r, 1e-9);
    CHECK_NEAR(req.g, deepAmber->transmittance.g, 1e-9);
    CHECK(requiredTransmittance({0, 0.5, 0.5}, {0.5, 0.5, 0.5}).r == 1.0);
    // Brightest within tolerance transmits at least as much as best match.
    const auto brightest = brightestGelWithin(target, 6.0, opts);
    CHECK(brightest.has_value());
    CHECK(brightest->deltaE <= 6.0);
    CHECK(brightest->transmissionY >= matches[0].transmissionY - 1e-9);
    CHECK(!brightestGelWithin({0.0, 1.0, 0.0}, 0.001, opts).has_value());
    // Color + correction combos contain exactly one correction gel.
    for (const auto& m : matchGelWithCorrection(target, 5, opts)) {
        CHECK(m.gels.size() == 2);
        const int corr = (m.gels[0].category == GelCategory::Correction) +
                         (m.gels[1].category == GelCategory::Correction);
        CHECK(corr == 1);
    }
    // Kelvin shift: 6500 -> 3200 needs CTO; 3200 -> 6500 needs CTB;
    // tiny shift needs nothing.
    const KelvinShiftMatch cto = gelForKelvinShift(6500, 3200);
    CHECK(!cto.gels.empty());
    CHECK(std::abs(cto.kelvinError) < 400);
    CHECK(cto.achievedKelvin < 6500);
    const KelvinShiftMatch ctb = gelForKelvinShift(3200, 6500);
    CHECK(!ctb.gels.empty());
    CHECK(ctb.achievedKelvin > 3200);
    CHECK(gelForKelvinShift(3200, 3250).gels.empty());
    CHECK(gelForKelvinShift(3200, 3200).gels.empty());
    // Gel vs LED comparison is coherent.
    const GelVsEmitter cmp = compareGelVsEmitters(target, EmitterSet::rgbw(),
                                                  opts);
    CHECK(cmp.bestGel.has_value());
    CHECK(cmp.emitterMix.drives.size() == 4);
    CHECK(cmp.gelCloser == (cmp.bestGel->deltaE < cmp.emitterMix.deltaE));
}

// ---------------------------------------------------------------- palettes
static void testOkLab() {
    // Reference: sRGB red in OKLab ~ (0.628, 0.225, 0.126).
    const OkLab red = srgbToOkLab({1, 0, 0});
    CHECK_NEAR(red.l, 0.628, 0.005);
    CHECK_NEAR(red.a, 0.225, 0.005);
    CHECK_NEAR(red.b, 0.126, 0.005);
    CHECK_NEAR(srgbToOkLab({1, 1, 1}).l, 1.0, 1e-6);
    CHECK_NEAR(srgbToOkLab({0, 0, 0}).l, 0.0, 1e-12);
    for (Srgb c : {Srgb{0.2, 0.4, 0.9}, Srgb{0.9, 0.3, 0.1},
                   Srgb{0.5, 0.5, 0.5}, Srgb{0.1, 0.8, 0.4}}) {
        const Srgb back = okLabToSrgb(srgbToOkLab(c));
        CHECK_NEAR(back.r, c.r, 1e-6);
        CHECK_NEAR(back.g, c.g, 1e-6);
        CHECK_NEAR(back.b, c.b, 1e-6);
        const OkLch lch = okLabToOkLch(srgbToOkLab(c));
        const OkLab lab2 = okLchToOkLab(lch);
        CHECK_NEAR(lab2.a, srgbToOkLab(c).a, 1e-9);
    }
    // Out-of-gamut OKLCh is chroma-reduced into sRGB, hue preserved.
    const Srgb oog = okLabToSrgb(okLchToOkLab({0.7, 0.35, 30}));
    CHECK(oog.r >= 0 && oog.r <= 1 && oog.g >= 0 && oog.b >= 0);
    CHECK(hueDistanceDeg(okLabToOkLch(srgbToOkLab(oog)).hDeg, 30) < 3.0);
    CHECK(deltaEOk(srgbToOkLab({1, 0, 0}), srgbToOkLab({0, 0, 1})) > 30);
    CHECK_NEAR(deltaEOk(red, red), 0.0, 1e-12);
}

static void testPaletteGenerators() {
    const Srgb base{0.39, 0.40, 0.95};
    const auto triadic = harmonyPaletteOk(base, Harmony::Triadic);
    CHECK(triadic.size() == 3);
    CHECK(deltaE2000Srgb(triadic[0], base) < 1.0); // base first
    const auto many = harmonyPaletteOk(base, Harmony::Analogous, 8);
    CHECK(many.size() == 8);
    CHECK(minPairwiseDeltaE(many) > 2.0);
    // Tonal scale: lightness strictly increases.
    const auto tonal = tonalScale({0.8, 0.2, 0.2}, 9);
    CHECK(tonal.size() == 9);
    for (std::size_t i = 1; i < tonal.size(); ++i)
        CHECK(srgbToOkLab(tonal[i]).l > srgbToOkLab(tonal[i - 1]).l);
    // Sequential/diverging endpoints preserved.
    const auto seq = sequentialPalette({0, 0, 0.2}, {1, 0.9, 0.6}, 7);
    CHECK(seq.size() == 7);
    CHECK(deltaE2000Srgb(seq.front(), {0, 0, 0.2}) < 1.0);
    CHECK(deltaE2000Srgb(seq.back(), {1, 0.9, 0.6}) < 1.0);
    const auto div = divergingPalette({0.1, 0.2, 0.8}, {0.95, 0.95, 0.95},
                                      {0.8, 0.15, 0.1}, 9);
    CHECK(div.size() == 9);
    CHECK(srgbToOkLab(div[4]).l > srgbToOkLab(div[0]).l);
    CHECK(srgbToOkLab(div[4]).l > srgbToOkLab(div[8]).l);
    const auto multi = multiStopGradient(
        {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 13, Easing::SmoothStep);
    CHECK(multi.size() == 13);
    CHECK(multiStopGradient({}, 5).empty());
    CHECK(multiStopGradient({{1, 0, 0}}, 4).size() == 4);
    // Categorical: deterministic, well separated.
    const auto cat1 = categoricalPalette(8, 42);
    const auto cat2 = categoricalPalette(8, 42);
    CHECK(cat1.size() == 8 && cat1 == cat2);
    CHECK(minPairwiseDeltaE(cat1) > 12.0);
    CHECK(categoricalPalette(0).empty());
    // Temperature ramp warms->cools monotonically in blue/red ratio.
    const auto temp = temperaturePalette(1800, 6500, 6);
    CHECK(temp.size() == 6);
    CHECK(temp.front().r > temp.front().b);
    CHECK(temp.back().b > temp.front().b);
    // Gel palette from a category.
    const auto gels = gelPalette(GelCategory::Warm, 4);
    CHECK(gels.size() == 4);
    CHECK(gelPalette(GelCategory::Warm, 0).empty());
}

static void testAccessibilityAndCvd() {
    // Pale yellow on white fails 4.5:1; adjustment darkens it to pass.
    const AccessibleResult fixed =
        makeAccessible({{0.95, 0.9, 0.4}, {0.1, 0.1, 0.1}}, {1, 1, 1}, 4.5);
    CHECK(fixed.allPass);
    CHECK(fixed.contrasts[0] >= 4.5);
    CHECK(srgbToOkLab(fixed.colors[0]).l < srgbToOkLab({0.95, 0.9, 0.4}).l);
    CHECK_NEAR(fixed.colors[1].r, 0.1, 1e-9); // already passing: untouched
    // On black, a dark color is lightened.
    const AccessibleResult onBlack =
        makeAccessible({{0.1, 0.1, 0.3}}, {0, 0, 0}, 4.5);
    CHECK(onBlack.allPass && onBlack.contrasts[0] >= 4.5);
    // Impossible ratio reports failure honestly.
    const AccessibleResult impossible =
        makeAccessible({{0.5, 0.5, 0.5}}, {0.5, 0.5, 0.5}, 21.0);
    CHECK(!impossible.allPass);
    // CVD simulation: red/green collapse under deuteranopia, blue/yellow
    // survive better; severity 0 is identity; gray stays gray.
    const Srgb red{0.85, 0.15, 0.1}, green{0.15, 0.7, 0.2};
    const double normalDe = deltaE2000Srgb(red, green);
    const double deutanDe = deltaE2000Srgb(
        simulateCvd(red, CvdType::Deuteranopia),
        simulateCvd(green, CvdType::Deuteranopia));
    CHECK(deutanDe < normalDe);
    CHECK(simulateCvd(red, CvdType::Protanopia, 0.0) == red);
    const Srgb graySim = simulateCvd({0.5, 0.5, 0.5}, CvdType::Tritanopia);
    CHECK_NEAR(graySim.r, graySim.g, 0.02);
    const Srgb achro = simulateCvd(red, CvdType::Achromatopsia);
    CHECK_NEAR(achro.r, achro.g, 1e-12);
    CHECK(std::string(cvdTypeName(CvdType::Tritanopia)) == "Tritanopia");
    // Blue/orange categorical pair is CVD-distinguishable; red/green is not
    // at a strict threshold.
    CHECK(paletteCvdScore({{0.1, 0.3, 0.9}, {0.95, 0.55, 0.1}},
                          CvdType::Deuteranopia) > 15);
    CHECK(!paletteDistinguishable({red, green}, 25.0));
    CHECK(paletteDistinguishable({{0.1, 0.3, 0.9}, {0.95, 0.55, 0.1},
                                  {0.95, 0.95, 0.95}}, 8.0));
}

static void testPixelsAnalysisIo() {
    // Synthetic image: 60% red-ish, 30% blue-ish, 10% white-ish + jitter.
    std::vector<Srgb> pixels;
    for (int i = 0; i < 600; ++i)
        pixels.push_back({0.85, 0.15 + 0.001 * (i % 10), 0.12});
    for (int i = 0; i < 300; ++i)
        pixels.push_back({0.12, 0.25, 0.85});
    for (int i = 0; i < 100; ++i)
        pixels.push_back({0.95, 0.95, 0.93});
    const auto palette = paletteFromPixels(pixels, 3);
    CHECK(palette.size() == 3);
    double weightSum = 0;
    for (const auto& w : palette) weightSum += w.weight;
    CHECK_NEAR(weightSum, 1.0, 0.01);
    CHECK(palette[0].weight > 0.45);              // red dominates
    CHECK(palette[0].color.r > palette[0].color.b);
    CHECK(palette[0].weight >= palette[1].weight);
    CHECK(paletteFromPixels({}, 3).empty());
    CHECK(paletteFromPixels(pixels, 0).empty());
    const auto noKmeans = paletteFromPixels(pixels, 3, 0);
    CHECK(noKmeans.size() == 3);

    // Analysis.
    const std::vector<Srgb> colors = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1},
                                      {1, 0.01, 0.01}};
    const PaletteAnalysis a = analyzePalette(colors);
    CHECK(a.count == 4);
    CHECK(a.minDeltaE < 2.3);
    CHECK(a.nearDuplicates.size() == 1);
    CHECK(a.hueSpreadDeg > 180);
    CHECK(a.meanLightness > 0.3 && a.meanLightness < 0.9);
    const PaletteAnalysis warm = analyzePalette({{0.9, 0.4, 0.1},
                                                 {0.95, 0.6, 0.2}});
    const PaletteAnalysis cool = analyzePalette({{0.1, 0.3, 0.9},
                                                 {0.2, 0.5, 0.95}});
    CHECK(warm.warmth > cool.warmth);
    CHECK(analyzePalette({}).count == 0);
    // Sort + dedupe.
    const auto sorted = sortPalette(colors, PaletteSortKey::Lightness);
    for (std::size_t i = 1; i < sorted.size(); ++i)
        CHECK(srgbToOkLab(sorted[i]).l >= srgbToOkLab(sorted[i - 1]).l - 1e-9);
    CHECK(deduplicatePalette(colors, 2.3).size() == 3);
    // Naming.
    CHECK(nearestColorName({1, 0, 0}) == "Red");
    CHECK(nearestColorName({0, 0, 0}) == "Black");
    CHECK(nearestColorName({1, 1, 1}) == "White");
    const auto names = namePalette({{1, 0, 0}, {0.98, 0.02, 0.02}});
    CHECK(names.size() == 2 && names[0] != names[1]);
    // Blend modes.
    CHECK(deltaE2000Srgb(blendColors({1, 1, 1}, {0.5, 0.2, 0.9},
                                     BlendMode::Multiply),
                         {0.5, 0.2, 0.9}) < 1.0);
    CHECK(blendColors({0, 0, 0}, {0.5, 0.2, 0.9}, BlendMode::Screen).b > 0.8);
    CHECK(blendColors({0.2, 0.2, 0.2}, {0.3, 0.3, 0.3},
                      BlendMode::Additive).r > 0.35);
    CHECK(blendColors({0.2, 0.2, 0.2}, {0.9, 0.1, 0.1},
                      BlendMode::Normal, 0.0) == Srgb({0.2, 0.2, 0.2}));
    // Export / import roundtrips.
    const std::vector<Srgb> pal = {{0.2, 0.4, 0.9}, {0.95, 0.3, 0.1},
                                   {0.1, 0.8, 0.4}};
    const std::string css = paletteToCss(pal, "lumen");
    CHECK(css.find("--lumen-1: #") != std::string::npos);
    const auto fromCss = parseHexPalette(css);
    CHECK(fromCss.size() == 3);
    CHECK_NEAR(fromCss[0].r, pal[0].r, 0.01);
    const std::string json = paletteToJson(pal, "Test \"quoted\"");
    CHECK(json.find("\\\"quoted\\\"") != std::string::npos);
    CHECK(parseHexPalette(json).size() == 3);
    const std::string gpl = paletteToGpl(pal, "Test");
    CHECK(gpl.find("GIMP Palette") == 0);
    CHECK(gpl.find("Name: Test") != std::string::npos);
    CHECK(parseHexPalette(paletteToHexList(pal)).size() == 3);
    CHECK(parseHexPalette("no colors here #12 #xyz").empty());
    CHECK(parseHexPalette("#f00 and #00FF00").size() == 2);
}

int main() {
    testGamutGeometry();
    testGamutMapping();
    testResponseCurves();
    testMatrixAndWhiteBalance();
    testFixtureMatchingAndDrift();
    testGelMatching();
    testOkLab();
    testPaletteGenerators();
    testAccessibilityAndCvd();
    testPixelsAnalysisIo();
    std::cout << "color2: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

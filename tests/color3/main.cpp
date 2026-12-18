// LUMEN color3 tests: spectral, appearance/HDR, fades/chases, light
// quality, fixture channel mapping. Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color2/*.cpp
//        src/color3/*.cpp tests/color3/main.cpp -o /tmp/color3_tests
#include "lumen/color3/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::color;
namespace c3 = lumen::color3;
using namespace lumen::color3;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ---------------------------------------------------------------- spectral
static void testSpectral() {
    // Equal-energy spectrum -> xy near (1/3, 1/3).
    const auto ee = spdEqualEnergy().toXy();
    CHECK(ee.has_value());
    CHECK_NEAR(ee->x, 1.0 / 3, 0.01);
    CHECK_NEAR(ee->y, 1.0 / 3, 0.01);
    // Blackbody SPD chromaticity tracks the planckian table; CCT round-trips.
    for (double k : {1800.0, 2700.0, 3200.0, 4000.0, 5600.0, 6500.0}) {
        const auto xy = spdBlackbody(k).toXy();
        const Xy table = planckianXy(k);
        CHECK(xy.has_value());
        CHECK_NEAR(xy->x, table.x, 0.008);
        CHECK_NEAR(xy->y, table.y, 0.008);
        CHECK_NEAR(cctDuvFromXy(*xy).kelvin, k, k * 0.04);
        CHECK(std::abs(cctDuvFromXy(*xy).duv) < 0.004);
    }
    // Wien: hotter blackbody peaks bluer.
    CHECK(spdBlackbody(6500).peakWavelengthNm() < spdBlackbody(2700).peakWavelengthNm());
    CHECK(spdBlackbody(2700).centroidNm() > spdBlackbody(6500).centroidNm());
    // Gaussian emitter stats.
    const Spd g = spdGaussian(530, 30);
    CHECK_NEAR(g.peakWavelengthNm(), 530, 3);
    CHECK_NEAR(g.fwhmNm(), 30, 4);
    CHECK_NEAR(g.peak(), 1.0, 1e-9);
    CHECK(g.valueAt(530) > g.valueAt(560));
    CHECK_NEAR(g.valueAt(300), 0.0, 1e-12);
    CHECK(g.powerFraction(500, 560) > 0.9);
    CHECK(g.powerFraction(380, 780) > 0.99);
    // Luminous efficacy: 555 nm ~683 lm/W, deep red far less, white LED range.
    CHECK(spdGaussian(555, 4).luminousEfficacyLmPerW() > 620);
    CHECK(spdGaussian(650, 4).luminousEfficacyLmPerW() < 160);
    const double effWhite = spdPhosphorLed(4000).luminousEfficacyLmPerW();
    CHECK(effWhite > 200 && effWhite < 420);
    // Phosphor LED lands near requested CCT.
    for (double k : {2700.0, 4000.0, 6500.0}) {
        const auto xy = spdPhosphorLed(k).toXy();
        CHECK(xy.has_value());
        CHECK_NEAR(cctDuvFromXy(*xy).kelvin, k, k * 0.12);
    }
    // RGB LED mix: pure red die is red-dominant.
    const Srgb red = spdRgbLed(1, 0, 0).toSrgbPreview();
    CHECK(red.r > red.g && red.r > red.b);
    CHECK(spdRgbLed(0, 0, 0).isBlack());
    CHECK(!spdRgbLed(0, 0, 0).toXy().has_value());
    // Algebra + normalization.
    const Spd sum = spdGaussian(450, 20) + spdGaussian(650, 20);
    CHECK(sum.peak() > 0.99);
    CHECK_NEAR(sum.normalizedToPeak().peak(), 1.0, 1e-9);
    CHECK_NEAR(sum.normalizedToPower().totalPower(), 1.0, 1e-9);
    CHECK_NEAR((sum * 2).peak(), 2 * sum.peak(), 1e-9);
    // Samples/text round trip.
    const Spd fromSamples = spdFromSamples({{700, 1}, {400, 0}, {550, 0.5}});
    CHECK_NEAR(fromSamples.valueAt(550), 0.5, 0.02);
    CHECK_NEAR(fromSamples.valueAt(380), 0.0, 1e-12); // outside data -> 0
    const auto parsed = spdFromText("# comment\n400,0.1\n500 0.9\n600;0.2\n");
    CHECK(parsed.has_value());
    CHECK(parsed->peakWavelengthNm() == 500);
    CHECK(!spdFromText("nonsense").has_value());
    const auto roundTrip = spdFromText(spdToText(spdGaussian(600, 40)));
    CHECK(roundTrip.has_value());
    CHECK(spdCosineSimilarity(*roundTrip, spdGaussian(600, 40)) > 0.999);
    // Similarity / metamerism: blackbody vs RGB-LED white = classic metamers.
    CHECK_NEAR(spdCosineSimilarity(g, g), 1.0, 1e-12);
    CHECK(spdCosineSimilarity(spdGaussian(450, 15), spdGaussian(650, 15)) < 0.05);
    CHECK_NEAR(spdRmsDifference(g, g), 0.0, 1e-12);
    const auto self = metamerReport(spdBlackbody(4000), spdBlackbody(4000));
    CHECK(self.colorDeltaE < 0.01 && !self.areMetamers);
    // Spectrum locus sanity: 520 nm is greenish, 650 reddish.
    const auto locusG = spectrumLocusXy(520);
    const auto locusR = spectrumLocusXy(650);
    CHECK(locusG && locusG->y > 0.7);
    CHECK(locusR && locusR->x > 0.65);
    CHECK(!spectrumLocusXy(300).has_value());
    // Dominant wavelength / purity.
    const auto domRed = dominantWavelength({0.64, 0.33});
    CHECK(domRed.valid && !domRed.isComplementary);
    CHECK(domRed.wavelengthNm > 595 && domRed.wavelengthNm < 640);
    CHECK(domRed.excitationPurity > 0.8);
    const auto domGreen = dominantWavelength({0.30, 0.60});
    CHECK(domGreen.valid && domGreen.wavelengthNm > 500 && domGreen.wavelengthNm < 560);
    const auto domPurple = dominantWavelength({0.35, 0.15});
    CHECK(domPurple.valid && domPurple.isComplementary);
    CHECK(domPurple.wavelengthNm > 480 && domPurple.wavelengthNm < 580);
    const auto domWhite = dominantWavelength(whiteXy(WhitePoint::D65));
    CHECK(domWhite.valid && domWhite.excitationPurity < 0.01);
    const auto domNearWhite = dominantWavelength({0.33, 0.34});
    CHECK(domNearWhite.excitationPurity < domRed.excitationPurity);
    CHECK(!dominantWavelength({std::numeric_limits<double>::quiet_NaN(), 0}).valid);
    // Emitter list construction.
    const Spd two = spdFromEmitters({{"A", 450, 20, 1}, {"B", 630, 20, 0.5}});
    CHECK(two.valueAt(450) > two.valueAt(630));
}

// -------------------------------------------------------------- appearance
static void testAppearance() {
    // Luv round trip + white/black anchors.
    const Xyz xyz = srgbToXyz({0.3, 0.55, 0.8});
    const Luv luv = xyzToLuv(xyz);
    const Xyz back = luvToXyz(luv);
    CHECK_NEAR(back.x, xyz.x, 1e-6);
    CHECK_NEAR(back.y, xyz.y, 1e-6);
    CHECK_NEAR(back.z, xyz.z, 1e-6);
    CHECK_NEAR(xyzToLuv(whiteXyz(WhitePoint::D65)).l, 100, 0.01);
    CHECK_NEAR(xyzToLuv({0, 0, 0}).l, 0, 1e-9);
    CHECK_NEAR(deltaEuv(luv, luv), 0, 1e-12);
    const LchUv lch = luvToLchUv(luv);
    const Luv luv2 = lchUvToLuv(lch);
    CHECK_NEAR(luv2.u, luv.u, 1e-9);
    CHECK_NEAR(luv2.v, luv.v, 1e-9);
    // HWB round trip incl. gray axis.
    for (Srgb c : {Srgb{1, 0, 0}, Srgb{0.2, 0.6, 0.9}, Srgb{0.5, 0.5, 0.5},
                   Srgb{0.9, 0.85, 0.1}}) {
        const Srgb rt = hwbToSrgb(srgbToHwb(c));
        CHECK_NEAR(rt.r, c.r, 0.01); CHECK_NEAR(rt.g, c.g, 0.01);
        CHECK_NEAR(rt.b, c.b, 0.01);
    }
    const Srgb gray = hwbToSrgb({120, 0.7, 0.7}); // w+b>1 -> gray
    CHECK_NEAR(gray.r, 0.5, 1e-9);
    CHECK_NEAR(gray.r, gray.g, 1e-12);
    // YCbCr round trips, all standards; limited range anchors.
    for (auto std : {LumaStandard::Bt601, LumaStandard::Bt709, LumaStandard::Bt2020}) {
        const Srgb c{0.25, 0.6, 0.85};
        const Srgb rt = yCbCrToSrgb(srgbToYCbCr(c, std), std);
        CHECK_NEAR(rt.r, c.r, 0.01); CHECK_NEAR(rt.g, c.g, 0.01);
        CHECK_NEAR(rt.b, c.b, 0.01);
        const Srgb rt8 = yCbCr8LimitedToSrgb(srgbToYCbCr8Limited(c, std), std);
        CHECK_NEAR(rt8.r, c.r, 0.02); CHECK_NEAR(rt8.g, c.g, 0.02);
    }
    CHECK(srgbToYCbCr8Limited({0, 0, 0}).y == 16);
    CHECK(srgbToYCbCr8Limited({1, 1, 1}).y == 235);
    CHECK(srgbToYCbCr8Limited({1, 1, 1}).cb == 128);
    // PQ / HLG round trips + anchors.
    CHECK_NEAR(pqEncode(0), 0, 1e-6); // ST 2084 formula floor ~7.3e-7
    CHECK_NEAR(pqEncode(1), 1, 1e-6);
    for (double v : {0.001, 0.01, 0.1, 0.5, 0.9})
        CHECK_NEAR(pqDecode(pqEncode(v)), v, 1e-6);
    CHECK(pqEncode(0.01) > 0.45 && pqEncode(0.01) < 0.56); // 100 cd/m2 ~0.508
    for (double v : {0.001, 0.05, 0.3, 1.0})
        CHECK_NEAR(hlgDecode(hlgEncode(v)), v, 1e-6);
    CHECK_NEAR(hlgEncode(1.0 / 12), 0.5, 1e-9);
    // ICtCp round trip + gray has ~zero chroma.
    const LinearRgb lin{0.2, 0.5, 0.8};
    const LinearRgb rtLin = iCtCpToLinearRec2020(linearRec2020ToICtCp(lin));
    CHECK_NEAR(rtLin.r, lin.r, 0.01);
    CHECK_NEAR(rtLin.g, lin.g, 0.01);
    CHECK_NEAR(rtLin.b, lin.b, 0.01);
    const ICtCp grayI = linearRec2020ToICtCp({0.4, 0.4, 0.4});
    CHECK(std::abs(grayI.ct) < 0.05 && std::abs(grayI.cp) < 0.05); // near-neutral
    CHECK_NEAR(deltaEItp(grayI, grayI), 0, 1e-12);
    CHECK(deltaEItp(linearRec2020ToICtCp({1, 0, 0}),
                    linearRec2020ToICtCp({0, 0, 1})) > 10);
    // Tone mapping: monotonic, bounded, exposure shifts.
    for (auto t : {ToneMap::Reinhard, ToneMap::ReinhardExtended, ToneMap::AcesApprox,
                   ToneMap::Filmic, ToneMap::Exponential}) {
        CHECK(std::string(toneMapName(t)).size() > 0);
        double prev = -1;
        for (double v : {0.0, 0.1, 0.5, 1.0, 2.0, 8.0, 64.0}) {
            const double m = toneMap({v, v, v}, t).r;
            CHECK(m >= prev && m >= 0 && m <= 1.0);
            prev = m;
        }
        CHECK_NEAR(toneMap({0, 0, 0}, t).r, 0, 0.01);
        CHECK(toneMap({0.5, 0.5, 0.5}, t, +1.0).r > toneMap({0.5, 0.5, 0.5}, t).r);
    }
    const LinearRgb lumMapped = toneMapLuminance({4, 1, 0.25}, ToneMap::Reinhard);
    CHECK(lumMapped.r > lumMapped.g && lumMapped.g > lumMapped.b); // hue kept
    CHECK(toneMapToSrgb({2, 2, 2}, ToneMap::AcesApprox).r > 0.8);
    // Appearance heuristics behave directionally.
    CHECK_NEAR(helmholtzKohlrauschFactor({0.5, 0.5, 0.5}), 1.0, 0.01);
    CHECK(helmholtzKohlrauschFactor({0.1, 0.2, 1.0}) > 1.03); // saturated blue
    CHECK(hkCompensatedLevel({0.1, 0.2, 1.0}, {0.5, 0.5, 0.5}, 0.8) < 0.8);
    CHECK(huntChromaScale(0.9, 0.3) > 1.0);
    CHECK(huntChromaScale(0.1, 0.5) < 1.0);
    CHECK_NEAR(huntChromaScale(0.5, 0.5), 1.0, 1e-9);
    const Srgb onDark = simultaneousContrastPreview({0.5, 0.5, 0.5}, {0, 0, 0});
    const Srgb onLight = simultaneousContrastPreview({0.5, 0.5, 0.5}, {1, 1, 1});
    CHECK(onDark.r > onLight.r); // gray reads lighter on black
    const Srgb bloom = bloomColor({1, 0, 0}, 4.0);
    CHECK(bloom.g > 0.5 && bloom.r == 1.0); // desaturates toward white
    CHECK_NEAR(bloomColor({1, 0, 0}, 0.5).r, 0.5, 1e-9);
}

// -------------------------------------------------------------------- fade
static void testFade() {
    // Easings: endpoints + monotonic (except steps).
    for (auto e : {c3::Easing::Linear, c3::Easing::SmoothStep, c3::Easing::EaseInQuad,
                   c3::Easing::EaseOutQuad, c3::Easing::EaseInOutQuad,
                   c3::Easing::EaseInCubic, c3::Easing::EaseOutCubic,
                   c3::Easing::EaseInOutCubic, c3::Easing::EaseInSine,
                   c3::Easing::EaseOutSine, c3::Easing::EaseInOutSine,
                   c3::Easing::EaseInExpo, c3::Easing::EaseOutExpo}) {
        CHECK(std::string(easingName(e)).size() > 0);
        CHECK_NEAR(applyEasing(e, 0), 0, 1e-9);
        CHECK_NEAR(applyEasing(e, 1), 1, 1e-9);
        double prev = 0;
        for (int i = 1; i <= 20; ++i) {
            const double v = applyEasing(e, i / 20.0);
            CHECK(v >= prev - 1e-12 && v <= 1.0);
            prev = v;
        }
    }
    CHECK(applyEasing(c3::Easing::StepEnd, 0.99) == 0);
    CHECK(applyEasing(c3::Easing::StepStart, 0.01) == 1);
    CHECK(applyEasing(c3::Easing::EaseInQuad, 0.5) < 0.5);
    CHECK(applyEasing(c3::Easing::EaseOutQuad, 0.5) > 0.5);
    // Interpolation endpoints in every space; midpoint sanity.
    const Srgb red{1, 0, 0}, blue{0, 0, 1};
    for (auto s : {InterpSpace::Srgb, InterpSpace::LinearRgb, InterpSpace::OkLab,
                   InterpSpace::Lab, InterpSpace::LchShortest, InterpSpace::LchLongest,
                   InterpSpace::Hsv, InterpSpace::Xyz}) {
        CHECK(std::string(interpSpaceName(s)).size() > 0);
        CHECK(deltaE2000Srgb(interpolateColor(red, blue, 0, s), red) < 0.01);
        CHECK(deltaE2000Srgb(interpolateColor(red, blue, 1, s), blue) < 0.01);
        const Srgb mid = interpolateColor(red, blue, 0.5, s);
        CHECK(mid.r >= 0 && mid.r <= 1 && mid.b >= 0 && mid.b <= 1);
    }
    // Linear-light midpoint is brighter than gamma midpoint.
    CHECK(interpolateColor(red, blue, 0.5, InterpSpace::LinearRgb).r
          > interpolateColor(red, blue, 0.5, InterpSpace::Srgb).r);
    // Gradient stops.
    const std::vector<Srgb> stops{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    CHECK(deltaE2000Srgb(gradientAt(stops, 0), stops[0]) < 0.01);
    CHECK(deltaE2000Srgb(gradientAt(stops, 0.5), stops[1]) < 0.01);
    CHECK(deltaE2000Srgb(gradientAt(stops, 1), stops[2]) < 0.01);
    CHECK(gradientSteps(stops, 5).size() == 5);
    CHECK(gradientSteps({}, 3).size() == 3);
    // Fade plan: frame count, endpoints, dip.
    FadeOptions opts; opts.durationSec = 2.0; opts.fps = 40;
    const auto frames = planFade(red, blue, opts);
    CHECK(frames.size() == 81);
    CHECK_NEAR(frames.front().timeSec, 0, 1e-9);
    CHECK_NEAR(frames.back().timeSec, 2.0, 1e-9);
    CHECK(deltaE2000Srgb(frames.front().color, red) < 0.01);
    CHECK(deltaE2000Srgb(frames.back().color, blue) < 0.01);
    FadeOptions dip = opts; dip.dipAmount = 1.0; dip.dipFloor = 0.0;
    const auto dipFrames = planFade(red, blue, dip);
    CHECK(dipFrames[dipFrames.size() / 2].intensity < 0.05);
    CHECK_NEAR(dipFrames.front().intensity, 1.0, 1e-9);
    CHECK(planFade(red, blue, [] { FadeOptions o; o.durationSec = 0; return o; }())
              .size() == 1);
    const FadeFrame sampled = sampleFade(frames, 1.0);
    CHECK_NEAR(sampled.timeSec, 1.0, 1e-9);
    CHECK(sampleFade(frames, -5).timeSec == 0);
    CHECK(sampleFade(frames, 99).timeSec == 2.0);
    // Drive crossfade + dip compensation.
    const EmitterSet set = EmitterSet::rgbw();
    const std::vector<double> from{1, 0, 0, 0}, to{0, 0, 1, 0};
    const auto midPlain = crossfadeDrives(set, from, to, 0.5);
    const auto midComp = crossfadeDrives(set, from, to, 0.5, {1.0, c3::Easing::Linear});
    CHECK(drivesOutputY(set, midComp) >= drivesOutputY(set, midPlain));
    for (double d : midComp) CHECK(d >= 0 && d <= 1.0);
    CHECK(crossfadeDrives(set, from, to, 0) == from);
    CHECK(crossfadeDrives(set, from, to, 1) == to);
    // Chases.
    const auto fwd = chaseLevels(8, 0.0, ChasePattern::Forward, 0.25);
    CHECK(fwd.size() == 8);
    CHECK(fwd[0] > 0.9 && fwd[4] < 0.1);
    const auto fwdHalf = chaseLevels(8, 0.5, ChasePattern::Forward, 0.25);
    CHECK(fwdHalf[4] > fwd[4]);
    const auto center = chaseLevels(9, 0.0, ChasePattern::CenterOut, 0.3);
    CHECK(center[4] > center[0]);
    const auto alt0 = chaseLevels(6, 0.1, ChasePattern::Alternate);
    const auto alt1 = chaseLevels(6, 0.6, ChasePattern::Alternate);
    CHECK(alt0[0] > alt0[1] && alt1[1] > alt1[0]);
    const auto rnd1 = chaseLevels(16, 0.3, ChasePattern::RandomOrder, 0.3, 7);
    const auto rnd2 = chaseLevels(16, 0.3, ChasePattern::RandomOrder, 0.3, 7);
    CHECK(rnd1 == rnd2); // deterministic
    for (auto p : {ChasePattern::Forward, ChasePattern::Reverse, ChasePattern::PingPong,
                   ChasePattern::CenterOut, ChasePattern::EdgesIn,
                   ChasePattern::RandomOrder, ChasePattern::Alternate})
        CHECK(std::string(chasePatternName(p)).size() > 0);
    CHECK(chaseLevels(0, 0.5).empty());
    const auto chaseCol = chaseColors(6, stops, 0.0);
    CHECK(chaseCol.size() == 6);
    CHECK(deltaE2000Srgb(chaseCol[0], stops[0]) < 1.0);
    const auto rainbow = rainbowRig(12, 0.0);
    CHECK(rainbow.size() == 12);
    std::set<int> hues;
    for (const auto& c : rainbow) hues.insert(static_cast<int>(srgbToHsv(c).hDeg / 30));
    CHECK(hues.size() >= 8); // genuinely spread around the wheel
    // Procedural looks: deterministic, bounded, warm.
    const auto c1 = candleFlicker(1.234, 42), c2 = candleFlicker(1.234, 42);
    CHECK(c1.intensity == c2.intensity && c1.kelvin == c2.kelvin);
    CHECK(c1.intensity > 0.3 && c1.intensity <= 1.0);
    CHECK(c1.color.r > c1.color.b);
    double minI = 1, maxI = 0;
    for (double t = 0; t < 10; t += 0.05) {
        const double i = fireFlicker(t, 3).intensity;
        minI = std::min(minI, i); maxI = std::max(maxI, i);
    }
    CHECK(maxI - minI > 0.15); // actually flickers
    int strikes = 0;
    for (double t = 0; t < 60; t += 0.01)
        if (lightningIntensity(t, 5, 6.0) > 0.5) ++strikes;
    CHECK(strikes > 0 && strikes < 200); // brief flashes, mostly dark
    CHECK(lightningIntensity(1.0, 5, 0.0) == 0);
    CHECK_NEAR(breathingLevel(0, 6.0, 0.15), 0.15, 0.01);
    CHECK(breathingLevel(3.0, 6.0, 0.15) > 0.95);
    // Flash guard: rapid full strobe gets clamped; slow fade does not.
    FlashGuard guard;
    int clamped = 0;
    for (int i = 0; i < 40; ++i) {
        const bool on = i % 2 == 0;
        const auto r = guard.process(on ? Srgb{1, 1, 1} : Srgb{0, 0, 0}, 1.0, i * 0.05);
        if (r.clamped) ++clamped;
    }
    CHECK(clamped > 0);
    CHECK(guard.totalClamped() == clamped);
    std::vector<FadeFrame> strobe;
    for (int i = 0; i < 40; ++i)
        strobe.push_back({i * 0.05, i % 2 ? Srgb{0, 0, 0} : Srgb{1, 1, 1}, 1.0});
    CHECK(firstFlashViolation(strobe) >= 0);
    CHECK(firstFlashViolation(frames) == -1); // 2 s colour fade is safe
}

// ----------------------------------------------------------------- quality
static void testQuality() {
    CHECK(syntheticReflectances().size() == syntheticReflectanceNames().size());
    CHECK(syntheticReflectances().size() >= 12);
    // Perfect diffuser reads as D65 under any illuminant (white-normalized).
    Spd white; white.v.fill(1.0);
    const Xyz w = reflectanceXyz(spdPhosphorLed(3000), white);
    const Xyz d65 = whiteXyz(WhitePoint::D65);
    CHECK_NEAR(w.x, d65.x, 1e-9);
    CHECK_NEAR(w.y, d65.y, 1e-9);
    // Blackbody vs itself: perfect fidelity.
    const auto bb = analyzeLightQuality(spdBlackbody(4000));
    CHECK(bb.fidelity > 97);
    CHECK_NEAR(bb.gamutIndex, 100, 3);
    CHECK(bb.grade == "A");
    CHECK_NEAR(bb.kelvin, 4000, 200);
    // Phosphor LED: good but imperfect; RGB white: worse fidelity (gaps).
    const auto phos = analyzePhosphorLed(4000);
    CHECK(phos.fidelity > 70 && phos.fidelity < 100);
    CHECK(phos.luminousEfficacy > 200);
    CHECK(!phos.worstSample.empty());
    const auto rgbW = analyzeRgbLedWhite(4000);
    CHECK(rgbW.fidelity < phos.fidelity);
    CHECK(std::abs(rgbW.duv) < 0.02);
    // Ranking puts blackbody first.
    const auto ranked = rankByFidelity(
        {spdRgbLed(1, 0.8, 0.6), spdBlackbody(4000), spdPhosphorLed(4000)});
    CHECK(ranked.size() == 3);
    CHECK(ranked[0].fidelity >= ranked[1].fidelity);
    CHECK(ranked[1].fidelity >= ranked[2].fidelity);
    // Black SPD handled.
    CHECK(analyzeLightQuality(Spd{}).grade == "F");
    // SDCM / bins.
    CHECK_NEAR(sdcmFromKelvin(planckianXy(4000), 4000), 0, 0.5);
    CHECK(sdcmFromKelvin({0.45, 0.45}, 4000) > 10);
    CHECK(inWhiteBin(planckianXy(4000), 4000));
    CHECK(!inWhiteBin(planckianXy(2700), 6500));
    CHECK(!inWhiteBin({0.2, 0.5}, 4000));
    // Dimming models.
    const Xy shifted = chromaticityAtDimLevel({0.38, 0.38}, {0.02, 0.01}, 0.0);
    CHECK_NEAR(shifted.x, 0.40, 1e-9);
    CHECK_NEAR(chromaticityAtDimLevel({0.38, 0.38}, {0.02, 0.01}, 1.0).x, 0.38, 1e-9);
    CHECK(filamentKelvinAtDimLevel(3200, 1.0) > 3100);
    CHECK(filamentKelvinAtDimLevel(3200, 0.1) < 2000);
    CHECK(filamentKelvinAtDimLevel(3200, 0.5) < filamentKelvinAtDimLevel(3200, 1.0));
    const Srgb dimFil = filamentColorAtDimLevel(3200, 0.2);
    CHECK(dimFil.r > dimFil.b && dimFil.r < 0.6);
    // Gamut volumes order correctly.
    const double vSrgb = labGamutVolume(srgbSpace());
    const double vP3 = labGamutVolume(displayP3Space());
    const double v2020 = labGamutVolume(rec2020Space());
    CHECK(vSrgb > 100000);
    CHECK(vP3 > vSrgb);
    CHECK(v2020 > vP3);
    CHECK(emitterLabGamutVolume(EmitterSet::rgbwac())
          > emitterLabGamutVolume(EmitterSet::rgb()));
    CHECK(emitterLabGamutVolume(EmitterSet{}) == 0);
    // White report: solved RGBW white is close to target.
    const EmitterSet set = EmitterSet::rgbw(4000);
    const auto mix = solveMix(set, kelvinToXyz(4000, 0.8));
    const WhiteReport rep = whiteReport(set, mix.drives, 4000);
    CHECK(rep.deltaE < 3.0);
    CHECK(rep.sdcm < 12);
    CHECK(std::abs(rep.duv) < 0.01);
}

// ---------------------------------------------------------------- channels
static void testChannels() {
    // Role names/aliases.
    CHECK(std::string(channelRoleName(ChannelRole::Red)) == "Red");
    CHECK(channelRoleFromName("r") == ChannelRole::Red);
    CHECK(channelRoleFromName("Colour Wheel") == ChannelRole::ColorWheel);
    CHECK(channelRoleFromName("cct") == ChannelRole::Kelvin);
    CHECK(!channelRoleFromName("gobo").has_value());
    // Layouts.
    CHECK(layoutRgb().footprint() == 3);
    CHECK(layoutRgbawc().footprint() == 6);
    CHECK(layoutDimmerRgb16().footprint() == 8);
    CHECK(layoutByName("rgbw").has_value());
    CHECK(!layoutByName("nope").has_value());
    CHECK(standardLayouts().size() == 10);
    // RGB encode/decode round trip.
    ColorRequest req; req.color = {0.9, 0.3, 0.15}; req.intensity = 0.8;
    const auto encRgb = encodeColor(layoutRgb(), req);
    CHECK(encRgb.values.size() == 3);
    const DecodedColor decRgb = decodeColor(layoutRgb(), encRgb.values.data(),
                                            encRgb.values.size());
    CHECK(decRgb.valid);
    CHECK(deltaE2000Srgb(decRgb.color, Srgb{0.9, 0.3, 0.15}) < 8);
    // RGBW white request uses the white emitter.
    ColorRequest white; white.useKelvin = true; white.kelvin = 4000;
    const auto encW = encodeColor(layoutRgbw(), white);
    CHECK(encW.values[3] > 0); // White channel driven
    CHECK(encW.achievedDeltaE < 5);
    // 16-bit layout: fine byte carries resolution.
    ColorRequest dim; dim.color = {1, 0, 0}; dim.intensity = 0.5;
    const auto enc16 = encodeColor(layoutDimmerRgb16(), dim);
    CHECK(enc16.values[0] == 127 || enc16.values[0] == 128);
    const DecodedColor dec16 = decodeColor(layoutDimmerRgb16(), enc16.values.data(),
                                           enc16.values.size());
    CHECK_NEAR(dec16.intensity, 0.5, 0.01);
    CHECK(dec16.color.r > dec16.color.g);
    // CMY: red = magenta+yellow flags in, cyan open.
    ColorRequest redReq; redReq.color = {1, 0, 0};
    const auto encCmy = encodeColor(layoutCmyCto(), redReq);
    CHECK(encCmy.values[1] < 60);   // cyan flag mostly open
    CHECK(encCmy.values[2] > 180);  // magenta in
    CHECK(encCmy.values[3] > 180);  // yellow in
    const DecodedColor decCmy = decodeColor(layoutCmyCto(), encCmy.values.data(),
                                            encCmy.values.size());
    CHECK(decCmy.color.r > decCmy.color.g);
    // CTO warms a daylight source toward tungsten.
    CHECK(ctoChannelValue(5600, 3200) > 150);
    CHECK(ctoChannelValue(3200, 3200) == 0);
    CHECK(ctoChannelValue(3200, 5600) == 0); // CTO cannot cool
    // Wheel: nearest slot + note + split.
    const auto wheel = standardColorWheel();
    CHECK(wheel.size() == 12);
    double de = 0;
    CHECK(nearestWheelSlot(wheel, {1, 0.05, 0.05}, &de) == 1);
    CHECK(de < 1.0);
    CHECK(wheelChannelValue(wheel, 1, 0.5) > wheelChannelValue(wheel, 1, 0.0));
    const auto encWheel = encodeColor(layoutColorWheel(), redReq);
    CHECK(encWheel.note.find("wheel") != std::string::npos);
    const DecodedColor decWheel = decodeColor(layoutColorWheel(),
                                              encWheel.values.data(), 2);
    CHECK(decWheel.color.r > 0.8);
    // Hue/sat, XY, kelvin layouts round-trip approximately.
    ColorRequest green; green.color = {0.1, 0.9, 0.3};
    const auto encHs = encodeColor(layoutHueSat(), green);
    const DecodedColor decHs = decodeColor(layoutHueSat(), encHs.values.data(), 3);
    CHECK(deltaE2000Srgb(decHs.color, green.color) < 12);
    const auto encXy = encodeColor(layoutXy(), green);
    const DecodedColor decXy = decodeColor(layoutXy(), encXy.values.data(), 3);
    CHECK(decXy.color.g > decXy.color.r);
    ColorRequest kReq; kReq.useKelvin = true; kReq.kelvin = 3200;
    const auto encK = encodeColor(layoutKelvin(), kReq);
    const DecodedColor decK = decodeColor(layoutKelvin(), encK.values.data(), 2);
    CHECK_NEAR(decK.kelvin, 3200, 150);
    // Kelvin channel mapping round trip + direction.
    for (double k : {2700.0, 4000.0, 6500.0})
        CHECK_NEAR(kelvinFromChannel(kelvinChannelValue(k)), k, 60);
    CHECK(kelvinChannelValue(2700) < kelvinChannelValue(6500)); // zero = warm end
    CHECK_NEAR(xyFromChannel(xyChannelValue(0.3127)), 0.3127, 0.01);
    // Encode into a patched frame leaves neighbours untouched.
    std::vector<std::uint8_t> frame(512, 0xAB);
    EncodeResult report;
    CHECK(encodeColorInto(frame, 100, layoutRgbw(), white, &report));
    CHECK(frame[99] == 0xAB && frame[104] == 0xAB);
    CHECK(frame[100] == report.values[0]);
    CHECK(!encodeColorInto(frame, 510, layoutRgbw(), white));
    // Decode guards.
    CHECK(!decodeColor(layoutRgb(), nullptr, 0).valid);
    CHECK(!decodeColor(layoutRgb(), encRgb.values.data(), 2).valid);
    // Every standard layout encodes a colour without crashing, right size.
    for (const auto& layout : standardLayouts()) {
        const auto e = encodeColor(layout, green);
        CHECK(static_cast<int>(e.values.size()) == layout.footprint());
    }
}

int main() {
    testSpectral();
    testAppearance();
    testFade();
    testQuality();
    testChannels();
    std::cout << "color3 tests: " << g_checks << " checks, "
              << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

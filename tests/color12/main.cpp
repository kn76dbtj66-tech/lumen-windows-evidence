// LUMEN color12 tests: sky, keying, sparkle, aurora, rainbow.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color12/*.cpp
//        tests/color12/main.cpp
#include "lumen/color12/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>

using namespace lumen::color;
namespace c12 = lumen::color12;
using namespace lumen::color12;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ------------------------------------------------------------------ sky
static void testSky() {
    CHECK(twilightPhaseForElevation(30) == TwilightPhase::Day);
    CHECK(twilightPhaseForElevation(5) == TwilightPhase::GoldenHour);
    CHECK(twilightPhaseForElevation(-0.5) == TwilightPhase::Sunset);
    CHECK(twilightPhaseForElevation(-3) == TwilightPhase::CivilTwilight);
    CHECK(twilightPhaseForElevation(-9) == TwilightPhase::NauticalTwilight);
    CHECK(twilightPhaseForElevation(-15) == TwilightPhase::AstronomicalTwilight);
    CHECK(twilightPhaseForElevation(-30) == TwilightPhase::Night);
    CHECK(std::string(twilightPhaseName(TwilightPhase::CivilTwilight)) ==
          "civil-twilight");
    CHECK(isGoldenHour(3) && isGoldenHour(-2) && !isGoldenHour(20));
    CHECK(isBlueHour(-5) && !isBlueHour(5) && !isBlueHour(-10));
    // Air mass: ~1 overhead, large at horizon, inf below.
    CHECK_NEAR(airMass(90), 1.0, 0.01);
    CHECK(airMass(0) > 30 && airMass(0) < 45);
    CHECK(airMass(10) > airMass(30) && airMass(30) > airMass(60));
    CHECK(std::isinf(airMass(-5)));
    // Rayleigh: blue scattered away first, worse with turbidity.
    CHECK(rayleighTransmittance(650, 30) > rayleighTransmittance(450, 30));
    CHECK(rayleighTransmittance(550, 60) > rayleighTransmittance(550, 2));
    CHECK(rayleighTransmittance(550, 5, 3) < rayleighTransmittance(550, 5, 1));
    CHECK(rayleighTransmittance(550, -5) == 0);
    // Disc: near-white high, red at sunset, gone below horizon.
    const Srgb noon = solarDiscColor(50), dusk = solarDiscColor(0.5);
    CHECK(noon.r > 0.9 && noon.b > 0.7);
    CHECK(dusk.r > dusk.g && dusk.g > dusk.b && dusk.b < 0.2);
    CHECK(solarDiscColor(-2) == Srgb({0, 0, 0}));
    CHECK(solarRedBlueRatio(0) > 10 * solarRedBlueRatio(50));
    CHECK(solarRedBlueRatio(50) > 1.0 && solarRedBlueRatio(50) < 1.6);
    // Sky colours: blue zenith by day, orange horizon at sunset, dark night.
    const Srgb zen = skyZenithColor(40);
    CHECK(zen.b > zen.g && zen.g > zen.r);
    const Srgb hor = skyHorizonColor(0);
    CHECK(hor.r > hor.g && hor.g > hor.b);
    CHECK(skyZenithColor(-18).b < 0.1);
    CHECK(skyHorizonColor(40).b > skyHorizonColor(0).b);
    // Dome: toward-sun horizon warmer than antisolar at sunset; zenith
    // sample equals the zenith colour.
    CHECK(skyColorAt(0, 2, 0).r > skyColorAt(0, 2, 180).r);
    CHECK_NEAR(skyColorAt(20, 90).b, skyZenithColor(20).b, 1e-9);
    const auto grad = skyGradientStops(0, 5);
    CHECK(grad.size() == 5);
    CHECK_NEAR(grad.front().r, skyColorAt(0, 0, 180).r, 1e-9);
    CHECK(skyGradientStops(0, 1).size() == 2); // clamped
    // Brightness monotonic + inverse round-trip + stops.
    CHECK_NEAR(skyBrightnessRelative(60), 1.0, 1e-9);
    CHECK(skyBrightnessRelative(0) > skyBrightnessRelative(-6));
    CHECK(skyBrightnessRelative(-6) > skyBrightnessRelative(-18));
    CHECK_NEAR(elevationForBrightness(skyBrightnessRelative(-4)), -4, 0.05);
    CHECK(elevationForBrightness(2) == 60);
    CHECK(elevationForBrightness(0) == -18);
    CHECK(brightnessStopsBetween(30, -6) > 5);
    CHECK_NEAR(brightnessStopsBetween(-6, 30),
               -brightnessStopsBetween(30, -6), 1e-9);
    CHECK(explainSky(-3).find("civil-twilight") != std::string::npos);
}

// --------------------------------------------------------------- keying
static void testKeying() {
    const Srgb green{0.05, 0.75, 0.10};
    const Srgb skin{0.72, 0.52, 0.40};
    CHECK_NEAR(keyChromaDistance(green, green), 0, 1e-12);
    // Shaded backdrop (same chroma, quarter linear brightness) still keys.
    CHECK(keyChromaDistance(Srgb::fromLinear(green.toLinear() * 0.25), green) <
          0.02);
    CHECK(keyChromaDistance(skin, green) > 0.5);
    CHECK(keyChromaDistance({0, 0, 0}, green) == 1.0); // black is opaque
    KeySettings s;
    s.key = green;
    CHECK(matteAlpha(green, s) == 0);
    CHECK(matteAlpha(skin, s) == 1);
    const double mid = matteAlpha({0.05, 0.55, 0.30}, s);
    CHECK(mid > 0 && mid < 1);
    // Despill pulls green excess down; skin and grey keys untouched-ish.
    const Srgb spilled{0.4, 0.8, 0.4};
    CHECK(despill(spilled, green, 1.0).g <= 0.4 + 1e-9);
    CHECK_NEAR(despill(spilled, green, 0.0).g, 0.8, 1e-9);
    CHECK(despill(skin, green).g <= skin.g);
    CHECK(despill(spilled, {0.5, 0.5, 0.5}).g == 0.8); // no dominant channel
    // Composite: backdrop pixel shows background, skin shows itself.
    const Srgb bg{0.1, 0.2, 0.9};
    CHECK_NEAR(compositeOver(green, bg, s).b, bg.b, 1e-6);
    CHECK_NEAR(compositeOver(skin, bg, s).r, skin.r, 0.02);
    // Estimation: median recovers the backdrop, spread reported.
    const std::vector<Srgb> backdrop = {{0.04, 0.74, 0.09}, {0.06, 0.76, 0.11},
                                        {0.05, 0.75, 0.10}, {0.05, 0.73, 0.10},
                                        {0.05, 0.75, 0.10}};
    const auto est = estimateKeyColor(backdrop);
    CHECK(est.valid && est.coverage == 1.0 && est.maxDeltaE < 6);
    CHECK_NEAR(est.key.g, 0.75, 1e-9);
    CHECK(!estimateKeyColor({}).valid);
    // Recommendation: separable with skin wardrobe, not with green shirt.
    const auto rec = recommendKeySettings(backdrop, {skin, {0.2, 0.2, 0.8}});
    CHECK(rec.separable);
    CHECK(rec.settings.innerThreshold < rec.settings.outerThreshold);
    CHECK(matteAlpha(backdrop[0], rec.settings) < 0.05);
    CHECK(matteAlpha(skin, rec.settings) == 1);
    const auto bad = recommendKeySettings(backdrop, {{0.06, 0.72, 0.12}});
    CHECK(!bad.separable);
    CHECK(explainKeying(bad).find("NOT separable") != std::string::npos);
    // Frame matte + feather + stats.
    std::vector<Srgb> frame(16, green);
    frame[5] = skin; frame[6] = skin; frame[9] = skin; frame[10] = skin;
    const auto matte = matteForFrame(frame, 4, 4, s);
    CHECK(matte.size() == 16);
    const auto stats = matteStats(matte);
    CHECK_NEAR(stats.keyedFraction, 0.75, 1e-9);
    CHECK_NEAR(stats.opaqueFraction, 0.25, 1e-9);
    CHECK_NEAR(stats.meanAlpha, 0.25, 1e-9);
    const auto feathered = matteForFrame(frame, 4, 4, s, 1);
    CHECK(feathered[5] < 1.0 && feathered[5] > 0.3); // edge softened
    CHECK(matteForFrame(frame, 3, 3, s).empty());      // size mismatch
    CHECK(matteStats({}).meanAlpha == 0);
}

// -------------------------------------------------------------- sparkle
static void testSparkle() {
    CHECK(sparkleSurfaceFromName("mirror-ball") == SparkleSurface::MirrorBall);
    CHECK(!sparkleSurfaceFromName("disco").has_value());
    CHECK(sparklePreset(SparkleSurface::MirrorBall).facetSizeMm >
          sparklePreset(SparkleSurface::Glitter).facetSizeMm);
    // Aligned crystal facets glint more often than wide-spread glitter.
    const double pCrystal = glintProbability(SparkleSurface::CrystalBead);
    const double pGlitter = glintProbability(SparkleSurface::Glitter);
    CHECK(pCrystal > pGlitter && pGlitter > 0 && pCrystal < 1);
    CHECK(glintProbability(SparkleSurface::Glitter, 3) > pGlitter);
    CHECK(glintProbability(SparkleSurface::Glitter, 0) == 0);
    CHECK_NEAR(expectedGlints(SparkleSurface::Glitter, 10000),
               10000 * pGlitter, 1e-9);
    CHECK_NEAR(facetCountForGlints(SparkleSurface::Glitter,
                                   expectedGlints(SparkleSurface::Glitter, 5000)),
               5000, 1e-6);
    CHECK(glintCountStdDev(SparkleSurface::Glitter, 10000) > 0);
    CHECK(probabilityAtLeastOneGlint(SparkleSurface::Glitter, 0) == 0);
    CHECK(probabilityAtLeastOneGlint(SparkleSurface::Glitter, 100000) > 0.999);
    // Coverage: glitter needs vastly more facets than mirror tiles.
    CHECK(facetCountForCoverage(SparkleSurface::Glitter, 1.0) >
          100 * facetCountForCoverage(SparkleSurface::MirrorBall, 1.0));
    CHECK_NEAR(facetCountForCoverage(SparkleSurface::MirrorBall, 1.0, 1.0),
               10000, 1); // 1 cm facets over 1 m2
    // Angular size / resolution.
    CHECK(facetAngularSizeArcmin(SparkleSurface::MirrorBall, 10) > 3);
    CHECK(facetResolvable(SparkleSurface::MirrorBall, 10));
    CHECK(!facetResolvable(SparkleSurface::Glitter, 10));
    CHECK_NEAR(facetAngularSizeArcmin(SparkleSurface::MirrorBall,
                                      resolutionDistanceM(SparkleSurface::MirrorBall)),
               1.0, 1e-6);
    // Contrast: mirror ball far punchier than metal flake.
    CHECK(glintContrastStops(SparkleSurface::MirrorBall) > 5);
    CHECK(glintContrastRatio(SparkleSurface::MirrorBall) >
          glintContrastRatio(SparkleSurface::MetalFlakePaint));
    CHECK_NEAR(glintContrastStops(SparkleSurface::Glitter),
               std::log2(glintContrastRatio(SparkleSurface::Glitter)), 1e-12);
    // Iridescence rotates crystal hue, mirror keeps the light colour.
    const Srgb white{0.9, 0.9, 0.9}, red{0.9, 0.1, 0.1};
    CHECK(glintColor(SparkleSurface::MirrorBall, red, 40).r >
          glintColor(SparkleSurface::MirrorBall, red, 40).b);
    const Srgb crystal = glintColor(SparkleSurface::CrystalBead, red, 40);
    CHECK(crystal.b > 0.1 || crystal.g > 0.1); // hue rotated away from red
    CHECK(glintColor(SparkleSurface::MirrorBall, white).r > 0.8);
    // Deterministic field: same seed identical, stats consistent.
    const auto f1 = simulateSparkleField(SparkleSurface::SequinFabric, 4000, white, 7);
    const auto f2 = simulateSparkleField(SparkleSurface::SequinFabric, 4000, white, 7);
    const auto f3 = simulateSparkleField(SparkleSurface::SequinFabric, 4000, white, 8);
    CHECK(f1.intensities == f2.intensities);
    CHECK(f1.intensities != f3.intensities);
    CHECK(f1.maxIntensity <= sparklePreset(SparkleSurface::SequinFabric).reflectance);
    CHECK(f1.brightFraction > 0 && f1.brightFraction < 0.1);
    CHECK_NEAR(f1.meanIntensity,
               std::accumulate(f1.intensities.begin(), f1.intensities.end(), 0.0) / 4000,
               1e-12);
    CHECK(simulateSparkleField(SparkleSurface::Glitter, 0, white).intensities.empty());
    CHECK(explainSparkle(SparkleSurface::MirrorBall, 10).find("mirror-ball") !=
          std::string::npos);
}

// --------------------------------------------------------------- aurora
static void testAurora() {
    const auto lines = auroraLines();
    CHECK(lines.size() == 4);
    CHECK_NEAR(lines[0].wavelengthNm, 557.7, 1e-9);
    // Green body at 110 km, red tops in a storm, purple fringe low.
    const Srgb body = auroraColorAtAltitude(110, 5);
    CHECK(body.g > body.r && body.g > body.b);
    const Srgb tops = auroraColorAtAltitude(320, 9);
    CHECK(tops.r > tops.g);
    const Srgb fringe = auroraColorAtAltitude(90, 9);
    CHECK(fringe.b > fringe.g);
    // Quiet arc is dimmer and greener than a storm.
    CHECK(auroraColorAtAltitude(110, 1).g < auroraColorAtAltitude(110, 9).g);
    CHECK(auroraRedGreenRatio(9) > 3 * auroraRedGreenRatio(1));
    CHECK(auroraDominantWavelengthNm(1) > 530 &&
          auroraDominantWavelengthNm(1) < 580);
    const auto profile = auroraColumnProfile(6, 9);
    CHECK(profile.size() == 9);
    CHECK(auroraColumnProfile(6, 1).size() == 2);
    // Brightness exponential in Kp + inverse.
    CHECK_NEAR(auroraBrightnessRelative(2), 1.0, 1e-12);
    CHECK(auroraBrightnessRelative(9) > 1000);
    CHECK_NEAR(kpForBrightness(auroraBrightnessRelative(6.5)), 6.5, 1e-9);
    CHECK(kpForBrightness(0) == 0 && kpForBrightness(1e9) == 9);
    // Latitude planning.
    CHECK_NEAR(minKpForLatitude(75), 0, 1e-9);
    CHECK(minKpForLatitude(45) > minKpForLatitude(60));
    CHECK(minKpForLatitude(30) == 10);
    CHECK(auroraVisibleAt(67, 3) && !auroraVisibleAt(50, 3));
    CHECK(auroraVisibleAt(-67, 3)); // southern hemisphere symmetric
    // Moonlight washout.
    CHECK_NEAR(auroraContrast(5, 0), 1.0, 1e-12);
    CHECK(auroraContrast(2, 50) < 0.05);
    CHECK(auroraContrast(9, 50) > auroraContrast(2, 50));
    // Curtain banding varies, bounded, brighter when active.
    double meanQuiet = 0, meanStorm = 0;
    for (int i = 0; i < 100; ++i) {
        const double x = i / 100.0;
        const double q = curtainBrightness(x, 3, 1);
        CHECK(q >= 0 && q <= 1);
        meanQuiet += q;
        meanStorm += curtainBrightness(x, 3, 9);
    }
    CHECK(meanStorm > meanQuiet);
    CHECK(curtainBrightness(0.1, 0, 5) != curtainBrightness(0.1, 5, 5));
    CHECK(explainAurora(7, 58).find("Kp") != std::string::npos);
}

// -------------------------------------------------------------- rainbow
static void testRainbow() {
    // Index falls with wavelength (normal dispersion).
    CHECK(waterRefractiveIndex(400) > waterRefractiveIndex(700));
    CHECK(waterRefractiveIndex(550) > 1.33 && waterRefractiveIndex(550) < 1.34);
    // Primary: violet inside (~40.6), red outside (~42.5).
    CHECK_NEAR(bowAngleDeg(1, 400), 40.6, 0.3);
    CHECK_NEAR(bowAngleDeg(1, 700), 42.5, 0.3);
    CHECK(bowAngleDeg(1, 700) > bowAngleDeg(1, 550) &&
          bowAngleDeg(1, 550) > bowAngleDeg(1, 400));
    // Secondary: reversed and wider out (~50.2 red .. ~53.6 violet).
    CHECK_NEAR(bowAngleDeg(2, 700), 50.2, 0.3);
    CHECK_NEAR(bowAngleDeg(2, 400), 53.6, 0.3);
    CHECK(bowAngleDeg(2, 400) > bowAngleDeg(2, 700));
    CHECK(bowAngleDeg(3, 550) == 0);
    CHECK(bowWidthDeg(2) > bowWidthDeg(1) && bowWidthDeg(1) > 1.5);
    CHECK(alexanderDarkBandDeg() > 7 && alexanderDarkBandDeg() < 9);
    // Spectrum stops make the reversal explicit.
    const auto p = bowSpectrumStops(1, 7), s = bowSpectrumStops(2, 7);
    CHECK(p.front().angleDeg < p.back().angleDeg);
    CHECK(s.front().angleDeg > s.back().angleDeg);
    CHECK(p.front().color.b > p.front().color.r); // violet end
    CHECK(p.back().color.r > p.back().color.b);   // red end
    CHECK(spectralPreviewColor(530).g > spectralPreviewColor(530).r);
    // Arc height / visibility vs sun elevation.
    CHECK(bowVisible(1, 0) && bowVisible(1, 30) && !bowVisible(1, 50));
    CHECK_NEAR(bowArcHeightDeg(1, 0), bowAngleDeg(1, 550), 1e-9);
    CHECK_NEAR(bowVisibleFraction(1, 0), 0.5, 1e-9);
    CHECK(bowVisibleFraction(1, -10) > 0.5);
    CHECK(bowVisibleFraction(1, 60) == 0);
    CHECK(bowVisible(2, 45) && !bowVisible(1, 45)); // secondary higher
    // Drop size: fogbow washed out, big drops vivid; secondary dimmer.
    CHECK(bowSaturation(0.05) < 0.15 && bowSaturation(2) > 0.9);
    CHECK(bowIntensityRelative(1, 1) > 4 * bowIntensityRelative(2, 1));
    CHECK(bowIntensityRelative(1, 2) > bowIntensityRelative(1, 0.05));
    CHECK(bowIntensityRelative(3, 1) == 0);
    // Supernumerary fringes widen as drops shrink.
    CHECK(supernumerarySpacingDeg(0.25) > supernumerarySpacingDeg(1.0));
    CHECK_NEAR(supernumerarySpacingDeg(0.5), 0.9, 1e-9);
    CHECK(explainRainbow(10, 1).find("Alexander") != std::string::npos);
}

int main() {
    testSky();
    testKeying();
    testSparkle();
    testAurora();
    testRainbow();
    std::cout << "color12: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}

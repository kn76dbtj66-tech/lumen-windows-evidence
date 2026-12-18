// LUMEN color13 tests: shadow, flame, effects, birefringence, makeup.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color13/*.cpp
//        tests/color13/main.cpp
#include "lumen/color13/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::color;
using namespace lumen::color13;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ---------------------------------------------------------------- shadow
static void testShadow() {
    const std::vector<ShadowSource> rg = {{{1, 0, 0}, 1, 0.1},
                                          {{0, 1, 0}, 1, 0.1}};
    // Shadow of the red source is lit only by green (coloured shadow).
    const LinearRgb sh = shadowLight(rg, 0);
    CHECK_NEAR(sh.r, 0, 1e-12); CHECK_NEAR(sh.g, 1, 1e-12);
    CHECK(shadowLight(rg, 1).r == 1 && shadowLight(rg, 1).g == 0);
    CHECK(totalLight(rg).r == 1 && totalLight(rg).g == 1);
    // Partial occlusion and ambient.
    CHECK_NEAR(shadowLight(rg, 0, 0.5).r, 0.5, 1e-12);
    CHECK_NEAR(shadowLight(rg, 0, 1.0, {0.1, 0.1, 0.1}).b, 0.1, 1e-12);
    CHECK(shadowPreview(rg, 0).g > 0.99 && shadowPreview(rg, 0).r == 0);
    // Single source, no ambient: black shadow, infinite stops.
    const std::vector<ShadowSource> one = {{{1, 1, 1}, 2, 0.05}};
    CHECK(std::isinf(shadowStops(one, 0)));
    CHECK(shadowStops(rg, 0) > 0);
    CHECK_NEAR(shadowContrastRatio(rg, 0),
               std::pow(2.0, shadowStops(rg, 0)), 1e-9);
    // Fill solver: adding the computed neutral ambient hits the target.
    const double fill = fillForShadowStops(one, 0, 2.0);
    CHECK(fill > 0);
    CHECK_NEAR(shadowStops(one, 0, {fill, fill, fill}), 2.0, 1e-6);
    CHECK(fillForShadowStops(rg, 0, 10.0) == 0); // already deeper? no:
    // (10 stops is deeper than actual, so no fill needed)
    CHECK(std::isinf(fillForShadowStops(one, 0, 0.0)));
    // Geometry: penumbra = D*b/a, umbra, projection, softness.
    CHECK_NEAR(penumbraWidthM(0.1, 2, 3), 0.15, 1e-12);
    CHECK_NEAR(umbraWidthM(0.5, 0.1, 2, 3), 1.1, 1e-12);
    CHECK_NEAR(projectedWidthM(0.5, 2, 3), 1.25, 1e-12);
    CHECK_NEAR(umbraWidthM(0.5, 0.1, 2, 3) + 2 * penumbraWidthM(0.1, 2, 3),
               projectedWidthM(0.5, 2, 3) + penumbraWidthM(0.1, 2, 3), 1e-12);
    // Wide source far throw: umbra vanishes.
    CHECK(umbraWidthM(0.1, 0.5, 1, 10) == 0);
    CHECK(edgeSoftness(0.5, 0.1, 2, 3) > 0 && edgeSoftness(0.5, 0.1, 2, 3) < 1);
    CHECK(edgeSoftness(0.5, 0.0, 2, 3) == 0); // point source, hard edge
    CHECK_NEAR(throwForPenumbraM(0.15, 0.1, 2), 3.0, 1e-12);
    CHECK(std::isinf(throwForPenumbraM(0.15, 0.0, 2)));
    // Edge profile.
    CHECK(occlusionAtOffset(-0.1, 0.2) == 0);
    CHECK(occlusionAtOffset(0.1, 0.2) == 1);
    CHECK_NEAR(occlusionAtOffset(0, 0.2), 0.5, 1e-12);
    CHECK(occlusionAtOffset(-1, 0) == 0 && occlusionAtOffset(1, 0) == 1);
    CHECK_NEAR(shadowLightAtOffset(rg, 0, 0, 0.2).r, 0.5, 1e-12);
    CHECK(explainShadow(rg, 0).find("shadow of source 0") != std::string::npos);
}

// ----------------------------------------------------------------- flame
static void testFlame() {
    const Srgb candle = flameColorForTemperature(1400);
    CHECK(candle.r > candle.g && candle.g > candle.b && candle.b < 0.25);
    const Srgb hot = flameColorForTemperature(3200);
    CHECK(hot.b > candle.b && hot.r >= hot.g && hot.g >= hot.b);
    CHECK(flameColorForTemperature(6500).b > hot.b);
    // Inverse round-trip.
    const auto t = temperatureForFlameColor(flameColorForTemperature(1800));
    CHECK(t.has_value());
    CHECK_NEAR(*t, 1800, 200);
    CHECK(!temperatureForFlameColor({0, 0, 0}).has_value());
    CHECK(!temperatureForFlameColor({0.1, 0.9, 0.2}).has_value());
    // Presets.
    CHECK(flamePreset(FlameKind::GasBlue).color.b >
          flamePreset(FlameKind::GasBlue).color.r);
    CHECK(flamePreset(FlameKind::SodiumFlare).color.r >
          flamePreset(FlameKind::SodiumFlare).color.g);
    CHECK(allFlameKinds().size() == 6);
    CHECK(std::string(flameKindName(FlameKind::WoodFire)) == "wood-fire");
    // Colourants.
    CHECK(colourants().size() == 8);
    const auto sr = colourantByName("strontium-red");
    const auto ba = colourantByName("barium-green");
    CHECK(sr.has_value() && ba.has_value());
    CHECK(!colourantByName("unobtainium").has_value());
    CHECK(sr->color.r > sr->color.g);
    CHECK(ba->color.g > ba->color.r);
    // Washout grows with continuum; inverse round-trips.
    CHECK(washoutDeltaE(*sr, 0) == 0);
    CHECK(washoutDeltaE(*sr, 0.8) > washoutDeltaE(*sr, 0.3));
    const double frac = continuumForWashout(*sr, 10.0);
    CHECK(frac > 0 && frac < 1);
    CHECK_NEAR(washoutDeltaE(*sr, frac), 10.0, 0.5);
    CHECK(continuumForWashout(*sr, 0) == 0);
    // Red + green colourants mix toward desaturated yellow-white.
    const Srgb blend = blendColourants(*sr, *ba, 0.5);
    CHECK(blend.r > 0.4 && blend.g > 0.4);
    CHECK(srgbToHsv(blend).s < srgbToHsv(sr->color).s);
    CHECK_NEAR(blendColourants(*sr, *ba, 0).r, sr->color.r, 1e-9);
    // Flicker: deterministic, bounded, wood > candle.
    CHECK(flameFlickerFactor(FlameKind::Candle, 1.23) ==
          flameFlickerFactor(FlameKind::Candle, 1.23));
    for (double ts = 0; ts < 2; ts += 0.01) {
        const double f = flameFlickerFactor(FlameKind::WoodFire, ts);
        CHECK(f >= 0.2 && f <= 1.8);
    }
    CHECK(flickerStrength(FlameKind::WoodFire) >
          flickerStrength(FlameKind::Candle));
    CHECK(flickerStrength(FlameKind::GasBlue) <
          flickerStrength(FlameKind::WoodFire));
    CHECK(explainFlame(FlameKind::Candle).find("candle") != std::string::npos);
    CHECK(explainColourant(*sr, 0.5).find("strontium-red") != std::string::npos);
}

// --------------------------------------------------------------- effects
static void testEffects() {
    // Bezold-Bruecke invariants.
    CHECK_NEAR(bezoldBruckeShiftDeg(60, 100), 0, 1e-9);
    CHECK_NEAR(bezoldBruckeShiftDeg(240, 100), 0, 1e-9);
    CHECK(bezoldBruckeShiftDeg(0, 1) == 0);
    CHECK(bezoldBruckeShiftDeg(0, 100) > 0);   // red -> toward yellow
    CHECK(bezoldBruckeShiftDeg(150, 100) < 0); // green -> toward yellow
    CHECK(std::abs(bezoldBruckeShiftDeg(150, 10000)) <= 24.0); // clamped
    CHECK(bezoldBruckeAppearance({0.5, 0.5, 0.5}, 100) == Srgb({0.5, 0.5, 0.5}));
    // Abney.
    CHECK(abneyShiftDeg(150, 0) == 0);
    CHECK(abneyShiftDeg(150, 0.5) != 0);
    const Srgb desat = abneyAppearance({1, 0, 0}, 0.5);
    CHECK(desat.g > 0.2 && desat.r >= desat.g); // moved toward white
    CHECK_NEAR(abneyAppearance({1, 0, 0}, 0).r, 1.0, 1e-9);
    // Hunt.
    CHECK_NEAR(huntColourfulnessFactor(100), 1.0, 1e-12);
    CHECK(huntColourfulnessFactor(5) < 1);
    CHECK(huntColourfulnessFactor(1000) > 1);
    CHECK(chromaForConstantColourfulness(40, 5) > 40);
    CHECK(chromaForConstantColourfulness(40, 1000) < 40);
    auto chroma = [](const Srgb& c) {
        const Lab l = srgbToLab(c); return std::hypot(l.a, l.b);
    };
    CHECK(chroma(huntAppearance({0.8, 0.2, 0.2}, 5)) <
          chroma(huntAppearance({0.8, 0.2, 0.2}, 100)));
    // Helmholtz-Kohlrausch.
    CHECK_NEAR(helmholtzKohlrauschFactor({0.5, 0.5, 0.5}), 1.0, 0.01);
    CHECK(helmholtzKohlrauschFactor({0, 0, 1}) >
          helmholtzKohlrauschFactor({1, 1, 0}));
    CHECK(helmholtzKohlrauschFactor({0, 0, 1}) <= 1.65);
    CHECK_NEAR(equivalentGreyLuminance({0.5, 0.5, 0.5}, 50), 50, 1.0);
    // Simultaneous contrast: grey on red goes greenish (a* < 0).
    const Lab grey{50, 0, 0}, red{50, 60, 40};
    CHECK(simultaneousContrastLab(grey, red).a < 0);
    CHECK(simultaneousContrastLab(grey, red, 0).a == 0);
    CHECK(simultaneousContrastAppearance({0.5, 0.5, 0.5}, {1, 0, 0}).g >
          simultaneousContrastAppearance({0.5, 0.5, 0.5}, {1, 0, 0}).r);
    CHECK_NEAR(inducedHueDeg(0), 180, 1e-9);
    CHECK_NEAR(inducedHueDeg(270), 90, 1e-9);
    // Crispening peaks at the background.
    CHECK(crispeningFactor(50, 50) > crispeningFactor(80, 50));
    CHECK_NEAR(crispeningFactor(50, 50), 1.8, 1e-9);
    CHECK(perceivedLightnessDifference(48, 52, 50) >
          perceivedLightnessDifference(48, 52, 90));
    CHECK(explainEffects({1, 0, 0}, 10, 50).find("Bezold") != std::string::npos);
}

// ---------------------------------------------------------- birefringence
static void testBirefringence() {
    CHECK_NEAR(retardanceNm(0.01, 25), 250, 1e-9);
    CHECK_NEAR(thicknessForRetardanceUm(250, 0.01), 25, 1e-9);
    CHECK(std::isinf(thicknessForRetardanceUm(250, 0)));
    CHECK(retardanceOrder(0) == 1 && retardanceOrder(549) == 1);
    CHECK(retardanceOrder(550) == 2 && retardanceOrder(1650) == 4);
    CHECK_NEAR(retardanceOrderFraction(275), 0.5, 1e-9);
    CHECK(isSensitiveTint(550) && isSensitiveTint(1100));
    CHECK(!isSensitiveTint(275) && !isSensitiveTint(0));
    // Crossed at R=0 black; parallel white; complementary luminances.
    CHECK(retardanceColor(0) == Srgb({0, 0, 0}));
    const Srgb par0 = retardanceColor(0, false);
    CHECK(par0.r > 0.99 && par0.g > 0.99 && par0.b > 0.99);
    for (double r : {100.0, 275.0, 550.0, 800.0, 1400.0})
        CHECK_NEAR(retardanceLuminance(r, true) + retardanceLuminance(r, false),
                   1.0, 1e-9);
    // First-order white ~275 nm; sensitive tint 550 suppresses green.
    const Srgb white = retardanceColor(275);
    CHECK(white.r > 0.7 && white.g > 0.7 && white.b > 0.7);
    const Srgb tint = retardanceColor(550);
    CHECK(tint.g < tint.r && tint.g < tint.b);
    // Sweep + inverse match.
    const auto sweep = retardanceSweep(1100, 12);
    CHECK(sweep.size() == 12);
    CHECK(sweep.front() == Srgb({0, 0, 0}));
    const RetardanceMatch m = retardanceForColor(retardanceColor(800));
    CHECK(m.deltaE < 1.5);
    CHECK(m.retardanceNm >= 0 && m.retardanceNm <= 2200);
    // Materials & stacking & rotation.
    CHECK(birefringentMaterials().size() >= 6);
    const auto cello = birefringentMaterialByName("cellophane");
    CHECK(cello.has_value());
    CHECK_NEAR(stackedRetardanceNm(*cello, 2),
               2 * stackedRetardanceNm(*cello, 1), 1e-9);
    CHECK(stackedColor(*cello, 0) == Srgb({0, 0, 0}));
    CHECK_NEAR(rotationTransmission(0), 0, 1e-12);
    CHECK_NEAR(rotationTransmission(45), 1, 1e-12);
    CHECK_NEAR(rotationTransmission(90), 0, 1e-12);
    CHECK(retardanceColorAtAngle(275, 0) == Srgb({0, 0, 0}));
    CHECK(retardanceColorAtAngle(275, 45).g > 0.7);
    CHECK(explainRetardance(550).find("sensitive tint") != std::string::npos);
}

// ---------------------------------------------------------------- makeup
static void testMakeup() {
    CHECK(skinTones().size() == 6);
    const auto tan = skinToneByName("tan");
    CHECK(tan.has_value());
    CHECK(!skinToneByName("nope").has_value());
    CHECK(nearestSkinTone(tan->color).tone.name == "tan");
    CHECK(nearestSkinTone(tan->color).deltaE == 0);
    CHECK(std::string(undertoneName(Undertone::Olive)) == "olive");
    // Foundation ranking sorted, best is a close match for preset skin.
    const auto ranked = rankFoundations(tan->color);
    CHECK(ranked.size() == foundationShades().size());
    for (std::size_t i = 1; i < ranked.size(); ++i)
        CHECK(deltaE2000Srgb(tan->color, ranked[i - 1].color) <=
              deltaE2000Srgb(tan->color, ranked[i].color));
    const FoundationMatch m = bestFoundation(tan->color);
    CHECK(m.deltaE < 3.0);
    CHECK(m.marginOverRunnerUp >= 0);
    CHECK(isFoundationMatch(1.5) && !isFoundationMatch(3.0));
    // White light leaves skin unchanged; red light casts it.
    CHECK(skinUnderLight(tan->color, {1, 1, 1}) == tan->color);
    CHECK(skinCastDeltaE(tan->color, {1, 1, 1}) == 0);
    CHECK(skinCastDeltaE(tan->color, {1, 0.1, 0.1}) > 5);
    const LinearRgb rescue = rescueLightForSkin(tan->color, {1, 1, 1});
    CHECK(rescue.r == 1 && rescue.g == 1 && rescue.b == 1);
    const LinearRgb rescue2 = rescueLightForSkin(tan->color, {1, 0.01, 0.5});
    CHECK(rescue2.g == 4.0); // capped
    CHECK_NEAR(rescue2.b, 2.0, 1e-9);
    // Correctors neutralise.
    const Corrector green = correctorFor(SkinConcern::Redness);
    CHECK(green.color.g > green.color.r);
    CHECK(!green.rationale.empty());
    const Srgb reddened{0.90, 0.45, 0.40};
    CHECK(neutralisationChromaDrop(reddened, green, 0.3) > 0);
    CHECK_NEAR(applyCorrector(reddened, green, 0).r, reddened.r, 1e-9);
    CHECK(applyCorrector(reddened, green, 1) == green.color);
    CHECK(std::string(skinConcernName(SkinConcern::DarkCircles)) == "dark-circles");
    CHECK(correctorFor(SkinConcern::DarkCircles).color.r >
          correctorFor(SkinConcern::DarkCircles).color.b); // peach
    // Feature contrast + distance washout.
    const Srgb lip{0.65, 0.10, 0.15};
    CHECK(featureDeltaE(tan->color, lip) > 10);
    CHECK(featureLuminanceRatio(tan->color, lip) > 1.5);
    CHECK(featureAtDistance(lip, tan->color, 0.05, 0) == lip);
    const double nearDe = featureDeltaE(
        tan->color, featureAtDistance(lip, tan->color, 0.05, 2));
    const double farDe = featureDeltaE(
        tan->color, featureAtDistance(lip, tan->color, 0.05, 30));
    CHECK(farDe < nearDe);
    const double half = halfContrastDistanceM(lip, tan->color, 0.05);
    CHECK(half > 0);
    CHECK_NEAR(featureDeltaE(tan->color,
                             featureAtDistance(lip, tan->color, 0.05, half)),
               0.5 * featureDeltaE(tan->color, lip),
               0.1 * featureDeltaE(tan->color, lip));
    CHECK(explainMakeup(tan->color, {1, 0.5, 0.5}).find("foundation") !=
          std::string::npos);
}

int main() {
    testShadow();
    testFlame();
    testEffects();
    testBirefringence();
    testMakeup();
    std::cout << "color13: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

// LUMEN color18 tests: resin, mirror, snow, velour, foliage.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/color/*.cpp
//        src/color18/*.cpp tests/color18/main.cpp
#include "lumen/color18/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

using namespace lumen::color;
using namespace lumen::color18;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)
static const double kInf = std::numeric_limits<double>::infinity();

// ------------------------------------------------------------------ resin
static void testResin() {
    CHECK(resinPresets().size() == 8);
    const auto clear = resinByName("crystal clear epoxy");
    const auto ruby = resinByName("ruby translucent resin");
    const auto milky = resinByName("milky opal resin");
    const auto uvStable = resinByName("uv-stable clear resin");
    CHECK(clear.has_value() && ruby.has_value() && milky.has_value());
    CHECK(uvStable.has_value());
    CHECK(!resinByName("nope").has_value());
    const ResinMatch m = nearestResin(ruby->base);
    CHECK(std::string(m.resin.name) == "ruby translucent resin");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainResin(*clear).find("resin") != std::string::npos);

    CHECK_NEAR(resinTransmission(*clear, 0.0), 1.0, 1e-12);
    CHECK(resinTransmission(*clear, 10.0) > resinTransmission(*milky, 10.0));
    CHECK(resinTransmission(*ruby, 20.0) < resinTransmission(*ruby, 5.0));
    CHECK_NEAR(thicknessForTransmission(*ruby, resinTransmission(*ruby, 12.0)),
               12.0, 1e-9);
    CHECK(thicknessForTransmission(*ruby, 1.0) == 0.0);
    CHECK(thicknessForTransmission(*ruby, 0.0) == kInf);

    const Srgb white{1, 1, 1}, black{0, 0, 0};
    CHECK(deltaE2000Srgb(resinColorOver(*ruby, 0.0, white), white) < 1e-9);
    CHECK(relativeLuminance(resinColorOver(*ruby, 20.0, white)) <
          relativeLuminance(resinColorOver(*ruby, 5.0, white)));
    CHECK(deltaE2000Srgb(resinColorOver(*ruby, 20.0, white), ruby->base) <
          deltaE2000Srgb(resinColorOver(*ruby, 2.0, white), ruby->base));
    // Milky resin scatters its own colour back over a black background.
    CHECK(relativeLuminance(resinColorOver(*milky, 15.0, black)) >
          relativeLuminance(resinColorOver(*milky, 3.0, black)));
    CHECK(relativeLuminance(resinColorOver(*milky, 15.0, black)) > 0.05);
    // Clear resin barely changes the background at modest thickness.
    CHECK(deltaE2000Srgb(resinColorOver(*clear, 5.0, {0.2, 0.4, 0.8}),
                         {0.2, 0.4, 0.8}) < 5.0);

    CHECK(bubbleScatterFraction(0.0) == 0.0);
    CHECK(bubbleScatterFraction(0.8) > bubbleScatterFraction(0.2));
    CHECK_NEAR(bubbleDensityForScatter(bubbleScatterFraction(0.45)), 0.45,
               1e-9);
    CHECK(bubbleDensityForScatter(1.0) == kInf);
    CHECK(bubbleDensityForScatter(0.0) == 0.0);
    CHECK(relativeLuminance(bubbledResinColor(*ruby, 0.9)) >
          relativeLuminance(ruby->base));
    CHECK(deltaE2000Srgb(bubbledResinColor(*ruby, 0.0), ruby->base) < 1e-9);

    CHECK(resinYellowingFraction(*clear, 0.0, 1.0) == 0.0);
    CHECK(resinYellowingFraction(*clear, 5.0, 1.0) >
          resinYellowingFraction(*uvStable, 5.0, 1.0));
    CHECK_NEAR(yearsForResinYellowing(
                   *clear, resinYellowingFraction(*clear, 3.0, 0.6), 0.6),
               3.0, 1e-9);
    CHECK(yearsForResinYellowing(*clear, 1.0, 1.0) == kInf);
    CHECK(yellowedResinColor(*clear, 10.0, 1.0).b <
          yellowedResinColor(*clear, 10.0, 1.0).r); // amber shift
    CHECK(deltaE2000Srgb(yellowedResinColor(*clear, 0.0, 1.0), clear->base) <
          1e-9);

    CHECK(resinCureFraction(0.0, 20.0) == 0.0);
    CHECK(resinCureFraction(10.0, 30.0) > resinCureFraction(10.0, 20.0));
    CHECK(resinCureFraction(10.0, 20.0) > resinCureFraction(10.0, 10.0));
    CHECK_NEAR(hoursForResinCure(resinCureFraction(9.0, 24.0), 24.0), 9.0,
               1e-9);
    CHECK(hoursForResinCure(1.0, 20.0) == kInf);
    CHECK(hoursForResinCure(0.0, 20.0) == 0.0);

    CHECK(resinGlossWidthDeg(1.0) < resinGlossWidthDeg(0.0));
    CHECK_NEAR(resinGlossWidthDeg(1.0), 8.0, 1e-12);
    CHECK(relativeLuminance(resinHighlightColor(*ruby, 0.9, 0.0)) >
          relativeLuminance(ruby->base));
    CHECK(relativeLuminance(resinHighlightColor(*ruby, 0.9, 50.0)) <
          relativeLuminance(resinHighlightColor(*ruby, 0.9, 0.0)));
}

// ----------------------------------------------------------------- mirror
static void testMirror() {
    CHECK(mirrorPresets().size() == 8);
    const auto silver = mirrorByName("silver glass mirror");
    const auto gold = mirrorByName("gold mirror");
    const auto antique = mirrorByName("antique mirror");
    const auto twoWay = mirrorByName("two-way half-silvered mirror");
    CHECK(silver.has_value() && gold.has_value() && antique.has_value());
    CHECK(twoWay.has_value());
    CHECK(!mirrorByName("nope").has_value());
    const MirrorMatch m = nearestMirror(gold->tint);
    CHECK(std::string(m.mirror.name) == "gold mirror");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainMirror(*silver).find("mirror") != std::string::npos);

    const Srgb white{1, 1, 1};
    const Srgb silverWhite = reflectedMirrorColor(*silver, white);
    CHECK(relativeLuminance(silverWhite) < 1.0);
    CHECK(relativeLuminance(silverWhite) > 0.85);
    CHECK(std::abs(silverWhite.r - silverWhite.b) < 0.05); // near neutral
    const Srgb goldWhite = reflectedMirrorColor(*gold, white);
    CHECK(goldWhite.b < goldWhite.g && goldWhite.g < goldWhite.r);
    CHECK(deltaE2000Srgb(reflectedMirrorColor(*silver, {0, 0, 0}),
                         {0, 0, 0}) < 1e-9);

    CHECK_NEAR(mirrorReflectivityAtAngle(*silver, 0.0), 0.95, 1e-12);
    CHECK_NEAR(mirrorReflectivityAtAngle(*twoWay, 90.0), 1.0, 1e-12);
    CHECK(mirrorReflectivityAtAngle(*twoWay, 80.0) >
          mirrorReflectivityAtAngle(*twoWay, 30.0));
    CHECK_NEAR(angleForMirrorReflectivity(
                   *twoWay, mirrorReflectivityAtAngle(*twoWay, 65.0)),
               65.0, 1e-9);
    CHECK(angleForMirrorReflectivity(*silver, 0.5) == 0.0);
    CHECK(angleForMirrorReflectivity(*silver, 1.0) == 90.0);

    CHECK(mirrorFoxingFraction(0.0, 1.0) == 0.0);
    CHECK(mirrorFoxingFraction(10.0, 1.0) > mirrorFoxingFraction(10.0, 0.0));
    CHECK_NEAR(yearsForMirrorFoxing(mirrorFoxingFraction(7.0, 0.8), 0.8),
               7.0, 1e-9);
    CHECK(yearsForMirrorFoxing(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(foxedMirrorColor(*silver, white, 30.0, 1.0)) <
          relativeLuminance(reflectedMirrorColor(*silver, white)));
    CHECK(deltaE2000Srgb(foxedMirrorColor(*silver, white, 0.0, 1.0),
                         reflectedMirrorColor(*silver, white)) < 1e-9);

    CHECK_NEAR(twoWayVisibility(100.0, 100.0), 0.5, 1e-12);
    CHECK(twoWayVisibility(0.0, 0.0) == 0.0);
    CHECK(twoWayVisibility(10.0, 90.0) > twoWayVisibility(90.0, 10.0));
    CHECK_NEAR(backLuminanceForVisibility(80.0, twoWayVisibility(80.0, 25.0)),
               25.0, 1e-9);
    CHECK(backLuminanceForVisibility(80.0, 1.0) == kInf);
    CHECK(backLuminanceForVisibility(80.0, 0.0) == 0.0);
    const Srgb front{0.9, 0.9, 0.9}, back{0.8, 0.1, 0.1};
    CHECK(deltaE2000Srgb(twoWayMirrorColor(*twoWay, front, back, 100.0, 1.0),
                         reflectedMirrorColor(*twoWay, front)) <
          deltaE2000Srgb(twoWayMirrorColor(*twoWay, front, back, 1.0, 100.0),
                         reflectedMirrorColor(*twoWay, front)));
    CHECK(deltaE2000Srgb(twoWayMirrorColor(*twoWay, front, back, 1.0, 100.0),
                         back) < 12.0);

    CHECK(mirrorGlossWidthDeg(*antique) > mirrorGlossWidthDeg(*silver));
    CHECK(relativeLuminance(mirrorHighlightColor(*silver, white, 0.0)) >=
          relativeLuminance(reflectedMirrorColor(*silver, white)));
    const Srgb grey{0.4, 0.4, 0.4};
    CHECK(relativeLuminance(mirrorHighlightColor(*silver, grey, 40.0)) <
          relativeLuminance(mirrorHighlightColor(*silver, grey, 0.0)));
}

// ------------------------------------------------------------------- snow
static void testSnow() {
    CHECK(snowPresets().size() == 8);
    const auto powder = snowByName("fresh powder snow");
    const auto icy = snowByName("icy crust snow");
    const auto flock = snowByName("artificial flock snow");
    const auto glitter = snowByName("glitter snow dressing");
    CHECK(powder.has_value() && icy.has_value() && flock.has_value());
    CHECK(glitter.has_value());
    CHECK(!snowByName("nope").has_value());
    const SnowMatch m = nearestSnow(powder->base);
    CHECK(std::string(m.snow.name) == "fresh powder snow");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainSnow(*powder).find("snow") != std::string::npos);

    CHECK(snowCoverage(*powder, 0.0) == 0.0);
    CHECK(snowCoverage(*powder, 10.0) > snowCoverage(*icy, 10.0));
    CHECK(snowCoverage(*powder, 100.0) > 0.99);
    CHECK_NEAR(depthForSnowCoverage(*icy, snowCoverage(*icy, 25.0)), 25.0,
               1e-9);
    CHECK(depthForSnowCoverage(*powder, 1.0) == kInf);
    CHECK(depthForSnowCoverage(*powder, 0.0) == 0.0);
    const Srgb ground{0.15, 0.12, 0.10};
    CHECK(deltaE2000Srgb(snowColorOver(*powder, 0.0, ground), ground) < 1e-9);
    CHECK(relativeLuminance(snowColorOver(*powder, 30.0, ground)) >
          relativeLuminance(snowColorOver(*powder, 3.0, ground)));
    CHECK(deltaE2000Srgb(snowColorOver(*powder, 200.0, ground),
                         powder->base) < 1.0);

    CHECK(relativeLuminance(compactedSnowColor(*powder, 1.0)) <
          relativeLuminance(powder->base));
    CHECK(deltaE2000Srgb(compactedSnowColor(*powder, 0.0), powder->base) <
          1e-9);

    CHECK(footprintCompaction(*powder, 0.0) == 0.0);
    CHECK(footprintCompaction(*powder, 70.0) >
          footprintCompaction(*icy, 70.0));
    CHECK_NEAR(loadForFootprintCompaction(
                   *icy, footprintCompaction(*icy, 55.0)),
               55.0, 1e-9);
    CHECK(loadForFootprintCompaction(*powder, 1.0) == kInf);
    const Srgb print = footprintSnowColor(*powder, 1.0);
    CHECK(print.b > print.r); // blue shadow hollow
    CHECK(relativeLuminance(print) < relativeLuminance(powder->base));

    CHECK(snowMeltFraction(10.0, 0.0) == 0.0);
    CHECK(snowMeltFraction(10.0, -5.0) == 0.0);
    CHECK(snowMeltFraction(10.0, 10.0) > snowMeltFraction(10.0, 3.0));
    CHECK_NEAR(hoursForSnowMelt(snowMeltFraction(6.0, 8.0), 8.0), 6.0, 1e-9);
    CHECK(hoursForSnowMelt(0.5, 0.0) == kInf);
    CHECK(hoursForSnowMelt(1.0, 10.0) == kInf);
    CHECK(hoursForSnowMelt(0.0, 0.0) == 0.0);
    CHECK(deltaE2000Srgb(meltedSnowColor(*powder, 200.0, 15.0, ground),
                         ground) < 2.0);
    CHECK(relativeLuminance(meltedSnowColor(*powder, 0.0, 15.0, ground)) >
          relativeLuminance(meltedSnowColor(*powder, 20.0, 15.0, ground)));

    CHECK(snowGlintWidthDeg(*glitter) < snowGlintWidthDeg(*flock));
    CHECK(relativeLuminance(snowGlintColor(*glitter, 0.0)) >=
          relativeLuminance(glitter->base));
    const auto packed = snowByName("packed snow");
    CHECK(relativeLuminance(snowGlintColor(*packed, 30.0)) <
          relativeLuminance(snowGlintColor(*packed, 0.0)));
}

// ----------------------------------------------------------------- velour
static void testVelour() {
    CHECK(velourPresets().size() == 8);
    const auto black = velourByName("black stage velour");
    const auto burgundy = velourByName("burgundy velour");
    const auto gold = velourByName("gold velour");
    const auto ivory = velourByName("ivory velour");
    CHECK(black.has_value() && burgundy.has_value() && gold.has_value());
    CHECK(ivory.has_value());
    CHECK(!velourByName("nope").has_value());
    const VelourMatch m = nearestVelour(burgundy->base);
    CHECK(std::string(m.velour.name) == "burgundy velour");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainVelour(*black).find("velour") != std::string::npos);

    CHECK_NEAR(pileShadingFactor(*burgundy, 0.0), 1.0, 1e-12);
    CHECK(pileShadingFactor(*burgundy, 1.0) > 1.0);
    CHECK(pileShadingFactor(*burgundy, -1.0) < 1.0);
    CHECK_NEAR(pileDirectionForFactor(*burgundy,
                                      pileShadingFactor(*burgundy, 0.6)),
               0.6, 1e-9);
    CHECK(pileDirectionForFactor(*burgundy, 1.6) > 1.0); // unreachable
    const VelourPreset flat{"flat test", {0.5, 0.2, 0.2}, 0.5, 0.0};
    CHECK(pileDirectionForFactor(flat, 1.0) == 0.0);
    CHECK(pileDirectionForFactor(flat, 1.2) == kInf);
    CHECK(relativeLuminance(velourPileColor(*burgundy, 1.0)) >
          relativeLuminance(burgundy->base));
    CHECK(relativeLuminance(velourPileColor(*burgundy, -1.0)) <
          relativeLuminance(burgundy->base));
    CHECK(deltaE2000Srgb(velourPileColor(*burgundy, 0.0), burgundy->base) <
          1e-9);

    CHECK_NEAR(foldShadingFactor(0.0, 4.0, 1.0), 1.0, 1e-12);
    CHECK_NEAR(foldShadingFactor(0.125, 4.0, 1.0), 0.55, 1e-12);
    CHECK(foldShadingFactor(0.125, 4.0, 0.0) == 1.0);
    CHECK(foldShadingFactor(0.5, 0.0, 1.0) == 1.0);
    CHECK(relativeLuminance(velourFoldColor(*burgundy, 0.125, 4.0, 1.0, 0.0)) <
          relativeLuminance(velourFoldColor(*burgundy, 0.0, 4.0, 1.0, 0.0)));

    CHECK(velourDustFraction(0.0, 1.0) == 0.0);
    CHECK(velourDustFraction(12.0, 1.0) > velourDustFraction(12.0, 0.0));
    CHECK_NEAR(monthsForVelourDust(velourDustFraction(9.0, 0.7), 0.7), 9.0,
               1e-9);
    CHECK(monthsForVelourDust(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(dustyVelourColor(*black, 24.0, 1.0)) >
          relativeLuminance(black->base)); // dust lightens black
    CHECK(relativeLuminance(dustyVelourColor(*ivory, 24.0, 1.0)) <
          relativeLuminance(ivory->base)); // and darkens ivory

    CHECK(pileRecoveryFraction(0.0) == 0.0);
    CHECK(pileRecoveryFraction(72.0) > 0.98);
    CHECK_NEAR(hoursForPileRecovery(pileRecoveryFraction(20.0)), 20.0, 1e-9);
    CHECK(hoursForPileRecovery(1.0) == kInf);
    CHECK(relativeLuminance(crushedVelourColor(*burgundy, 1.0, 0.0)) >
          relativeLuminance(burgundy->base));
    CHECK(deltaE2000Srgb(crushedVelourColor(*burgundy, 1.0, 500.0),
                         burgundy->base) < 0.5);
    CHECK(deltaE2000Srgb(crushedVelourColor(*burgundy, 0.0, 0.0),
                         burgundy->base) < 1e-9);

    CHECK(velourGlossWidthDeg(*black) > velourGlossWidthDeg(*gold));
    CHECK(relativeLuminance(velourHighlightColor(*burgundy, 0.0)) >
          relativeLuminance(burgundy->base));
    CHECK(relativeLuminance(velourHighlightColor(*burgundy, 90.0)) <
          relativeLuminance(velourHighlightColor(*burgundy, 0.0)));
}

// ---------------------------------------------------------------- foliage
static void testFoliage() {
    CHECK(foliagePresets().size() == 8);
    const auto holly = foliageByName("holly dark green foliage");
    const auto ivy = foliageByName("ivy foliage");
    const auto fern = foliageByName("fern foliage");
    CHECK(holly.has_value() && ivy.has_value() && fern.has_value());
    CHECK(!foliageByName("nope").has_value());
    const FoliageMatch m = nearestFoliage(ivy->base);
    CHECK(std::string(m.foliage.name) == "ivy foliage");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainFoliage(*fern).find("foliage") != std::string::npos);

    CHECK(foliageCoverage(0.0, 50.0) == 0.0);
    CHECK(foliageCoverage(200.0, 0.0) == 0.0);
    CHECK(foliageCoverage(400.0, 50.0) > foliageCoverage(100.0, 50.0));
    CHECK(foliageCoverage(100.0, 100.0) > foliageCoverage(100.0, 25.0));
    CHECK_NEAR(leavesForFoliageCoverage(50.0, foliageCoverage(180.0, 50.0)),
               180.0, 1e-9);
    CHECK(leavesForFoliageCoverage(50.0, 1.0) == kInf);
    CHECK(leavesForFoliageCoverage(0.0, 0.5) == kInf);
    CHECK(leavesForFoliageCoverage(50.0, 0.0) == 0.0);
    const Srgb backing{0.10, 0.08, 0.06};
    CHECK(deltaE2000Srgb(foliageColorOver(*ivy, 0.0, 50.0, backing),
                         backing) < 1e-9);
    CHECK(deltaE2000Srgb(foliageColorOver(*ivy, 2000.0, 50.0, backing),
                         ivy->base) < 1.0);

    CHECK(relativeLuminance(backlitLeafColor(*fern, 1.0)) >
          relativeLuminance(fern->base));
    CHECK(deltaE2000Srgb(backlitLeafColor(*fern, 0.0), fern->base) < 1e-9);
    const FoliagePreset opaque{"opaque test", fern->base, 0.0, 0.5};
    const FoliagePreset translucent{"translucent test", fern->base, 1.0, 0.5};
    CHECK(relativeLuminance(backlitLeafColor(translucent, 1.0)) >
          relativeLuminance(backlitLeafColor(opaque, 1.0)));

    CHECK(autumnShiftFraction(0.0, 1.0) == 0.0);
    CHECK(autumnShiftFraction(30.0, 1.0) > autumnShiftFraction(30.0, 0.0));
    CHECK_NEAR(daysForAutumnShift(autumnShiftFraction(21.0, 0.8), 0.8), 21.0,
               1e-9);
    CHECK(daysForAutumnShift(1.0, 1.0) == kInf);
    CHECK(autumnLeafColor(*ivy, 60.0, 1.0).r > ivy->base.r);
    CHECK(deltaE2000Srgb(autumnLeafColor(*ivy, 0.0, 1.0), ivy->base) < 1e-9);

    CHECK(foliageFadeFraction(0.0, 1.0) == 0.0);
    CHECK(foliageFadeFraction(12.0, 1.0) > foliageFadeFraction(12.0, 0.0));
    CHECK_NEAR(monthsForFoliageFade(foliageFadeFraction(8.0, 0.6), 0.6), 8.0,
               1e-9);
    CHECK(monthsForFoliageFade(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(fadedFoliageColor(*holly, 36.0, 1.0)) >
          relativeLuminance(holly->base));
    CHECK(deltaE2000Srgb(fadedFoliageColor(*holly, 0.0, 1.0), holly->base) <
          1e-9);

    CHECK_NEAR(leafVariationFactor(0.37), leafVariationFactor(0.37), 0.0);
    bool inRange = true, varies = false;
    double first = leafVariationFactor(0.0);
    for (int i = 0; i <= 20; ++i) {
        const double f = leafVariationFactor(i / 20.0);
        if (f < 0.85 || f > 1.15) inRange = false;
        if (std::abs(f - first) > 0.01) varies = true;
    }
    CHECK(inRange);
    CHECK(varies);

    CHECK(foliageGlossWidthDeg(*holly) < foliageGlossWidthDeg(*fern));
    CHECK(relativeLuminance(foliageHighlightColor(*holly, 0.0)) >
          relativeLuminance(holly->base));
    CHECK(relativeLuminance(foliageHighlightColor(*holly, 60.0)) <
          relativeLuminance(foliageHighlightColor(*holly, 0.0)));
}

int main() {
    testResin();
    testMirror();
    testSnow();
    testVelour();
    testFoliage();
    std::cout << "color18: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

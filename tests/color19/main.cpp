// LUMEN color19 tests: cork, thatch, wax, mosaic, paperboard.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/color/*.cpp
//        src/color19/*.cpp tests/color19/main.cpp
#include "lumen/color19/all.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
using namespace lumen::color;
using namespace lumen::color19;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)
static const double kInf = std::numeric_limits<double>::infinity();

static void testCork() {
    CHECK(corkPresets().size() == 8);
    const auto oak = corkByName("oak bark");
    const auto birch = corkByName("birch bark");
    CHECK(oak.has_value() && birch.has_value());
    CHECK(!corkByName("nope").has_value());
    const CorkMatch m = nearestCork(oak->base);
    CHECK(std::string(m.cork.name) == "oak bark");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainCork(*oak).find("cork") != std::string::npos);
    CHECK_NEAR(fissureShadingFactor(*oak, 0.0), 1.0, 1e-12);
    CHECK(fissureShadingFactor(*oak, 1.0) < fissureShadingFactor(*birch, 1.0));
    CHECK_NEAR(fissureDepthForFactor(*oak, fissureShadingFactor(*oak, 0.6)), 0.6, 1e-9);
    CHECK(fissureDepthForFactor(*oak, 0.1) > 1.0); // honestly unreachable
    const CorkPreset smooth{"smooth", {0.5,0.5,0.5}, 0.0, 0.5};
    CHECK(fissureDepthForFactor(smooth, 0.9) == kInf);
    CHECK(fissureDepthForFactor(smooth, 1.0) == 0.0);
    CHECK(relativeLuminance(corkFissureColor(*oak, 1.0)) < relativeLuminance(oak->base));
    CHECK(corkMoistureFraction(*oak, 0.0) == 0.0);
    CHECK(corkMoistureFraction(*oak, 4.0) > corkMoistureFraction(*birch, 4.0));
    CHECK_NEAR(hoursForCorkMoisture(*oak, corkMoistureFraction(*oak, 3.0)), 3.0, 1e-9);
    CHECK(hoursForCorkMoisture(*oak, 1.0) == kInf);
    CHECK(hoursForCorkMoisture(*oak, 0.0) == 0.0);
    CHECK(relativeLuminance(wetCorkColor(*oak, 10.0)) < relativeLuminance(oak->base));
    CHECK(deltaE2000Srgb(wetCorkColor(*oak, 0.0), oak->base) < 1e-9);
    CHECK(corkBleachFraction(0.0, 1.0) == 0.0);
    CHECK(corkBleachFraction(5.0, 1.0) > corkBleachFraction(5.0, 0.0));
    CHECK_NEAR(yearsForCorkBleach(corkBleachFraction(4.0, 0.6), 0.6), 4.0, 1e-9);
    CHECK(yearsForCorkBleach(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(bleachedCorkColor(*oak, 20.0, 1.0)) > relativeLuminance(oak->base));
    CHECK_NEAR(corkGranuleFactor(7, 0.0), 1.0, 1e-12);
    CHECK(corkGranuleFactor(7, 0.3) == corkGranuleFactor(7, 0.3)); // deterministic
    CHECK(std::abs(corkGranuleFactor(7, 0.3) - 1.0) <= 0.3);
    CHECK(deltaE2000Srgb(corkGranuleColor(*oak, 3, 0.0), oak->base) < 1e-9);
    CHECK(corkGlossWidthDeg(*oak) > 40.0);
    CHECK(relativeLuminance(corkHighlightColor(*oak, 0.0)) > relativeLuminance(oak->base));
    CHECK(relativeLuminance(corkHighlightColor(*oak, 0.0)) >
          relativeLuminance(corkHighlightColor(*oak, 90.0)));
}

static void testThatch() {
    CHECK(thatchPresets().size() == 8);
    const auto reed = thatchByName("golden reed thatch");
    const auto heather = thatchByName("dark heather thatch");
    CHECK(reed.has_value() && heather.has_value());
    CHECK(!thatchByName("nope").has_value());
    const ThatchMatch m = nearestThatch(reed->base);
    CHECK(std::string(m.thatch.name) == "golden reed thatch");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainThatch(*reed).find("thatch") != std::string::npos);
    CHECK(strandShadingFactor(*reed, 0.0) > 1.0);
    CHECK(strandShadingFactor(*reed, 90.0) < 1.0);
    CHECK_NEAR(strandShadingFactor(*reed, 45.0), 1.0, 1e-9);
    CHECK_NEAR(strandAngleForFactor(*reed, strandShadingFactor(*reed, 30.0)), 30.0, 1e-9);
    CHECK(std::isnan(strandAngleForFactor(*reed, 2.0)));
    const ThatchPreset flat{"flat", {0.5,0.5,0.5}, 0.0, 0.5};
    CHECK(std::isnan(strandAngleForFactor(flat, 1.0)));
    CHECK(relativeLuminance(thatchStrandColor(*reed, 0.0)) >
          relativeLuminance(thatchStrandColor(*reed, 90.0)));
    CHECK(thatchWeatheringFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(yearsForThatchWeathering(thatchWeatheringFraction(3.0, 0.5), 0.5), 3.0, 1e-9);
    CHECK(yearsForThatchWeathering(1.0, 1.0) == kInf);
    // Weathering desaturates fresh straw toward grey.
    const auto fresh = thatchByName("fresh wheat straw");
    const Srgb w = weatheredThatchColor(*fresh, 15.0, 1.0);
    CHECK((w.r - w.b) < (fresh->base.r - fresh->base.b));
    CHECK(thatchSaturationFraction(*reed, 0.0) == 0.0);
    CHECK(thatchSaturationFraction(*heather, 10.0) > thatchSaturationFraction(*reed, 10.0));
    CHECK_NEAR(rainForThatchSaturation(*reed, thatchSaturationFraction(*reed, 12.0)), 12.0, 1e-9);
    CHECK(rainForThatchSaturation(*reed, 1.0) == kInf);
    CHECK(relativeLuminance(wetThatchColor(*reed, 30.0)) < relativeLuminance(reed->base));
    CHECK(thatchDryingFraction(0.0, 1.0) == 0.0);
    CHECK(thatchDryingFraction(5.0, 1.0) > thatchDryingFraction(5.0, 0.0));
    CHECK_NEAR(hoursForThatchDrying(thatchDryingFraction(4.0, 0.7), 0.7), 4.0, 1e-9);
    CHECK(hoursForThatchDrying(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(dryingThatchColor(*reed, 30.0, 48.0, 1.0)) >
          relativeLuminance(dryingThatchColor(*reed, 30.0, 0.0, 1.0)));
    CHECK(deltaE2000Srgb(dryingThatchColor(*reed, 0.0, 10.0, 1.0), reed->base) < 1e-9);
    CHECK(thatchMossFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(monthsForThatchMoss(thatchMossFraction(9.0, 0.8), 0.8), 9.0, 1e-9);
    CHECK(monthsForThatchMoss(1.0, 1.0) == kInf);
    CHECK(mossyThatchColor(*reed, 36.0, 1.0).g > mossyThatchColor(*reed, 36.0, 1.0).r);
    CHECK(thatchGlossWidthDeg(*heather) > thatchGlossWidthDeg(*reed));
    CHECK(relativeLuminance(thatchHighlightColor(*reed, 0.0)) > relativeLuminance(reed->base));
}

static void testWax() {
    CHECK(waxPresets().size() == 8);
    const auto ivory = waxByName("ivory pillar wax");
    const auto black = waxByName("black wax");
    const auto gel = waxByName("translucent gel wax");
    CHECK(ivory.has_value() && black.has_value() && gel.has_value());
    CHECK(!waxByName("nope").has_value());
    const WaxMatch m = nearestWax(ivory->base);
    CHECK(std::string(m.wax.name) == "ivory pillar wax");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainWax(*ivory).find("wax") != std::string::npos);
    CHECK_NEAR(waxGlowFraction(*gel, 0.0), gel->translucency01, 1e-12);
    CHECK(waxGlowFraction(*gel, 5.0) > waxGlowFraction(*black, 5.0));
    CHECK(waxGlowFraction(*ivory, 20.0) < waxGlowFraction(*ivory, 5.0));
    CHECK_NEAR(thicknessForWaxGlow(*ivory, waxGlowFraction(*ivory, 9.0)), 9.0, 1e-9);
    CHECK(thicknessForWaxGlow(*ivory, 0.0) == kInf);
    CHECK(thicknessForWaxGlow(*ivory, 1.0) == 0.0);
    CHECK(relativeLuminance(backlitWaxColor(*ivory, 2.0)) >
          relativeLuminance(backlitWaxColor(*ivory, 30.0)));
    CHECK_NEAR(meltPoolFraction(*ivory, ivory->meltPointC), 0.5, 1e-12);
    CHECK(meltPoolFraction(*ivory, 80.0) > meltPoolFraction(*ivory, 40.0));
    CHECK_NEAR(temperatureForMeltPool(*ivory, meltPoolFraction(*ivory, 63.0)), 63.0, 1e-9);
    CHECK(temperatureForMeltPool(*ivory, 1.0) == kInf);
    CHECK(temperatureForMeltPool(*ivory, 0.0) == -kInf);
    CHECK(relativeLuminance(moltenWaxColor(*ivory, 90.0)) > relativeLuminance(ivory->base));
    CHECK(waxSootFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(hoursForWaxSoot(waxSootFraction(8.0, 0.5), 0.5), 8.0, 1e-9);
    CHECK(hoursForWaxSoot(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(sootyWaxColor(*ivory, 50.0, 1.0)) < relativeLuminance(ivory->base));
    CHECK(deltaE2000Srgb(sootyWaxColor(*ivory, 0.0, 1.0), ivory->base) < 1e-9);
    CHECK(waxDripCoverage(0.0) == 0.0);
    CHECK_NEAR(dripsForWaxCoverage(waxDripCoverage(1.5)), 1.5, 1e-9);
    CHECK(dripsForWaxCoverage(1.0) == kInf);
    CHECK(relativeLuminance(waxDripColor(*ivory, 3.0)) > relativeLuminance(ivory->base));
    CHECK(waxGlossWidthDeg(*gel) < waxGlossWidthDeg(*ivory));
    CHECK(relativeLuminance(waxHighlightColor(*ivory, 0.0)) >
          relativeLuminance(waxHighlightColor(*ivory, 90.0)));
}

static void testMosaic() {
    CHECK(mosaicPresets().size() == 8);
    const auto cobalt = mosaicByName("cobalt glass mosaic");
    const auto terra = mosaicByName("terracotta mosaic");
    CHECK(cobalt.has_value() && terra.has_value());
    CHECK(!mosaicByName("nope").has_value());
    const MosaicMatch m = nearestMosaic(cobalt->base);
    CHECK(std::string(m.mosaic.name) == "cobalt glass mosaic");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainMosaic(*cobalt).find("mosaic") != std::string::npos);
    CHECK_NEAR(groutFraction(20.0, 0.0), 0.0, 1e-12);
    CHECK_NEAR(groutFraction(0.0, 2.0), 1.0, 1e-12);
    CHECK(groutFraction(10.0, 2.0) > groutFraction(25.0, 2.0)); // small tiles, more grout
    CHECK(groutFraction(20.0, 4.0) > groutFraction(20.0, 1.0));
    CHECK_NEAR(groutWidthForFraction(20.0, groutFraction(20.0, 3.0)), 3.0, 1e-9);
    CHECK(groutWidthForFraction(20.0, 1.0) == kInf);
    CHECK(groutWidthForFraction(20.0, 0.0) == 0.0);
    const Srgb grout{0.85, 0.83, 0.78};
    CHECK(deltaE2000Srgb(mosaicAverageColor(*cobalt, 20.0, 0.0, grout), cobalt->base) < 1e-9);
    CHECK(relativeLuminance(mosaicAverageColor(*cobalt, 10.0, 4.0, grout)) >
          relativeLuminance(mosaicAverageColor(*cobalt, 25.0, 1.0, grout)));
    CHECK(mosaicTileFactor(*cobalt, 5) == mosaicTileFactor(*cobalt, 5));
    CHECK(std::abs(mosaicTileFactor(*cobalt, 5) - 1.0) <= cobalt->variation01);
    CHECK(mosaicTileFactor(*cobalt, 5) != mosaicTileFactor(*cobalt, 6));
    CHECK(deltaE2000Srgb(mosaicTileColor(*cobalt, 5), cobalt->base) > 0.0);
    CHECK(groutStainFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(monthsForGroutStain(groutStainFraction(14.0, 0.6), 0.6), 14.0, 1e-9);
    CHECK(monthsForGroutStain(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(stainedGroutColor(grout, 60.0, 1.0)) < relativeLuminance(grout));
    CHECK(relativeLuminance(stainedMosaicColor(*cobalt, 15.0, 3.0, grout, 60.0, 1.0)) <
          relativeLuminance(mosaicAverageColor(*cobalt, 15.0, 3.0, grout)));
    const Srgb substrate{0.35, 0.30, 0.26};
    CHECK(deltaE2000Srgb(damagedMosaicColor(*cobalt, 20.0, 2.0, grout, 1.0, substrate),
                         substrate) < 1e-9);
    CHECK(deltaE2000Srgb(damagedMosaicColor(*cobalt, 20.0, 2.0, grout, 0.0, substrate),
                         mosaicAverageColor(*cobalt, 20.0, 2.0, grout)) < 1e-9);
    CHECK(mosaicGlossWidthDeg(*cobalt) < mosaicGlossWidthDeg(*terra));
    CHECK(relativeLuminance(mosaicHighlightColor(*cobalt, 0.0)) > relativeLuminance(cobalt->base));
}

static void testPaper() {
    CHECK(paperPresets().size() == 8);
    const auto corr = paperByName("corrugated board");
    const auto white = paperByName("white card stock");
    const auto news = paperByName("newsprint");
    CHECK(corr.has_value() && white.has_value() && news.has_value());
    CHECK(!paperByName("nope").has_value());
    const PaperMatch m = nearestPaper(corr->base);
    CHECK(std::string(m.paper.name) == "corrugated board");
    CHECK(m.deltaE < 1e-6 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainPaper(*corr).find("paper") != std::string::npos);
    CHECK_NEAR(fluteShadingFactor(*corr, 0.0, 10.0), 1.0, 1e-9); // crest
    CHECK(fluteShadingFactor(*corr, 0.05, 10.0) < 0.8);          // trough
    CHECK_NEAR(fluteShadingFactor(*white, 0.05, 10.0), 1.0, 1e-12); // flat
    CHECK_NEAR(fluteShadingFactor(*corr, 0.5, 0.0), 1.0, 1e-12);
    CHECK(relativeLuminance(flutedPaperColor(*corr, 0.05, 10.0)) < relativeLuminance(corr->base));
    CHECK(paperWarpFraction(*corr, 0.9, 0.0) == 0.0);
    CHECK(paperWarpFraction(*corr, 0.0, 100.0) == 0.0);
    CHECK(paperWarpFraction(*news, 0.9, 24.0) > paperWarpFraction(*white, 0.9, 24.0));
    CHECK(paperWarpFraction(*corr, 0.5, 1000.0) <= 0.25 + 1e-12); // rh^2 ceiling
    CHECK_NEAR(hoursForPaperWarp(*corr, 0.9, paperWarpFraction(*corr, 0.9, 10.0)), 10.0, 1e-9);
    CHECK(hoursForPaperWarp(*corr, 0.5, 0.25) == kInf); // at ceiling
    CHECK(hoursForPaperWarp(*corr, 0.0, 0.1) == kInf);
    CHECK(hoursForPaperWarp(*corr, 0.9, 0.0) == 0.0);
    CHECK(relativeLuminance(cockledPaperColor(*white, 1.0, 100.0)) < relativeLuminance(white->base));
    CHECK(paperYellowingFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(yearsForPaperYellowing(paperYellowingFraction(6.0, 0.7), 0.7), 6.0, 1e-9);
    CHECK(yearsForPaperYellowing(1.0, 1.0) == kInf);
    const Srgb y = yellowedPaperColor(*white, 20.0, 1.0);
    CHECK(y.b < y.r); // amber shift
    CHECK(deltaE2000Srgb(yellowedPaperColor(*white, 0.0, 1.0), white->base) < 1e-9);
    CHECK(paperFoxingFraction(0.0, 1.0) == 0.0);
    CHECK_NEAR(yearsForPaperFoxing(paperFoxingFraction(12.0, 0.8), 0.8), 12.0, 1e-9);
    CHECK(yearsForPaperFoxing(1.0, 1.0) == kInf);
    CHECK(relativeLuminance(foxedPaperColor(*white, 40.0, 1.0)) < relativeLuminance(white->base));
    CHECK(deltaE2000Srgb(paperEdgeColor(*white, 0.0), white->base) < 1e-9);
    CHECK(relativeLuminance(paperEdgeColor(*white, 1.0)) < relativeLuminance(white->base));
    CHECK(paperGlossWidthDeg(*white) > paperGlossWidthDeg(*corr));
    CHECK(relativeLuminance(paperHighlightColor(*white, 0.0)) > relativeLuminance(white->base));
}

int main() {
    testCork(); testThatch(); testWax(); testMosaic(); testPaper();
    std::cout << "color19: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

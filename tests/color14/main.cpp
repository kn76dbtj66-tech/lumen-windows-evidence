// LUMEN color14 tests: bioluminescence, responsive, gem, holography,
// indicator. Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color14/*.cpp
//        tests/color14/main.cpp
#include "lumen/color14/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::color;
using namespace lumen::color14;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// --------------------------------------------------------- bioluminescence
static void testBio() {
    CHECK(allBioKinds().size() == 6);
    CHECK(std::string(bioKindName(BioKind::Firefly)) == "firefly");
    // Emission colours: firefly yellow-green, dinoflagellate blue.
    const Srgb ff = emissionColor(BioKind::Firefly);
    CHECK(ff.g > ff.r && ff.r > ff.b);
    const Srgb dino = emissionColor(BioKind::Dinoflagellate);
    CHECK(dino.b > dino.g && dino.g > dino.r);
    // Wavelength preview anchors.
    CHECK(wavelengthPreview(650).r > 0.9 && wavelengthPreview(650).b == 0);
    CHECK(wavelengthPreview(470).b > 0.9);
    CHECK(wavelengthPreview(380).b > 0); // clamped, not black
    // Gaussian emission: peak 1, half at FWHM/2 from peak.
    CHECK_NEAR(emissionAt(BioKind::Firefly, 560), 1.0, 1e-12);
    CHECK_NEAR(emissionAt(BioKind::Firefly, 560 + 30), 0.5, 1e-9);
    CHECK(emissionAt(BioKind::Firefly, 400) < 0.01);
    // Flash envelope: pulse then dark; continuous fungal never dark.
    CHECK(flashFactor(BioKind::Firefly, 0.175) > 0.99); // pulse centre
    CHECK(flashFactor(BioKind::Firefly, 1.5) == 0.0);   // between pulses
    CHECK(flashFactor(BioKind::Fungal, 3.0) > 0.8);
    CHECK_NEAR(dutyCycle(BioKind::Firefly), 0.35 / 2.5, 1e-12);
    CHECK(dutyCycle(BioKind::Fungal) == 1.0);
    CHECK_NEAR(flashesPerMinute(BioKind::Firefly), 24.0, 1e-9);
    CHECK(flashesPerMinute(BioKind::Fungal) == 0.0);
    // Mean of sin^2 pulse = duty/2.
    CHECK_NEAR(meanFlashFactor(BioKind::Firefly), dutyCycle(BioKind::Firefly) / 2, 0.01);
    CHECK(meanFlashFactor(BioKind::Fungal) > 0.85);
    // Synchrony coherence.
    CHECK_NEAR(synchronyFactor(0), 1.0, 1e-12);
    CHECK_NEAR(synchronyFactor(1.0), std::exp(-0.5), 1e-12);
    CHECK(synchronyFactor(3.0) < 0.02);
    const SwarmBrightness sync = swarmBrightness(BioKind::Firefly, 100, 0.0);
    const SwarmBrightness incoh = swarmBrightness(BioKind::Firefly, 100, 5.0);
    CHECK_NEAR(sync.peak, 100.0, 1e-9);          // all flash at once
    CHECK_NEAR(incoh.peak, incoh.mean, 0.1);     // no peak above mean
    CHECK_NEAR(sync.mean, incoh.mean, 1e-9);     // same total light
    // Water: blue-green window, red absorbed much faster.
    CHECK(waterAttenuationPerM(490) < waterAttenuationPerM(650));
    CHECK(waterAttenuationPerM(650) > 10 * waterAttenuationPerM(490));
    CHECK_NEAR(waterTransmittance(490, 0), 1.0, 1e-12);
    CHECK(waterTransmittance(650, 10) < waterTransmittance(490, 10));
    // Firefly colour through water loses its red share (hue shifts green).
    const Srgb through = colorThroughWater(BioKind::Firefly, 20);
    CHECK(through.r / std::max(through.g, 1e-9) <
          ff.r / std::max(ff.g, 1e-9));
    // Received brightness / visibility.
    CHECK(receivedBrightness(BioKind::Firefly, 2) <
          receivedBrightness(BioKind::Firefly, 1));
    const double vis = visibilityDistanceM(BioKind::Firefly, 0.001);
    CHECK(vis > 10 && vis < 100);
    CHECK_NEAR(receivedBrightness(BioKind::Firefly, vis), 0.001, 1e-5);
    CHECK(visibilityDistanceM(BioKind::Fungal, 1000) == 0.0);
    CHECK(std::isinf(contrastVsAmbient(BioKind::Firefly, 1, 0)));
    CHECK(contrastVsAmbient(BioKind::Firefly, 1, 0.5) > 1);
    CHECK(explainBioluminescence(BioKind::Firefly).find("firefly") !=
          std::string::npos);
}

// ------------------------------------------------------------- responsive
static void testResponsive() {
    const auto thermos = thermoPresets();
    CHECK(thermos.size() == 4);
    const ThermoMaterial& leuco = thermos[0];
    // Logistic: 0.5 at midpoint, 0.1/0.9 at midpoint -/+ width/2.
    CHECK_NEAR(thermoFraction(leuco, leuco.transitionC, true), 0.5, 1e-12);
    CHECK_NEAR(thermoFraction(leuco, leuco.transitionC - leuco.widthC / 2, true),
               0.1, 1e-9);
    CHECK_NEAR(thermoFraction(leuco, leuco.transitionC + leuco.widthC / 2, true),
               0.9, 1e-9);
    // Hysteresis: cooling branch is further along at the same temperature.
    const double mid = leuco.transitionC - leuco.hysteresisC / 2;
    CHECK(thermoFraction(leuco, mid, false) > thermoFraction(leuco, mid, true));
    CHECK(hysteresisDeltaE(leuco, mid) > 1.0);
    CHECK(hysteresisDeltaE(leuco, -40) < 0.01); // branches merge far away
    // Inverse round-trip both branches.
    CHECK_NEAR(tempForThermoFraction(leuco, thermoFraction(leuco, 29, true), true),
               29, 1e-9);
    CHECK_NEAR(tempForThermoFraction(leuco, thermoFraction(leuco, 29, false), false),
               29, 1e-9);
    CHECK(thermoColor(leuco, -20, true).b > thermoColor(leuco, 60, true).b);

    const auto photos = photoPresets();
    CHECK(photos.size() == 4);
    const PhotoMaterial& lens = photos[0];
    CHECK(photoSteadyFraction(lens, 0) == 0.0);
    CHECK(photoSteadyFraction(lens, 10) > photoSteadyFraction(lens, 2));
    CHECK(photoSteadyFraction(lens, 1000) <= lens.maxDarkening);
    // Kinetics approach steady state; long time lands on it.
    CHECK_NEAR(photoFractionAfter(lens, 0, 5, 100000),
               photoSteadyFraction(lens, 5), 1e-6);
    CHECK(photoFractionAfter(lens, 0, 5, 10) > 0 &&
          photoFractionAfter(lens, 0, 5, 10) < photoSteadyFraction(lens, 5));
    // Fading in the dark decays toward zero.
    CHECK(photoFractionAfter(lens, 0.8, 0, 100) < 0.8);
    // Time-to-fraction round-trip + honest infinities.
    const double tHalf = photoTimeToFraction(
        lens, 0, 5, photoSteadyFraction(lens, 5) / 2);
    CHECK(tHalf > 0 && std::isfinite(tHalf));
    CHECK_NEAR(photoFractionAfter(lens, 0, 5, tHalf),
               photoSteadyFraction(lens, 5) / 2, 1e-9);
    CHECK(std::isinf(photoTimeToFraction(lens, 0, 5, 0.99))); // beyond steady
    CHECK(photoTimeToFraction(lens, 0.3, 5, 0.3) == 0.0);
    // UV inverse round-trip.
    const double uv = uvForPhotoFraction(lens, 0.5);
    CHECK_NEAR(photoSteadyFraction(lens, uv), 0.5, 1e-9);
    CHECK(std::isinf(uvForPhotoFraction(lens, lens.maxDarkening)));
    CHECK(photoColor(lens, 1).r < photoColor(lens, 0).r);

    const auto electros = electroPresets();
    CHECK(electros.size() == 3);
    const ElectroMaterial& wo3 = electros[0];
    CHECK_NEAR(electroTransmittance(wo3, 0), wo3.bleachedTransmittance, 1e-12);
    // OD 1 (charge = 1/CE) cuts transmittance tenfold.
    CHECK_NEAR(electroTransmittance(wo3, 1.0 / wo3.colorationEfficiency),
               wo3.bleachedTransmittance / 10, 1e-12);
    CHECK_NEAR(chargeForTransmittance(wo3, electroTransmittance(wo3, 0.01)),
               0.01, 1e-12);
    CHECK(chargeForTransmittance(wo3, 0.95) == 0.0);
    CHECK(std::isinf(chargeForTransmittance(wo3, 0.0)));
    CHECK(electroFraction(wo3, 0) == 0.0);
    CHECK(electroFraction(wo3, 0.1) > 0.99);
    CHECK(electroColor(wo3, 0.05).b > electroColor(wo3, 0.05).r + 0.3); // turns blue
    CHECK_NEAR(electroSwitchingEnergyJPerCm2(wo3, 0.01),
               wo3.driveVoltage * 0.01, 1e-12);
    CHECK_NEAR(electroFractionForVoltage(1.0, 1.0, 0.4), 0.5, 1e-12);
    CHECK(explainResponsive(leuco).find("leuco") != std::string::npos);
    CHECK(explainPhoto(lens, 5).find("lens-grey") != std::string::npos);
    CHECK(explainElectro(wo3, 0.01).find("wo3-blue") != std::string::npos);
}

// -------------------------------------------------------------------- gem
static void testGem() {
    CHECK(gemPresets().size() == 10);
    const Gem ruby = *gemByName("ruby");
    const Gem tanzanite = *gemByName("tanzanite");
    const Gem garnet = *gemByName("garnet");
    const Gem diamond = *gemByName("diamond");
    CHECK(!gemByName("unobtainium").has_value());
    // Pleochroism: polariser angle selects axis colours.
    CHECK(deltaE2000Srgb(pleochroicColor(ruby, 0), ruby.axisColors[0]) < 0.01);
    CHECK(deltaE2000Srgb(pleochroicColor(ruby, 90), ruby.axisColors[1]) < 0.01);
    const Srgb mid = pleochroicColor(ruby, 45);
    CHECK(mid.r > mid.g && mid.r > mid.b); // still red family
    CHECK(pleochroismDeltaE(ruby) > 3);
    CHECK(pleochroismDeltaE(garnet) == 0.0); // cubic: none
    CHECK(pleochroismDeltaE(tanzanite) > pleochroismDeltaE(ruby));
    // Trichroic direction mix reaches the third axis at elevation 90.
    CHECK(deltaE2000Srgb(trichroicColor(tanzanite, 0, 90),
                         tanzanite.axisColors[2]) < 0.01);
    CHECK(deltaE2000Srgb(trichroicColor(tanzanite, 0, 0),
                         tanzanite.axisColors[0]) < 0.01);
    // Beer-Lambert depth: longer path = darker, more saturated.
    CHECK(relativeLuminance(colorThroughPath(ruby, 5)) <
          relativeLuminance(colorThroughPath(ruby, 1)));
    CHECK(relativeLuminance(colorThroughPath(diamond, 10)) > 0.8);
    const double path = pathForLuminance(ruby, 0.05);
    CHECK(path > 0 && std::isfinite(path));
    CHECK_NEAR(relativeLuminance(colorThroughPath(ruby, path)), 0.05, 0.005);
    CHECK(pathForLuminance(ruby, 1.0) == 0.0);
    CHECK(std::isinf(pathForLuminance(ruby, 0.0)));
    // Optics: diamond traps far more light than quartz-family stones.
    CHECK_NEAR(criticalAngleDeg(diamond), 24.4, 0.2);
    CHECK(criticalAngleDeg(*gemByName("amethyst")) > 38);
    CHECK(lightReturnProxy(diamond) > lightReturnProxy(ruby));
    CHECK(lightReturnProxy(diamond) > 0.8);
    // Fire: diamond = 1 by construction, others below.
    CHECK_NEAR(fireScore(diamond), 1.0, 1e-12);
    CHECK(fireScore(ruby) < 0.6);
    CHECK(fireSpreadDeg(diamond) > 2.0 && fireSpreadDeg(diamond) < 3.0);
    CHECK_NEAR(fireSpreadDeg(diamond, 2), 2 * fireSpreadDeg(diamond), 1e-9);
    // Nearest gem lookup.
    const GemMatch m = nearestGem(ruby.axisColors[0]);
    CHECK(std::string(m.gem.name) == "ruby");
    CHECK(m.deltaE < 0.01 && m.runnerUpDeltaE > m.deltaE);
    CHECK(explainGem(ruby).find("ruby") != std::string::npos);
}

// ------------------------------------------------------------- holography
static void testHolography() {
    // Counter-propagating beams: fringe spacing = lambda/2.
    CHECK_NEAR(fringeSpacingNm(532, 180), 266.0, 1e-9);
    CHECK(fringeSpacingNm(532, 30) > fringeSpacingNm(532, 90));
    CHECK(std::isinf(fringeSpacingNm(532, 0)));
    // Reflection fringes inside emulsion are finer than lambda/2.
    CHECK_NEAR(reflectionFringeSpacingNm(532, 1.5), 532 / 3.0, 1e-9);
    CHECK(reflectionFringeSpacingNm(532, 1.5, 45) >
          reflectionFringeSpacingNm(532, 1.5, 0));
    CHECK_NEAR(linesPerMm(500), 2000.0, 1e-9);
    CHECK_NEAR(spacingNmForLinesPerMm(linesPerMm(333)), 333.0, 1e-9);
    // Grating equation: 1000 lines/mm, 550 nm, normal incidence.
    const auto a1 = gratingDiffractionAngleDeg(550, 1000, 0, 1);
    CHECK(a1.has_value());
    CHECK_NEAR(*a1, 33.37, 0.05); // asin(0.55)
    CHECK_NEAR(*gratingDiffractionAngleDeg(550, 1000, 0, 0), 0.0, 1e-12);
    CHECK(!gratingDiffractionAngleDeg(550, 1000, 0, 2).has_value()); // evanescent
    CHECK(maxGratingOrder(550, 1000) == 1);
    CHECK(maxGratingOrder(400, 1000) == 2);
    const auto disp = angularDispersionDegPerNm(550, 1000, 0, 1);
    CHECK(disp.has_value() && *disp > 0.05 && *disp < 0.09);
    CHECK(!angularDispersionDegPerNm(550, 1000, 0, 5).has_value());
    // Selectivity: thicker emulsion = narrower bandwidth.
    CHECK(spectralSelectivityNm(550, 20) < spectralSelectivityNm(550, 5));
    CHECK(spectralSelectivityNm(550, 10) > 5 && spectralSelectivityNm(550, 10) < 20);
    CHECK(angularSelectivityDeg(550, 10) > 0 && angularSelectivityDeg(550, 10) < 5);
    CHECK(multiplexCapacity(60, 550, 10) > 10);
    // Kogelnik efficiency: 0 at no modulation, saturates toward 1.
    CHECK(diffractionEfficiency(0, 10, 550) == 0.0);
    CHECK(diffractionEfficiency(0.05, 10, 550) > 0.9);
    const double dn = indexModulationForEfficiency(0.8, 10, 550);
    CHECK_NEAR(diffractionEfficiency(dn, 10, 550), 0.8, 1e-9);
    CHECK(std::isinf(indexModulationForEfficiency(1.0, 10, 550)));
    CHECK(indexModulationForEfficiency(0.0, 10, 550) == 0.0);
    // Shrinkage blue shift + compensation round-trip.
    CHECK_NEAR(shrunkReplayNm(550, 0.1), 495.0, 1e-9);
    CHECK_NEAR(shrunkReplayNm(recordingNmForTarget(550, 0.1), 0.1), 550.0, 1e-9);
    // Rainbow hologram sweep.
    CHECK_NEAR(rainbowWavelengthNm(-30), 650.0, 1e-12);
    CHECK_NEAR(rainbowWavelengthNm(30), 450.0, 1e-12);
    CHECK_NEAR(rainbowWavelengthNm(0), 550.0, 1e-12);
    CHECK_NEAR(rainbowWavelengthNm(90), 450.0, 1e-12); // clamped
    CHECK_NEAR(rainbowAngleForWavelength(rainbowWavelengthNm(12)), 12.0, 1e-9);
    CHECK(rainbowColor(-30).r > rainbowColor(-30).b);
    CHECK(rainbowColor(30).b > rainbowColor(30).r);
    CHECK(rainbowSeatDeltaE(0, 0) == 0.0);
    CHECK(rainbowSeatDeltaE(0, 20) > 10); // seats really see different colours
    CHECK(explainHologram(550, 10).find("550") != std::string::npos);
}

// -------------------------------------------------------------- indicator
static void testIndicator() {
    const auto presets = indicatorPresets();
    CHECK(presets.size() == 8);
    // Henderson-Hasselbalch anchors.
    CHECK_NEAR(baseFraction(7.1, 7.1), 0.5, 1e-12);
    CHECK_NEAR(baseFraction(8.1, 7.1), 0.909, 0.001);
    CHECK_NEAR(baseFraction(6.1, 7.1), 0.091, 0.001);
    CHECK(baseFraction(2, 7.1) < 0.001 && baseFraction(12, 7.1) > 0.999);
    const Indicator& btb = presets[4]; // bromothymol blue, pKa 7.1
    CHECK(std::string(btb.name) == "bromothymol-blue");
    CHECK(indicatorColor(btb, 4).g > indicatorColor(btb, 4).b);  // yellow acid
    CHECK(indicatorColor(btb, 10).b > indicatorColor(btb, 10).r); // blue base
    const PhRange range = transitionRange(btb);
    CHECK_NEAR(range.low, 6.1, 1e-12);
    CHECK_NEAR(range.high, 8.1, 1e-12);
    CHECK(inTransition(btb, 7.1) && !inTransition(btb, 10));
    // Sensitivity peaks at pKa with value ln(10)/4.
    CHECK_NEAR(fractionSensitivity(7.1, 7.1), std::log(10.0) / 4, 1e-12);
    CHECK(fractionSensitivity(5.1, 7.1) < fractionSensitivity(7.1, 7.1));
    CHECK(deltaEPerPh(btb, 7.1) > deltaEPerPh(btb, 4.0));
    // Universal indicator rainbow.
    CHECK(universalColor(0).r > universalColor(0).g);
    CHECK(universalColor(7).g > universalColor(7).r);   // neutral green
    CHECK(universalColor(14).b > universalColor(14).g); // violet
    CHECK(deltaE2000Srgb(universalColor(-5), universalColor(0)) == 0.0);
    // pH estimation round-trips.
    const PhEstimate est = estimatePhUniversal(universalColor(5.3));
    CHECK_NEAR(est.ph, 5.3, 0.15);
    CHECK(est.reliable);
    const PhEstimate est2 = estimatePh(btb, indicatorColor(btb, 7.6));
    CHECK_NEAR(est2.ph, 7.6, 0.1);
    CHECK(est2.reliable);
    // Off-gradient colour is flagged unreliable (pure saturated magenta
    // is not on the universal chart).
    CHECK(!estimatePhUniversal({1.0, 0.0, 1.0}).reliable);
    // Best indicator choice + suitability honesty.
    const IndicatorChoice neutral = bestIndicatorForPh(7.0);
    CHECK(std::string(neutral.indicator.name) == "bromothymol-blue");
    CHECK(neutral.suitable);
    const IndicatorChoice strongAcid = bestIndicatorForPh(1.0);
    CHECK(!strongAcid.suitable); // no preset reaches pH 1
    CHECK(std::string(bestIndicatorForPh(9.3).indicator.name) ==
          "phenolphthalein");
    // Titration sweep + endpoint sharpness near pKa.
    const auto sweep = titrationSweep(btb, 4, 10, 60);
    CHECK(sweep.size() == 61);
    const EndpointJump jump = sharpestEndpoint(btb, 4, 10);
    CHECK(jump.deltaE > 0);
    CHECK_NEAR(jump.atPh, 7.1, 0.3);
    CHECK(explainIndicator(btb, 7.1).find("bromothymol") !=
          std::string::npos);
}

int main() {
    testBio();
    testResponsive();
    testGem();
    testHolography();
    testIndicator();
    std::cout << "color14: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

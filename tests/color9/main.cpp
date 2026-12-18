// LUMEN color9 tests: vision, cvd, chart, optics, temporal.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color2/*.cpp
//        src/color9/*.cpp tests/color9/main.cpp
#include "lumen/color9/all.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::color;
namespace c9 = lumen::color9;
using namespace lumen::color9;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ------------------------------------------------------------- vision
static void testVision() {
    CHECK(regimeForLuminance(0.001) == AdaptationRegime::Scotopic);
    CHECK(regimeForLuminance(0.5) == AdaptationRegime::Mesopic);
    CHECK(regimeForLuminance(100) == AdaptationRegime::Photopic);
    CHECK(std::string(adaptationRegimeName(AdaptationRegime::Mesopic)) == "mesopic");
    CHECK_NEAR(photopicEfficiency(555), 1, 1e-12);
    CHECK_NEAR(scotopicEfficiency(507), 1, 1e-12);
    CHECK(scotopicEfficiency(450) > photopicEfficiency(450) * 3);
    CHECK(photopicEfficiency(650) > scotopicEfficiency(650));
    CHECK_NEAR(photopicEfficiency(200), 0, 1e-12);
    CHECK_NEAR(mesopicCoefficient(0.005), 0, 0.01);
    CHECK_NEAR(mesopicCoefficient(5), 1, 0.01);
    CHECK(mesopicCoefficient(0.1) > mesopicCoefficient(0.01));
    CHECK_NEAR(peakSensitivityNm(0.001), 507, 1);
    CHECK_NEAR(peakSensitivityNm(100), 555, 1);
    CHECK(peakSensitivityNm(0.1) > 507 && peakSensitivityNm(0.1) < 555);
    // Purkinje: blue gains, red loses as luminance falls.
    CHECK(purkinjeGain(450, 0.01) > 1.5);
    CHECK(purkinjeGain(650, 0.01) < 0.8);
    CHECK_NEAR(purkinjeGain(500, 1000), 1, 0.05);
    CHECK_NEAR(mesopicEfficiency(555, 1000), 1, 0.01);
    // Pupil / trolands.
    CHECK(pupilDiameterMm(0.01) > 6.0);
    CHECK(pupilDiameterMm(1000) < 3.5);
    CHECK(pupilDiameterMm(1) > pupilDiameterMm(100));
    CHECK(pupilDiameterMm(0.01, 70) < pupilDiameterMm(0.01, 20));
    CHECK(pupilDiameterMm(1e9) >= 2.0 && pupilDiameterMm(1e-9) <= 8.0);
    CHECK_NEAR(retinalIlluminanceTd(100, 2.0), 100 * 3.141592653589793, 1e-9);
    CHECK(trolandsForLuminance(100) > trolandsForLuminance(1));
    // Adaptation.
    CHECK_NEAR(darkAdaptationFraction(0), 0, 1e-12);
    CHECK(darkAdaptationFraction(5) > 0.3 && darkAdaptationFraction(5) < 0.6);
    CHECK(darkAdaptationFraction(40) > 0.95);
    CHECK(darkAdaptationFraction(10) > darkAdaptationFraction(2));
    CHECK_NEAR(darkAdaptationThresholdCdM2(0), 1e-2, 1e-9);
    CHECK(darkAdaptationThresholdCdM2(60) < 2e-6);
    CHECK(darkAdaptationGainStops(60) > 12);
    CHECK(lightAdaptationFraction(60) > 0.99);
    CHECK(lightAdaptationFraction(1) < lightAdaptationFraction(10));
    // Flicker fusion / CSF / acuity.
    CHECK(criticalFlickerFusionHz(100) > criticalFlickerFusionHz(1));
    CHECK(criticalFlickerFusionHz(100, 45) > criticalFlickerFusionHz(100, 0));
    CHECK(criticalFlickerFusionHz(100) > 35 && criticalFlickerFusionHz(100) < 70);
    CHECK(contrastSensitivity(6) > contrastSensitivity(0.5));
    CHECK(contrastSensitivity(6) > contrastSensitivity(40));
    CHECK(contrastSensitivity(6, 0.01) < contrastSensitivity(6, 100));
    const double peak = peakSensitivityCpd();
    CHECK(peak >= 3 && peak <= 12);
    CHECK(visualAcuityArcmin(100) < 1.2);
    CHECK(visualAcuityArcmin(0.001) > 5);
    // Thresholds / brightness.
    CHECK(weberFraction(0.001) > weberFraction(1));
    CHECK(weberFraction(1) > weberFraction(1000));
    CHECK_NEAR(weberFraction(10000), 0.015, 0.002);
    CHECK_NEAR(jndLuminanceStep(100), 100 * weberFraction(100), 1e-12);
    CHECK_NEAR(stevensBrightness(100, 100), 1, 1e-12);
    CHECK(stevensBrightness(10000, 100) > stevensBrightness(100, 100));
    CHECK(stevensBrightness(1, 0.01) < stevensBrightness(1, 100) * 1.5);
    // Afterimage / Broca-Sulzer.
    const Srgb after = afterimageColor(Srgb{1, 0, 0});
    CHECK(after.g > after.r && after.b > after.r); // red -> cyan-ish
    CHECK(deltaE2000Srgb(afterimageColor(Srgb{0.5, 0.5, 0.5}, 0),
                         Srgb::fromLinear({0.18, 0.18, 0.18})) < 0.01);
    CHECK(afterimageStrength(0, 1000) > afterimageStrength(0, 1));
    CHECK(afterimageStrength(30) < afterimageStrength(1));
    CHECK(brocaSulzerFactor(100) > 1.3);
    CHECK(brocaSulzerFactor(100) > brocaSulzerFactor(5));
    CHECK(brocaSulzerFactor(100) > brocaSulzerFactor(2000));
    CHECK(explainVision(0.5).find("mesopic") != std::string::npos);
}

// ------------------------------------------------------------- cvd
static void testCvd() {
    using lumen::color2::CvdType;
    const Srgb red{0.85, 0.15, 0.15}, green{0.15, 0.75, 0.2};
    CHECK(deltaE2000Srgb(daltonize(red, CvdType::Protanopia, 0), red) < 0.01);
    CHECK(daltonizeShift(red, CvdType::Protanopia) > 1.0);
    CHECK(daltonizeShift(Srgb{0.5, 0.5, 0.5}, CvdType::Deuteranopia) < 2.0);
    const auto batch = daltonizePalette({red, green}, CvdType::Deuteranopia);
    CHECK(batch.size() == 2);
    // Daltonized red/green should be more separable for a protanope
    // (the pair is already lightness-separable for a deuteranope).
    const auto simOrig = lumen::color2::simulateCvd(red, CvdType::Protanopia);
    const auto simOrigG = lumen::color2::simulateCvd(green, CvdType::Protanopia);
    const auto daltP = daltonizePalette({red, green}, CvdType::Protanopia);
    const auto simDalt = lumen::color2::simulateCvd(daltP[0], CvdType::Protanopia);
    const auto simDaltG = lumen::color2::simulateCvd(daltP[1], CvdType::Protanopia);
    CHECK(deltaE2000Srgb(simDalt, simDaltG) >
          deltaE2000Srgb(simOrig, simOrigG) + 5.0);
    CHECK(deltaE2000Srgb(lumen::color2::simulateCvd(batch[0], CvdType::Deuteranopia),
                         lumen::color2::simulateCvd(batch[1], CvdType::Deuteranopia)) > 15.0);
    // Audit.
    const std::vector<Srgb> palette{red, green, Srgb{0.15, 0.3, 0.9},
                                    Srgb{0.95, 0.85, 0.2}};
    const CvdAudit audit = auditPaletteCvd(palette, CvdType::Deuteranopia);
    CHECK(audit.pairs.size() == 6);
    CHECK(audit.pairs.front().retention <= audit.pairs.back().retention);
    CHECK(audit.meanRetention < 1.0);
    CHECK(audit.passFraction >= 0 && audit.passFraction <= 1);
    CHECK(!audit.explain.empty());
    CHECK(auditPaletteCvd({}, CvdType::Protanopia).pairs.empty());
    CHECK(auditPaletteAllCvd(palette).size() == 4);
    const auto sweep = severitySweep({red, green}, CvdType::Deuteranopia);
    CHECK(sweep.size() == 11);
    CHECK(sweep.front() > sweep.back());
    // Repair pushes a confusable pair apart in lightness.
    const CvdRepair repair =
        repairPaletteForCvd({Srgb{0.75, 0.3, 0.3}, Srgb{0.35, 0.62, 0.3}},
                            CvdType::Deuteranopia, 1.0, 8.0);
    CHECK(repair.after.worstDeltaSimulated >=
          repair.before.worstDeltaSimulated - 1e-9);
    CHECK(repair.after.passFraction == 1.0);
    CHECK(repair.colors.size() == 2);
    // Confusion geometry.
    CHECK_NEAR(copunctalPoint(CvdType::Protanopia).x, 0.747, 1e-9);
    const Xy c = copunctalPoint(CvdType::Deuteranopia);
    const Xy p{0.3, 0.4};
    const Xy a{c.x + 0.5 * (p.x - c.x), c.y + 0.5 * (p.y - c.y)};
    const Xy b{c.x + 0.8 * (p.x - c.x), c.y + 0.8 * (p.y - c.y)};
    CHECK(onSameConfusionLine(a, b, CvdType::Deuteranopia));
    CHECK(!onSameConfusionLine(Xy{0.7, 0.3}, Xy{0.15, 0.06},
                               CvdType::Deuteranopia, 0.5));
    CHECK(onSameConfusionLine(a, b, CvdType::Achromatopsia));
    const double ang = confusionLineAngleDeg(p, CvdType::Tritanopia);
    CHECK(ang >= 0 && ang < 180);
    // Ishihara plate: deterministic, has foreground, vanishes for deutan.
    const auto plate = makeIshiharaPlate(8, Srgb{0.8, 0.25, 0.2},
                                         Srgb{0.25, 0.65, 0.25}, 42, 800);
    const auto plate2 = makeIshiharaPlate(8, Srgb{0.8, 0.25, 0.2},
                                          Srgb{0.25, 0.65, 0.25}, 42, 800);
    CHECK(plate.dots.size() == 800);
    CHECK(plate.dots[0].color == plate2.dots[0].color);
    std::size_t fg = 0;
    for (const auto& d : plate.dots) if (d.foreground) ++fg;
    CHECK(fg > 50 && fg < 700);
    CHECK(plateVanishingScore(plate, CvdType::Deuteranopia) >
          plateVanishingScore(plate, CvdType::Tritanopia));
    CHECK(digitMaskRows(8).size() == 5);
    CHECK(digitMaskRows(8)[0] == "###");
    CHECK(digitMaskRows(-1)[0] == digitMaskRows(9)[0]);
    CHECK(explainCvd(CvdType::Tritanopia).find("copunctal") == std::string::npos);
    CHECK(!explainCvd(CvdType::Tritanopia).empty());
}

// ------------------------------------------------------------- chart
static void testChart() {
    const auto& chart = colorChecker24();
    CHECK(chart.size() == 24);
    CHECK(chartPatchReference("red").has_value());
    CHECK(!chartPatchReference("nope").has_value());
    const auto neutrals = neutralPatchIndices();
    CHECK(neutrals.size() == 6);
    for (std::size_t k = 1; k < neutrals.size(); ++k)
        CHECK(relativeLuminance(chart[neutrals[k]].reference) <
              relativeLuminance(chart[neutrals[k - 1]].reference));
    CHECK_NEAR(chartPatchCenter(0).x, 0.5 / 6, 1e-12);
    CHECK_NEAR(chartPatchCenter(23).y, 3.5 / 4, 1e-12);
    const auto img = renderChartImage(600, 400);
    CHECK(img.size() == 600u * 400u);
    CHECK(deltaE2000Srgb(img[350 * 600 + 50], chart[18].reference) < 0.01);
    // White balance: warm cast neutralised by grey-world.
    const std::vector<LinearRgb> warm{{0.4, 0.2, 0.1}, {0.4, 0.2, 0.1}};
    const auto gains = estimateWhiteBalance(warm);
    CHECK(gains.valid);
    CHECK_NEAR(gains.r, 0.5, 1e-12);
    CHECK_NEAR(gains.g, 1.0, 1e-12);
    CHECK_NEAR(gains.b, 2.0, 1e-12);
    const LinearRgb fixed = applyWhiteBalance(warm[0], gains);
    CHECK_NEAR(fixed.r, fixed.g, 1e-12);
    CHECK_NEAR(fixed.b, fixed.g, 1e-12);
    CHECK(gainWarmthRatio(gains) < 1.0); // gains compensate a warm illuminant
    CHECK(!estimateWhiteBalance({}).valid);
    const auto wp = estimateWhiteBalance({{0.1, 0.1, 0.1}, {0.8, 0.4, 0.2}},
                                         WhiteBalanceMethod::WhitePatch);
    CHECK_NEAR(wp.r, 0.5, 1e-12);
    const auto sog = estimateWhiteBalance(warm, WhiteBalanceMethod::ShadesOfGray, 6);
    CHECK_NEAR(sog.r, 0.5, 1e-9);
    CHECK(whiteBalanceMethodFromName("shades-of-grey") ==
          WhiteBalanceMethod::ShadesOfGray);
    CHECK(!whiteBalanceMethodFromName("nope").has_value());
    CHECK(std::string(whiteBalanceMethodName(WhiteBalanceMethod::GrayWorld)) ==
          "gray-world");
    const auto ng = gainsFromNeutral({0.2, 0.4, 0.8});
    CHECK_NEAR(ng.r, 2.0, 1e-12);
    CHECK_NEAR(ng.b, 0.5, 1e-12);
    const Srgb corrected = applyWhiteBalance(Srgb{0.8, 0.5, 0.3}, gains);
    CHECK(corrected.b > 0.3);
    // CCM fit recovers a known transform.
    std::vector<LinearRgb> ref, meas;
    for (const auto& p : chart) {
        const LinearRgb r = p.reference.toLinear();
        ref.push_back(r);
        meas.push_back({1.2 * r.r + 0.05 * r.g, 0.9 * r.g + 0.03 * r.b,
                        1.1 * r.b - 0.02 * r.r});
    }
    const auto ccm = fitColorCorrectionMatrix(meas, ref, 1e-9);
    CHECK(ccm.has_value());
    for (std::size_t i = 0; i < ref.size(); ++i) {
        const LinearRgb out = applyCcm(meas[i], *ccm);
        CHECK_NEAR(out.r, ref[i].r, 2e-3);
        CHECK_NEAR(out.g, ref[i].g, 2e-3);
        CHECK_NEAR(out.b, ref[i].b, 2e-3);
    }
    CHECK(ccmDeviationFromIdentity(*ccm) > 0.05);
    const auto ccmN = fitColorCorrectionMatrix(meas, ref, 1e-6, true);
    CHECK(ccmN.has_value());
    for (int row = 0; row < 3; ++row)
        CHECK_NEAR(ccmN->m[row][0] + ccmN->m[row][1] + ccmN->m[row][2], 1.0, 1e-9);
    CHECK(!fitColorCorrectionMatrix({{1, 0, 0}}, {{1, 0, 0}}).has_value());
    CHECK(deltaE2000Srgb(applyCcm(chart[14].reference, *ccm),
                         chart[14].reference) > 0.0);
    // Report: perfect chart grades excellent; shifted chart worse.
    std::vector<Srgb> perfect, shifted;
    for (const auto& p : chart) {
        perfect.push_back(p.reference);
        shifted.push_back(Srgb{std::min(1.0, p.reference.r * 1.15),
                               p.reference.g * 0.9, p.reference.b * 0.85});
    }
    const ChartReport good = evaluateChart(perfect);
    CHECK_NEAR(good.meanDeltaE, 0, 1e-9);
    CHECK(good.grade == "excellent");
    CHECK_NEAR(good.meanChromaRatio, 1, 1e-9);
    const ChartReport bad = evaluateChart(shifted);
    CHECK(bad.meanDeltaE > 1.0);
    CHECK(bad.maxDeltaE >= bad.meanDeltaE);
    CHECK(bad.patches.front().deltaE == bad.maxDeltaE);
    CHECK(!bad.worstPatch.empty());
    CHECK(evaluateChart({}).grade == "poor");
    CHECK(explainChart(bad).find("dE2000") != std::string::npos);
    // Exposure / skin.
    CHECK_NEAR(exposureOffsetStops(Srgb::fromLinear({0.36, 0.36, 0.36}),
                                   Srgb::fromLinear({0.18, 0.18, 0.18})),
               1.0, 0.02);
    CHECK(exposureOffsetStops(Srgb{0.2, 0.2, 0.2}, Srgb{0.8, 0.8, 0.8}) < 0);
    CHECK_NEAR(skinItaDeg(Lab{70, 10, 15}), 53.13, 0.1);
    CHECK(std::string(skinItaCategory(60)) == "very light");
    CHECK(std::string(skinItaCategory(45)) == "light");
    CHECK(std::string(skinItaCategory(0)) == "brown");
    CHECK(std::string(skinItaCategory(-40)) == "dark");
    CHECK_NEAR(labChroma(Lab{50, 3, 4}), 5, 1e-12);
    CHECK_NEAR(labHueDeg(Lab{50, 0, 1}), 90, 1e-9);
}

// ------------------------------------------------------------- optics
static void testOptics() {
    CHECK_NEAR(refractiveIndex(Glass::Bk7, 587.6), 1.5168, 0.001);
    CHECK_NEAR(refractiveIndex(Glass::FusedSilica, 587.6), 1.4584, 0.001);
    CHECK_NEAR(refractiveIndex(Glass::Sf10, 587.6), 1.7283, 0.002);
    CHECK(refractiveIndex(Glass::Bk7, 486.1) > refractiveIndex(Glass::Bk7, 656.3));
    CHECK(refractiveIndex(Glass::Water, 550) > 1.32 &&
          refractiveIndex(Glass::Water, 550) < 1.35);
    CHECK_NEAR(abbeNumber(Glass::Bk7), 64.2, 1.5);
    CHECK_NEAR(abbeNumber(Glass::Sf10), 28.5, 1.5);
    CHECK(abbeNumber(Glass::FusedSilica) > abbeNumber(Glass::Bk7));
    CHECK(dispersionPerNm(Glass::Bk7, 550) < 0);
    CHECK(std::abs(dispersionPerNm(Glass::Sf10, 550)) >
          std::abs(dispersionPerNm(Glass::Bk7, 550)));
    CHECK(glassFromName("SF10") == Glass::Sf10);
    CHECK(!glassFromName("diamond").has_value());
    CHECK(std::string(glassName(Glass::Bk7)) == "BK7");
    // Snell / critical / prism.
    CHECK_NEAR(*snellAngleDeg(1.0, 1.5, 45), 28.13, 0.05);
    CHECK(!snellAngleDeg(1.5, 1.0, 60).has_value());
    CHECK_NEAR(*criticalAngleDeg(1.5, 1.0), 41.81, 0.05);
    CHECK(!criticalAngleDeg(1.0, 1.5).has_value());
    const double nBk7 = refractiveIndex(Glass::Bk7, 550);
    const double minDev = prismMinimumDeviationDeg(nBk7, 60);
    CHECK_NEAR(minDev, 38.7, 0.4);
    const double inc = prismMinDeviationIncidenceDeg(nBk7, 60);
    CHECK_NEAR(*prismDeviationDeg(nBk7, 60, inc), minDev, 0.05);
    CHECK(*prismDeviationDeg(nBk7, 60, inc + 15) > minDev);
    const auto dispBk7 = prismAngularDispersionDeg(Glass::Bk7, 60, inc);
    const auto dispSf10 = prismAngularDispersionDeg(
        Glass::Sf10, 60, prismMinDeviationIncidenceDeg(
                             refractiveIndex(Glass::Sf10, 550), 60));
    CHECK(dispBk7.has_value() && *dispBk7 > 0.3);
    CHECK(dispSf10.has_value() && *dispSf10 > *dispBk7);
    // Lenses.
    CHECK_NEAR(lensmakerFocalMm(1.5, 100, -100), 100, 1e-9);
    CHECK_NEAR(lensmakerFocalMm(1.5, 50, 1e12), 100, 0.01); // plano-convex
    CHECK(focalAtWavelengthMm(Glass::Bk7, 100, 486.1) < 100);
    CHECK(focalAtWavelengthMm(Glass::Bk7, 100, 656.3) > 100);
    CHECK(chromaticFocalSpreadMm(Glass::Sf10, 100) >
          chromaticFocalSpreadMm(Glass::Bk7, 100));
    CHECK(chromaticFocalSpreadMm(Glass::Bk7, 100) > 0.5);
    CHECK_NEAR(airyRadiusUm(2.8, 550), 1.879, 0.01);
    CHECK(airyRadiusUm(8) > airyRadiusUm(2));
    CHECK_NEAR(diffractionCutoffCyclesPerMm(2.8, 550), 649, 5);
    const DepthOfField dof = depthOfFieldMm(50, 2.8, 2000);
    CHECK(dof.nearMm < 2000 && dof.farMm > 2000);
    CHECK(depthOfFieldMm(50, 8, 2000).totalMm > dof.totalMm);
    const double hyper = hyperfocalMm(50, 8);
    CHECK(std::isinf(depthOfFieldMm(50, 8, hyper + 1000).farMm));
    // Fibre / etendue.
    CHECK_NEAR(fiberNumericalAperture(1.48, 1.46), 0.2425, 0.001);
    CHECK_NEAR(fiberAcceptanceAngleDeg(1.48, 1.46), 14.03, 0.1);
    CHECK_NEAR(etendueMm2Sr(10, 0.5), 5, 1e-12);
    CHECK(etendueFromNaMm2Sr(10, 0.25) > 0);
    // Polarisation.
    CHECK_NEAR(degreeOfPolarization(stokesUnpolarized()), 0, 1e-12);
    CHECK_NEAR(degreeOfPolarization(stokesLinear(2, 30)), 1, 1e-12);
    CHECK_NEAR(polarizationAngleDeg(stokesLinear(1, 30)), 30, 1e-9);
    CHECK_NEAR(polarizationAngleDeg(stokesLinear(1, 150)), 150, 1e-9);
    CHECK_NEAR(ellipticityAngleDeg(stokesCircular(1, true)), 45, 1e-9);
    CHECK_NEAR(ellipticityAngleDeg(stokesCircular(1, false)), -45, 1e-9);
    CHECK(isPhysicalStokes(stokesLinear(1, 10)));
    CHECK(!isPhysicalStokes(Stokes{1, 2, 0, 0}));
    const Stokes throughPol = applyMueller(muellerPolarizer(0), stokesUnpolarized());
    CHECK_NEAR(throughPol.i, 0.5, 1e-12);
    CHECK_NEAR(degreeOfPolarization(throughPol), 1, 1e-12);
    const Stokes crossed = applyMueller(
        muellerPolarizer(90), applyMueller(muellerPolarizer(0), stokesUnpolarized()));
    CHECK_NEAR(crossed.i, 0, 1e-12);
    const Stokes rotated = applyMueller(muellerRotator(30), stokesLinear(1, 0));
    CHECK_NEAR(polarizationAngleDeg(rotated), 30, 1e-9);
    const Stokes circular = applyMueller(muellerRetarder(90, 0), stokesLinear(1, 45));
    CHECK_NEAR(std::abs(circular.v), 1, 1e-9); // quarter-wave: linear -> circular
    const Stokes depol = applyMueller(muellerDepolarizer(1), stokesLinear(1, 0));
    CHECK_NEAR(degreeOfPolarization(depol), 0, 1e-12);
    const Stokes ident = applyMueller(muellerIdentity(), stokesLinear(1, 20));
    CHECK_NEAR(ident.q, stokesLinear(1, 20).q, 1e-12);
    const MuellerMatrix combo =
        multiplyMueller(muellerPolarizer(45), muellerPolarizer(45));
    CHECK_NEAR(applyMueller(combo, stokesUnpolarized()).i, 0.5, 1e-12);
    CHECK_NEAR(malusIntensity(1, 0), 1, 1e-12);
    CHECK_NEAR(malusIntensity(1, 90), 0, 1e-12);
    CHECK_NEAR(malusIntensity(1, 90, 0.001), 0.001, 1e-12);
    CHECK_NEAR(malusIntensity(1, 45), 0.5, 1e-12);
    CHECK_NEAR(quarterWaveThicknessUm(0.01, 550), 13.75, 1e-9);
    CHECK_NEAR(halfWaveThicknessUm(0.01, 550), 27.5, 1e-9);
    CHECK_NEAR(waveplateRetardanceDeg(0.01, quarterWaveThicknessUm(0.01, 550), 550),
               90, 1e-9);
    CHECK(!explainOptics(Glass::Bk7).empty());
}

// ------------------------------------------------------------- temporal
static void testTemporal() {
    CHECK_NEAR(talbotPlateauLevel({0, 1, 0, 1}), 0.5, 1e-12);
    CHECK_NEAR(talbotPlateauLevel({}), 0, 1e-12);
    const Srgb avg = talbotPlateauColor({Srgb{0, 0, 0}, Srgb{1, 1, 1}});
    CHECK_NEAR(avg.r, 0.735, 0.005); // linear 0.5 encoded
    CHECK_NEAR(modulationDepth({0, 1}), 1, 1e-12);
    CHECK_NEAR(modulationDepth({0.5, 0.5}), 0, 1e-12);
    CHECK_NEAR(modulationDepth({0.25, 0.75}), 0.5, 1e-12);
    CHECK_NEAR(waveformDuty({1, 0, 0, 0}), 0.25, 1e-12);
    const auto wave = pwmWaveform(0.25, 100, 10000, 0.1);
    CHECK(wave.size() == 1000);
    CHECK_NEAR(talbotPlateauLevel(wave), 0.25, 0.01);
    CHECK_NEAR(waveformDuty(wave), 0.25, 0.01);
    CHECK_NEAR(pwmPerceivedLevel(0.3), 0.3, 1e-12);
    const Xy full{0.31, 0.33}, low{0.28, 0.30};
    CHECK_NEAR(pwmChromaticity(full, low, 1).x, full.x, 1e-12);
    CHECK_NEAR(pwmChromaticity(full, low, 0).x, low.x, 1e-12);
    CHECK(pwmChromaticity(full, low, 0.01).x < pwmChromaticity(full, low, 0.5).x);
    CHECK(pwmStepsAtFrequency(1000, 10) == 100000);
    CHECK_NEAR(pwmMaxFrequencyForSteps(256, 10), 390625, 1);
    CHECK(pwmMaxFrequencyForSteps(65536, 10) < pwmMaxFrequencyForSteps(256, 10));
    // FRC.
    const auto frc = frcFrameValues(0.5, 1, 4);
    CHECK(frc.size() == 4);
    CHECK_NEAR(frcPerceivedLevel(frc, 1), 0.5, 1e-12);
    const auto frc8 = frcFrameValues(0.1, 8, 4);
    CHECK_NEAR(frcPerceivedLevel(frc8, 8), 0.1, 0.002);
    CHECK_NEAR(frcPerceivedLevel(frcFrameValues(1, 8, 4), 8), 1, 1e-12);
    CHECK_NEAR(frcPerceivedLevel(frcFrameValues(0, 8, 4), 8), 0, 1e-12);
    CHECK_NEAR(frcEffectiveBits(6, 4), 8, 1e-12);
    CHECK_NEAR(frcEffectiveBits(8, 1), 8, 1e-12);
    // Colour wheel.
    const auto rgbw = colorWheel(WheelPreset::Rgbw);
    CHECK(rgbw.size() == 4);
    CHECK_NEAR(wheelSegmentDuty(rgbw, "white"), 0.25, 1e-12);
    CHECK_NEAR(wheelSegmentDuty(colorWheel(WheelPreset::Rgbrgb), "red"), 1.0 / 3, 1e-9);
    CHECK_NEAR(wheelSegmentDuty(rgbw, "magenta"), 0, 1e-12);
    CHECK_NEAR(wheelBrightnessGain(colorWheel(WheelPreset::Rgb)), 1, 1e-9);
    CHECK_NEAR(wheelBrightnessGain(rgbw), 1.5, 1e-9);
    CHECK(wheelBrightnessGain(colorWheel(WheelPreset::Rgbcyw)) > 1.5);
    CHECK_NEAR(sequentialFieldRateHz(colorWheel(WheelPreset::Rgb), 60), 180, 1e-9);
    CHECK_NEAR(colorBreakupArcmin(30, 180), 10, 1e-9);
    CHECK(std::string(colorBreakupBand(1)) == "invisible");
    CHECK(std::string(colorBreakupBand(10)) == "visible");
    CHECK(std::string(colorBreakupBand(30)) == "severe");
    CHECK(std::string(wheelPresetName(WheelPreset::Rgbw)) == "RGBW");
    // Persistence / motion.
    CHECK_NEAR(persistenceLevel(0, 0.005), 1, 1e-12);
    CHECK_NEAR(persistenceLevel(0.005, 0.005), std::exp(-1), 1e-12);
    CHECK(mprtMs(0.005) > 10 && mprtMs(0.005) < 12);
    CHECK_NEAR(motionBlurPx(600, 60), 10, 1e-9);
    CHECK(motionBlurPx(600, 60, 0.01) > motionBlurPx(600, 60));
    CHECK_NEAR(strobeFreezeBlurMm(10, 0.001), 10, 1e-9);
    // Aliasing / camera.
    CHECK_NEAR(beatFrequencyHz(120, 60), 0, 1e-12);
    CHECK_NEAR(beatFrequencyHz(1000, 60), 20, 1e-9);
    CHECK_NEAR(beatFrequencyHz(50, 60), 10, 1e-9);
    CHECK(shutterIntegratesPwm(1.0 / 60, 600));
    CHECK(!shutterIntegratesPwm(1.0 / 60, 500));
    const auto shutters = bandingFreeShutters(600, 1.0 / 60, 4);
    CHECK(shutters.size() == 4);
    CHECK_NEAR(shutters[0], 1.0 / 60, 1e-9);
    for (double s : shutters) CHECK(shutterIntegratesPwm(s, 600));
    CHECK(shutters[1] < shutters[0]);
    CHECK_NEAR(rollingShutterBands(1000, 0.02), 20, 1e-9);
    CHECK(!explainTemporal(1000, 0.5).empty());
}

int main() {
    testVision();
    testCvd();
    testChart();
    testOptics();
    testTemporal();
    std::cout << "color9: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

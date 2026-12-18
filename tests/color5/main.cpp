// LUMEN color5 tests: adaptation, difference, transfer, emitter_opt, measure.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color2/*.cpp
//        src/color5/*.cpp tests/color5/main.cpp -o /tmp/color5_tests
#include "lumen/color5/all.hpp"

#include "lumen/color/temperature.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::color;
namespace c5 = lumen::color5;
using namespace lumen::color5;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ------------------------------------------------------------- adaptation
static void testAdaptation() {
    const Xyz d65 = whiteXyz(WhitePoint::D65);
    const Xyz d50 = whiteXyz(WhitePoint::D50);
    for (CatModel m : {CatModel::XyzScaling, CatModel::VonKriesHpe,
                       CatModel::Bradford, CatModel::Cat02, CatModel::Cat16}) {
        const Xyz adapted = adaptColor(d65, d65, d50, m, 1.0);
        CHECK_NEAR(adapted.x, d50.x, 1e-9);
        CHECK_NEAR(adapted.y, d50.y, 1e-9);
        CHECK_NEAR(adapted.z, d50.z, 1e-9);
        // Degree 0 is identity; same-white adaptation is identity.
        const Xyz c{0.2, 0.3, 0.1};
        const Xyz id = adaptColor(c, d65, d50, m, 0.0);
        CHECK_NEAR(id.x, c.x, 1e-9);
        const Xyz same = adaptColor(c, d65, d65, m, 1.0);
        CHECK_NEAR(same.z, c.z, 1e-9);
        // Round trip.
        const Xyz back = adaptColor(adaptColor(c, d65, d50, m), d50, d65, m);
        CHECK_NEAR(back.x, c.x, 1e-9);
        CHECK_NEAR(back.y, c.y, 1e-9);
    }
    // Bradford model agrees with the core Bradford implementation.
    const Xyz c{0.25, 0.4, 0.05};
    const Xyz viaCat = adaptColor(c, WhitePoint::D65, WhitePoint::A,
                                  CatModel::Bradford);
    const Xyz viaCore = adaptBradford(c, WhitePoint::D65, WhitePoint::A);
    CHECK_NEAR(viaCat.x, viaCore.x, 1e-6);
    CHECK_NEAR(viaCat.z, viaCore.z, 1e-6);
    // Degenerate whites -> identity, no NaNs.
    const Xyz deg = adaptColor(c, Xyz{0, 0, 0}, d50);
    CHECK_NEAR(deg.x, c.x, 1e-12);
    CHECK(catModelFromName("CAT16") == CatModel::Cat16);
    CHECK(catModelFromName("von kries") == CatModel::VonKriesHpe);
    CHECK(!catModelFromName("nope").has_value());
    CHECK(std::string(catModelName(CatModel::Cat02)) == "CAT02");
    // Partial degree lands between source and destination whites.
    const Xyz half = adaptColor(d65, d65, d50, CatModel::Cat16, 0.5);
    CHECK(half.z > d50.z && half.z < d65.z);
    // adaptSrgb keeps white roughly white after clamping.
    const Srgb w = adaptSrgb({1, 1, 1}, WhitePoint::D65, WhitePoint::D50);
    CHECK(w.r > 0.9 && w.g > 0.9 && w.b > 0.8);

    // Degree of adaptation: rises with luminance, surround ordering.
    CHECK(degreeOfAdaptation(1000) > 0.99);
    CHECK(degreeOfAdaptation(0) < degreeOfAdaptation(100));
    CHECK(degreeOfAdaptation(100, Surround::Dark) <
          degreeOfAdaptation(100, Surround::Average));
    CHECK(degreeOfAdaptation(-5) >= 0 && degreeOfAdaptation(1e9) <= 1);

    // Mixed illuminants: same + same = same; warm+cool lands between.
    const Xy warm = planckianXy(3200), cool = planckianXy(6500);
    const auto sameMix = mixIlluminants(warm, warm, 0.5);
    CHECK(sameMix.valid);
    CHECK_NEAR(sameMix.xy.x, warm.x, 1e-9);
    CHECK_NEAR(sameMix.kelvin, 3200, 60);
    const auto mix = mixIlluminants(warm, cool, 0.5);
    CHECK(mix.valid && mix.kelvin > 3200 && mix.kelvin < 6500);
    CHECK(std::abs(mix.duv) < 0.01);
    CHECK_NEAR(mixIlluminants(warm, cool, 0.0).kelvin, 3200, 60);
    CHECK_NEAR(mixIlluminants(warm, cool, 1.0).kelvin, 6500, 120);
    // Brighter B pulls the mix toward B.
    CHECK(mixIlluminants(warm, cool, 0.5, 4.0).kelvin > mix.kelvin);
    CHECK(!mixIlluminants({0, 0}, cool, 0.5).valid);

    // Illuminant estimation + white balance neutralises a warm cast.
    std::vector<Srgb> warmPixels(64, Srgb{0.8, 0.6, 0.4});
    const LinearRgb illum = estimateIlluminant(warmPixels,
                                               IlluminantEstimator::GrayWorld);
    CHECK_NEAR(illum.r, 1.0, 1e-9);
    CHECK(illum.b < illum.g && illum.g < illum.r);
    const Srgb neutral = applyWhiteBalance({0.8, 0.6, 0.4},
                                           whiteBalanceGains(illum));
    CHECK_NEAR(neutral.r, neutral.g, 1e-6);
    CHECK_NEAR(neutral.g, neutral.b, 1e-6);
    // Boost-only gains: smallest gain is 1, none below.
    const LinearRgb boost = whiteBalanceGains(illum, false);
    CHECK_NEAR(boost.r, 1.0, 1e-9);
    CHECK(boost.g > 1 && boost.b > boost.g);
    // Shades of gray with p=1 equals gray world.
    const LinearRgb shades1 = estimateIlluminant(
        warmPixels, IlluminantEstimator::ShadesOfGray, 1.0);
    CHECK_NEAR(shades1.g, illum.g, 1e-9);
    // Robust white patch ignores a single hot pixel.
    std::vector<Srgb> scene(100, Srgb{0.5, 0.5, 0.5});
    scene[0] = {1, 0, 0};
    const LinearRgb wp = estimateIlluminant(scene, IlluminantEstimator::WhitePatch);
    CHECK_NEAR(wp.r, wp.g, 1e-9);
    CHECK(estimateIlluminant({}) == LinearRgb({1, 1, 1}));
    CHECK(estimateIlluminant({{0, 0, 0}}) == LinearRgb({1, 1, 1}));
    CHECK(std::string(illuminantEstimatorName(IlluminantEstimator::GrayWorld)) ==
          "gray world");
}

// ------------------------------------------------------------- difference
static void testDifference() {
    const Lab ref{50, 2.6772, -79.7751}, sample{50, 0, -82.7485};
    // Sharma et al. CIEDE2000 reference pair #1.
    CHECK_NEAR(deltaE2000Weighted(ref, sample), 2.0425, 1e-3);
    CHECK_NEAR(deltaE2000Weighted(ref, sample), deltaE2000(ref, sample), 1e-9);
    CHECK_NEAR(deltaE(ref, sample, DeltaEMetric::Ciede2000), 2.0425, 1e-3);
    // kL=2 shrinks a pure-lightness difference.
    const Lab dark{40, 0, 0}, light{60, 0, 0};
    CHECK(deltaE2000Weighted(dark, light, 2.0) <
          deltaE2000Weighted(dark, light, 1.0));
    CHECK_NEAR(deltaE(dark, light, DeltaEMetric::Ciede2000Textiles),
               deltaE2000Weighted(dark, light, 2.0), 1e-12);

    // CMC: identity, l weighting, asymmetry.
    CHECK_NEAR(deltaECmc(ref, ref), 0, 1e-12);
    CHECK(deltaECmc(dark, light, 2, 1) < deltaECmc(dark, light, 1, 1));
    const Lab a{60, 30, 10}, b{55, 20, 25};
    CHECK(std::abs(deltaECmc(a, b) - deltaECmc(b, a)) > 1e-6);
    CHECK(deltaE(a, b, DeltaEMetric::Cmc21) < deltaE(a, b, DeltaEMetric::Cmc11));
    // CMC dark-reference SL branch (L < 16).
    CHECK(deltaECmc({10, 0, 0}, {12, 0, 0}, 1, 1) > 0);

    // Weighted LCh with unit weights equals CIE76.
    CHECK_NEAR(deltaEWeightedLch(a, b), deltaE76(a, b), 1e-9);
    CHECK(deltaEWeightedLch(a, b, 0, 1, 1) < deltaEWeightedLch(a, b));

    // Metric dispatch + names.
    CHECK_NEAR(deltaE(a, b, DeltaEMetric::Cie76), deltaE76(a, b), 1e-12);
    CHECK_NEAR(deltaE(a, b, DeltaEMetric::Cie94GraphicArts),
               deltaE94(a, b, true), 1e-12);
    CHECK_NEAR(deltaE(a, b, DeltaEMetric::Cie94Textiles),
               deltaE94(a, b, false), 1e-12);
    CHECK(deltaE(Srgb{1, 0, 0}, Srgb{0, 0, 1}, DeltaEMetric::OkLab) > 10);
    CHECK_NEAR(deltaE(Srgb{0.5, 0.5, 0.5}, Srgb{0.5, 0.5, 0.5},
                      DeltaEMetric::OkLab), 0, 1e-9);
    CHECK(deltaEMetricFromName("cmc(1:1)") == DeltaEMetric::Cmc11);
    CHECK(deltaEMetricFromName("CIEDE2000 textiles") ==
          DeltaEMetric::Ciede2000Textiles);
    CHECK(!deltaEMetricFromName("banana").has_value());
    CHECK(std::string(deltaEMetricName(DeltaEMetric::Cmc21)) == "CMC(2:1)");

    // Tolerances / grades / labels.
    CHECK(toleranceVerdict(0.5, {}) == ToleranceVerdict::Pass);
    CHECK(toleranceVerdict(1.5, {}) == ToleranceVerdict::Warn);
    CHECK(toleranceVerdict(3.0, {}) == ToleranceVerdict::Fail);
    CHECK(std::string(toleranceVerdictName(ToleranceVerdict::Warn)) == "warn");
    CHECK(deltaEGrade(0.2) == 'A' && deltaEGrade(0.8) == 'B' &&
          deltaEGrade(1.5) == 'C' && deltaEGrade(3) == 'D' &&
          deltaEGrade(5) == 'E' && deltaEGrade(9) == 'F');
    CHECK_NEAR(jndCount(2.3), 1.0, 1e-9);
    CHECK(perceptibility(0.5) == Perceptibility::Imperceptible);
    CHECK(perceptibility(8) == Perceptibility::Different);
    CHECK(std::string(perceptibilityName(Perceptibility::Close)) == "close");

    // Batch stats.
    const DeltaEStats st = deltaEStats({0.5, 1.0, 1.5, 4.0}, 1.0);
    CHECK(st.count == 4);
    CHECK_NEAR(st.mean, 1.75, 1e-9);
    CHECK_NEAR(st.median, 1.25, 1e-9);
    CHECK_NEAR(st.max, 4.0, 1e-9);
    CHECK_NEAR(st.fractionWithin, 0.5, 1e-9);
    CHECK(deltaEStats({}).count == 0);
    const std::vector<Srgb> pal{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    CHECK_NEAR(comparePalettes(pal, pal).mean, 0, 1e-12);
    CHECK(comparePalettes(pal, {{1, 0, 0}}).count == 1);

    const auto near = nearestByMetric({0.9, 0.1, 0.1}, pal);
    CHECK(near && near->index == 0 && near->deltaE > 0);
    CHECK(!nearestByMetric({0, 0, 0}, {}).has_value());

    const auto matrix = pairwiseDeltaE(pal);
    CHECK(matrix.size() == 3 && matrix[0][0] == 0);
    CHECK_NEAR(matrix[0][1], matrix[1][0], 1e-9);
    CHECK(minPairwiseDeltaE(pal) > 20);
    CHECK(std::isinf(minPairwiseDeltaE({{1, 0, 0}})));
    CHECK(countDistinguishable({{1, 0, 0}, {1, 0, 0}, {0, 0, 1}}, 5) == 2);
    CHECK(countDistinguishable(pal, 0.1) == 3);
}

// --------------------------------------------------------------- transfer
static void testTransfer() {
    const TransferCurve curves[] = {
        TransferCurve::Linear, TransferCurve::Gamma18, TransferCurve::Gamma22,
        TransferCurve::Gamma24, TransferCurve::Bt1886, TransferCurve::Lstar,
        TransferCurve::LogGeneric, TransferCurve::LogC, TransferCurve::SLog3,
        TransferCurve::VLog};
    for (TransferCurve c : curves) {
        for (double x : {0.0, 0.01, 0.18, 0.5, 1.0}) {
            const double rt = transferDecode(c, transferEncode(c, x));
            CHECK_NEAR(rt, x, 1e-6);
        }
        // Monotonic increasing.
        CHECK(transferEncode(c, 0.1) < transferEncode(c, 0.5));
        CHECK(transferEncode(c, 0.5) < transferEncode(c, 1.0));
    }
    // Known anchors: 18% grey in log encodings.
    CHECK_NEAR(transferEncode(TransferCurve::LogC, 0.18), 0.391, 0.002);
    CHECK_NEAR(transferEncode(TransferCurve::SLog3, 0.18), 420.0 / 1023.0, 0.002);
    CHECK_NEAR(transferEncode(TransferCurve::VLog, 0.18), 0.423, 0.003);
    CHECK_NEAR(transferEncode(TransferCurve::Gamma22, 0.25),
               std::pow(0.25, 1.0 / 2.2), 1e-12);
    CHECK_NEAR(transferEncode(TransferCurve::Lstar, 1.0), 1.0, 1e-9);
    CHECK_NEAR(transferEncode(TransferCurve::Lstar, 0.18), 0.496, 0.01);
    // HDR headroom: log curves keep rising above 1.0 linear.
    CHECK(transferEncode(TransferCurve::LogC, 8.0) >
          transferEncode(TransferCurve::LogC, 1.0));
    CHECK_NEAR(transferDecode(TransferCurve::LogC,
                              transferEncode(TransferCurve::LogC, 8.0)),
               8.0, 1e-6);
    // BT.1886 with black offset lifts blacks, white stays 1.
    CHECK(bt1886Decode(0.0, 1.0, 0.01) > 0);
    CHECK_NEAR(bt1886Decode(1.0, 1.0, 0.01), 1.0, 1e-9);
    CHECK_NEAR(bt1886Encode(bt1886Decode(0.4, 100.0, 0.1), 100.0, 0.1), 0.4, 1e-9);
    // Colour round trip.
    const LinearRgb lin{0.2, 0.4, 0.8};
    const LinearRgb rt = transferDecodeColor(
        TransferCurve::SLog3, transferEncodeColor(TransferCurve::SLog3, lin));
    CHECK_NEAR(rt.g, 0.4, 1e-9);
    CHECK(transferCurveFromName("s-log3") == TransferCurve::SLog3);
    CHECK(transferCurveFromName("BT.1886") == TransferCurve::Bt1886);
    CHECK(!transferCurveFromName("???").has_value());
    CHECK(std::string(transferCurveName(TransferCurve::Lstar)) == "CIE L*");

    // Exposure maths.
    CHECK_NEAR(stopsToMultiplier(3), 8, 1e-12);
    CHECK_NEAR(multiplierToStops(0.25), -2, 1e-12);
    CHECK(std::isinf(multiplierToStops(0)));
    CHECK_NEAR(applyExposureStops({0.1, 0.2, 0.3}, 1).g, 0.4, 1e-12);
    CHECK_NEAR(exposureValue(2.8, 1.0 / 125), 9.94, 0.02);
    CHECK_NEAR(exposureValue(2.8, 1.0 / 125, 400),
               exposureValue(2.8, 1.0 / 125, 100) - 2, 1e-9);
    CHECK(std::isnan(exposureValue(0, 1)));
    CHECK_NEAR(ndStops(0.25), 2, 1e-12);
    CHECK_NEAR(ndTransmittance(3), 0.125, 1e-12);
    CHECK_NEAR(dynamicRangeStops(1000, 1), 9.97, 0.01);
    CHECK(dynamicRangeStops(1, 1000) == 0);

    // Soft clip.
    CHECK_NEAR(softClip(0.5, 0.8), 0.5, 1e-12);
    CHECK(softClip(2.0, 0.8) < 1.0 && softClip(2.0, 0.8) > 0.8);
    CHECK(softClip(100.0, 0.8) <= 1.0);
    CHECK(softClip(0.9, 0.8) < softClip(1.5, 0.8));
    CHECK_NEAR(softClipColor({0.5, 2, 0.5}).r, 0.5, 1e-12);

    // Quantisation / banding.
    CHECK_NEAR(ditherAmplitude(8), 0.5 / 255.0, 1e-12);
    CHECK(codeStepsPerStop(TransferCurve::Gamma22, 0.18, 8) > 32);
    CHECK(bandingRisk(TransferCurve::Gamma22, 0.18, 8) == BandingRisk::Low);
    CHECK(bandingRisk(TransferCurve::Linear, 0.001, 8) == BandingRisk::High);
    CHECK(codeStepsPerStop(TransferCurve::LogC, 0.18, 10) >
          codeStepsPerStop(TransferCurve::LogC, 0.18, 8));
    CHECK(std::string(bandingRiskName(BandingRisk::Medium)) == "medium");
}

// ------------------------------------------------------------ emitter_opt
static EmitterSet testSet() {
    EmitterSet set;
    set.emitters.push_back({"R", {0.64, 0.33, 0.03}, 1.0, 10.0});
    set.emitters.push_back({"G", {0.30, 0.60, 0.10}, 0.8, 8.0});
    set.emitters.push_back({"B", {0.15, 0.06, 0.79}, 1.0, 12.0});
    return set;
}

static void testEmitterOpt() {
    const EmitterSet set = testSet();
    const std::vector<double> full{1, 1, 1}; // 30 W
    const auto within = applyPowerBudget(set, full, 40);
    CHECK(!within.limited && within.scale == 1);
    const auto limited = applyPowerBudget(set, full, 15);
    CHECK(limited.limited);
    CHECK_NEAR(limited.scale, 0.5, 1e-9);
    CHECK_NEAR(limited.wattsAfter, 15, 1e-9);
    CHECK_NEAR(limited.drives[0], 0.5, 1e-9);
    CHECK(!applyPowerBudget(set, full, 0).limited); // unlimited

    CHECK_NEAR(thermalDerate(1.0, 25), 1.0, 1e-12);
    CHECK_NEAR(thermalDerate(1.0, 90), 0.3, 1e-12);
    CHECK_NEAR(thermalDerate(1.0, 75), 0.65, 1e-9);
    CHECK_NEAR(thermalDerate(1.0, 200), 0.3, 1e-12);
    const auto caps = deratedMaxDrives(set, 90);
    CHECK_NEAR(caps[1], 0.8 * 0.3, 1e-9);
    // Rescale preserves ratios; clip does not.
    const auto rescaled = clampDrivesToCaps({1, 0.5, 0.25}, {0.5, 1, 1}, true);
    CHECK_NEAR(rescaled[0], 0.5, 1e-9);
    CHECK_NEAR(rescaled[1], 0.25, 1e-9);
    const auto clipped = clampDrivesToCaps({1, 0.5, 0.25}, {0.5, 1, 1}, false);
    CHECK_NEAR(clipped[1], 0.5, 1e-9);

    CHECK(efficacyProxy(set, full) > 0);
    CHECK(efficacyProxy(set, {0, 0, 0}) == 0);
    const double y = set.combined(full).y;
    CHECK_NEAR(scaleForTargetY(set, full, y / 2), 0.5, 1e-9);
    CHECK(scaleForTargetY(set, {0, 0, 0}, 1) == 0);

    // Temporal dithering: average tracks a fractional code.
    TemporalDitherer dither(8);
    std::set<int> codes;
    for (int i = 0; i < 1000; ++i) codes.insert(dither.next(100.4 / 255.0));
    CHECK(codes == std::set<int>({100, 101}));
    CHECK_NEAR(dither.achievedAverage(), 100.4 / 255.0, 0.001);
    const auto seq = temporalDitherSequence(0.5, 16, 8);
    CHECK(seq.size() == 16);
    for (int code : seq) CHECK(code == 127 || code == 128);
    CHECK(temporalDitherSequence(1.0, 4, 8) == std::vector<int>({255, 255, 255, 255}));
    CHECK(temporalDitherSequence(0.0, 4, 8) == std::vector<int>({0, 0, 0, 0}));
    // Different phases desynchronise fixtures.
    CHECK(temporalDitherSequence(100.4 / 255.0, 32, 8, 0.0) !=
          temporalDitherSequence(100.4 / 255.0, 32, 8, 0.5));
    CHECK(ditherPhaseForFixture(0) == 0);
    CHECK(ditherPhaseForFixture(1) > 0 && ditherPhaseForFixture(1) < 1);
    CHECK(ditherPhaseForFixture(2) != ditherPhaseForFixture(3));

    // PWM quantisation + min pulse.
    CHECK_NEAR(pwmDuty(0.5, 8), 128.0 / 255.0, 1e-9);
    CHECK_NEAR(pwmDuty(0.001, 12, 0.01, MinPulsePolicy::BumpToMin), 0.01, 1e-12);
    CHECK_NEAR(pwmDuty(0.001, 12, 0.01, MinPulsePolicy::DropToZero), 0.0, 1e-12);
    CHECK_NEAR(pwmDuty(0, 12, 0.01), 0.0, 1e-12); // off stays off

    // Dimmer laws.
    for (DimmerLaw law : {DimmerLaw::Linear, DimmerLaw::Square, DimmerLaw::Cube,
                          DimmerLaw::Logarithmic, DimmerLaw::SCurve,
                          DimmerLaw::Exponential}) {
        CHECK_NEAR(dimmerLawDrive(0, law), 0, 1e-12);
        CHECK_NEAR(dimmerLawDrive(1, law), 1, 1e-9);
        CHECK(dimmerLawDrive(0.25, law) < dimmerLawDrive(0.75, law));
        CHECK_NEAR(inverseDimmerLawDrive(dimmerLawDrive(0.37, law), law), 0.37,
                   1e-6);
    }
    CHECK(dimmerLawDrive(0.5, DimmerLaw::Square) <
          dimmerLawDrive(0.5, DimmerLaw::Linear));
    CHECK(dimmerLawDrive(0.5, DimmerLaw::Logarithmic) >
          dimmerLawDrive(0.5, DimmerLaw::Linear));
    // Deadband + floor.
    CHECK(dimmerLawDrive(0.05, DimmerLaw::Linear, 0.1, 0.1) == 0);
    CHECK(dimmerLawDrive(0.11, DimmerLaw::Linear, 0.1, 0.1) >= 0.1);
    CHECK_NEAR(inverseDimmerLawDrive(
                   dimmerLawDrive(0.6, DimmerLaw::Square, 0.1, 0.1),
                   DimmerLaw::Square, 0.1, 0.1),
               0.6, 1e-6);
    CHECK(dimmerLawFromName("s-curve") == DimmerLaw::SCurve);
    CHECK(!dimmerLawFromName("banana").has_value());
    CHECK(std::string(dimmerLawName(DimmerLaw::Cube)) == "cube");

    // Slew + smoothing.
    CHECK_NEAR(slewLimit(0, 1, 2.0, 0.1), 0.2, 1e-12);
    CHECK_NEAR(slewLimit(0.9, 1, 2.0, 0.1), 1.0, 1e-12);
    CHECK_NEAR(slewLimit(0, 1, 0, 0.1), 0.0, 1e-12);
    DriveSmoother smoother(0.1);
    CHECK(smoother.update(1.0, 0.0) == 0);
    double v = 0;
    for (int i = 0; i < 200; ++i) v = smoother.update(1.0, 0.01);
    CHECK(v > 0.999 && smoother.settled(1.0, 0.01));
    DriveSmoother instant(0.0);
    CHECK(instant.update(0.7, 0.01) == 0.7);
    MultiDriveSmoother multi(3, 0.0);
    CHECK(multi.update({0.1, 0.2, 0.3}, 0.01) ==
          std::vector<double>({0.1, 0.2, 0.3}));
    multi.reset(0.5);
    CHECK(multi.values()[1] == 0.5);

    // Quantisation report.
    const QuantizationReport q = quantizationReport({0, 0.5, 1, 1.2}, 8);
    CHECK(q.clipped == 1);
    CHECK_NEAR(q.maxAbsError, 0.5 / 255.0, 1e-9);
    CHECK(q.rmsError > 0 && q.rmsError <= q.maxAbsError);
    CHECK(quantizationReport({}, 8).maxAbsError == 0);
}

// ---------------------------------------------------------------- measure
static void testMeasure() {
    const std::vector<Xyz> vals{{0.2, 0.3, 0.1}, {0.4, 0.5, 0.3}, {0.3, 0.4, 0.2}};
    const Xyz avg = averageXyz(vals);
    CHECK_NEAR(avg.x, 0.3, 1e-9);
    CHECK_NEAR(medianXyz(vals).y, 0.4, 1e-9);
    CHECK_NEAR(weightedAverageXyz(vals, {1, 0, 0}).x, 0.2, 1e-9);
    CHECK_NEAR(weightedAverageXyz(vals, {0, 0, 0}).x, 0.3, 1e-9);
    CHECK(averageXyz({}).isBlack());

    std::vector<XyzSample> samples;
    for (int i = 0; i < 9; ++i)
        samples.push_back({{0.30, 0.32, 0.28}, i * 60.0, "s"});
    samples.push_back({{0.9, 0.1, 0.9}, 540.0, "outlier"});
    const SampleStats stats = sampleStats(samples);
    CHECK(stats.count == 10);
    CHECK(stats.maxY == 0.32 && stats.minY == 0.1);
    CHECK(stats.stdDev.y > 0);
    CHECK(sampleStats({}).count == 0);

    const auto cleaned = rejectOutliers(samples);
    CHECK(cleaned.size() == 9);
    for (const auto& s : cleaned) CHECK(s.label != "outlier");
    CHECK(rejectOutliers({{vals[0], 0, "a"}}).size() == 1);

    const Repeatability rep = repeatability(cleaned);
    CHECK(!rep.empty && rep.meanDeltaE < 1e-9 && rep.maxDeltaE < 1e-9);
    CHECK(repeatability({}).empty);
    CHECK(repeatability(samples).maxDeltaE > 5);

    // Drift: Y grows 10% over one hour.
    std::vector<XyzSample> drift;
    for (int i = 0; i <= 4; ++i)
        drift.push_back({{0.3, 0.30 * (1 + 0.025 * i), 0.28}, i * 900.0, "d"});
    const DriftReport dr = driftReport(drift);
    CHECK(dr.valid);
    CHECK_NEAR(dr.hours, 1.0, 1e-9);
    CHECK_NEAR(dr.slopeYPerHour, 0.03, 1e-6);
    CHECK_NEAR(dr.yChangePercent, 10.0, 1e-6);
    CHECK(dr.deltaEFirstLast > 0);
    CHECK(!driftReport({{vals[0], 0, "x"}}).valid);
    CHECK(!driftReport({{vals[0], 5, "x"}, {vals[1], 5, "y"}}).valid);

    // Monte-Carlo uncertainty: zero sigma -> zero; deterministic; grows.
    const Xyz target{0.3, 0.32, 0.28};
    CHECK_NEAR(monteCarloDeltaE(target, {0, 0, 0}, 100).meanDeltaE, 0, 1e-12);
    const auto mc1 = monteCarloDeltaE(target, {0.005, 0.005, 0.005}, 500, 7);
    const auto mc2 = monteCarloDeltaE(target, {0.005, 0.005, 0.005}, 500, 7);
    CHECK(mc1.meanDeltaE == mc2.meanDeltaE && mc1.trials == 500);
    CHECK(mc1.meanDeltaE > 0 && mc1.p95DeltaE >= mc1.meanDeltaE);
    CHECK(monteCarloDeltaE(target, {0.02, 0.02, 0.02}, 500, 7).meanDeltaE >
          mc1.meanDeltaE);
    CHECK(monteCarloDeltaE(target, {0.01, 0.01, 0.01}, 0).trials == 0);

    // Tolerance ellipsoid.
    const XyzTolerance tol{target, {0.01, 0.02, 0.01}};
    CHECK(withinTolerance(target, tol));
    CHECK_NEAR(toleranceDistance({0.31, 0.32, 0.28}, tol), 1.0, 1e-9);
    CHECK(!withinTolerance({0.35, 0.32, 0.28}, tol));

    // Ranking + session analysis/reports.
    const auto ranked = rankByDeltaE(samples, target);
    CHECK(ranked.size() == samples.size());
    CHECK(samples[ranked.front()].label != "outlier");
    CHECK(samples[ranked.back()].label == "outlier");

    MeasurementSession session;
    session.name = "rig A";
    session.target = target;
    session.toleranceDeltaE = 1.0;
    session.samples = cleaned;
    const SessionReport report = analyzeSession(session);
    CHECK(report.pass);
    CHECK_NEAR(report.fractionWithinTolerance, 1.0, 1e-12);
    session.samples = samples; // includes the outlier
    CHECK(!analyzeSession(session).pass);
    const std::string csv = sessionToCsv(session);
    CHECK(csv.rfind("label,time_sec,x,y,z", 0) == 0);
    CHECK(csv.find("outlier") != std::string::npos);
    const std::string text = sessionReportText(session);
    CHECK(text.find("rig A") != std::string::npos);
    CHECK(text.find("FAIL") != std::string::npos);
    CHECK(!analyzeSession(MeasurementSession{}).pass);
}

int main() {
    testAdaptation();
    testDifference();
    testTransfer();
    testEmitterOpt();
    testMeasure();
    std::cout << "color5: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

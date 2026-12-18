// LUMEN led10 tests: HDR tone/ABL/quantisation, aging/lifetime,
// outdoor solar/trespass. Self-contained harness (no gtest), same style
// as tests/led9.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led10/*.cpp
//        tests/led10/main.cpp -o /tmp/led10_tests
#include "lumen/led10/led10.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led10;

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
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

// ------------------------------------------------------------------- HDR
static void testTransfer() {
    CHECK_NEAR(pqEotfNits(0.0), 0.0, 1e-12);
    CHECK_NEAR(pqEotfNits(1.0), 10000.0, 1e-6);
    CHECK_NEAR(pqEotfNits(0.5), 92.2457, 0.01);       // ST 2084 table value
    CHECK_NEAR(pqEotfNits(0.75), 983.378, 0.05);
    CHECK(pqEotfNits(0.25) < pqEotfNits(0.5));
    CHECK_NEAR(pqEotfNits(2.0), 10000.0, 1e-6);       // clamped
    CHECK(pqEotfNits(kNaN) == 0.0);
    for (double nits : {0.1, 1.0, 100.0, 1000.0, 4000.0, 10000.0})
        CHECK_NEAR(pqEotfNits(pqInverseSignal(nits)), nits, nits * 1e-9 + 1e-9);
    CHECK(pqInverseSignal(0.0) == 0.0);
    CHECK_NEAR(pqInverseSignal(20000.0), 1.0, 1e-9);  // clamped to 10000

    CHECK_NEAR(hlgSceneLinear(0.0), 0.0, 1e-12);
    CHECK_NEAR(hlgSceneLinear(0.5), 1.0 / 12.0, 1e-12);
    CHECK_NEAR(hlgSceneLinear(1.0), 1.0, 1e-6);
    CHECK(hlgSceneLinear(0.75) > hlgSceneLinear(0.5));
    CHECK_NEAR(hlgDisplayNits(1.0, 1000.0), 1000.0, 1e-3);
    CHECK_NEAR(hlgDisplayNits(0.5, 1000.0, 1.0), 1000.0 / 12.0, 1e-9);
    CHECK(hlgDisplayNits(0.5, -1.0) == 0.0);

    CHECK_NEAR(gammaDecode(0.5, 2.2), std::pow(0.5, 2.2), 1e-12);
    CHECK_NEAR(gammaEncode(gammaDecode(0.37, 2.2), 2.2), 0.37, 1e-12);
    CHECK_NEAR(srgbDecode(0.04045), 0.04045 / 12.92, 1e-12);
    CHECK_NEAR(srgbEncode(srgbDecode(0.6)), 0.6, 1e-12);
    CHECK_NEAR(srgbDecode(1.0), 1.0, 1e-12);
}

static void testToneMap() {
    ToneMapSpec spec;  // 4000 -> 1000, knee 700, rolloff 2
    CHECK(validateToneMap(spec).empty());
    CHECK_NEAR(toneMapNits(spec, 0.0), 0.0, 1e-12);
    CHECK_NEAR(toneMapNits(spec, 350.0), 350.0, 1e-12);   // identity
    CHECK_NEAR(toneMapNits(spec, 700.0), 700.0, 1e-12);   // knee exact
    CHECK_NEAR(toneMapNits(spec, 4000.0), 1000.0, 1e-9);  // peak exact
    CHECK_NEAR(toneMapNits(spec, 9000.0), 1000.0, 1e-9);  // hard clip
    // x=(2350-700)/3300=0.5, y=0.5*3/(1+1)=0.75 -> 700+300*0.75=925
    CHECK_NEAR(toneMapNits(spec, 2350.0), 925.0, 1e-9);
    double prev = -1;
    for (double l = 0; l <= 4000; l += 137) {
        const double out = toneMapNits(spec, l);
        CHECK(out > prev);
        prev = out;
        CHECK_NEAR(toneMapInverseNits(spec, out), l, 1e-6);
    }
    CHECK_NEAR(toneMapInverseNits(spec, 1000.0), 4000.0, 1e-9);
    // Rolloff 0 = linear ramp knee->peak.
    ToneMapSpec linear = spec; linear.rolloff = 0.0;
    CHECK_NEAR(toneMapNits(linear, 2350.0), 850.0, 1e-9);
    // Stronger rolloff preserves more highlight separation near the knee.
    ToneMapSpec strong = spec; strong.rolloff = 8.0;
    CHECK(toneMapNits(strong, 1000.0) > toneMapNits(spec, 1000.0));

    ToneMapSpec bad = spec; bad.displayPeakNits = 5000.0;
    CHECK(hasCode(validateToneMap(bad), "hdr.tone_peak_order"));
    CHECK(toneMapNits(bad, 100.0) == 0.0);
    ToneMapSpec badKnee = spec; badKnee.kneeNits = 1000.0;
    CHECK(hasCode(validateToneMap(badKnee), "hdr.tone_knee"));

    const auto curve = sampleToneCurve(spec, 33);
    CHECK(curve.size() == 33);
    CHECK_NEAR(curve.front().sceneNits, 1.0, 1e-9);
    CHECK_NEAR(curve.back().sceneNits, 4000.0, 1e-6);
    CHECK_NEAR(curve.back().displayNits, 1000.0, 1e-6);
    CHECK_NEAR(curve.front().slope, 1.0, 1e-6);       // identity region
    CHECK(curve.back().slope < 0.1);                  // compressed highlights
    CHECK(sampleToneCurve(bad, 33).empty());

    const auto rep = analyzeToneMap(spec, {100, 700, 2350, 4000, 8000, kNaN, -5});
    CHECK(rep.ok);
    CHECK(rep.samples == 5);
    CHECK_NEAR(rep.compressionRatio, 4.0, 1e-12);
    CHECK_NEAR(rep.fractionAboveKnee, 3.0 / 5.0, 1e-12);
    CHECK_NEAR(rep.fractionClipped, 1.0 / 5.0, 1e-12);
    CHECK(hasCode(rep.issues, "hdr.tone_clipping"));
    CHECK(hasCode(rep.issues, "hdr.tone_samples_dropped"));
    CHECK_NEAR(rep.maxSceneNits, 8000.0, 1e-12);
    CHECK(!analyzeToneMap(spec, {}).ok);
    CHECK(!analyzeToneMap(bad, {100}).ok);
}

static void testAbl() {
    AblSpec abl;  // peak 1500, full-field 600
    CHECK(validateAbl(abl).empty());
    CHECK_NEAR(ablKneeApl(abl), 0.4, 1e-12);
    CHECK_NEAR(ablPeakNits(abl, 0.0), 1500.0, 1e-12);
    CHECK_NEAR(ablPeakNits(abl, 0.4), 1500.0, 1e-9);
    CHECK_NEAR(ablPeakNits(abl, 0.8), 750.0, 1e-9);   // 600/0.8
    CHECK_NEAR(ablPeakNits(abl, 1.0), 600.0, 1e-12);
    CHECK_NEAR(ablPeakNits(abl, 5.0), 600.0, 1e-12);   // APL clamped
    CHECK(maxAplForPeak(abl, 1500.0) == std::optional<double>(0.4));
    CHECK(maxAplForPeak(abl, 600.0) == std::optional<double>(1.0));
    CHECK(!maxAplForPeak(abl, 2000.0));                // above peak
    // Power: idle 200, max 6000. At cap (apl 1, request 1500 -> 600):
    CHECK_NEAR(ablPowerWatts(abl, 1.0, 1500.0), 6000.0, 1e-9);
    CHECK_NEAR(ablPowerWatts(abl, 0.0, 1500.0), 200.0, 1e-12);
    // apl 0.2 at peak: dynamic = 0.2*1500/600 = 0.5 -> 200+5800*0.5
    CHECK_NEAR(ablPowerWatts(abl, 0.2, 1500.0), 3100.0, 1e-9);
    AblSpec bad = abl; bad.fullFieldNits = 2000.0;
    CHECK(hasCode(validateAbl(bad), "hdr.abl_peak_order"));
    CHECK(ablPeakNits(bad, 0.5) == 0.0);
}

static void testQuantisation() {
    const auto q10 = analyzePqQuantisation(10, 0.1, 1000.0);
    const auto q12 = analyzePqQuantisation(12, 0.1, 1000.0);
    CHECK(q10.ok && q12.ok);
    CHECK(q12.codesInRange > q10.codesInRange);
    CHECK(q12.maxStepRatio < q10.maxStepRatio);
    CHECK(q10.maxStepRatio > 0.0 && q10.maxStepRatio < 0.05);
    CHECK(q10.worstNits >= 0.1 && q10.worstNits <= 1000.0);
    CHECK(q10.meanStepRatio <= q10.maxStepRatio);
    const auto bits = minBitsForStep(0.01, 0.1, 1000.0);
    CHECK(bits.has_value());
    if (bits) {
        CHECK(analyzePqQuantisation(*bits, 0.1, 1000.0).maxStepRatio <= 0.01);
        if (*bits > 4)
            CHECK(analyzePqQuantisation(*bits - 1, 0.1, 1000.0)
                      .maxStepRatio > 0.01);
    }
    CHECK(!minBitsForStep(1e-9, 0.1, 1000.0));  // unreachable, not faked
    CHECK(!analyzePqQuantisation(3, 0.1, 1000.0).ok);
    CHECK(hasCode(analyzePqQuantisation(10, 1000.0, 0.1).issues,
                  "hdr.quant_range"));
}

// ----------------------------------------------------------------- aging
static void testDepreciation() {
    CHECK_NEAR(maintenanceAt(0.0, 50000.0), 1.0, 1e-12);
    CHECK_NEAR(maintenanceAt(50000.0, 50000.0), 0.70, 1e-12);
    CHECK_NEAR(maintenanceAt(10000.0, 50000.0), 0.93115, 1e-4);
    CHECK(maintenanceAt(-1.0, 50000.0) == 0.0);
    CHECK(hoursToMaintenance(0.70, 50000.0) ==
          std::optional<double>(50000.0));
    CHECK(hoursToMaintenance(1.0, 50000.0) == std::optional<double>(0.0));
    const auto h90 = hoursToMaintenance(0.90, 50000.0);
    CHECK(h90.has_value());
    if (h90) CHECK_NEAR(maintenanceAt(*h90, 50000.0), 0.90, 1e-12);
    CHECK(!hoursToMaintenance(0.0, 50000.0));
    CHECK(!hoursToMaintenance(1.5, 50000.0));
    CHECK(alphaFromL70(0.0) == 0.0);
}

static void testArrheniusThermal() {
    CHECK_NEAR(arrheniusFactor(0.7, 25.0, 25.0), 1.0, 1e-12);
    CHECK_NEAR(arrheniusFactor(0.7, 25.0, 85.0), 95.998, 0.05);
    CHECK(arrheniusFactor(0.7, 85.0, 25.0) < 1.0);
    CHECK_NEAR(equivalentHours(100.0, 0.7, 25.0, 85.0), 9599.8, 5.0);
    CHECK(arrheniusFactor(0.0, 25.0, 85.0) == 0.0);
    CHECK(arrheniusFactor(0.7, -300.0, 85.0) == 0.0);

    ThermalSpec spec;  // 25C, 800W, eff .2, R .05, limit 105
    CHECK(validateThermal(spec).empty());
    CHECK_NEAR(junctionTempC(spec), 57.0, 1e-12);  // 25+800*.8*.05
    CHECK(maxElectricalWatts(spec).has_value());
    CHECK_NEAR(*maxElectricalWatts(spec), 2000.0, 1e-9);
    const auto ok = deratingFor(spec);
    CHECK(ok.ok && !ok.derated);
    CHECK_NEAR(ok.driveFraction, 1.0, 1e-12);
    CHECK_NEAR(ok.headroomC, 48.0, 1e-12);

    ThermalSpec hot = spec;
    hot.ambientC = 45.0; hot.thermalResistanceCperW = 0.10;
    CHECK_NEAR(junctionTempC(hot), 109.0, 1e-12);
    const auto derated = deratingFor(hot);
    CHECK(derated.ok && derated.derated);
    CHECK_NEAR(derated.allowedWatts, 750.0, 1e-9);   // 60/(.8*.1)
    CHECK_NEAR(derated.driveFraction, 0.9375, 1e-12);
    CHECK(hasCode(derated.issues, "aging.thermal_derated"));

    ThermalSpec impossible = spec; impossible.ambientC = 110.0;
    CHECK(hasCode(validateThermal(impossible), "aging.thermal_ambient_over"));
    CHECK(!maxElectricalWatts(impossible));
    CHECK(!deratingFor(impossible).ok);
}

static void testCompensation() {
    const double h80 = *hoursToMaintenance(0.80, 50000.0);
    const std::vector<CabinetAge> cabs = {
        {"new", 0.0, 0.0}, {"old", h80, 0.0}, {"mid", h80 / 2, 0.0}};
    const auto plan = planCompensation(cabs, 50000.0);
    CHECK(plan.ok);
    CHECK_NEAR(plan.targetMaintenance, 0.80, 1e-12);
    CHECK_NEAR(plan.headroomLoss, 0.20, 1e-12);
    CHECK(plan.entries.size() == 3);
    CHECK_NEAR(plan.entries[0].gain, 0.80, 1e-12);   // dim the new one
    CHECK_NEAR(plan.entries[1].gain, 1.0, 1e-12);    // oldest untouched
    CHECK_NEAR(plan.residualSpread, 0.0, 1e-12);     // perfect match
    CHECK(plan.boosted == 0);
    CHECK(hasCode(plan.issues, "aging.comp_dim_hard"));  // 0.80 < 0.85 warn

    const auto boosted = planCompensation(cabs, 50000.0, 1.10);
    CHECK_NEAR(boosted.targetMaintenance, 0.88, 1e-12);
    CHECK_NEAR(boosted.entries[1].gain, 1.10, 1e-12);
    CHECK(boosted.boosted == 1);
    CHECK(hasCode(boosted.issues, "aging.comp_boost"));
    CHECK_NEAR(boosted.residualSpread, 0.0, 1e-12);

    const auto dup = planCompensation({{"a", 0, 0}, {"a", 10, 0}, {"", 0, 0},
                                       {"b", -1, 0}}, 50000.0);
    CHECK(dup.ok && dup.entries.size() == 1);
    CHECK(hasCode(dup.issues, "aging.comp_duplicate"));
    CHECK(hasCode(dup.issues, "aging.comp_invalid"));
    CHECK(!planCompensation({}, 50000.0).ok);
    CHECK(!planCompensation(cabs, 50000.0, 0.5).ok);  // maxBoost < 1
    // Per-cabinet L70 override: same hours, longer-lived unit fades less.
    const auto mixed = planCompensation(
        {{"a", 50000.0, 50000.0}, {"b", 50000.0, 100000.0}}, 50000.0);
    CHECK_NEAR(mixed.entries[0].maintenance, 0.70, 1e-12);
    CHECK(mixed.entries[1].maintenance > mixed.entries[0].maintenance);
}

static void testShiftForecast() {
    CHECK_NEAR(colourShiftAt(4000.0, 0.002), 0.004, 1e-12);  // sqrt model
    CHECK_NEAR(colourShiftAt(4000.0, 0.001, ShiftModel::Linear), 0.004, 1e-12);
    CHECK(hoursToColourShift(0.004, 0.002) == std::optional<double>(4000.0));
    CHECK(hoursToColourShift(0.004, 0.001, ShiftModel::Linear) ==
          std::optional<double>(4000.0));
    CHECK(!hoursToColourShift(0.0, 0.002));
    CHECK(std::string(toString(ShiftModel::Sqrt)) == "sqrt");

    const std::vector<LifetimeUnit> units = {
        {"fresh", 0, 10, 40000, 50000, 1.0},   // 10000h left /10 = 1000d
        {"tired", 0, 10, 60000, 50000, 1.0},   // 10000h over = -1000d
        {"hot",   0, 10, 40000, 50000, 2.0},   // stress x2 -> 500d
        {"bad",   0, 25, 0, 50000, 1.0},       // >24 h/day excluded
    };
    const auto f = forecastReplacements(units, 0.70, 100.0, 600.0);
    CHECK(f.ok);
    CHECK(f.entries.size() == 3);
    CHECK(f.entries[0].id == "tired" && f.entries[0].overdue);
    CHECK_NEAR(f.entries[0].replacementDay, -900.0, 1e-9);
    CHECK(f.entries[1].id == "hot" && f.entries[1].dueWithinHorizon);
    CHECK_NEAR(f.entries[1].daysFromNow, 500.0, 1e-9);
    CHECK(f.entries[2].id == "fresh" && !f.entries[2].dueWithinHorizon);
    CHECK(f.overdue == 1 && f.dueWithinHorizon == 1);
    CHECK(hasCode(f.issues, "aging.forecast_invalid"));
    CHECK(hasCode(f.issues, "aging.forecast_overdue"));
    CHECK(!forecastReplacements(units, 0.0, 0.0, 10.0).ok);
    CHECK(!forecastReplacements({}, 0.7, 0.0, 10.0).ok);
}

// ----------------------------------------------------------------- solar
static void testSolarPosition() {
    const auto noon = solarPosition(41.9, 172, 12.0);  // Rome, solstice
    CHECK(noon.ok && noon.isDay);
    CHECK_NEAR(noon.declinationDeg, 23.439, 0.01);
    CHECK_NEAR(noon.elevationDeg, 71.54, 0.05);   // 90-|41.9-23.44|
    CHECK_NEAR(noon.azimuthDeg, 180.0, 0.5);      // due south at noon
    const auto winter = solarPosition(41.9, 355, 12.0);
    CHECK_NEAR(winter.elevationDeg, 24.66, 0.05);
    const auto morning = solarPosition(41.9, 172, 6.0);
    CHECK(morning.azimuthDeg > 45.0 && morning.azimuthDeg < 135.0);
    const auto evening = solarPosition(41.9, 172, 18.0);
    CHECK(evening.azimuthDeg > 225.0 && evening.azimuthDeg < 315.0);
    const auto night = solarPosition(41.9, 172, 0.0);
    CHECK(!night.isDay && night.elevationDeg < 0.0);
    const auto equator = solarPosition(0.0, 80, 12.0);
    CHECK(equator.elevationDeg > 89.0);
    // Southern hemisphere: noon sun to the north.
    const auto sydney = solarPosition(-33.9, 355, 12.0);
    CHECK(sydney.isDay);
    CHECK(sydney.azimuthDeg < 10.0 || sydney.azimuthDeg > 350.0);
    CHECK(!solarPosition(91.0, 172, 12.0).ok);
    CHECK(!solarPosition(41.9, 367, 12.0).ok);
    CHECK(!solarPosition(41.9, 172, 25.0).ok);

    CHECK_NEAR(clearSkyLux(90.0), 110000.0, 1e-9);
    CHECK(clearSkyLux(0.0) == 0.0 && clearSkyLux(-5.0) == 0.0);
    CHECK(clearSkyLux(30.0) < clearSkyLux(60.0));
    CHECK_NEAR(clearSkyLux(90.0, 0.5), 55000.0, 1e-9);
}

static void testDaylight() {
    OutdoorWall wall;  // 10x5, facing south, refl .10, peak 6000, black 1
    CHECK(validateOutdoorWall(wall).empty());
    CHECK_NEAR(wallAreaM2(wall), 50.0, 1e-12);
    const auto noon = solarPosition(41.9, 172, 12.0);
    const double luxSouth = incidentLuxOnWall(noon, wall);
    CHECK(luxSouth > 30000.0 && luxSouth < 60000.0);
    OutdoorWall north = wall; north.facingAzimuthDeg = 0.0;
    const double luxNorth = incidentLuxOnWall(noon, north);
    CHECK(luxNorth > 0.0 && luxNorth < luxSouth);  // diffuse only
    const auto night = solarPosition(41.9, 172, 0.0);
    CHECK(incidentLuxOnWall(night, wall) == 0.0);

    CHECK_NEAR(reflectedNits(31415.9265, 0.10), 1000.0, 0.01);
    // No ambient: contrast = peak/black; required peak for 5:1 is 5 nits.
    CHECK_NEAR(contrastInSun(wall, 0.0), 6000.0, 1e-9);
    CHECK(requiredPeakForContrast(wall, 0.0, 5.0) ==
          std::optional<double>(5.0));  // 5*(black=1 + 0) - 0
    CHECK(!requiredPeakForContrast(wall, 0.0, 0.5));
    const double contrastNoon = contrastInSun(wall, luxSouth);
    CHECK(contrastNoon > 3.0 && contrastNoon < 8.0);
    const auto required = requiredPeakForContrast(wall, luxSouth, 5.0);
    CHECK(required.has_value());
    if (required) {
        OutdoorWall brighter = wall; brighter.peakNits = *required;
        CHECK_NEAR(contrastInSun(brighter, luxSouth), 5.0, 1e-9);
    }

    const auto profile = daylightProfile(41.9, 172, wall, 5.0, 1.0);
    CHECK(profile.ok);
    CHECK(profile.points.size() == 25);
    CHECK(profile.daylightHours > 12.0 && profile.daylightHours < 18.0);
    CHECK(profile.maxRequiredPeakNits > 1000.0);
    CHECK(profile.worstHour >= 9.0 && profile.worstHour <= 15.0);
    CHECK(profile.energySavingFraction > 0.0 &&
          profile.energySavingFraction < 1.0);
    for (const auto& p : profile.points) {
        CHECK(p.dimmingFraction >= 0.05 && p.dimmingFraction <= 1.0);
        CHECK(p.achievable == (p.requiredPeakNits <= wall.peakNits));
    }
    // A dim wall cannot hold 5:1 at noon: shortfall is reported.
    OutdoorWall dim = wall; dim.peakNits = 1000.0;
    const auto dimProfile = daylightProfile(41.9, 172, dim, 5.0, 1.0);
    CHECK(dimProfile.unachievableSamples > 0);
    CHECK(hasCode(dimProfile.issues, "solar.profile_shortfall"));
    // Polar night: no daylight demand, flagged.
    const auto polar = daylightProfile(80.0, 355, wall, 5.0, 2.0);
    CHECK(polar.ok && polar.daylightHours == 0.0);
    CHECK(hasCode(polar.issues, "solar.profile_polar_night"));
    CHECK(!daylightProfile(41.9, 172, wall, 0.5).ok);
    OutdoorWall bad = wall; bad.blackNits = 7000.0;
    CHECK(hasCode(validateOutdoorWall(bad), "solar.wall_luminance"));
}

static void testTrespass() {
    OutdoorWall wall;  // 50 m2, peak 6000
    Receptor house{"house", 50.0, 0.0, 10.0};
    CHECK_NEAR(illuminanceAtReceptor(wall, 6000.0, house), 120.0, 1e-9);
    CHECK(maxLuminanceForReceptor(wall, house) ==
          std::optional<double>(500.0));  // 10*2500/50
    Receptor side{"side", 50.0, 60.0, 10.0};
    CHECK_NEAR(illuminanceAtReceptor(wall, 6000.0, side), 60.0, 1e-9);
    Receptor behind{"behind", 50.0, 120.0, 10.0};
    CHECK(illuminanceAtReceptor(wall, 6000.0, behind) == 0.0);
    CHECK(!maxLuminanceForReceptor(wall, behind));  // unconstrained

    Receptor far{"far", 500.0, 0.0, 10.0};  // 6000*50/250000 = 1.2 lux
    const auto report = analyzeTrespass(wall, {house, far, behind,
                                               {"house", 10, 0, 1},
                                               {"bad", -1, 0, 1}});
    CHECK(report.ok);
    CHECK(report.entries.size() == 3);
    CHECK(!report.entries[0].compliantAtPeak);
    CHECK_NEAR(report.entries[0].curfewDimmingFraction, 500.0 / 6000.0, 1e-12);
    CHECK(report.entries[1].compliantAtPeak);
    CHECK_NEAR(report.governingDimmingFraction, 500.0 / 6000.0, 1e-12);
    CHECK(report.governingReceptorId == "house");
    CHECK(hasCode(report.issues, "solar.receptor_duplicate"));
    CHECK(hasCode(report.issues, "solar.receptor_invalid"));
    CHECK(hasCode(report.issues, "solar.trespass_over"));
    const auto clean = analyzeTrespass(wall, {far});
    CHECK(clean.governingReceptorId.empty());
    CHECK_NEAR(clean.governingDimmingFraction, 1.0, 1e-12);
    CHECK(!analyzeTrespass(wall, {}).ok);
}

// --------------------------------------------------------------- exports
static void testExports() {
    ToneMapSpec spec; AblSpec abl;
    const auto tone = analyzeToneMap(spec, {100, 2000, 4000});
    const auto quant = analyzePqQuantisation(10, 0.1, 1000.0);
    CHECK(contains(toneCurveCsv(spec, 5), "scene_nits,display_nits,slope"));
    CHECK(contains(hdrJson(spec, abl, quant), "\"ablKneeApl\":0.4"));
    CHECK(contains(hdrReport(spec, tone, abl, quant), "HDR tone/ABL"));
    CHECK(contains(explainHdrAI(tone, abl, quant), "average picture level"));

    const auto plan = planCompensation({{"a,b", 0, 0}, {"c", 10000, 0}},
                                       50000.0);
    CHECK(contains(compensationCsv(plan), "\"a,b\""));  // CSV escaping
    const auto forecast = forecastReplacements(
        {{"u\"1", 0, 10, 0, 50000, 1.0}}, 0.7, 0.0, 365.0);
    ThermalSpec thermal;
    const auto derate = deratingFor(thermal);
    CHECK(contains(agingJson(plan, forecast, derate), "u\\\"1"));
    CHECK(contains(agingReport(plan, forecast, derate), "Aging/lifetime"));
    CHECK(contains(explainAgingAI(plan, forecast, derate), "oldest cabinet"));

    OutdoorWall wall;
    const auto profile = daylightProfile(41.9, 172, wall, 5.0, 2.0);
    const auto trespass = analyzeTrespass(wall, {{"house", 50, 0, 10}});
    CHECK(contains(daylightCsv(profile), "solar_time_h,elevation_deg"));
    CHECK(contains(solarJson(profile, trespass), "\"governingReceptor\""));
    CHECK(contains(solarReport(profile, trespass), "Outdoor solar"));
    CHECK(contains(explainSolarAI(profile, trespass), "Daylight demand"));
    CHECK(contains(explainSolarAI(profile, trespass), "house"));
}

int main() {
    testTransfer();
    testToneMap();
    testAbl();
    testQuantisation();
    testDepreciation();
    testArrheniusThermal();
    testCompensation();
    testShiftForecast();
    testSolarPosition();
    testDaylight();
    testTrespass();
    testExports();
    std::cout << "led10: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}

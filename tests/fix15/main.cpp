// Fixture depth-15 tests (lumen::fix15). Standalone build: see README.md.
#include "lumen/fix15/fix15.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix15;

static int g_checks = 0, g_fails = 0;
#define CHECK(...)                                                        \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(__VA_ARGS__)) {                                             \
            ++g_fails;                                                    \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
        }                                                                 \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
template <typename T>
static bool hasCode(const std::vector<T>& v, const std::string& code) {
    for (const auto& i : v)
        if (i.code == code) return true;
    return false;
}
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kInf = std::numeric_limits<double>::infinity();

// ---------------------------------------------------------- accessories
static void testGelStacks() {
    CHECK(near(*gelStackTransmission({}), 1.0)); // empty stack is real 1
    CHECK(near(*gelStackTransmission({0.5, 0.5}), 0.25));
    CHECK(near(*gelStackTransmission({0.8, 0.5, 1.0}), 0.4));
    CHECK(!gelStackTransmission({0.5, 0.0}));
    CHECK(!gelStackTransmission({1.5}));
    CHECK(!gelStackTransmission({kNaN}));
    CHECK(gelsForTargetTransmission(0.5, 0.25) == 2);
    CHECK(gelsForTargetTransmission(0.5, 0.3) == 2);  // 0.25 <= 0.3, 0.5 > 0.3
    CHECK(gelsForTargetTransmission(0.5, 0.5) == 1);
    CHECK(gelsForTargetTransmission(0.5, 1.0) == 0);
    CHECK(gelsForTargetTransmission(1.0, 1.0) == 0);
    CHECK(!gelsForTargetTransmission(1.0, 0.5)); // clear gel never dims
    CHECK(!gelsForTargetTransmission(0.0, 0.5));
    CHECK(!gelsForTargetTransmission(0.5, 0.0));
    CHECK(near(*gelTransmissionAfter(0.5, 3), 0.125));
    CHECK(near(*gelTransmissionAfter(0.5, 0), 1.0));
    CHECK(!gelTransmissionAfter(0.5, -1));
}

static void testBarnDoorAndSnoot() {
    // Fully open: tip at (axial L, radial R) -> atan2(R, L).
    CHECK(near(*barnDoorCutHalfAngleDeg(0.1, 0.1, 0.0), 45.0));
    // Flap long enough to reach axis at asin(R/L)=30deg closes the side.
    CHECK(near(*barnDoorCutHalfAngleDeg(0.05, 0.1, 30.0), 0.0, 1e-9));
    CHECK(near(*barnDoorCutHalfAngleDeg(0.05, 0.1, 60.0), 0.0));
    const double cut = *barnDoorCutHalfAngleDeg(0.1, 0.2, 20.0);
    CHECK(cut > 0.0 && cut < 45.0);
    CHECK(near(*barnDoorFlapAngleDeg(0.1, 0.2, cut), 20.0, 1e-9)); // inverse
    CHECK(near(*barnDoorFlapAngleDeg(0.05, 0.1, 0.0), 30.0));
    CHECK(!barnDoorFlapAngleDeg(0.2, 0.1, 0.0)); // flap cannot reach axis
    CHECK(!barnDoorCutHalfAngleDeg(0.1, 0.1, 90.0));
    CHECK(!barnDoorCutHalfAngleDeg(0.0, 0.1, 10.0));
    CHECK(!barnDoorCutHalfAngleDeg(0.1, -0.1, 10.0));
    CHECK(!barnDoorFlapAngleDeg(0.1, 0.1, kNaN));

    auto snoot = snootAngles(0.2, 0.1, 0.0); // point source
    CHECK(snoot && near(snoot->spillHalfDeg, std::atan2(0.1, 0.2) * 180.0 / 3.14159265358979323846));
    CHECK(snoot && near(snoot->fullBeamHalfDeg, snoot->spillHalfDeg));
    auto wide = snootAngles(0.2, 0.1, 0.05);
    CHECK(wide && wide->spillHalfDeg > wide->fullBeamHalfDeg && wide->fullBeamHalfDeg > 0.0);
    auto covered = snootAngles(0.2, 0.05, 0.05); // source as wide as exit
    CHECK(covered && near(covered->fullBeamHalfDeg, 0.0));
    CHECK(!snootAngles(0.0, 0.1, 0.0));
    CHECK(!snootAngles(0.2, 0.1, -0.01));
    const double len = *snootLengthForSpillM(0.1, 0.05, wide->spillHalfDeg);
    CHECK(near(len, 0.2, 1e-9));
    CHECK(!snootLengthForSpillM(0.1, 0.0, 0.0));
    CHECK(!snootLengthForSpillM(0.1, 0.0, 90.0));
}

static void testGelCuts() {
    // Four 250x250 cuts tile a 500x500 sheet exactly, no kerf.
    auto exact = planGelCuts(500, 500, {{"a", 250, 250, 4}}, 0, false);
    CHECK(exact.verdict == GelCutVerdict::Ready);
    CHECK(exact.sheets == 1 && exact.totalCuts == 4);
    CHECK(exact.wasteFraction && near(*exact.wasteFraction, 0.0));
    // Kerf pushes the second cut off the shelf and the next shelf off
    // the sheet: 250+10+250 > 500 both ways, so each cut needs a sheet.
    auto kerfed = planGelCuts(500, 500, {{"a", 250, 250, 2}}, 10, false);
    CHECK(kerfed.sheets == 2);
    // Rotation rescues a cut that only fits turned.
    auto noRot = planGelCuts(300, 500, {{"a", 400, 200, 1}}, 0, false);
    CHECK(noRot.verdict == GelCutVerdict::Invalid);
    CHECK(noRot.unplacedIds.size() == 1 && noRot.unplacedIds[0] == "a");
    auto rot = planGelCuts(300, 500, {{"a", 400, 200, 1}}, 0, true);
    CHECK(rot.verdict == GelCutVerdict::Ready && rot.sheets == 1);
    // Oversize cut is named; placed cuts still counted, verdict Invalid.
    auto mixed = planGelCuts(500, 500, {{"ok", 100, 100, 2}, {"big", 600, 100, 1}}, 0, true);
    CHECK(mixed.verdict == GelCutVerdict::Invalid);
    CHECK(mixed.sheets == 1 && mixed.totalCuts == 3);
    CHECK(hasCode(mixed.issues, "cut_larger_than_sheet"));
    // Empty list: ready, no sheets, no invented waste figure.
    auto empty = planGelCuts(500, 500, {}, 0, true);
    CHECK(empty.verdict == GelCutVerdict::Ready && empty.sheets == 0);
    CHECK(!empty.wasteFraction);
    // Invalid inputs.
    CHECK(planGelCuts(0, 500, {{"a", 10, 10, 1}}, 0, true).verdict == GelCutVerdict::Invalid);
    CHECK(planGelCuts(500, 500, {{"a", 10, 10, 1}}, -1, true).verdict == GelCutVerdict::Invalid);
    auto dup = planGelCuts(500, 500, {{"a", 10, 10, 1}, {"a", 20, 20, 1}}, 0, true);
    CHECK(dup.verdict == GelCutVerdict::Invalid && hasCode(dup.issues, "duplicate_id"));
    CHECK(planGelCuts(500, 500, {{"a", 10, 10, 0}}, 0, true).verdict == GelCutVerdict::Invalid);
    CHECK(planGelCuts(500, 500, {{"a", kNaN, 10, 1}}, 0, true).verdict ==
          GelCutVerdict::Invalid);
    // Waste is between 0 and 1 for a partial sheet.
    auto partial = planGelCuts(500, 500, {{"a", 250, 500, 1}}, 0, false);
    CHECK(partial.wasteFraction && near(*partial.wasteFraction, 0.5));
}

static void testFit() {
    AccessorySpec spec;
    spec.innerDiameterMm = 160.0;
    spec.tabWidthMm = 20.0;
    spec.minClearanceMm = 0.0;
    spec.maxClearanceMm = 5.0;
    auto report = checkAccessoryFit(spec, {{"fits", 158.0, 25.0},
                                           {"edge", 155.0, 20.0},   // clearance 5, tab == slot
                                           {"tight", 162.0, 25.0},  // negative clearance
                                           {"loose", 140.0, 25.0},  // clearance 20 > max
                                           {"tab", 158.0, 10.0},    // tab wider than slot
                                           {"unk", std::nullopt, 25.0},
                                           {"bad", -1.0, 25.0}});
    CHECK(report.fits == 2 && report.noFit == 3 && report.unknown == 1 && report.invalid == 1);
    CHECK(report.entries[0].verdict == FitVerdict::Fits);
    CHECK(report.entries[1].verdict == FitVerdict::Fits);
    CHECK(report.entries[5].verdict == FitVerdict::Unknown);
    CHECK(report.tightestId && *report.tightestId == "tight"); // clearance -2
    // Unknown accessory spec: nothing is counted as fitting.
    AccessorySpec unknownSpec;
    unknownSpec.minClearanceMm = 0.0;
    unknownSpec.maxClearanceMm = 5.0;
    auto unknown = checkAccessoryFit(unknownSpec, {{"a", 158.0, 25.0}});
    CHECK(unknown.unknown == 1 && unknown.fits == 0);
    // Empty clearance range invalidates.
    AccessorySpec badSpec = spec;
    badSpec.minClearanceMm = 6.0;
    auto bad = checkAccessoryFit(badSpec, {{"a", 158.0, 25.0}});
    CHECK(bad.invalid == 1 && hasCode(bad.issues, "invalid_clearance_range"));
    auto dup = checkAccessoryFit(spec, {{"a", 158.0, 25.0}, {"a", 158.0, 25.0}});
    CHECK(dup.invalid == 1 && hasCode(dup.issues, "duplicate_id"));
}

// ---------------------------------------------------------- dimmer
static void testCurves() {
    for (auto kind : {CurveKind::Linear, CurveKind::Power, CurveKind::Exponential,
                      CurveKind::Logarithmic, CurveKind::SCurve}) {
        CHECK(near(*curveOutput(kind, 0.0, 2.0), 0.0));
        CHECK(near(*curveOutput(kind, 1.0, 2.0), 1.0));
        // Round trip through the inverse.
        CHECK(near(*curveInput(kind, *curveOutput(kind, 0.37, 2.0), 2.0), 0.37, 1e-9));
        // Monotone increasing.
        CHECK(*curveOutput(kind, 0.25, 2.0) < *curveOutput(kind, 0.5, 2.0));
        CHECK(*curveOutput(kind, 0.5, 2.0) < *curveOutput(kind, 0.75, 2.0));
    }
    CHECK(near(*curveOutput(CurveKind::Power, 0.5, 2.0), 0.25));
    CHECK(near(*curveOutput(CurveKind::SCurve, 0.5, 0.0), 0.5));
    CHECK(*curveOutput(CurveKind::Logarithmic, 0.5, 9.0) > 0.5); // lifts low end
    CHECK(*curveOutput(CurveKind::Exponential, 0.5, 3.0) < 0.5); // holds low end down
    CHECK(!curveOutput(CurveKind::Power, 0.5, 0.0));
    CHECK(!curveOutput(CurveKind::Power, -0.1, 2.0));
    CHECK(!curveOutput(CurveKind::Linear, 1.1, 0.0));
    CHECK(!curveInput(CurveKind::Exponential, kNaN, 2.0));
}

static void testQuantisation() {
    CHECK(quantiseCode(0.0, 8) == 0);
    CHECK(quantiseCode(1.0, 8) == 255);
    CHECK(quantiseCode(0.5, 8) == 128); // 127.5 rounds up
    CHECK(quantiseCode(1.0, 16) == 65535);
    CHECK(!quantiseCode(0.5, 0));
    CHECK(!quantiseCode(0.5, 17));
    CHECK(near(*codeLevel(255, 8), 1.0));
    CHECK(!codeLevel(256, 8));
    CHECK(near(*curveOutputAtCode(CurveKind::Power, 255, 8, 2.0), 1.0));
    CHECK(codeForCurveOutput(CurveKind::Linear, 0.5, 8, 0.0) == 128);
    // Linear low-end ratio is exactly 2; a square law makes it 4.
    CHECK(near(*lowEndStepRatio(CurveKind::Linear, 8, 0.0), 2.0));
    CHECK(near(*lowEndStepRatio(CurveKind::Power, 8, 2.0), 4.0, 1e-9));
    CHECK(!lowEndStepRatio(CurveKind::Linear, 1, 0.0));
    // Codes with output < 0.5: linear 8-bit codes 1..127.
    CHECK(codesBelowOutput(CurveKind::Linear, 8, 0.0, 0.5) == 127);
    // Square law: (c/255)^2 < 0.5 -> c < 180.3 -> 180 codes.
    CHECK(codesBelowOutput(CurveKind::Power, 8, 2.0, 0.5) == 180);
    CHECK(codesBelowOutput(CurveKind::Linear, 8, 0.0, 1.0) == 254);
    CHECK(!codesBelowOutput(CurveKind::Linear, 8, 0.0, 0.0));
}

static void testFadeAndPwm() {
    // Linear full fade over 1s at 10Hz: ten jumps of 0.1.
    CHECK(near(*fadeMaxOutputJump(CurveKind::Linear, 0.0, 1.0, 1.0, 10.0, 0.0), 0.1));
    // Fade shorter than one update: single jump of the whole range.
    CHECK(near(*fadeMaxOutputJump(CurveKind::Linear, 0.2, 0.8, 0.01, 10.0, 0.0), 0.6));
    // Square law fade up: worst jump is the last step.
    const double up = *fadeMaxOutputJump(CurveKind::Power, 0.0, 1.0, 1.0, 10.0, 2.0);
    CHECK(near(up, 1.0 - 0.81));
    // Downward fade mirrors it.
    CHECK(near(*fadeMaxOutputJump(CurveKind::Power, 1.0, 0.0, 1.0, 10.0, 2.0), up));
    CHECK(near(*fadeMaxOutputJump(CurveKind::Linear, 0.5, 0.5, 1.0, 10.0, 0.0), 0.0));
    CHECK(!fadeMaxOutputJump(CurveKind::Linear, 0.0, 1.0, 0.0, 10.0, 0.0));
    CHECK(!fadeMaxOutputJump(CurveKind::Linear, 0.0, 1.0, 1.0, kInf, 0.0));

    CHECK(near(*pwmCyclesPerExposure(20000.0, 1.0 / 50.0), 400.0));
    CHECK(near(*pwmCyclesPerFrame(1000.0, 25.0), 40.0));
    CHECK(near(*pwmBeatHz(1000.0, 25.0), 0.0));   // exact multiple
    CHECK(near(*pwmBeatHz(1010.0, 25.0), 10.0));  // 1010 - 40*25
    CHECK(near(*pwmBeatHz(990.0, 25.0), 10.0));   // nearest multiple is 1000
    CHECK(!pwmBeatHz(0.0, 25.0));
    CHECK(!pwmCyclesPerExposure(1000.0, 0.0));

    auto report = assessPwmForCameras(1000.0, 10.0,
                                      {{"ok", 25.0, 1.0 / 50.0},     // 20 cycles >= 10
                                       {"edge", 25.0, 0.01},          // exactly 10 cycles
                                       {"low", 25.0, 1.0 / 500.0},    // 2 cycles
                                       {"unk", std::nullopt, 0.01},
                                       {"bad", -25.0, 0.01}});
    CHECK(report.meets == 2 && report.below == 1 && report.unknown == 1 && report.invalid == 1);
    CHECK(report.fewestCyclesId && *report.fewestCyclesId == "low");
    // Unknown PWM: every camera unknown, none meets.
    auto unknown = assessPwmForCameras(std::nullopt, 10.0, {{"a", 25.0, 0.01}});
    CHECK(unknown.unknown == 1 && unknown.meets == 0);
    auto badThreshold = assessPwmForCameras(1000.0, 0.0, {{"a", 25.0, 0.01}});
    CHECK(badThreshold.invalid == 1 && hasCode(badThreshold.issues, "invalid_threshold"));
}

static void testDimToWarm() {
    CHECK(near(*dimToWarmKelvin(0.0, 1800.0, 3200.0, 1.0), 1800.0));
    CHECK(near(*dimToWarmKelvin(1.0, 1800.0, 3200.0, 1.0), 3200.0));
    CHECK(near(*dimToWarmKelvin(0.5, 1800.0, 3200.0, 1.0), 2500.0));
    CHECK(near(*levelForKelvin(2500.0, 1800.0, 3200.0, 1.0), 0.5));
    CHECK(near(*levelForKelvin(*dimToWarmKelvin(0.3, 1800.0, 3200.0, 2.0), 1800.0, 3200.0, 2.0),
               0.3, 1e-9));
    CHECK(!dimToWarmKelvin(0.5, 3200.0, 1800.0, 1.0)); // warm above full
    CHECK(!levelForKelvin(4000.0, 1800.0, 3200.0, 1.0));
    CHECK(!levelForKelvin(3200.0, 3200.0, 3200.0, 1.0)); // no unique level
    CHECK(near(*dimToWarmKelvin(0.5, 3200.0, 3200.0, 1.0), 3200.0));
}

// ---------------------------------------------------------- motion
static void testProfiles() {
    // Trapezoid: vmax 90, amax 180 -> ramp 0.5s / 22.5deg each end.
    auto trap = motionProfile(180.0, 90.0, 180.0);
    CHECK(trap && !trap->triangular);
    CHECK(near(trap->accelTimeSec, 0.5) && near(trap->accelDistanceDeg, 22.5));
    CHECK(near(trap->cruiseTimeSec, 1.5) && near(trap->timeSec, 2.5));
    CHECK(near(trap->peakVelDegPerSec, 90.0));
    // Triangular: 45deg never reaches 90deg/s; peak sqrt(45*180)=90... use 20deg.
    auto tri = motionProfile(20.0, 90.0, 180.0);
    CHECK(tri && tri->triangular && near(tri->cruiseTimeSec, 0.0));
    CHECK(near(tri->peakVelDegPerSec, 60.0)); // sqrt(20*180)
    CHECK(near(tri->timeSec, 2.0 / 3.0));
    CHECK(near(tri->accelDistanceDeg, 10.0));
    // Boundary distance vmax^2/amax = 45 is trapezoidal with zero cruise.
    auto edge = motionProfile(45.0, 90.0, 180.0);
    CHECK(edge && !edge->triangular && near(edge->cruiseTimeSec, 0.0));
    CHECK(near(edge->timeSec, 1.0));
    auto zero = motionProfile(0.0, 90.0, 180.0);
    CHECK(zero && near(zero->timeSec, 0.0) && near(zero->peakVelDegPerSec, 0.0));
    CHECK(!motionProfile(-1.0, 90.0, 180.0));
    CHECK(!motionProfile(10.0, 0.0, 180.0));
    CHECK(!motionProfile(10.0, 90.0, kNaN));

    CHECK(near(*motionDistanceAt(180.0, 90.0, 180.0, 0.0), 0.0));
    CHECK(near(*motionDistanceAt(180.0, 90.0, 180.0, 0.5), 22.5));
    CHECK(near(*motionDistanceAt(180.0, 90.0, 180.0, 1.25), 90.0)); // mid-cruise
    CHECK(near(*motionDistanceAt(180.0, 90.0, 180.0, 2.5), 180.0));
    CHECK(!motionDistanceAt(180.0, 90.0, 180.0, 2.6)); // past the move
    CHECK(!motionDistanceAt(180.0, 90.0, 180.0, -0.1));
    CHECK(near(*motionVelocityAt(180.0, 90.0, 180.0, 0.25), 45.0));
    CHECK(near(*motionVelocityAt(180.0, 90.0, 180.0, 1.0), 90.0));
    CHECK(near(*motionVelocityAt(180.0, 90.0, 180.0, 2.25), 45.0));
    CHECK(near(*motionVelocityAt(20.0, 90.0, 180.0, 1.0 / 3.0), 60.0)); // triangular peak
}

static void testMoveTimeInverses() {
    // Slowing the trapezoid above to 4s at same accel needs lower peak;
    // profile at that peak must take exactly 4s.
    const double v = *peakVelForMoveTime(180.0, 4.0, 180.0);
    CHECK(v < 90.0);
    CHECK(near(motionProfile(180.0, v, 180.0)->timeSec, 4.0, 1e-9));
    // At natural time the required peak is the natural peak.
    CHECK(near(*peakVelForMoveTime(180.0, 2.5, 180.0), 90.0, 1e-9));
    CHECK(near(*peakVelForMoveTime(20.0, 2.0 / 3.0, 180.0), 60.0, 1e-9));
    // Faster than triangular limit 2*sqrt(180/180)=2s: impossible.
    CHECK(!peakVelForMoveTime(180.0, 1.9, 180.0));
    CHECK(near(*peakVelForMoveTime(0.0, 1.0, 180.0), 0.0));
    CHECK(!peakVelForMoveTime(180.0, 0.0, 180.0));

    // Accel for target time: triangular regime 4d/T^2.
    CHECK(near(*accelForMoveTime(20.0, 2.0 / 3.0, 90.0), 180.0, 1e-9));
    // Trapezoidal regime: round trip through the profile.
    const double a = *accelForMoveTime(180.0, 2.5, 90.0);
    CHECK(near(a, 180.0, 1e-9));
    const double a2 = *accelForMoveTime(180.0, 2.2, 90.0);
    CHECK(near(motionProfile(180.0, 90.0, a2)->timeSec, 2.2, 1e-9));
    // T == d/vmax needs infinite acceleration.
    CHECK(!accelForMoveTime(180.0, 2.0, 90.0));
    CHECK(!accelForMoveTime(180.0, 1.0, 90.0));
    CHECK(near(*accelForMoveTime(0.0, 1.0, 90.0), 0.0));
}

static void testSyncArrival() {
    std::vector<MotionFixture> group = {{"slow", 180.0, 90.0, 180.0},  // 2.5s natural
                                        {"fast", 45.0, 90.0, 180.0}};  // 1.0s natural
    auto sync = planSyncArrival(group, std::nullopt);
    CHECK(sync.verdict == SyncVerdict::Ready);
    CHECK(sync.arrivalTimeSec && near(*sync.arrivalTimeSec, 2.5));
    CHECK(sync.slowestId && *sync.slowestId == "slow");
    CHECK(sync.ready == 2);
    // Slowest keeps its natural peak; fast one is scaled down and its
    // profile at the scaled peak really takes 2.5s.
    CHECK(near(*sync.entries[0].scaledPeakVelDegPerSec, 90.0, 1e-9));
    const double scaled = *sync.entries[1].scaledPeakVelDegPerSec;
    CHECK(scaled < 90.0);
    CHECK(near(motionProfile(45.0, scaled, 180.0)->timeSec, 2.5, 1e-9));
    // Explicit later target also works.
    auto later = planSyncArrival(group, 4.0);
    CHECK(later.verdict == SyncVerdict::Ready && near(*later.arrivalTimeSec, 4.0));
    // Target faster than the slowest: named TooFast, no invented peak.
    auto rushed = planSyncArrival(group, 2.0);
    CHECK(rushed.verdict == SyncVerdict::TooFast);
    CHECK(rushed.entries[0].verdict == SyncVerdict::TooFast);
    CHECK(!rushed.entries[0].scaledPeakVelDegPerSec);
    CHECK(rushed.entries[1].verdict == SyncVerdict::Ready);
    // Unknown member: whole report unknown, no partial arrival time.
    auto unknown = planSyncArrival({{"a", 180.0, 90.0, 180.0}, {"b", std::nullopt, 90.0, 180.0}},
                                   std::nullopt);
    CHECK(unknown.verdict == SyncVerdict::Unknown);
    CHECK(!unknown.arrivalTimeSec);
    CHECK(unknown.entries[0].naturalTimeSec && near(*unknown.entries[0].naturalTimeSec, 2.5));
    CHECK(unknown.unknown == 2 && unknown.ready == 0);
    // Invalid member and duplicate ids.
    auto invalid = planSyncArrival({{"a", -5.0, 90.0, 180.0}}, std::nullopt);
    CHECK(invalid.verdict == SyncVerdict::Invalid && !invalid.arrivalTimeSec);
    auto dup = planSyncArrival({{"a", 10.0, 90.0, 180.0}, {"a", 10.0, 90.0, 180.0}},
                               std::nullopt);
    CHECK(dup.verdict == SyncVerdict::Invalid && hasCode(dup.issues, "duplicate_id"));
    // Empty group is unknown, not vacuous ready.
    auto empty = planSyncArrival({}, std::nullopt);
    CHECK(empty.verdict == SyncVerdict::Unknown && !empty.arrivalTimeSec);
    // Zero-distance group lands at 0.
    auto still = planSyncArrival({{"a", 0.0, 90.0, 180.0}}, std::nullopt);
    CHECK(still.verdict == SyncVerdict::Ready && near(*still.arrivalTimeSec, 0.0));
    CHECK(near(*still.entries[0].scaledPeakVelDegPerSec, 0.0));
    // Bad target time.
    CHECK(planSyncArrival(group, -1.0).verdict == SyncVerdict::Invalid);
}

static void testAnglesAndSettling() {
    CHECK(near(*shortestAngularDeltaDeg(350.0, 10.0), 20.0));
    CHECK(near(*shortestAngularDeltaDeg(10.0, 350.0), -20.0));
    CHECK(near(*shortestAngularDeltaDeg(0.0, 180.0), 180.0));  // tie -> +180
    CHECK(near(*shortestAngularDeltaDeg(0.0, -180.0), 180.0));
    CHECK(near(*shortestAngularDeltaDeg(45.0, 45.0), 0.0));
    CHECK(near(*shortestAngularDeltaDeg(0.0, 720.0), 0.0));
    CHECK(near(*longestAngularDeltaDeg(350.0, 10.0), -340.0));
    CHECK(near(*longestAngularDeltaDeg(45.0, 45.0), 0.0));
    CHECK(!shortestAngularDeltaDeg(kNaN, 0.0));
    CHECK(wholeRevolutions(750.0) == 2);
    CHECK(wholeRevolutions(-750.0) == -2);
    CHECK(near(*revolutionRemainderDeg(750.0), 30.0));
    CHECK(near(*revolutionRemainderDeg(-750.0), -30.0));
    CHECK(near(*cableWrapTurnsAfter(1.5, 180.0), 2.0));
    CHECK(near(*cableWrapTurnsAfter(0.0, -360.0), -1.0));
    CHECK(cableWrapWithinLimit(2.0, 2.0) == true); // boundary inside
    CHECK(cableWrapWithinLimit(-2.5, 2.0) == false);
    CHECK(!cableWrapWithinLimit(1.0, -1.0));

    CHECK(near(*settlingResidualDeg(2.0, 0.5, 0.0), 2.0));
    CHECK(near(*settlingResidualDeg(2.0, 0.5, 0.5), 2.0 / std::exp(1.0)));
    CHECK(near(*settlingTimeSec(2.0, 0.5, 2.0 / std::exp(1.0)), 0.5, 1e-9));
    CHECK(near(*settlingTimeSec(2.0, 0.5, 3.0), 0.0)); // already settled
    CHECK(!settlingTimeSec(2.0, 0.5, 0.0));            // never reaches zero
    CHECK(!settlingResidualDeg(2.0, 0.0, 1.0));
    CHECK(!settlingResidualDeg(-1.0, 0.5, 1.0));
}

int main() {
    testGelStacks();
    testBarnDoorAndSnoot();
    testGelCuts();
    testFit();
    testCurves();
    testQuantisation();
    testFadeAndPwm();
    testDimToWarm();
    testProfiles();
    testMoveTimeInverses();
    testSyncArrival();
    testAnglesAndSettling();
    std::printf("fix15: %d checks, %d fails\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

// Fixture depth-13 tests (lumen::fix13). Standalone build: see README.md.
#include "lumen/fix13/fix13.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix13;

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

// ------------------------------------------------------------- strobe
static void testStrobeConversions() {
    CHECK(strobePeriodSeconds(4.0) && near(*strobePeriodSeconds(4.0), 0.25));
    CHECK(!strobePeriodSeconds(0.0)); // off has no period
    CHECK(!strobePeriodSeconds(-1.0));
    CHECK(!strobePeriodSeconds(kNaN));
    CHECK(strobeRateHz(0.25) && near(*strobeRateHz(0.25), 4.0));
    CHECK(!strobeRateHz(0.0));

    CHECK(pulseWidthSeconds(10.0, 0.1) && near(*pulseWidthSeconds(10.0, 0.1), 0.01));
    CHECK(pulseWidthSeconds(10.0, 1.0) && near(*pulseWidthSeconds(10.0, 1.0), 0.1));
    CHECK(!pulseWidthSeconds(0.0, 0.5));
    CHECK(!pulseWidthSeconds(10.0, 0.0));
    CHECK(!pulseWidthSeconds(10.0, 1.5));
    CHECK(dutyFraction(10.0, 0.01) && near(*dutyFraction(10.0, 0.01), 0.1));
    CHECK(!dutyFraction(10.0, 0.2)); // pulse longer than period
    CHECK(darkGapSeconds(10.0, 0.1) && near(*darkGapSeconds(10.0, 0.1), 0.09));
    CHECK(darkGapSeconds(10.0, 1.0) && near(*darkGapSeconds(10.0, 1.0), 0.0));

    // Flash starts in [0, window): exact multiples do not double-count.
    CHECK(flashesInWindow(2.0, 1.0) && *flashesInWindow(2.0, 1.0) == 2);
    CHECK(flashesInWindow(2.5, 1.0) && *flashesInWindow(2.5, 1.0) == 3);
    CHECK(flashesInWindow(0.0, 1.0) && *flashesInWindow(0.0, 1.0) == 0);
    CHECK(flashesInWindow(3.0, 0.5) && *flashesInWindow(3.0, 0.5) == 2);
    CHECK(!flashesInWindow(2.0, 0.0));
    CHECK(!flashesInWindow(-2.0, 1.0));

    CHECK(flashesDuringRamp(0.0, 10.0, 2.0) && near(*flashesDuringRamp(0.0, 10.0, 2.0), 10.0));
    CHECK(flashesDuringRamp(5.0, 5.0, 3.0) && near(*flashesDuringRamp(5.0, 5.0, 3.0), 15.0));
    CHECK(!flashesDuringRamp(-1.0, 5.0, 1.0));
    CHECK(rampDurationForFlashes(0.0, 10.0, 10.0) &&
          near(*rampDurationForFlashes(0.0, 10.0, 10.0), 2.0));
    CHECK(rampDurationForFlashes(0.0, 0.0, 0.0) &&
          near(*rampDurationForFlashes(0.0, 0.0, 0.0), 0.0));
    CHECK(!rampDurationForFlashes(0.0, 0.0, 5.0)); // never accumulates
}

static void testStrobeEnergyPhase() {
    CHECK(energyPerFlashJ(100.0, 0.01) && near(*energyPerFlashJ(100.0, 0.01), 1.0));
    CHECK(!energyPerFlashJ(-100.0, 0.01));
    CHECK(averagePowerW(100.0, 0.1) && near(*averagePowerW(100.0, 0.1), 10.0));
    CHECK(averagePowerW(100.0, 0.0) && near(*averagePowerW(100.0, 0.0), 0.0));
    CHECK(!averagePowerW(100.0, 1.1));
    CHECK(peakPowerW(10.0, 0.1) && near(*peakPowerW(10.0, 0.1), 100.0));
    CHECK(!peakPowerW(10.0, 0.0));
    CHECK(!peakPowerW(0.0, 0.0)); // undefined, not 0

    auto cap = maxDutyForAveragePower(100.0, 10.0);
    CHECK(cap && near(cap->maxDutyFraction, 0.1) && !cap->clamped);
    auto capFull = maxDutyForAveragePower(100.0, 150.0);
    CHECK(capFull && near(capFull->maxDutyFraction, 1.0) && capFull->clamped);
    auto capExact = maxDutyForAveragePower(100.0, 100.0);
    CHECK(capExact && near(capExact->maxDutyFraction, 1.0) && !capExact->clamped);
    auto capZeroPeak = maxDutyForAveragePower(0.0, 10.0);
    CHECK(capZeroPeak && near(capZeroPeak->maxDutyFraction, 1.0) && capZeroPeak->clamped);
    CHECK(!maxDutyForAveragePower(100.0, -1.0));

    auto aligned = phaseSpread({10.0, 10.0, 370.0});
    CHECK(aligned && near(aligned->spreadDeg, 0.0) && near(aligned->meanResultant, 1.0));
    CHECK(aligned && aligned->meanPhaseDeg && near(*aligned->meanPhaseDeg, 10.0, 1e-9));
    auto opposed = phaseSpread({0.0, 180.0});
    CHECK(opposed && near(opposed->spreadDeg, 180.0) && near(opposed->meanResultant, 0.0, 1e-9));
    CHECK(opposed && !opposed->meanPhaseDeg); // mean undefined, not invented
    auto trio = phaseSpread({0.0, 120.0, 240.0});
    CHECK(trio && near(trio->spreadDeg, 240.0) && near(trio->meanResultant, 0.0, 1e-9));
    auto single = phaseSpread({-90.0});
    CHECK(single && near(single->spreadDeg, 0.0) && single->meanPhaseDeg &&
          near(*single->meanPhaseDeg, 270.0, 1e-9));
    CHECK(!phaseSpread({}));
    CHECK(!phaseSpread({0.0, kNaN})); // unknown phase not dropped

    CHECK(alignDelaySeconds(90.0, 0.0, 2.0) && near(*alignDelaySeconds(90.0, 0.0, 2.0), 0.375));
    CHECK(alignDelaySeconds(0.0, 0.0, 2.0) && near(*alignDelaySeconds(0.0, 0.0, 2.0), 0.0));
    CHECK(!alignDelaySeconds(0.0, 0.0, 0.0));
}

static void testStrobeVerdicts() {
    FlashLimit limit;
    limit.maxRateHz = 3.0;
    limit.maxFlashes = 3;
    limit.windowSeconds = 1.0;
    CHECK(validateFlashLimit(limit).empty());
    CHECK(hasCode(validateFlashLimit(FlashLimit{}), "empty_limit"));

    StrobeFixture ok{"A", 3.0, 0.1, 100.0}; // exactly at both limits: Within
    auto a = assessStrobe(ok, limit);
    CHECK(a.verdict == FlashVerdict::Within);
    CHECK(a.flashesInWindow && *a.flashesInWindow == 3);
    CHECK(a.averageW && near(*a.averageW, 10.0));

    StrobeFixture fast{"B", 3.1, std::nullopt, std::nullopt};
    CHECK(assessStrobe(fast, limit).verdict == FlashVerdict::Exceeds);
    // Rate under maxRate but too many starts in the window still exceeds:
    FlashLimit windowOnly;
    windowOnly.maxFlashes = 2;
    windowOnly.windowSeconds = 1.0;
    CHECK(assessStrobe(StrobeFixture{"C", 2.5, {}, {}}, windowOnly).verdict ==
          FlashVerdict::Exceeds); // 3 starts
    StrobeFixture off{"D", 0.0, 0.0, 100.0};
    CHECK(assessStrobe(off, limit).verdict == FlashVerdict::Within);
    StrobeFixture unknown{"E", std::nullopt, 0.1, 100.0};
    auto u = assessStrobe(unknown, limit);
    CHECK(u.verdict == FlashVerdict::Unknown && hasCode(u.issues, "unknown_rate"));
    CHECK(u.averageW && near(*u.averageW, 10.0)); // known figures still reported
    // No declared limit: nothing is Within.
    CHECK(assessStrobe(ok, FlashLimit{}).verdict == FlashVerdict::Unknown);
    StrobeFixture bad{"F", -1.0, {}, {}};
    CHECK(assessStrobe(bad, limit).verdict == FlashVerdict::Invalid);
    StrobeFixture badDuty{"G", 1.0, 1.5, {}};
    CHECK(assessStrobe(badDuty, limit).verdict == FlashVerdict::Invalid);

    auto report = evaluateStrobe({ok, fast, unknown, bad, ok}, limit);
    CHECK(report.within == 2 && report.exceeds == 1 && report.unknown == 1 &&
          report.invalid == 1);
    CHECK(report.passRate && near(*report.passRate, 2.0 / 3.0));
    CHECK(report.worstId && *report.worstId == "B");
    CHECK(hasCode(report.issues, "duplicate_id"));
    auto noneAssessed = evaluateStrobe({unknown}, limit);
    CHECK(!noneAssessed.passRate); // unknowns never inflate the rate
    CHECK(std::string(kStrobeDisclaimer).find("not a") != std::string::npos);
}

// ------------------------------------------------------------- wheel
static void testWheelLayout() {
    CHECK(near(normalizeDeg360(-90.0), 270.0));
    CHECK(near(normalizeDeg360(720.0), 0.0));
    CHECK(std::isnan(normalizeDeg360(kNaN)));
    CHECK(near(shortestRotationDeg(350.0, 10.0), 20.0));
    CHECK(near(shortestRotationDeg(10.0, 350.0), -20.0));
    CHECK(near(shortestRotationDeg(0.0, 180.0), 180.0)); // deterministic tie
    CHECK(near(shortestRotationDeg(0.0, 540.0), 180.0));

    WheelSpec spec{8, 0.0, 20.0};
    CHECK(validateWheel(spec).empty());
    CHECK(slotPitchDeg(spec) && near(*slotPitchDeg(spec), 45.0));
    CHECK(slotAngleDeg(spec, 2) && near(*slotAngleDeg(spec, 2), 90.0));
    CHECK(!slotAngleDeg(spec, 8));
    CHECK(!slotAngleDeg(spec, -1));
    WheelSpec offset{4, 350.0, std::nullopt};
    CHECK(slotAngleDeg(offset, 1) && near(*slotAngleDeg(offset, 1), 80.0));
    CHECK(!slotPitchDeg(WheelSpec{0, 0.0, {}}));
    CHECK(hasCode(validateWheel(WheelSpec{0, 0.0, {}}), "invalid_slot_count"));
    CHECK(aperturePitchFraction(spec) && near(*aperturePitchFraction(spec), 20.0 / 45.0));
    CHECK(!aperturePitchFraction(offset)); // aperture unknown
    WheelSpec wide{8, 0.0, 60.0};
    CHECK(aperturePitchFraction(wide) && *aperturePitchFraction(wide) > 1.0);

    auto nearSlot = nearestSlot(spec, 100.0);
    CHECK(nearSlot && nearSlot->index == 2 && near(nearSlot->residualDeg, -10.0));
    auto tie = nearestSlot(spec, 22.5); // midway slot0/slot1: lower index
    CHECK(tie && tie->index == 0 && near(tie->residualDeg, -22.5));
    CHECK(!nearestSlot(spec, kNaN));
    CHECK(isIndexed(spec, 91.0, 2.0) && *isIndexed(spec, 91.0, 2.0));
    CHECK(isIndexed(spec, 100.0, 2.0) && !*isIndexed(spec, 100.0, 2.0));
    CHECK(!isIndexed(spec, 90.0, -1.0));

    CHECK(splitAngleDeg(spec, 7, 0.5) && near(*splitAngleDeg(spec, 7, 0.5), 337.5));
    CHECK(splitAngleDeg(spec, 7, 1.0) && near(*splitAngleDeg(spec, 7, 1.0), 0.0));
    CHECK(!splitAngleDeg(spec, 0, 1.5));
    CHECK(indexErrorDeg(350.0, 10.0) && near(*indexErrorDeg(350.0, 10.0), 20.0));
    CHECK(!indexErrorDeg(kNaN, 10.0));
}

static void testWheelMotionSpin() {
    CHECK(shortestDirection(350.0, 10.0) == WheelDirection::Clockwise);
    CHECK(shortestDirection(10.0, 350.0) == WheelDirection::CounterClockwise);
    CHECK(shortestDirection(45.0, 45.0) == WheelDirection::None);
    CHECK(indexTimeSeconds(350.0, 10.0, 20.0) &&
          near(*indexTimeSeconds(350.0, 10.0, 20.0), 1.0));
    CHECK(!indexTimeSeconds(0.0, 90.0, 0.0));

    // Trapezoid: 180 deg, slew 90 deg/s, accel 90 deg/s2.
    // Ramp distance v^2/a = 90, cruise 90 deg at 90 deg/s = 1 s, ramps 1 s each.
    auto trap = trapezoidMove(0.0, 180.0, 90.0, 90.0);
    CHECK(trap && near(trap->distanceDeg, 180.0) && near(trap->peakDegPerSec, 90.0));
    CHECK(trap && near(trap->accelSeconds, 1.0) && near(trap->cruiseSeconds, 1.0) &&
          near(trap->totalSeconds, 3.0));
    // Triangular: 22.5 deg never reaches slew; peak sqrt(22.5*90)=45.
    auto tri = trapezoidMove(0.0, 22.5, 90.0, 90.0);
    CHECK(tri && near(tri->peakDegPerSec, 45.0) && near(tri->cruiseSeconds, 0.0) &&
          near(tri->totalSeconds, 1.0));
    // Boundary: distance exactly v^2/a -> cruise 0 at full peak.
    auto edge = trapezoidMove(0.0, 90.0, 90.0, 90.0);
    CHECK(edge && near(edge->peakDegPerSec, 90.0) && near(edge->cruiseSeconds, 0.0) &&
          near(edge->totalSeconds, 2.0));
    auto still = trapezoidMove(45.0, 45.0, 90.0, 90.0);
    CHECK(still && near(still->totalSeconds, 0.0) && near(still->distanceDeg, 0.0));
    CHECK(!trapezoidMove(0.0, 90.0, 90.0, 0.0));
    // Trapezoid is never faster than the constant-speed idealisation.
    CHECK(trap->totalSeconds >= *indexTimeSeconds(0.0, 180.0, 90.0));

    WheelSpec spec{8, 0.0, 20.0};
    CHECK(rpmToDegPerSec(60.0) && near(*rpmToDegPerSec(60.0), 360.0));
    CHECK(rpmToDegPerSec(-30.0) && near(*rpmToDegPerSec(-30.0), -180.0));
    CHECK(degPerSecToRpm(360.0) && near(*degPerSecToRpm(360.0), 60.0));
    CHECK(slotPassHz(spec, 60.0) && near(*slotPassHz(spec, 60.0), 8.0));
    CHECK(slotPassHz(spec, -60.0) && near(*slotPassHz(spec, -60.0), 8.0));
    CHECK(slotPassHz(spec, 0.0) && near(*slotPassHz(spec, 0.0), 0.0));
    CHECK(apertureDwellSeconds(spec, 60.0) &&
          near(*apertureDwellSeconds(spec, 60.0), 20.0 / 360.0));
    CHECK(!apertureDwellSeconds(spec, 0.0)); // stopped: unbounded, not inf
    CHECK(!apertureDwellSeconds(WheelSpec{8, 0.0, {}}, 60.0));
    CHECK(rpmForSlotPassHz(spec, 8.0) && near(*rpmForSlotPassHz(spec, 8.0), 60.0));
    CHECK(!rpmForSlotPassHz(spec, -1.0));
}

static void testWheelPlan() {
    WheelSpec spec{8, 0.0, std::nullopt};
    WheelRequest ready{"W1", spec, 2, 350.0, 20.0, std::nullopt};
    WheelRequest trap{"W2", spec, 4, 0.0, 90.0, 90.0};
    WheelRequest unknown{"W3", spec, 1, std::nullopt, 20.0, std::nullopt};
    WheelRequest noSlew{"W4", spec, 1, 0.0, std::nullopt, std::nullopt};
    WheelRequest badSlot{"W5", spec, 9, 0.0, 20.0, std::nullopt};
    auto report = planWheelMoves({ready, trap, unknown, noSlew, badSlot, ready});
    CHECK(report.ready == 3 && report.unknown == 2 && report.invalid == 1);
    CHECK(report.entries[0].rotationDeg && near(*report.entries[0].rotationDeg, 100.0));
    CHECK(report.entries[0].moveSeconds && near(*report.entries[0].moveSeconds, 5.0));
    CHECK(report.entries[1].moveSeconds && near(*report.entries[1].moveSeconds, 3.0));
    CHECK(report.entries[2].verdict == WheelVerdict::Unknown &&
          !report.entries[2].moveSeconds); // unknown is not a zero move
    CHECK(report.entries[4].verdict == WheelVerdict::Invalid &&
          hasCode(report.entries[4].issues, "invalid_slot"));
    CHECK(report.slowestId && *report.slowestId == "W1");
    CHECK(hasCode(report.issues, "duplicate_id"));
}

// ------------------------------------------------------------- outdoor
static void testWind() {
    CHECK(kmhToMs(36.0) && near(*kmhToMs(36.0), 10.0));
    CHECK(msToKmh(10.0) && near(*msToKmh(10.0), 36.0));
    CHECK(mphToMs(10.0) && near(*mphToMs(10.0), 4.4704, 1e-9));
    CHECK(knotsToMs(1.0) && near(*knotsToMs(1.0), 1852.0 / 3600.0, 1e-12));
    CHECK(!kmhToMs(-1.0));
    CHECK(beaufort(0.0) && *beaufort(0.0) == 0);
    CHECK(beaufort(0.29) && *beaufort(0.29) == 0);
    CHECK(beaufort(0.3) && *beaufort(0.3) == 1);
    CHECK(beaufort(10.7) && *beaufort(10.7) == 5);
    CHECK(beaufort(10.8) && *beaufort(10.8) == 6);
    CHECK(beaufort(40.0) && *beaufort(40.0) == 12);
    CHECK(!beaufort(-1.0));
    CHECK(gustMs(10.0, 1.5) && near(*gustMs(10.0, 1.5), 15.0));
    CHECK(!gustMs(10.0, 0.9)); // gust factor below 1 is not a gust

    CHECK(dynamicPressurePa(10.0) && near(*dynamicPressurePa(10.0), 61.25, 1e-9));
    CHECK(dynamicPressurePa(0.0) && near(*dynamicPressurePa(0.0), 0.0));
    CHECK(!dynamicPressurePa(10.0, 0.0));
    CHECK(dragForceN(10.0, 0.5, 1.2) && near(*dragForceN(10.0, 0.5, 1.2), 36.75, 1e-9));
    CHECK(!dragForceN(10.0, -0.5, 1.2));
    CHECK(forceScaleForSpeedFactor(1.5) && near(*forceScaleForSpeedFactor(1.5), 2.25));
    // Gust force = mean force * factor^2, and the inverse round-trips.
    auto gustForce = dragForceN(*gustMs(10.0, 1.5), 0.5, 1.2);
    CHECK(gustForce && near(*gustForce, 36.75 * 2.25, 1e-9));
    CHECK(windMsForForceN(36.75, 0.5, 1.2) && near(*windMsForForceN(36.75, 0.5, 1.2), 10.0, 1e-9));
    CHECK(!windMsForForceN(36.75, 0.0, 1.2));
    CHECK(overturningMomentNm(36.75, 2.0) && near(*overturningMomentNm(36.75, 2.0), 73.5));
    CHECK(restoringMomentNm(20.0, 0.4) &&
          near(*restoringMomentNm(20.0, 0.4), 20.0 * kGravityMs2 * 0.4, 1e-9));
}

static void testStability() {
    // F=36.75 N at 10 m/s, overturning 73.5 Nm, restoring ~78.45 Nm: SF~1.067.
    OutdoorFixture fixture{"F1", 0.5, 1.2, 2.0, 20.0, 0.4};
    auto marginal = assessStability(fixture, 10.0, 1.5);
    CHECK(marginal.verdict == StabilityVerdict::Marginal);
    CHECK(marginal.safetyFactor && near(*marginal.safetyFactor, 78.4532 / 73.5, 1e-4));
    CHECK(assessStability(fixture, 10.0, 1.0).verdict == StabilityVerdict::Stable);
    auto storm = assessStability(fixture, 20.0, 1.5); // force x4
    CHECK(storm.verdict == StabilityVerdict::Unstable);
    CHECK(storm.safetyFactor && *storm.safetyFactor < 1.0);
    // No declared required factor: never Stable, figures still reported.
    auto noFactor = assessStability(fixture, 10.0, std::nullopt);
    CHECK(noFactor.verdict == StabilityVerdict::Unknown && noFactor.forceN);
    OutdoorFixture unknownMass{"F2", 0.5, 1.2, 2.0, std::nullopt, 0.4};
    auto unknown = assessStability(unknownMass, 10.0, 1.5);
    CHECK(unknown.verdict == StabilityVerdict::Unknown && unknown.forceN &&
          !unknown.restoringNm);
    OutdoorFixture bad{"F3", -0.5, 1.2, 2.0, 20.0, 0.4};
    CHECK(assessStability(bad, 10.0, 1.5).verdict == StabilityVerdict::Invalid);
    CHECK(assessStability(fixture, -1.0, 1.5).verdict == StabilityVerdict::Invalid);
    CHECK(assessStability(fixture, 10.0, 0.0).verdict == StabilityVerdict::Invalid);
    auto calm = assessStability(fixture, 0.0, 1.5);
    CHECK(calm.verdict == StabilityVerdict::Stable && !calm.safetyFactor);

    auto report = evaluateOutdoor({fixture, unknownMass, bad, fixture}, 10.0, 1.5);
    CHECK(report.marginal == 2 && report.unknown == 1 && report.invalid == 1);
    CHECK(near(report.knownForceTotalN, 36.75 * 3, 1e-9)); // invalid adds nothing
    CHECK(report.forceUnknownCount == 1);                    // total is a lower bound
    CHECK(report.lowestSafetyId && *report.lowestSafetyId == "F1");
    CHECK(!report.issues.empty());
    CHECK(std::string(kOutdoorDisclaimer).find("not structural") != std::string::npos);
}

static void testIpTemperature() {
    auto ip65 = parseIpRating("IP65");
    CHECK(ip65 && ip65->solids && *ip65->solids == 6 && ip65->liquids && *ip65->liquids == 5 &&
          !ip65->kSuffix);
    auto ip69k = parseIpRating(" ip69k ");
    CHECK(ip69k && ip69k->kSuffix && ip69k->liquids && *ip69k->liquids == 9);
    auto ipx5 = parseIpRating("IPX5");
    CHECK(ipx5 && !ipx5->solids && ipx5->liquids && *ipx5->liquids == 5);
    CHECK(!parseIpRating("IP7"));    // too short
    CHECK(!parseIpRating("IP75"));   // solids max 6
    CHECK(!parseIpRating("IP6A"));   // not a digit/X
    CHECK(!parseIpRating("65"));     // missing IP
    CHECK(!parseIpRating("IP65KX")); // trailing junk
    CHECK(!parseIpRating(""));

    CHECK(ipMeets(*ip65, *parseIpRating("IP65")) == IpVerdict::Meets);
    CHECK(ipMeets(*ip65, *parseIpRating("IP54")) == IpVerdict::Meets);
    CHECK(ipMeets(*ip65, *parseIpRating("IP66")) == IpVerdict::Below);
    CHECK(ipMeets(*ipx5, *parseIpRating("IP65")) == IpVerdict::Unknown); // X never meets
    CHECK(ipMeets(*ip65, *parseIpRating("IPX5")) == IpVerdict::Meets);
    // Immersion 7 does not by itself prove jets 5: Unknown, not Meets.
    CHECK(ipMeets(*parseIpRating("IP67"), *ip65) == IpVerdict::Unknown);
    CHECK(ipMeets(*parseIpRating("IP67"), *parseIpRating("IP67")) == IpVerdict::Meets);
    CHECK(ipMeets(*ip69k, *ip65) == IpVerdict::Meets);
    IpRating malformed{9, 5, false};
    CHECK(ipMeets(malformed, *ip65) == IpVerdict::Invalid);

    auto within = checkTemperature(20.0, -10.0, 40.0);
    CHECK(within.verdict == TemperatureVerdict::Within && within.marginK &&
          near(*within.marginK, 20.0));
    CHECK(checkTemperature(40.0, -10.0, 40.0).verdict == TemperatureVerdict::Within);
    auto above = checkTemperature(45.0, -10.0, 40.0);
    CHECK(above.verdict == TemperatureVerdict::AboveMax && above.marginK &&
          near(*above.marginK, -5.0));
    auto below = checkTemperature(-15.0, -10.0, 40.0);
    CHECK(below.verdict == TemperatureVerdict::BelowMin && below.marginK &&
          near(*below.marginK, -5.0));
    CHECK(checkTemperature(std::nullopt, -10.0, 40.0).verdict == TemperatureVerdict::Unknown);
    CHECK(checkTemperature(20.0, std::nullopt, std::nullopt).verdict ==
          TemperatureVerdict::Unknown);
    auto oneBound = checkTemperature(20.0, std::nullopt, 40.0);
    CHECK(oneBound.verdict == TemperatureVerdict::Within && oneBound.marginK &&
          near(*oneBound.marginK, 20.0));
    CHECK(checkTemperature(20.0, 40.0, -10.0).verdict == TemperatureVerdict::Invalid);
    CHECK(checkTemperature(kNaN, -10.0, 40.0).verdict == TemperatureVerdict::Invalid);
}

int main() {
    testStrobeConversions();
    testStrobeEnergyPhase();
    testStrobeVerdicts();
    testWheelLayout();
    testWheelMotionSpin();
    testWheelPlan();
    testWind();
    testStability();
    testIpTemperature();
    std::printf("fix13: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

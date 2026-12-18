// Fixture depth-20 tests (lumen::fix20). Standalone build: see README.md.
#include "lumen/fix20/fix20.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix20;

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
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kInf = std::numeric_limits<double>::infinity();
static const double kPi = 3.14159265358979323846;

// -------------------------------------------------------------- catenary
static void testCatenary() {
    // Anchor: a = 5, half-span 5 (u = 1): sag = 5(cosh1-1), length
    // = 10*sinh1.
    const double sag = 5.0 * (std::cosh(1.0) - 1.0); // 2.7154...
    CatenaryCase c;
    c.spanM = 10.0;
    c.sagM = sag;
    c.linearMassKgPerM = 0.5;
    CHECK(isValidCatenaryCase(c));
    CHECK(near(*catenaryParameterM(c), 5.0, 1e-9));
    CHECK(near(*cableLengthM(c), 10.0 * std::sinh(1.0), 1e-9));
    CHECK(*cableLengthM(c) > c.spanM);
    CHECK(near(*extraLengthM(c), *cableLengthM(c) - 10.0, 1e-12));
    CHECK(near(*extraLengthPercent(c), 10.0 * *extraLengthM(c), 1e-9));
    CHECK(near(*supportAngleDeg(c), std::atan(std::sinh(1.0)) * 180.0 / kPi, 1e-9));
    CHECK(near(*horizontalTensionN(c), 0.5 * 9.80665 * 5.0, 1e-9));
    CHECK(near(*maxTensionN(c), 0.5 * 9.80665 * (5.0 + sag), 1e-9));
    CHECK(*maxTensionN(c) > *horizontalTensionN(c));
    // Vertical component at support carries half the cable weight:
    // sqrt(Tmax^2 - H^2) = lambda*g*length/2.
    const double vert = std::sqrt(*maxTensionN(c) * *maxTensionN(c) -
                                  *horizontalTensionN(c) * *horizontalTensionN(c));
    CHECK(near(vert, 0.5 * 9.80665 * *cableLengthM(c) / 2.0, 1e-6));

    // Clearance arithmetic and inverse.
    CHECK(near(*lowestPointHeightM(c, 6.0), 6.0 - sag, 1e-12));
    CHECK(near(*clearanceMarginM(c, 6.0, 3.0), 3.0 - sag, 1e-12));
    CHECK(near(*supportHeightForClearanceM(c, 3.0), 3.0 + sag, 1e-12));
    CHECK(!lowestPointHeightM(c, -1.0));
    CHECK(!clearanceMarginM(c, 6.0, kNaN));

    // Inverses round-trip.
    CHECK(near(*sagForLengthM(10.0, *cableLengthM(c)), sag, 1e-9));
    CHECK(near(*sagForHorizontalTensionM(c, *horizontalTensionN(c)), sag, 1e-9));
    CHECK(!sagForLengthM(10.0, 10.0));  // taut: refused
    CHECK(!sagForLengthM(10.0, 9.0));   // impossible
    CHECK(!sagForLengthM(10.0, 1e6));   // leaves declared domain
    CHECK(!sagForHorizontalTensionM(c, 0.0));
    CHECK(!sagForHorizontalTensionM(c, 1e-9)); // sag beyond domain

    // Unknown linear mass: geometry known, tension unknown.
    CatenaryCase unknownMass = c;
    unknownMass.linearMassKgPerM.reset();
    CHECK(isValidCatenaryCase(unknownMass));
    CHECK(cableLengthM(unknownMass).has_value());
    CHECK(!horizontalTensionN(unknownMass));
    CHECK(!maxTensionN(unknownMass));
    CHECK(!sagForHorizontalTensionM(unknownMass, 100.0));

    // Small sag: extra length ~ 8*sag^2/(3*span), angle small,
    // parabolic approximation close and inside its domain.
    CatenaryCase shallow;
    shallow.spanM = 10.0;
    shallow.sagM = 0.1;
    CHECK(near(*extraLengthM(shallow), 8.0 * 0.01 / 30.0, 1e-6));
    CHECK(*supportAngleDeg(shallow) < 3.0);
    CHECK(parabolicLengthApproxM(shallow).has_value());
    CHECK(std::abs(*parabolicLengthErrorM(shallow)) < 1e-5);
    // Deep sag: parabolic series refused beyond r = 0.25, exact fine.
    CHECK(!parabolicLengthApproxM(c)); // r = 0.27
    CHECK(!parabolicLengthErrorM(c));
    CatenaryCase atBound;
    atBound.spanM = 10.0;
    atBound.sagM = 2.5; // r exactly 0.25 passes
    CHECK(parabolicLengthApproxM(atBound).has_value());

    // Deeper sag at fixed span: more cable, steeper, less tension
    // per unit weight (larger sag, smaller a... a shrinks, H drops).
    CatenaryCase deep = c;
    deep.sagM = 5.0;
    CHECK(*cableLengthM(deep) > *cableLengthM(c));
    CHECK(*supportAngleDeg(deep) > *supportAngleDeg(c));
    CHECK(*horizontalTensionN(deep) < *horizontalTensionN(c));

    // Validation / honesty refusals.
    CatenaryCase bad = c;
    bad.sagM = 0.0;
    CHECK(!isValidCatenaryCase(bad));
    CHECK(!cableLengthM(bad));
    bad = c;
    bad.sagM = 20.1; // > 2*span
    CHECK(!isValidCatenaryCase(bad));
    bad.sagM = 20.0; // boundary of declared domain passes
    CHECK(isValidCatenaryCase(bad));
    CHECK(cableLengthM(bad).has_value());
    bad = c;
    bad.spanM = kInf;
    CHECK(!isValidCatenaryCase(bad));
    bad = c;
    bad.linearMassKgPerM = 0.0;
    CHECK(!isValidCatenaryCase(bad));
    bad = c;
    bad.gravityMps2 = -1.0;
    CHECK(!isValidCatenaryCase(bad));
    CHECK(!validateCatenaryCase(bad).empty());

    // Fleet: pass / below+unknown precedence / unknown / empty /
    // invalid-with-absent-partner / touching boundary.
    const CatenaryEntry ok{"ok", c, 6.0, 3.0};
    const CatenaryEntry low{"low", c, 5.0, 3.0}; // margin 2-sag < 0
    const CatenaryEntry unk{"unk", c, std::nullopt, 3.0};
    auto rep = catenaryFleetReport({ok});
    CHECK(rep.verdict == CatenaryVerdict::MeetsClearance);
    CHECK(rep.knownCount == 1 && rep.worstName == "ok");
    CHECK(std::string(rep.disclaimer) == kCatenaryDisclaimer);
    rep = catenaryFleetReport({low, unk});
    CHECK(rep.verdict == CatenaryVerdict::BelowClearance); // not masked
    CHECK(rep.belowNames.size() == 1 && rep.unknownNames.size() == 1);
    rep = catenaryFleetReport({unk});
    CHECK(rep.verdict == CatenaryVerdict::Unknown);
    rep = catenaryFleetReport({});
    CHECK(rep.verdict == CatenaryVerdict::Unknown && rep.knownCount == 0);
    const CatenaryEntry touching{"touch", c, 3.0 + sag, 3.0};
    rep = catenaryFleetReport({touching});
    CHECK(rep.verdict == CatenaryVerdict::MeetsClearance);
    CHECK(near(*rep.worstMarginM, 0.0, 1e-12));
    CatenaryEntry invalid{"bad", c, -1.0, std::nullopt};
    rep = catenaryFleetReport({ok, invalid});
    CHECK(rep.verdict == CatenaryVerdict::Invalid);
    CHECK(!rep.issues.empty());
    CHECK(std::string(toString(CatenaryVerdict::BelowClearance)) == "BelowClearance");
}

// ----------------------------------------------------------------- clamp
static void testClamp() {
    ClampCase c;
    c.boltDiameterM = 0.01;
    c.torqueNm = 20.0;
    c.nutFactorK = 0.2;
    c.frictionCoeff = 0.3;
    c.boltCount = 2;
    c.frictionInterfaces = 1;
    CHECK(isValidClampCase(c));
    CHECK(near(*preloadPerBoltN(c), 10000.0, 1e-9)); // 20/(0.2*0.01)
    CHECK(near(*totalNormalForceN(c), 20000.0, 1e-9));
    CHECK(near(*slipCapacityN(c), 6000.0, 1e-9));    // 0.3*20000*1
    CHECK(near(*nominalBoltStressPa(c), 10000.0 / (kPi * 1e-4 / 4.0), 1e-3));
    CHECK(near(*contactPressurePa(c, 0.002), 1e7, 1e-3));
    CHECK(!contactPressurePa(c, 0.0));

    // Inverses round-trip: load 3000, SF 2 exactly meets capacity.
    CHECK(near(*requiredPreloadPerBoltN(c, 3000.0, 2.0), 10000.0, 1e-9));
    CHECK(near(*requiredTorqueNm(c, 3000.0, 2.0), 20.0, 1e-9));
    CHECK(near(*utilisation(c, 3000.0, 2.0), 1.0, 1e-12));
    CHECK(near(*slipMarginN(c, 3000.0, 2.0), 0.0, 1e-9));
    CHECK(*slipMarginN(c, 3001.0, 2.0) < 0.0);
    CHECK(*utilisation(c, 1500.0, 2.0) < 1.0);
    // More interfaces / bolts scale capacity linearly.
    ClampCase more = c;
    more.frictionInterfaces = 2;
    CHECK(near(*slipCapacityN(more), 12000.0, 1e-9));
    CHECK(near(*requiredPreloadPerBoltN(more, 3000.0, 2.0), 5000.0, 1e-9));

    // Zero torque / zero friction are honestly zero capacity.
    ClampCase loose = c;
    loose.torqueNm = 0.0;
    CHECK(near(*preloadPerBoltN(loose), 0.0, 1e-12));
    CHECK(near(*slipCapacityN(loose), 0.0, 1e-12));
    CHECK(near(*utilisation(loose, 0.0, 2.0), 0.0, 1e-12));
    CHECK(!utilisation(loose, 1.0, 2.0)); // unbounded, not faked
    ClampCase slick = c;
    slick.frictionCoeff = 0.0;
    CHECK(near(*slipCapacityN(slick), 0.0, 1e-12));
    CHECK(!requiredPreloadPerBoltN(slick, 100.0, 1.5)); // friction cannot hold
    CHECK(!requiredTorqueNm(slick, 100.0, 1.5));

    // Unknown K / mu stay unknown, never defaulted.
    ClampCase noK = c;
    noK.nutFactorK.reset();
    CHECK(isValidClampCase(noK));
    CHECK(!preloadPerBoltN(noK));
    CHECK(!slipCapacityN(noK));
    CHECK(!nominalBoltStressPa(noK));
    CHECK(requiredPreloadPerBoltN(noK, 3000.0, 2.0).has_value()); // needs mu only
    CHECK(!requiredTorqueNm(noK, 3000.0, 2.0));
    ClampCase noMu = c;
    noMu.frictionCoeff.reset();
    CHECK(preloadPerBoltN(noMu).has_value());
    CHECK(!slipCapacityN(noMu));
    CHECK(!requiredPreloadPerBoltN(noMu, 3000.0, 2.0));
    CHECK(!utilisation(noMu, 1.0, 1.0));
    CHECK(!slipMarginN(noMu, 1.0, 1.0));

    // Refusals: SF below 1, negative load, out-of-domain K/mu.
    CHECK(!requiredPreloadPerBoltN(c, 100.0, 0.5));
    CHECK(!slipMarginN(c, -1.0, 2.0));
    CHECK(!utilisation(c, 100.0, kNaN));
    ClampCase bad = c;
    bad.nutFactorK = 0.0;
    CHECK(!isValidClampCase(bad));
    bad = c;
    bad.frictionCoeff = 2.1;
    CHECK(!isValidClampCase(bad));
    bad.frictionCoeff = 2.0; // declared boundary passes
    CHECK(isValidClampCase(bad));
    bad = c;
    bad.boltCount = 0;
    CHECK(!isValidClampCase(bad));
    bad = c;
    bad.torqueNm = kInf;
    CHECK(!isValidClampCase(bad));

    // Fleet.
    const ClampEntry ok{"ok", c, 2000.0, 2.0};
    const ClampEntry slip{"slip", c, 4000.0, 2.0};
    const ClampEntry unk{"unk", noMu, 100.0, 2.0}; // mu unknown
    auto rep = clampFleetReport({ok});
    CHECK(rep.verdict == ClampVerdict::WithinCapacity);
    CHECK(std::string(rep.disclaimer) == kClampDisclaimer);
    rep = clampFleetReport({slip, unk});
    CHECK(rep.verdict == ClampVerdict::ExceedsCapacity); // not masked
    CHECK(rep.exceedsNames.size() == 1 && rep.unknownNames.size() == 1);
    rep = clampFleetReport({unk});
    CHECK(rep.verdict == ClampVerdict::Unknown && rep.knownCount == 0);
    rep = clampFleetReport({});
    CHECK(rep.verdict == ClampVerdict::Unknown);
    const ClampEntry boundary{"edge", c, 3000.0, 2.0}; // margin exactly 0
    rep = clampFleetReport({boundary});
    CHECK(rep.verdict == ClampVerdict::WithinCapacity);
    ClampEntry invalid{"bad", c, 100.0, 0.5}; // SF < 1 present-but-invalid
    rep = clampFleetReport({ok, invalid});
    CHECK(rep.verdict == ClampVerdict::Invalid);
    CHECK(std::string(toString(ClampVerdict::Unknown)) == "Unknown");
}

// ------------------------------------------------------------- resonance
static void testResonance() {
    ResonanceCase c;
    c.massKg = 10.0;
    c.stiffnessNPerM = *stiffnessForFrequencyNPerM(10.0, 5.0);
    c.dampingRatio = 0.1;
    CHECK(isValidResonanceCase(c));
    CHECK(near(*naturalFrequencyHz(c), 5.0, 1e-12));
    CHECK(near(*naturalPeriodS(c), 0.2, 1e-12));
    CHECK(near(*dampedFrequencyHz(c), 5.0 * std::sqrt(0.99), 1e-12));
    CHECK(near(*effectiveStaticDeflectionM(c),
               *staticDeflectionForFrequencyM(5.0, 9.80665), 1e-12));
    CHECK(near(*criticalDampingCoeffNsPerM(c),
               2.0 * std::sqrt(*c.stiffnessNPerM * 10.0), 1e-9));
    CHECK(near(*dampingCoeffNsPerM(c), 0.1 * *criticalDampingCoeffNsPerM(c), 1e-9));
    CHECK(near(*massForFrequencyKg(*c.stiffnessNPerM, 5.0), 10.0, 1e-9));

    // Deflection-only route agrees; both-entered consistency exposed,
    // stiffness governs (declared precedence, not averaged).
    ResonanceCase byDefl;
    byDefl.massKg = 10.0;
    byDefl.staticDeflectionM = *staticDeflectionForFrequencyM(5.0, 9.80665);
    CHECK(near(*naturalFrequencyHz(byDefl), 5.0, 1e-9));
    CHECK(near(*effectiveStiffnessNPerM(byDefl), *c.stiffnessNPerM, 1e-6));
    ResonanceCase both = c;
    both.staticDeflectionM = *byDefl.staticDeflectionM * 2.0; // inconsistent
    CHECK(near(*stiffnessConsistencyRelDiff(both), 1.0, 1e-9));
    CHECK(near(*naturalFrequencyHz(both), 5.0, 1e-12)); // stiffness governs
    CHECK(!stiffnessConsistencyRelDiff(c));              // only one entered

    // Unknown stiffness+deflection: valid but frequency unknown.
    ResonanceCase unknown;
    unknown.massKg = 10.0;
    CHECK(isValidResonanceCase(unknown));
    CHECK(!naturalFrequencyHz(unknown));
    CHECK(!frequencyRatio(unknown, 5.0));
    CHECK(!transmissibility(unknown, 5.0));

    // Damping from decay, round-trip; refusals.
    CHECK(near(*logDecrement(10.0, 5.0), std::log(2.0), 1e-12));
    CHECK(near(*logDecrement(5.0, 5.0), 0.0, 1e-12)); // honestly no decay
    CHECK(!logDecrement(5.0, 10.0));                  // growing: refused
    CHECK(!logDecrement(10.0, 0.0));
    const double zeta = *dampingRatioFromLogDecrement(std::log(2.0));
    CHECK(near(zeta, std::log(2.0) / std::sqrt(4.0 * kPi * kPi + std::log(2.0) * std::log(2.0)),
               1e-12));
    CHECK(near(*logDecrementFromDampingRatio(zeta), std::log(2.0), 1e-12));
    CHECK(!dampingRatioFromLogDecrement(-0.1));
    CHECK(!logDecrementFromDampingRatio(1.0));
    CHECK(near(*dampingRatioFromLogDecrement(0.0), 0.0, 1e-12));

    // Response: static, resonance, isolation boundary, high ratio.
    CHECK(near(*frequencyRatio(c, 0.0), 0.0, 1e-12));
    CHECK(near(*transmissibility(c, 0.0), 1.0, 1e-12));
    CHECK(near(*dynamicAmplification(c, 5.0), 5.0, 1e-12)); // 1/(2*zeta)
    CHECK(near(*transmissibility(c, 5.0), std::sqrt(1.04) / 0.2, 1e-12));
    CHECK(near(*separationRatio(c, 5.0), 0.0, 1e-12));
    CHECK(near(*transmissibility(c, 5.0 * std::sqrt(2.0)), 1.0, 1e-12));
    CHECK(!*isIsolating(c, 5.0 * std::sqrt(2.0))); // boundary: T = 1
    CHECK(*isIsolating(c, 10.0));
    CHECK(!*isIsolating(c, 5.0));
    CHECK(*transmissibility(c, 25.0) < 0.1);
    CHECK(!transmissibility(c, -1.0));

    // Zero damping at exact resonance: unbounded, nullopt not huge.
    ResonanceCase undamped = c;
    undamped.dampingRatio = 0.0;
    CHECK(!transmissibility(undamped, 5.0));
    CHECK(!dynamicAmplification(undamped, 5.0));
    CHECK(transmissibility(undamped, 4.0).has_value());
    CHECK(near(*dampedFrequencyHz(undamped), 5.0, 1e-12));
    // Unknown damping: transmissibility unknown, never undamped-substituted.
    ResonanceCase noZeta = c;
    noZeta.dampingRatio.reset();
    CHECK(!transmissibility(noZeta, 10.0));
    CHECK(!dampedFrequencyHz(noZeta));
    CHECK(!dampingCoeffNsPerM(noZeta));
    CHECK(isIsolating(noZeta, 10.0).has_value()); // zeta-independent fact
    // Over-damped: no oscillation frequency.
    ResonanceCase over = c;
    over.dampingRatio = 1.5;
    CHECK(isValidResonanceCase(over));
    CHECK(!dampedFrequencyHz(over));
    CHECK(transmissibility(over, 5.0).has_value());

    // Validation refusals.
    ResonanceCase bad = c;
    bad.massKg = 0.0;
    CHECK(!isValidResonanceCase(bad));
    bad = c;
    bad.stiffnessNPerM = -5.0;
    CHECK(!isValidResonanceCase(bad));
    bad = c;
    bad.dampingRatio = kNaN;
    CHECK(!isValidResonanceCase(bad));
    CHECK(!stiffnessForFrequencyNPerM(10.0, 0.0));
    CHECK(!staticDeflectionForFrequencyM(5.0, 0.0));
    CHECK(!massForFrequencyKg(0.0, 5.0));

    // Fleet: separated / too-close+unknown / unknown mount / empty /
    // boundary / invalid partner.
    const ResonanceEntry ok{"ok", c, 10.0, 0.2};       // r=2, sep 1
    const ResonanceEntry close{"close", c, 5.5, 0.2};  // sep 0.1 < 0.2
    const ResonanceEntry unk{"unk", unknown, 10.0, 0.2};
    auto rep = resonanceFleetReport({ok});
    CHECK(rep.verdict == ResonanceVerdict::Separated);
    CHECK(std::string(rep.disclaimer) == kResonanceDisclaimer);
    rep = resonanceFleetReport({close, unk});
    CHECK(rep.verdict == ResonanceVerdict::TooClose); // not masked
    CHECK(rep.tooCloseNames.size() == 1 && rep.unknownNames.size() == 1);
    CHECK(rep.worstName == "close");
    rep = resonanceFleetReport({unk});
    CHECK(rep.verdict == ResonanceVerdict::Unknown && rep.knownCount == 0);
    rep = resonanceFleetReport({});
    CHECK(rep.verdict == ResonanceVerdict::Unknown);
    const ResonanceEntry boundary{"edge", c, 6.25, 0.25}; // sep exactly 0.25
    rep = resonanceFleetReport({boundary});
    CHECK(rep.verdict == ResonanceVerdict::Separated);
    ResonanceEntry invalid{"bad", c, -1.0, std::nullopt};
    rep = resonanceFleetReport({ok, invalid});
    CHECK(rep.verdict == ResonanceVerdict::Invalid);
    CHECK(std::string(toString(ResonanceVerdict::TooClose)) == "TooClose");
}

int main() {
    testCatenary();
    testClamp();
    testResonance();
    std::printf("fix20: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

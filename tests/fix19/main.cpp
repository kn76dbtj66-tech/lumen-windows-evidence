// Fixture depth-19 tests (lumen::fix19). Standalone build: see README.md.
#include "lumen/fix19/fix19.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix19;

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

// -------------------------------------------------------------- retention
static void testRetention() {
    const RetentionCase c{20.0, 0.3, 0.1, 9.80665};
    CHECK(isValidRetentionCase(c));
    CHECK(near(*weightN(c), 196.133, 1e-9));
    CHECK(near(*dropEnergyJ(c), 58.8399, 1e-9));
    CHECK(near(*speedAtEngagementMps(c), 2.4257, 1e-3));
    // (h+d)/d = 4 weights average, 8 peak under the spring model.
    CHECK(near(*averageArrestForceN(c), 784.532, 1e-9));
    CHECK(near(*linearSpringPeakForceN(c), 1569.064, 1e-9));
    CHECK(near(*averageDynamicFactor(c), 4.0, 1e-12));
    CHECK(near(*peakDynamicFactor(c), 8.0, 1e-12));
    // Energy identity: avg force * arrest distance = m*g*(h+d).
    CHECK(near(*averageArrestForceN(c) * c.arrestDistanceM,
               *weightN(c) * (c.dropHeightM + c.arrestDistanceM), 1e-9));

    // Zero drop: honestly 0 J / 0 m/s, average force exactly weight.
    const RetentionCase zero{20.0, 0.0, 0.1, 9.80665};
    CHECK(near(*dropEnergyJ(zero), 0.0, 1e-12));
    CHECK(near(*speedAtEngagementMps(zero), 0.0, 1e-12));
    CHECK(near(*averageArrestForceN(zero), *weightN(zero), 1e-12));
    // Longer arrest distance lowers the average toward weight.
    RetentionCase soft = c;
    soft.arrestDistanceM = 0.3;
    CHECK(*averageArrestForceN(soft) < *averageArrestForceN(c));
    CHECK(*averageArrestForceN(soft) > *weightN(c));
    // Caller-declared gravity is honoured (e.g. a gentler field).
    RetentionCase gentle = c;
    gentle.gravityMps2 = 1.62;
    CHECK(near(*weightN(gentle), 32.4, 1e-12));
    CHECK(near(*averageDynamicFactor(gentle), 4.0, 1e-12)); // gravity cancels

    // Inverses round-trip.
    const auto d = requiredArrestDistanceM(c, 1000.0);
    CHECK(d.has_value() && *d > 0.0 && *d < c.arrestDistanceM);
    RetentionCase adjusted = c;
    adjusted.arrestDistanceM = *d;
    CHECK(near(*averageArrestForceN(adjusted), 1000.0, 1e-9));
    CHECK(near(*maxDropHeightM(c, *averageArrestForceN(c)), c.dropHeightM, 1e-12));
    CHECK(near(*maxMassKg(c, *averageArrestForceN(c)), c.massKg, 1e-12));
    // A limit at/below weight with a real drop: no finite distance.
    CHECK(!requiredArrestDistanceM(c, *weightN(c)));
    CHECK(!requiredArrestDistanceM(c, *weightN(c) * 0.5));
    CHECK(!maxDropHeightM(c, *weightN(c) * 0.5));
    CHECK(near(*maxDropHeightM(c, *weightN(c)), 0.0, 1e-12));
    // Zero drop: minimum distance 0 at/above weight, impossible below.
    CHECK(near(*requiredArrestDistanceM(zero, *weightN(zero)), 0.0, 1e-12));
    CHECK(!requiredArrestDistanceM(zero, *weightN(zero) * 0.5));
    // maxMass ignores the entered mass.
    RetentionCase otherMass = c;
    otherMass.massKg = 999.0;
    CHECK(near(*maxMassKg(otherMass, 1000.0), *maxMassKg(c, 1000.0), 1e-12));
}

static void testRetentionInvalidAndFleet() {
    const RetentionCase c{20.0, 0.3, 0.1, 9.80665};
    CHECK(!isValidRetentionCase({0.0, 0.3, 0.1, 9.80665}));
    CHECK(!isValidRetentionCase({20.0, -0.1, 0.1, 9.80665}));
    CHECK(!isValidRetentionCase({20.0, 0.3, 0.0, 9.80665})); // singular, refused
    CHECK(!isValidRetentionCase({20.0, 0.3, 0.1, 0.0}));
    CHECK(!averageArrestForceN({kNaN, 0.3, 0.1, 9.80665}));
    CHECK(!dropEnergyJ({20.0, kInf, 0.1, 9.80665}));
    CHECK(!requiredArrestDistanceM(c, kNaN));
    CHECK(!maxDropHeightM(c, kInf));
    CHECK(!maxMassKg(c, 0.0));
    CHECK(!maxMassKg(c, -100.0));
    CHECK(validateRetentionCase({-1.0, -1.0, 0.0, 0.0}).size() == 4);

    const double avg = *averageArrestForceN(c);
    const std::vector<RetentionEntry> ok = {{"A", c, 1000.0}, {"B", c, avg}}; // boundary passes
    const auto okReport = retentionFleetReport(ok);
    CHECK(okReport.verdict == RetentionVerdict::WithinLimit);
    CHECK(okReport.knownCount == 2 && okReport.worstName == "B");
    CHECK(near(*okReport.worstUtilisation, 1.0, 1e-12));
    CHECK(!okReport.disclaimer.empty());
    const std::vector<RetentionEntry> over = {{"A", c, 100.0}};
    CHECK(retentionFleetReport(over).verdict == RetentionVerdict::ExceedsLimit);
    CHECK(retentionFleetReport(over).exceedsNames.size() == 1);
    const std::vector<RetentionEntry> unknown = {{"A", c, 1000.0}, {"B", std::nullopt, 1000.0}};
    const auto unknownReport = retentionFleetReport(unknown);
    CHECK(unknownReport.verdict == RetentionVerdict::Unknown);
    CHECK(unknownReport.unknownNames.size() == 1 && unknownReport.knownCount == 1);
    const std::vector<RetentionEntry> noLimit = {{"A", c, std::nullopt}};
    CHECK(retentionFleetReport(noLimit).verdict == RetentionVerdict::Unknown);
    const std::vector<RetentionEntry> mixed = {{"A", c, 100.0},
                                               {"B", std::nullopt, std::nullopt}};
    CHECK(retentionFleetReport(mixed).verdict == RetentionVerdict::ExceedsLimit); // not masked
    CHECK(retentionFleetReport({}).verdict == RetentionVerdict::Unknown);
    const std::vector<RetentionEntry> bad = {{"A", RetentionCase{0.0, 0.3, 0.1, 9.80665}, 1000.0}};
    CHECK(retentionFleetReport(bad).verdict == RetentionVerdict::Invalid);
    const std::vector<RetentionEntry> badPartial = {{"A", std::nullopt, -5.0}};
    CHECK(retentionFleetReport(badPartial).verdict == RetentionVerdict::Invalid);
    CHECK(std::string(toString(RetentionVerdict::WithinLimit)) == "WithinLimit");
    CHECK(std::string(toString(RetentionVerdict::Unknown)) == "Unknown");
}

// ------------------------------------------------------------------- sway
static void testSway() {
    const SwayCase c{2.0, 30.0, 20.0, 9.80665};
    CHECK(isValidSwayCase(c));
    CHECK(near(*swayPeriodS(c), 2.837, 1e-3));
    CHECK(near(*swayFrequencyHz(c) * *swayPeriodS(c), 1.0, 1e-12));
    CHECK(near(*horizontalDisplacementM(c), 1.0, 1e-12)); // 2*sin30
    CHECK(near(*riseM(c), 0.267949, 1e-6));
    CHECK(near(*bottomSpeedMps(c), 2.2924, 1e-3));
    CHECK(near(*bottomTensionFactor(c), 1.267949, 1e-6));
    CHECK(near(*bottomTensionN(c), *bottomTensionFactor(c) * 20.0 * 9.80665, 1e-9));
    CHECK(near(*clearanceMarginM(c, 1.5), 0.5, 1e-12));
    CHECK(near(*clearanceMarginM(c, 0.5), -0.5, 1e-12));

    // At rest: no displacement/rise/speed, tension exactly weight.
    const SwayCase rest{2.0, 0.0, 20.0, 9.80665};
    CHECK(near(*horizontalDisplacementM(rest), 0.0, 1e-12));
    CHECK(near(*riseM(rest), 0.0, 1e-12));
    CHECK(near(*bottomSpeedMps(rest), 0.0, 1e-12));
    CHECK(near(*bottomTensionFactor(rest), 1.0, 1e-12));
    CHECK(near(*swayPeriodS(rest), *swayPeriodS(c), 1e-12)); // small-angle: angle-free
    // Released from horizontal: displacement = length, factor 3.
    const SwayCase flat{2.0, 90.0, 20.0, 9.80665};
    CHECK(near(*horizontalDisplacementM(flat), 2.0, 1e-12));
    CHECK(near(*bottomTensionFactor(flat), 3.0, 1e-12));
    // Quadrupling length doubles the period.
    SwayCase longer = c;
    longer.lengthM = 8.0;
    CHECK(near(*swayPeriodS(longer), 2.0 * *swayPeriodS(c), 1e-12));

    // Inverses round-trip.
    CHECK(near(*lengthForPeriodM(*swayPeriodS(c), 9.80665), 2.0, 1e-12));
    CHECK(near(*maxAngleForGapDeg(2.0, 1.0), 30.0, 1e-12));
    CHECK(near(*maxAngleForGapDeg(2.0, 0.0), 0.0, 1e-12));
    CHECK(near(*maxAngleForGapDeg(2.0, 5.0), 90.0, 1e-12)); // caps at domain, not beyond

    // Declared decay.
    CHECK(near(*amplitudeAfterCyclesDeg(30.0, 0.9, 10.0), 10.460, 1e-3));
    CHECK(near(*amplitudeAfterCyclesDeg(30.0, 1.0, 100.0), 30.0, 1e-12)); // no decay, honest
    CHECK(near(*amplitudeAfterCyclesDeg(30.0, 0.9, 0.0), 30.0, 1e-12));
    const auto cycles = cyclesToSettle(30.0, 0.9, 3.0);
    CHECK(cycles.has_value() && near(*cycles, 21.854, 1e-3));
    CHECK(near(*amplitudeAfterCyclesDeg(30.0, 0.9, *cycles), 3.0, 1e-9));
    CHECK(near(*settleTimeS(c, 0.9, 3.0), *cycles * *swayPeriodS(c), 1e-12));
    CHECK(near(*cyclesToSettle(3.0, 0.9, 30.0), 0.0, 1e-12)); // already below
    CHECK(!cyclesToSettle(30.0, 1.0, 3.0));                    // never decays
    CHECK(!cyclesToSettle(30.0, 0.9, 0.0));                    // approaches, never reaches
    CHECK(!settleTimeS(c, 1.0, 3.0));
}

static void testSwayInvalidAndFleet() {
    const SwayCase c{2.0, 30.0, 20.0, 9.80665};
    CHECK(!isValidSwayCase({0.0, 30.0, 20.0, 9.80665}));
    CHECK(!isValidSwayCase({2.0, -1.0, 20.0, 9.80665}));
    CHECK(!isValidSwayCase({2.0, 90.1, 20.0, 9.80665})); // beyond declared domain
    CHECK(!isValidSwayCase({2.0, 30.0, 0.0, 9.80665}));
    CHECK(!swayPeriodS({2.0, 30.0, 20.0, kNaN}));
    CHECK(!clearanceMarginM(c, -0.5));
    CHECK(!lengthForPeriodM(0.0, 9.80665));
    CHECK(!lengthForPeriodM(2.0, 0.0));
    CHECK(!maxAngleForGapDeg(0.0, 1.0));
    CHECK(!maxAngleForGapDeg(2.0, -1.0));
    CHECK(!amplitudeAfterCyclesDeg(30.0, 0.0, 5.0));
    CHECK(!amplitudeAfterCyclesDeg(30.0, 1.1, 5.0)); // growth is not decay
    CHECK(!amplitudeAfterCyclesDeg(30.0, 0.9, -1.0));
    CHECK(!cyclesToSettle(30.0, 0.9, kNaN));
    CHECK(validateSwayCase({0.0, 120.0, 0.0, 0.0}).size() == 4);

    const double disp = *horizontalDisplacementM(c);
    const std::vector<SwayEntry> ok = {{"A", c, 1.5}, {"B", c, disp}}; // touching passes
    const auto okReport = swayFleetReport(ok);
    CHECK(okReport.verdict == SwayVerdict::ClearsGap);
    CHECK(okReport.knownCount == 2 && okReport.worstName == "B");
    CHECK(near(*okReport.worstMarginM, 0.0, 1e-12));
    CHECK(!okReport.disclaimer.empty());
    const std::vector<SwayEntry> clash = {{"A", c, 0.5}};
    CHECK(swayFleetReport(clash).verdict == SwayVerdict::ExceedsGap);
    CHECK(near(*swayFleetReport(clash).worstMarginM, -0.5, 1e-12));
    const std::vector<SwayEntry> unknown = {{"A", c, 1.5}, {"B", c, std::nullopt}};
    CHECK(swayFleetReport(unknown).verdict == SwayVerdict::Unknown);
    const std::vector<SwayEntry> mixed = {{"A", c, 0.5}, {"B", std::nullopt, std::nullopt}};
    CHECK(swayFleetReport(mixed).verdict == SwayVerdict::ExceedsGap); // not masked
    CHECK(swayFleetReport({}).verdict == SwayVerdict::Unknown);
    const std::vector<SwayEntry> bad = {{"A", SwayCase{2.0, 120.0, 20.0, 9.80665}, 1.5}};
    CHECK(swayFleetReport(bad).verdict == SwayVerdict::Invalid);
    const std::vector<SwayEntry> badPartial = {{"A", std::nullopt, -1.0}};
    CHECK(swayFleetReport(badPartial).verdict == SwayVerdict::Invalid);
    CHECK(std::string(toString(SwayVerdict::ClearsGap)) == "ClearsGap");
    CHECK(std::string(toString(SwayVerdict::ExceedsGap)) == "ExceedsGap");
}

// ------------------------------------------------------------- deflection
static void testDeflection() {
    const BeamCase c{6.0, 2.0e6, 1000.0, 100.0};
    CHECK(isValidBeamCase(c));
    // 1000*216/(48*2e6) + 5*100*1296/(384*2e6) = 0.00225 + 0.00084375.
    CHECK(near(*centreDeflectionM(c), 0.00309375, 1e-12));
    CHECK(near(*endSlopeRad(c), 0.001575, 1e-12));
    CHECK(near(*centreStiffnessNPerM(c), 444444.444, 1e-3));
    CHECK(near(*deflectionSpanFraction(c), 0.000515625, 1e-12));
    CHECK(near(*spanDeflectionRatio(c), 1939.39, 1e-2));
    // Stiffness identity: point-load-only centre deflection = P/k.
    const BeamCase pointOnly{6.0, 2.0e6, 1000.0, 0.0};
    CHECK(near(*centreDeflectionM(pointOnly), 1000.0 / *centreStiffnessNPerM(c), 1e-12));
    // Unloaded: honestly zero; ratio unbounded, refused not faked.
    const BeamCase unloaded{6.0, 2.0e6, 0.0, 0.0};
    CHECK(near(*centreDeflectionM(unloaded), 0.0, 1e-15));
    CHECK(near(*deflectionSpanFraction(unloaded), 0.0, 1e-15));
    CHECK(!spanDeflectionRatio(unloaded));
    // Doubling EI halves deflection; doubling span x8 point / x16 uniform.
    BeamCase stiff = c;
    stiff.flexuralRigidityNm2 = 4.0e6;
    CHECK(near(*centreDeflectionM(stiff), *centreDeflectionM(c) / 2.0, 1e-15));
    BeamCase longPoint{12.0, 2.0e6, 1000.0, 0.0};
    CHECK(near(*centreDeflectionM(longPoint), 8.0 * *centreDeflectionM(pointOnly), 1e-12));

    // Off-centre point load: under-load formula and curve agree.
    CHECK(near(*pointLoadDeflectionUnderLoadM(c, 1000.0, 1.5), 0.001265625, 1e-12));
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 1.5, 1.5),
               *pointLoadDeflectionUnderLoadM(c, 1000.0, 1.5), 1e-15));
    // Central load through the curve equals the central term.
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 3.0, 3.0), 0.00225, 1e-12));
    // Zero at supports; load on a support deflects nothing.
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 1.5, 0.0), 0.0, 1e-15));
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 1.5, 6.0), 0.0, 1e-15));
    CHECK(near(*pointLoadDeflectionUnderLoadM(c, 1000.0, 0.0), 0.0, 1e-15));
    CHECK(near(*pointLoadDeflectionUnderLoadM(c, 1000.0, 6.0), 0.0, 1e-15));
    // Mirror symmetry.
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 1.5, 3.0),
               *pointLoadDeflectionAtM(c, 1000.0, 4.5, 3.0), 1e-15));
    CHECK(near(*pointLoadDeflectionAtM(c, 1000.0, 1.5, 4.5),
               *pointLoadDeflectionAtM(c, 1000.0, 4.5, 1.5), 1e-15));

    // Uniform curve: mid-span equals uniform centre term, ends zero,
    // symmetric.
    CHECK(near(*uniformDeflectionAtM(c, 3.0), 0.00084375, 1e-12));
    CHECK(near(*uniformDeflectionAtM(c, 0.0), 0.0, 1e-15));
    CHECK(near(*uniformDeflectionAtM(c, 6.0), 0.0, 1e-15));
    CHECK(near(*uniformDeflectionAtM(c, 1.5), *uniformDeflectionAtM(c, 4.5), 1e-15));
    CHECK(*uniformDeflectionAtM(c, 1.5) < *uniformDeflectionAtM(c, 3.0));

    // Inverses round-trip.
    const auto ei = requiredFlexuralRigidityNm2(c, *centreDeflectionM(c));
    CHECK(ei.has_value() && near(*ei, 2.0e6, 1e-6));
    BeamCase adjusted = c;
    adjusted.flexuralRigidityNm2 = *requiredFlexuralRigidityNm2(c, 0.002);
    CHECK(near(*centreDeflectionM(adjusted), 0.002, 1e-12));
    CHECK(near(*requiredFlexuralRigidityNm2(unloaded, 0.002), 0.0, 1e-15));
    CHECK(near(*maxCentralPointLoadN(c, *centreDeflectionM(c)), 1000.0, 1e-9));
    // Uniform load alone busting the limit: nullopt, never negative.
    CHECK(!maxCentralPointLoadN(c, 0.0005));
    const BeamCase uniformOnly{6.0, 2.0e6, 0.0, 100.0};
    const double uniformCentre = *centreDeflectionM(uniformOnly);
    const auto tinyRoom = maxCentralPointLoadN(c, uniformCentre * (1.0 + 1e-9));
    CHECK(tinyRoom.has_value() && *tinyRoom >= 0.0 && *tinyRoom < 0.01);
}

static void testDeflectionInvalidAndFleet() {
    const BeamCase c{6.0, 2.0e6, 1000.0, 100.0};
    CHECK(!isValidBeamCase({0.0, 2.0e6, 1000.0, 100.0}));
    CHECK(!isValidBeamCase({6.0, 0.0, 1000.0, 100.0}));
    CHECK(!isValidBeamCase({6.0, 2.0e6, -1.0, 100.0}));
    CHECK(!isValidBeamCase({6.0, 2.0e6, 1000.0, -1.0}));
    CHECK(!centreDeflectionM({6.0, kNaN, 1000.0, 100.0}));
    CHECK(!pointLoadDeflectionAtM(c, -1.0, 1.5, 3.0));
    CHECK(!pointLoadDeflectionAtM(c, 1000.0, -0.1, 3.0));
    CHECK(!pointLoadDeflectionAtM(c, 1000.0, 1.5, 6.1));
    CHECK(!pointLoadDeflectionUnderLoadM(c, 1000.0, kInf));
    CHECK(!uniformDeflectionAtM(c, -1.0));
    CHECK(!requiredFlexuralRigidityNm2(c, 0.0));
    CHECK(!maxCentralPointLoadN(c, -0.002));
    CHECK(validateBeamCase({0.0, 0.0, -1.0, -1.0}).size() == 4);

    const double d = *centreDeflectionM(c);
    const std::vector<DeflectionEntry> ok = {{"A", c, 0.01}, {"B", c, d}}; // boundary passes
    const auto okReport = deflectionFleetReport(ok);
    CHECK(okReport.verdict == DeflectionVerdict::WithinLimit);
    CHECK(okReport.knownCount == 2 && okReport.worstName == "B");
    CHECK(near(*okReport.worstUtilisation, 1.0, 1e-12));
    CHECK(!okReport.disclaimer.empty());
    const std::vector<DeflectionEntry> over = {{"A", c, 0.001}};
    CHECK(deflectionFleetReport(over).verdict == DeflectionVerdict::ExceedsLimit);
    CHECK(deflectionFleetReport(over).exceedsNames.size() == 1);
    const std::vector<DeflectionEntry> unknown = {{"A", c, 0.01}, {"B", std::nullopt, 0.01}};
    const auto unknownReport = deflectionFleetReport(unknown);
    CHECK(unknownReport.verdict == DeflectionVerdict::Unknown);
    CHECK(unknownReport.unknownNames.size() == 1 && unknownReport.knownCount == 1);
    const std::vector<DeflectionEntry> mixed = {{"A", c, 0.001},
                                                {"B", std::nullopt, std::nullopt}};
    CHECK(deflectionFleetReport(mixed).verdict == DeflectionVerdict::ExceedsLimit); // not masked
    CHECK(deflectionFleetReport({}).verdict == DeflectionVerdict::Unknown);
    const std::vector<DeflectionEntry> bad = {{"A", BeamCase{6.0, 0.0, 1000.0, 100.0}, 0.01}};
    CHECK(deflectionFleetReport(bad).verdict == DeflectionVerdict::Invalid);
    const std::vector<DeflectionEntry> badPartial = {{"A", std::nullopt, 0.0}};
    CHECK(deflectionFleetReport(badPartial).verdict == DeflectionVerdict::Invalid);
    CHECK(std::string(toString(DeflectionVerdict::WithinLimit)) == "WithinLimit");
    CHECK(std::string(toString(DeflectionVerdict::Invalid)) == "Invalid");
}

int main() {
    testRetention();
    testRetentionInvalidAndFleet();
    testSway();
    testSwayInvalidAndFleet();
    testDeflection();
    testDeflectionInvalidAndFleet();
    std::printf("fix19: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}

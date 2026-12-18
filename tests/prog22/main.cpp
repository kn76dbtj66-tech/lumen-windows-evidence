// LUMEN prog22 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp src/prog17/prog17.cpp
//        src/prog18/prog18.cpp src/prog19/prog19.cpp src/prog20/prog20.cpp
//        src/prog21/prog21.cpp src/prog22/prog22.cpp
//        tests/prog22/main.cpp -o /tmp/prog22_tests && /tmp/prog22_tests
#include "lumen/prog22/prog22.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog22;
namespace prog2 = lumen::prog2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) <= 1e-9)

static double entryVal(const EntryMap& entries, FixtureId id,
                       const std::string& attr) {
    auto fi = entries.find(id);
    if (fi == entries.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second.value;
}
static prog2::ProgrammerDesk& deskOf(Prog22Desk& desk) {
    return desk.prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14
        .prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4
        .prog3.desk;
}
static double planVal(const ValueMap& values, FixtureId id,
                      const std::string& attr = "dimmer") {
    auto fi = values.find(id);
    if (fi == values.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second;
}
static ValueMap dimmerMap(std::vector<double> values) {
    ValueMap out;
    for (std::size_t i = 0; i < values.size(); ++i)
        out[static_cast<FixtureId>(i + 1)]["dimmer"] = values[i];
    return out;
}

// ----------------------------------------------------------------- voronoi
static void testVoronoi() {
    CHECK_NEAR(distanceBetween(DistanceMetric::Euclidean, 0, 0, 0.3, 0.4),
               0.5);
    CHECK_NEAR(distanceBetween(DistanceMetric::Manhattan, 0, 0, 0.3, 0.4),
               0.7);
    CHECK_NEAR(distanceBetween(DistanceMetric::Chebyshev, 0, 0, 0.3, 0.4),
               0.4);
    CHECK(distanceMetricFromName("manhattan") ==
          DistanceMetric::Manhattan);
    CHECK(!distanceMetricFromName("nope"));

    VoronoiLayout two{1, "Two",
                      {{0.0, 0.5, 1.0, 1.0}, {1.0, 0.5, 0.0, 1.0}},
                      false, ""};
    VoronoiSpec spec;
    spec.columns = 4;
    VoronoiPlan plan = planVoronoi({1, 2, 3, 4}, "dimmer", two, spec);
    CHECK(plan.owner.at(1) == 0 && plan.owner.at(2) == 0);
    CHECK(plan.owner.at(3) == 1 && plan.owner.at(4) == 1);
    CHECK(plan.seedCounts == std::vector<std::size_t>({2, 2}));
    CHECK_NEAR(planVal(plan.values, 1), 1.0);
    CHECK_NEAR(planVal(plan.values, 4), 0.0);
    CHECK_NEAR(plan.meanValue, 0.5);
    CHECK(plan.borderCount == 0);

    // Border band: the middle two fixtures nearly tie.
    spec.borderWidth = 0.4;
    spec.borderLevel = 0.5;
    VoronoiPlan border = planVoronoi({1, 2, 3, 4}, "dimmer", two, spec);
    CHECK(border.borderCount == 2);
    CHECK_NEAR(planVal(border.values, 2), 0.5);
    CHECK_NEAR(planVal(border.values, 3), 0.5);
    CHECK_NEAR(planVal(border.values, 1), 1.0);

    // Weight expands a territory past the geometric midpoint.
    VoronoiLayout weighted{2, "W",
                           {{0.0, 0.5, 1.0, 10.0}, {1.0, 0.5, 0.0, 1.0}},
                           false, ""};
    spec.borderWidth = 0.0;
    VoronoiPlan heavy = planVoronoi({1, 2, 3, 4}, "dimmer", weighted, spec);
    CHECK(heavy.owner.at(3) == 0);  // x=2/3 still owned by heavy seed
    CHECK(heavy.owner.at(4) == 1);

    // Falloff attenuates toward the background with raw distance.
    VoronoiLayout single{3, "S", {{0.0, 0.5, 1.0, 1.0}}, false, ""};
    spec.columns = 2;
    spec.falloff = 2.0;
    spec.background = 0.0;
    VoronoiPlan faded = planVoronoi({1, 2}, "dimmer", single, spec);
    CHECK_NEAR(planVal(faded.values, 1), 1.0);
    CHECK_NEAR(planVal(faded.values, 2), std::exp(-2.0));
    spec.background = 0.2;
    VoronoiPlan bg = planVoronoi({1, 2}, "dimmer", single, spec);
    CHECK_NEAR(planVal(bg.values, 2), 0.2 + 0.8 * std::exp(-2.0));

    // Empty layout / bad attribute -> empty plan.
    CHECK(planVoronoi({1}, "dimmer", VoronoiLayout{}, spec).values.empty());
    CHECK(planVoronoi({1}, "", two, spec).values.empty());
    CHECK((!VoronoiSpec{0, DistanceMetric::Euclidean, -1.0, 2.0, -1.0, 0.0}
                .validate()
                .empty()));

    VoronoiBook book;
    CHECK(book.useStarterLayouts() == 4);
    CHECK(book.useStarterLayouts() == 0);
    CHECK(book.findByName("centre ring") != nullptr);
    CHECK(book.findByName("CENTRE RING")->seeds.size() == 5);
    CHECK(!book.add({9, "corners", {{0.5, 0.5, 1.0, 1.0}}, false, ""}));
    CHECK(!book.add({0, "Bad", {{0.5, 0.5, 1.0, 1.0}}, false, ""}));
    CHECK(!book.add({9, "Empty", {}, false, ""}));
    CHECK(book.add({9, "  Mine ", {{2.0, -1.0, 9.0, 99.0}}, false, "note"}));
    CHECK(book.find(9)->name == "Mine");
    CHECK_NEAR(book.find(9)->seeds[0].x, 1.0);      // clamped
    CHECK_NEAR(book.find(9)->seeds[0].weight, 10.0);
    CHECK(book.search("NOTE").size() == 1);
    CHECK(book.nextFreeId() == std::optional<int>(5));
    CHECK(book.addSeed(9, {0.0, 0.0, 0.5, 1.0}));
    CHECK(book.find(9)->seeds.size() == 2);
    CHECK(book.removeSeed(9, 0));
    CHECK(!book.removeSeed(9, 0));  // last seed stays
    CHECK(book.rename(9, "Renamed"));
    CHECK(!book.rename(9, "Corners"));
    CHECK(book.duplicate(9, 10, "Copy"));
    CHECK(!book.duplicate(9, 10, "Copy2"));
    CHECK(book.setLocked(9, true));
    CHECK(!book.remove(9));
    CHECK(!book.addSeed(9, {0.0, 0.0, 0.5, 1.0}));
    CHECK(book.addSeed(9, {0.0, 0.0, 0.5, 1.0}, true));
    CHECK(book.remove(9, true));
    CHECK(book.validate().empty());
}

// --------------------------------------------------------------- automaton
static void testAutomaton() {
    // Rule 90 from a single cell, dead edges.
    std::vector<bool> row = {false, false, true, false, false};
    std::vector<bool> step1 = elementaryStep(row, 90, false);
    CHECK(step1 == std::vector<bool>({false, true, false, true, false}));
    std::vector<bool> step2 = elementaryStep(step1, 90, false);
    CHECK(step2 == std::vector<bool>({true, false, false, false, true}));
    // Wrap: the pattern re-enters from the other side.
    std::vector<bool> wrapped = elementaryStep(
        {true, false, false, false, false}, 90, true);
    CHECK(wrapped == std::vector<bool>({false, true, false, false, true}));
    CHECK(elementaryStep({}, 30, true).empty());

    // Life blinker oscillates (dead edges on a 3x3 grid).
    std::vector<bool> blinker(9, false);
    blinker[1] = blinker[4] = blinker[7] = true;
    auto parsed = parseLifeRule("B3/S23");
    CHECK(parsed.has_value());
    CHECK(parsed->first == (1 << 3));
    CHECK(parsed->second == ((1 << 2) | (1 << 3)));
    CHECK(parseLifeRule("s23/b3") == parsed);
    CHECK(lifeRuleString(parsed->first, parsed->second) == "B3/S23");
    CHECK(!parseLifeRule("B9/S23"));
    CHECK(!parseLifeRule("B33/S23"));
    CHECK(!parseLifeRule("B3S23"));
    CHECK(!parseLifeRule("X3/S23"));
    std::vector<bool> horizontal =
        lifeStep(blinker, 3, parsed->first, parsed->second, false);
    CHECK(horizontal ==
          std::vector<bool>({false, false, false, true, true, true, false,
                             false, false}));
    CHECK(lifeStep(horizontal, 3, parsed->first, parsed->second, false) ==
          blinker);
    CHECK(lifeStep(blinker, 4, parsed->first, parsed->second, false) ==
          std::vector<bool>(9, false));  // size not a multiple of columns

    // Plan: blinker from current values, missing reported.
    AutomatonSpec spec;
    spec.columns = 3;
    spec.wrap = false;
    spec.generations = 1;
    ValueMap current = dimmerMap({0, 1, 0, 0, 1, 0, 0, 1});
    AutomatonPlan plan = planAutomaton({1, 2, 3, 4, 5, 6, 7, 8, 9},
                                       "dimmer", current, spec);
    CHECK(plan.missing == std::vector<FixtureId>({9}));
    CHECK(plan.aliveBefore == 3 && plan.aliveAfter == 3);
    CHECK_NEAR(planVal(plan.values, 4), 1.0);
    CHECK_NEAR(planVal(plan.values, 2), 0.0);
    CHECK(plan.changed == 4);
    CHECK(!plan.stable && !plan.extinct);

    // Zero generations is the identity; blinker is not stable.
    spec.generations = 0;
    AutomatonPlan identity = planAutomaton({1, 2, 3, 4, 5, 6, 7, 8, 9},
                                           "dimmer", current, spec);
    CHECK(identity.generationsRun == 0);
    CHECK(identity.changed == 0);
    CHECK(!identity.stable);

    // A 2x2 block is a still life: stops after one generation.
    spec.generations = 10;
    spec.columns = 4;
    ValueMap block = dimmerMap({0, 0, 0, 0, 0, 1, 1, 0,
                                0, 1, 1, 0, 0, 0, 0, 0});
    std::vector<FixtureId> ids16;
    for (int i = 1; i <= 16; ++i) ids16.push_back(i);
    AutomatonPlan still = planAutomaton(ids16, "dimmer", block, spec);
    CHECK(still.stable);
    CHECK(still.generationsRun == 1);
    CHECK(still.aliveAfter == 4);
    CHECK(still.changed == 0);

    // Centre seed, elementary rule 30.
    AutomatonSpec elem;
    elem.mode = AutomatonMode::Elementary;
    elem.rule = 30;
    elem.seed = AutomatonSeed::Centre;
    elem.wrap = false;
    AutomatonPlan rule30 = planAutomaton({1, 2, 3, 4, 5}, "dimmer", {}, elem);
    CHECK(rule30.finalState ==
          std::vector<bool>({false, true, true, true, false}));
    CHECK(rule30.missing.empty());

    // Centre seed in Life dies immediately (extinct).
    AutomatonSpec life;
    life.columns = 3;
    life.wrap = false;
    life.seed = AutomatonSeed::Centre;
    AutomatonPlan dead = planAutomaton({1, 2, 3, 4, 5, 6, 7, 8, 9},
                                       "dimmer", {}, life);
    CHECK(dead.aliveBefore == 1);
    CHECK(dead.extinct && dead.aliveAfter == 0);

    CHECK(automatonModeFromName("life") == AutomatonMode::LifeLike);
    CHECK(automatonSeedFromName("center") == AutomatonSeed::Centre);
    AutomatonSpec bad;
    bad.rule = 300;
    bad.birthMask = 1 << 9;
    bad.generations = 999;
    CHECK(bad.validate().size() >= 3);
}

// ----------------------------------------------------------------- k-means
static void testKMeans() {
    ValueMap current = dimmerMap({0.0, 0.1, 0.9, 1.0});
    KMeansSpec spec;
    spec.k = 2;
    KMeansPlan plan = planKMeans({1, 2, 3, 4}, "dimmer", current, spec);
    CHECK(plan.centroids.size() == 2);
    CHECK_NEAR(plan.centroids[0], 0.05);
    CHECK_NEAR(plan.centroids[1], 0.95);
    CHECK(plan.counts == std::vector<std::size_t>({2, 2}));
    CHECK(plan.assignment.at(1) == 0 && plan.assignment.at(4) == 1);
    CHECK_NEAR(plan.inertia, 0.01);
    CHECK(plan.converged);
    CHECK_NEAR(planVal(plan.values, 2), 0.05);
    CHECK_NEAR(plan.meanBefore, 0.5);
    CHECK_NEAR(plan.meanAfter, 0.5);
    CHECK(plan.emptyClusters == 0);

    // Rank-scaled output with a blend.
    spec.output = KMeansOutput::RankScaled;
    spec.amount = 0.5;
    KMeansPlan ranked = planKMeans({1, 2, 3, 4}, "dimmer", current, spec);
    CHECK_NEAR(planVal(ranked.values, 1), 0.0);
    CHECK_NEAR(planVal(ranked.values, 2), 0.05);
    CHECK_NEAR(planVal(ranked.values, 3), 0.95);
    CHECK_NEAR(planVal(ranked.values, 4), 1.0);

    // k = 1 collapses to the mean; amount 0 is the identity.
    spec.output = KMeansOutput::Centroid;
    spec.k = 1;
    spec.amount = 1.0;
    KMeansPlan one = planKMeans({1, 2, 3, 4}, "dimmer", current, spec);
    CHECK(one.centroids.size() == 1);
    CHECK_NEAR(planVal(one.values, 3), 0.5);
    spec.amount = 0.0;
    KMeansPlan identity = planKMeans({1, 2, 3, 4}, "dimmer", current, spec);
    CHECK_NEAR(planVal(identity.values, 3), 0.9);

    // k larger than the present count clamps; missing reported.
    spec.k = 32;
    spec.amount = 1.0;
    ValueMap sparse{{1, {{"dimmer", 0.2}}}, {3, {{"dimmer", 0.8}}}};
    KMeansPlan clamped = planKMeans({1, 2, 3}, "dimmer", sparse, spec);
    CHECK(clamped.centroids.size() == 2);
    CHECK(clamped.missing == std::vector<FixtureId>({2}));
    CHECK_NEAR(clamped.inertia, 0.0);

    // All-equal values: extra clusters stay empty, honestly.
    spec.k = 3;
    KMeansPlan flat = planKMeans({1, 2, 3, 4}, "dimmer",
                                 dimmerMap({0.5, 0.5, 0.5, 0.5}), spec);
    CHECK(flat.counts == std::vector<std::size_t>({4, 0, 0}));
    CHECK(flat.emptyClusters == 2);
    CHECK_NEAR(flat.inertia, 0.0);

    // Farthest-point and seeded init are deterministic and sane.
    ValueMap spread = dimmerMap({0.0, 0.05, 0.5, 0.55, 0.95, 1.0});
    spec.k = 3;
    spec.init = KMeansInit::FarthestPoint;
    KMeansPlan far = planKMeans({1, 2, 3, 4, 5, 6}, "dimmer", spread, spec);
    CHECK(far.counts == std::vector<std::size_t>({2, 2, 2}));
    CHECK_NEAR(far.centroids[1], 0.525);
    spec.init = KMeansInit::SeededRandom;
    spec.seed = 42;
    KMeansPlan seeded1 =
        planKMeans({1, 2, 3, 4, 5, 6}, "dimmer", spread, spec);
    KMeansPlan seeded2 =
        planKMeans({1, 2, 3, 4, 5, 6}, "dimmer", spread, spec);
    CHECK(seeded1.centroids == seeded2.centroids);
    CHECK(seeded1.inertia >= far.inertia - 1e-12);

    CHECK(kMeansInitFromName("farthest-point") ==
          KMeansInit::FarthestPoint);
    CHECK(kMeansOutputFromName("rank") == KMeansOutput::RankScaled);
    KMeansSpec bad;
    bad.k = 0;
    bad.lo = 0.9;
    bad.hi = 0.1;
    CHECK(bad.validate().size() >= 2);
    CHECK(planKMeans({1}, "dimmer", {}, spec).values.empty());
}

// -------------------------------------------------------------------- haar
static void testHaar() {
    std::vector<double> coeff = haarForward({1.0, 0.0, 0.0, 0.0}, 2);
    CHECK(coeff.size() == 4);
    CHECK_NEAR(coeff[0], 0.5);
    CHECK_NEAR(coeff[1], 0.5);
    CHECK_NEAR(coeff[2], 1.0 / std::sqrt(2.0));
    CHECK_NEAR(coeff[3], 0.0);
    std::vector<double> signal = {0.1, 0.9, 0.3, 0.3, 0.8, 0.2, 0.5, 0.5};
    std::vector<double> round = haarInverse(haarForward(signal, 3), 3);
    for (std::size_t i = 0; i < signal.size(); ++i)
        CHECK_NEAR(round[i], signal[i]);
    CHECK(haarForward({1.0, 2.0, 3.0}, 1).empty());   // not power of two
    CHECK(haarForward({1.0, 2.0}, 2).empty());        // too many levels
    CHECK(haarInverse({1.0}, 1).empty());

    CHECK_NEAR(softThreshold(0.3, 0.1), 0.2);
    CHECK_NEAR(softThreshold(-0.3, 0.1), -0.2);
    CHECK_NEAR(softThreshold(0.05, 0.1), 0.0);
    CHECK_NEAR(hardThreshold(0.3, 0.1), 0.3);
    CHECK_NEAR(hardThreshold(0.05, 0.1), 0.0);

    // Threshold 0 denoise is the identity (5 present, padded to 8).
    HaarSpec spec;
    spec.threshold = 0.0;
    ValueMap current = dimmerMap({0.1, 0.4, 0.9, 0.2, 0.7});
    HaarPlan identity = planHaar({1, 2, 3, 4, 5, 6}, "dimmer", current,
                                 spec);
    CHECK(identity.missing == std::vector<FixtureId>({6}));
    CHECK(identity.paddedSize == 8);
    CHECK(identity.levelsUsed == 3);
    CHECK_NEAR(planVal(identity.values, 3), 0.9);
    CHECK(identity.changed == 0);
    CHECK_NEAR(identity.energyBefore, identity.energyAfter);

    // Approximation-only at one level averages each pair.
    spec.mode = HaarMode::ApproximationOnly;
    spec.levels = 1;
    HaarPlan approx = planHaar({1, 2, 3, 4}, "dimmer",
                               dimmerMap({0.0, 0.0, 1.0, 1.0}), spec);
    CHECK_NEAR(planVal(approx.values, 1), 0.0);
    CHECK_NEAR(planVal(approx.values, 3), 1.0);
    HaarPlan averaged = planHaar({1, 2, 3, 4}, "dimmer",
                                 dimmerMap({0.0, 1.0, 0.0, 1.0}), spec);
    for (int i = 1; i <= 4; ++i)
        CHECK_NEAR(planVal(averaged.values, i), 0.5);
    CHECK(averaged.zeroedCoefficients == 2);

    // Detail-only kills a constant, keeps the step (clamped).
    spec.mode = HaarMode::DetailOnly;
    spec.levels = 0;
    spec.threshold = 0.0;
    HaarPlan flat = planHaar({1, 2, 3, 4}, "dimmer",
                             dimmerMap({0.6, 0.6, 0.6, 0.6}), spec);
    for (int i = 1; i <= 4; ++i) CHECK_NEAR(planVal(flat.values, i), 0.0);
    HaarPlan step = planHaar({1, 2, 3, 4}, "dimmer",
                             dimmerMap({0.0, 0.0, 1.0, 1.0}), spec);
    CHECK_NEAR(planVal(step.values, 1), 0.0);
    CHECK_NEAR(planVal(step.values, 3), 0.5);

    // Denoise removes small pair noise but keeps the level.
    spec.mode = HaarMode::Denoise;
    spec.threshold = 0.1;
    HaarPlan denoised = planHaar({1, 2, 3, 4}, "dimmer",
                                 dimmerMap({0.5, 0.52, 0.5, 0.52}), spec);
    for (int i = 1; i <= 4; ++i)
        CHECK_NEAR(planVal(denoised.values, i), 0.51);
    CHECK(denoised.energyAfter < denoised.energyBefore);
    CHECK(denoised.zeroedCoefficients >= 2);

    // Amount 0 is the identity even in detail mode.
    spec.mode = HaarMode::DetailOnly;
    spec.amount = 0.0;
    HaarPlan blended = planHaar({1, 2}, "dimmer", dimmerMap({0.3, 0.8}),
                                spec);
    CHECK_NEAR(planVal(blended.values, 1), 0.3);
    CHECK(haarModeFromName("detail") == HaarMode::DetailOnly);
    CHECK(thresholdKindFromName("hard") == ThresholdKind::Hard);
    HaarSpec bad;
    bad.threshold = -1.0;
    CHECK(!bad.validate().empty());
}

// ------------------------------------------------------------------ halton
static void testHalton() {
    CHECK_NEAR(radicalInverse(1, 2), 0.5);
    CHECK_NEAR(radicalInverse(2, 2), 0.25);
    CHECK_NEAR(radicalInverse(3, 2), 0.75);
    CHECK_NEAR(radicalInverse(4, 2), 0.125);
    CHECK_NEAR(radicalInverse(5, 2), 0.625);
    CHECK_NEAR(radicalInverse(6, 2), 0.375);
    CHECK_NEAR(radicalInverse(7, 2), 0.875);
    CHECK_NEAR(radicalInverse(8, 2), 0.0625);
    CHECK_NEAR(radicalInverse(1, 3), 1.0 / 3.0);
    CHECK_NEAR(radicalInverse(2, 3), 2.0 / 3.0);
    CHECK_NEAR(radicalInverse(3, 3), 1.0 / 9.0);
    CHECK_NEAR(radicalInverse(4, 3), 4.0 / 9.0);
    CHECK_NEAR(radicalInverse(0, 2), 0.0);
    CHECK_NEAR(radicalInverse(5, 1), 0.0);

    std::vector<double> seq = haltonSequence(4, 2, 2, 2);
    CHECK(seq.size() == 4);
    CHECK_NEAR(seq[0], 0.25);
    CHECK_NEAR(seq[1], 0.125);
    CHECK(haltonSequence(4, 1).empty());
    CHECK(haltonSequence(4, 2, 0).empty());

    CHECK(isPrime(2) && isPrime(3) && isPrime(97));
    CHECK(!isPrime(1) && !isPrime(4) && !isPrime(91));
    CHECK(nextPrime(2) == 3);
    CHECK(nextPrime(3) == 5);
    CHECK(nextPrime(0) == 0);

    CHECK_NEAR(starDiscrepancy({0.125, 0.375, 0.625, 0.875}), 0.125);
    CHECK_NEAR(starDiscrepancy({}), 1.0);
    CHECK_NEAR(starDiscrepancy({0.0, 0.0, 0.0}), 1.0);
    // A Halton prefix is far more even than a clumped draw.
    CHECK(starDiscrepancy(haltonSequence(64, 2)) < 0.05);

    HaltonSpec spec;
    HaltonPlan plan = planHalton({1, 2, 3, 4}, "dimmer", spec);
    CHECK_NEAR(planVal(plan.values, 1), 0.5);
    CHECK_NEAR(planVal(plan.values, 2), 0.25);
    CHECK_NEAR(plan.mean, 0.40625);
    CHECK_NEAR(plan.minSample, 0.125);
    CHECK_NEAR(plan.maxSample, 0.75);
    spec.lo = 0.2;
    spec.hi = 0.6;
    spec.phase = 0.5;
    HaltonPlan shifted = planHalton({1, 2}, "dimmer", spec);
    CHECK_NEAR(planVal(shifted.values, 1), 0.2);        // fract(1.0) = 0
    CHECK_NEAR(planVal(shifted.values, 2), 0.2 + 0.4 * 0.75);
    spec.phase = 0.0;
    spec.lo = 0.0;
    spec.hi = 1.0;
    spec.reverse = true;
    HaltonPlan reversed = planHalton({1, 2, 3, 4}, "dimmer", spec);
    CHECK_NEAR(planVal(reversed.values, 1), 0.125);
    CHECK_NEAR(planVal(reversed.values, 4), 0.5);

    // 2-D pair: bases 2 and 3.
    spec.reverse = false;
    HaltonPairPlan pair = planHaltonPair({1, 2, 3}, "pan", "tilt", spec);
    CHECK(pair.secondBase == 3);
    CHECK(pair.points.size() == 3);
    CHECK_NEAR(pair.points[0].first, 0.5);
    CHECK_NEAR(pair.points[0].second, 1.0 / 3.0);
    CHECK_NEAR(planVal(pair.values, 2, "pan"), 0.25);
    CHECK_NEAR(planVal(pair.values, 2, "tilt"), 2.0 / 3.0);
    CHECK(planHaltonPair({1}, "pan", "pan", spec).values.empty());

    HaltonSpec bad;
    bad.base = 4;  // not prime
    CHECK(!bad.validate().empty());
    CHECK(HaltonSpec{}.validate().empty());
}

// ------------------------------------------------------------------ facade
static void testFacade() {
    Prog22Desk desk;
    deskOf(desk).live.select({1, 2, 3, 4, 5, 6, 7, 8, 9});
    CHECK(desk.layouts.useStarterLayouts() == 4);
    desk.voronoi.columns = 3;
    EditReport22 voronoi = desk.applyVoronoiSelection("dimmer", 1);
    CHECK(voronoi.applied == 9);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 9, "dimmer"), 0.25);
    CHECK(desk.applyVoronoiSelection("dimmer", 99).applied == 0);

    // Automaton advances on each apply: blinker flips and flips back.
    desk.applyValues(dimmerMap({0, 1, 0, 0, 1, 0, 0, 1, 0}));
    desk.automaton.columns = 3;
    desk.automaton.wrap = false;
    desk.automaton.generations = 1;
    EditReport22 life = desk.applyAutomatonSelection("dimmer");
    CHECK(life.applied == 9);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 4, "dimmer"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.0);
    desk.applyAutomatonSelection("dimmer");
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 4, "dimmer"), 0.0);

    deskOf(desk).live.select({1, 2, 3, 4});
    desk.applyValues(dimmerMap({0.0, 0.1, 0.9, 1.0}));
    desk.kmeans.k = 2;
    EditReport22 kmeans = desk.applyKMeansSelection("dimmer");
    CHECK(kmeans.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.05);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 0.95);

    desk.applyValues(dimmerMap({0.5, 0.52, 0.5, 0.52}));
    desk.haar.threshold = 0.1;
    EditReport22 haar = desk.applyHaarSelection("dimmer");
    CHECK(haar.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.51);

    EditReport22 halton = desk.applyHaltonSelection("dimmer");
    CHECK(halton.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.5);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.25);
    EditReport22 pair = desk.applyHaltonPairSelection("pan", "tilt");
    CHECK(pair.applied == 8);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "pan"), 0.5);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "tilt"), 1.0 / 3.0);

    // prog18's route spec has no default attributes; set them so
    // the whole-stack validation can read clean.
    desk.prog21.prog20.prog19.prog18.route.source = "red";
    desk.prog21.prog20.prog19.prog18.route.target = "green";
    CHECK(desk.validateAll().empty());
    CHECK(!desk.outputValues().empty());
}

// ------------------------------------------------------------ persistence
static void testPersistence() {
    Prog22Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    CHECK(desk.layouts.useStarterLayouts() == 4);
    CHECK(desk.layouts.setLocked(3, true));
    CHECK(desk.layouts.add(
        {9, "Mine", {{0.25, 0.75, 0.8, 2.0}}, false, "n"}));
    desk.voronoi.columns = 6;
    desk.voronoi.metric = DistanceMetric::Manhattan;
    desk.voronoi.falloff = 1.5;
    desk.voronoi.background = 0.1;
    desk.voronoi.borderWidth = 0.05;
    desk.voronoi.borderLevel = 0.9;
    desk.automaton.mode = AutomatonMode::Elementary;
    desk.automaton.rule = 110;
    desk.automaton.birthMask = (1 << 3) | (1 << 6);
    desk.automaton.surviveMask = (1 << 2) | (1 << 3);
    desk.automaton.columns = 12;
    desk.automaton.generations = 7;
    desk.automaton.wrap = false;
    desk.automaton.seed = AutomatonSeed::Centre;
    desk.automaton.threshold = 0.4;
    desk.automaton.onLevel = 0.9;
    desk.automaton.offLevel = 0.1;
    desk.kmeans.k = 5;
    desk.kmeans.init = KMeansInit::SeededRandom;
    desk.kmeans.seed = std::numeric_limits<std::uint64_t>::max();
    desk.kmeans.maxIterations = 42;
    desk.kmeans.output = KMeansOutput::RankScaled;
    desk.kmeans.lo = 0.2;
    desk.kmeans.hi = 0.8;
    desk.kmeans.amount = 0.5;
    desk.haar.levels = 2;
    desk.haar.mode = HaarMode::DetailOnly;
    desk.haar.thresholdKind = ThresholdKind::Hard;
    desk.haar.threshold = 0.07;
    desk.haar.amount = 0.75;
    desk.halton.base = 5;
    desk.halton.start = 9007199254740993ULL;  // beyond double precision
    desk.halton.stride = 3;
    desk.halton.phase = 0.25;
    desk.halton.lo = 0.1;
    desk.halton.hi = 0.9;
    desk.halton.reverse = true;

    std::string json = desk.toJson();
    Prog22Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.layouts.size() == 5);
    CHECK(restored.layouts.find(3)->locked);
    CHECK(restored.layouts.findByName("mine") != nullptr);
    CHECK_NEAR(restored.layouts.find(9)->seeds[0].weight, 2.0);
    CHECK(restored.voronoi.metric == DistanceMetric::Manhattan);
    CHECK_NEAR(restored.voronoi.falloff, 1.5);
    CHECK(restored.automaton.mode == AutomatonMode::Elementary);
    CHECK(restored.automaton.rule == 110);
    CHECK(restored.automaton.birthMask == ((1 << 3) | (1 << 6)));
    CHECK(restored.automaton.seed == AutomatonSeed::Centre);
    CHECK(!restored.automaton.wrap);
    CHECK(restored.kmeans.seed ==
          std::numeric_limits<std::uint64_t>::max());
    CHECK(restored.kmeans.output == KMeansOutput::RankScaled);
    CHECK(restored.haar.mode == HaarMode::DetailOnly);
    CHECK(restored.haar.thresholdKind == ThresholdKind::Hard);
    CHECK(restored.halton.start == 9007199254740993ULL);
    CHECK(restored.halton.stride == 3);
    CHECK(restored.halton.reverse);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.6);

    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":22}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":22,\"prog21\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testVoronoi();
    testAutomaton();
    testKMeans();
    testHaar();
    testHalton();
    testFacade();
    testPersistence();
    std::cout << "prog22: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

// LUMEN prog18 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp src/prog17/prog17.cpp
//        src/prog18/prog18.cpp tests/prog18/main.cpp -o /tmp/prog18_tests
//        && /tmp/prog18_tests
#include "lumen/prog18/prog18.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::prog18;
namespace prog2 = lumen::prog2;
namespace prog14 = lumen::prog14;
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
static prog2::ProgrammerDesk& deskOf(Prog18Desk& desk) {
    return desk.prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10
        .prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
static FixtureTypeProfile makeProfile(int id, const std::string& name,
                                      std::set<std::string> attrs) {
    FixtureTypeProfile profile;
    profile.id = id;
    profile.name = name;
    profile.attributes = std::move(attrs);
    return profile;
}

// --------------------------------------------------- capability profiles
static void testCapabilities() {
    CapabilityBook book;
    CHECK(book.add(makeProfile(1, "Wash", {"dimmer", "red", "green", "blue"})));
    CHECK(book.add(makeProfile(2, "Spot", {"dimmer", "pan", "tilt", "gobo"})));
    CHECK(!book.add(makeProfile(1, "Other", {"dimmer"})));     // id clash
    CHECK(!book.add(makeProfile(3, "wash", {"dimmer"})));      // name clash
    CHECK(!book.add(makeProfile(0, "Zero", {"dimmer"})));      // bad id
    CHECK(!book.add(makeProfile(3, "  ", {"dimmer"})));        // empty name
    CHECK(!book.add(makeProfile(3, "Empty", {})));             // no attrs
    // Attribute names normalise on the way in.
    CHECK(book.add(makeProfile(3, "Dimmer", {" Dimmer "})));
    CHECK(book.find(3)->supports("DIMMER"));
    CHECK(book.findByName("wash") != nullptr);
    CHECK(book.search("pan").size() == 1);
    CHECK(book.nextFreeId() == 4);

    CHECK(book.assignRange({1, 2, 3}, 1));
    CHECK(book.assign(4, 2));
    CHECK(!book.assign(5, 99));       // missing profile
    CHECK(!book.assign(0, 1));        // invalid fixture
    CHECK(book.typeOf(4) == 2);
    CHECK(!book.typeOf(9));
    CHECK(book.fixturesOfType(1) == std::vector<FixtureId>({1, 2, 3}));
    CHECK(book.support(1, "red") == Support::Supported);
    CHECK(book.support(1, "pan") == Support::Unsupported);
    CHECK(book.support(9, "pan") == Support::Unknown);
    CHECK(supportName(Support::Unknown) == "unknown");

    ValueMap values{{1, {{"dimmer", 0.5}, {"pan", 0.5}}},
                    {4, {{"pan", 0.25}, {"red", 1.0}}},
                    {9, {{"dimmer", 0.75}}}};
    CapabilityAudit audit = book.audit(values);
    CHECK(audit.checked == 5);
    CHECK(audit.supported == 2);
    CHECK(audit.unsupported.size() == 2);
    CHECK(audit.unsupported[0].fixture == 1);
    CHECK(audit.unsupported[0].attribute == "pan");
    CHECK(audit.unsupported[0].typeName == "Wash");
    CHECK(audit.unknownFixtures == std::set<FixtureId>({9}));
    CHECK(!audit.clean());
    CHECK(book.audit({{1, {{"dimmer", 1.0}}}}).clean());

    ValueMap kept = book.filterSupported(values);
    CHECK(kept.size() == 3);  // unknown fixture 9 kept by default
    CHECK(kept.at(1).count("pan") == 0);
    CHECK(kept.at(4).count("red") == 0);
    ValueMap dropped = book.filterSupported(values, false);
    CHECK(dropped.size() == 2 && dropped.count(9) == 0);

    // Common attributes: wash ∩ spot = {dimmer}; unknown empties.
    CHECK(book.commonAttributes({1, 4}) == std::set<std::string>({"dimmer"}));
    CHECK(book.commonAttributes({1, 2}).size() == 4);
    CHECK(book.commonAttributes({1, 9}).empty());
    CHECK(book.commonAttributes({}).empty());
    auto coverage = book.coverage({1, 2, 4, 9});
    CHECK(coverage.at("dimmer") == 3);
    CHECK(coverage.at("red") == 2);
    CHECK(coverage.at("pan") == 1);

    // Editing: locked profiles refuse without force; never empty.
    CHECK(book.addAttribute(1, "white"));
    CHECK(!book.addAttribute(1, "white"));  // already there
    CHECK(book.removeAttribute(1, "white"));
    CHECK(book.setLocked(1, true));
    CHECK(!book.addAttribute(1, "white"));
    CHECK(book.addAttribute(1, "white", true));
    CHECK(!book.remove(1));
    CHECK(book.setLocked(1, false));
    CHECK(!book.removeAttribute(3, "dimmer"));  // last attribute
    CHECK(book.duplicate(2, 7, "Spot copy"));
    CHECK(book.find(7)->attributes.size() == 4);
    CHECK(book.rename(7, "Beam"));
    CHECK(!book.rename(7, "Wash"));
    // Removing a profile drops its assignments.
    CHECK(book.remove(2));
    CHECK(!book.typeOf(4));
    CHECK(book.validate().empty());

    CapabilityBook starters;
    CHECK(starters.useStarterProfiles() == 4);
    CHECK(starters.useStarterProfiles() == 0);       // all present
    CHECK(starters.useStarterProfiles(true) == 4);   // replace reseeds
    CHECK(starters.findByName("Moving Spot")->supports("gobo"));
}

// ------------------------------------------------------ distribution tools
static void testDistribution() {
    Histogram h = histogram({0.0, 0.05, 0.5, 0.95, 1.0,
                             std::numeric_limits<double>::quiet_NaN()},
                            10);
    CHECK(h.count == 5 && h.ignored == 1);
    CHECK(h.bins[0] == 2 && h.bins[5] == 1 && h.bins[9] == 2);
    CHECK(h.peakBin() == 0);
    CHECK(h.emptyBins() == 7);
    CHECK_NEAR(h.min, 0.0);
    CHECK_NEAR(h.max, 1.0);
    CHECK(h.entropyBits() > 1.5 && h.entropyBits() < 1.6);
    CHECK(histogram({}, 4).count == 0);
    CHECK(histogram({0.5}, 0).bins.size() == 1);      // bins clamp low
    CHECK(histogram({0.5}, 9999).bins.size() == 256); // bins clamp high
    ValueMap values{{1, {{"dimmer", 0.2}}}, {2, {{"dimmer", 0.8}}}};
    CHECK(histogramAttribute(values, "dimmer", 2).bins ==
          std::vector<std::size_t>({1, 1}));
    CHECK(histogramAttribute(values, "dimmer", 2, {2}).count == 1);
    CHECK(histogramAttribute(values, "pan", 2).count == 0);

    // Equalise: ranks spread evenly, ties share the average rank.
    ValueMap clustered{{1, {{"dimmer", 0.40}}}, {2, {{"dimmer", 0.42}}},
                       {3, {{"dimmer", 0.42}}}, {4, {{"dimmer", 0.45}}}};
    DistributionPlan eq =
        planEqualise({1, 2, 3, 4, 5}, "dimmer", clustered);
    CHECK(eq.missing == std::vector<FixtureId>({5}));
    CHECK_NEAR(eq.values.at(1).at("dimmer"), 0.0);
    CHECK_NEAR(eq.values.at(2).at("dimmer"), 0.5);  // avg rank 1.5/3
    CHECK_NEAR(eq.values.at(3).at("dimmer"), 0.5);
    CHECK_NEAR(eq.values.at(4).at("dimmer"), 1.0);
    CHECK_NEAR(eq.sourceMin, 0.40);
    CHECK_NEAR(eq.sourceMax, 0.45);
    // Inverted target range flips the spread.
    DistributionPlan inv = planEqualise({1, 4}, "dimmer", clustered, 1.0, 0.0);
    CHECK_NEAR(inv.values.at(1).at("dimmer"), 1.0);
    CHECK_NEAR(inv.values.at(4).at("dimmer"), 0.0);
    // Single value lands on the midpoint.
    DistributionPlan one = planEqualise({1}, "dimmer", clustered, 0.2, 0.6);
    CHECK_NEAR(one.values.at(1).at("dimmer"), 0.4);

    DistributionPlan norm =
        planNormalise({1, 2, 4}, "dimmer", clustered, 0.1, 0.9);
    CHECK_NEAR(norm.values.at(1).at("dimmer"), 0.1);
    CHECK_NEAR(norm.values.at(2).at("dimmer"), 0.1 + 0.8 * 0.4);
    CHECK_NEAR(norm.values.at(4).at("dimmer"), 0.9);
    ValueMap flat{{1, {{"dimmer", 0.3}}}, {2, {{"dimmer", 0.3}}}};
    DistributionPlan flatNorm = planNormalise({1, 2}, "dimmer", flat);
    CHECK_NEAR(flatNorm.values.at(1).at("dimmer"), 0.5);

    DistributionPlan comp =
        planCompress({1, 4}, "dimmer", clustered, 0.5, 2.0);
    CHECK_NEAR(comp.values.at(1).at("dimmer"), 0.3);
    CHECK_NEAR(comp.values.at(4).at("dimmer"), 0.4);
    DistributionPlan squash =
        planCompress({1, 4}, "dimmer", clustered, 0.5, 0.0);
    CHECK_NEAR(squash.values.at(1).at("dimmer"), 0.5);
    CHECK(planEqualise({1}, "", clustered).values.empty());
}

// ===================================================== neighbour smoothing
static void testSmoothing() {
    CHECK(smoothKernelFromName("GAUSSIAN") == SmoothKernel::Gaussian);
    CHECK(!smoothKernelFromName("sinc"));
    CHECK(edgeModeFromName("wrap") == EdgeMode::Wrap);
    CHECK(!edgeModeFromName("mirror"));

    auto box = kernelWeights(SmoothKernel::Box, 1);
    CHECK(box.size() == 3);
    CHECK_NEAR(box[0], 1.0 / 3.0);
    auto tri = kernelWeights(SmoothKernel::Triangle, 1);
    CHECK_NEAR(tri[0], 0.25);
    CHECK_NEAR(tri[1], 0.5);
    auto gauss = kernelWeights(SmoothKernel::Gaussian, 2);
    CHECK(gauss.size() == 5);
    CHECK_NEAR(gauss[0] + gauss[1] + gauss[2] + gauss[3] + gauss[4], 1.0);
    CHECK(gauss[2] > gauss[1] && gauss[1] > gauss[0]);
    CHECK(kernelWeights(SmoothKernel::Box, 0).size() == 1);

    SmoothSpec spec;  // triangle, radius 1, shrink
    auto smoothed = smoothValues({0.0, 1.0, 0.0}, spec);
    CHECK_NEAR(smoothed[1], 0.5);
    // Shrink renormalises at the edge: (0.5*0 + 0.25*1) / 0.75.
    CHECK_NEAR(smoothed[0], 1.0 / 3.0);
    CHECK_NEAR(smoothed[2], 1.0 / 3.0);

    spec.edge = EdgeMode::Zero;
    auto zeroed = smoothValues({0.0, 1.0, 0.0}, spec);
    CHECK_NEAR(zeroed[0], 0.25);
    spec.edge = EdgeMode::Clamp;
    auto clamped = smoothValues({1.0, 0.0, 0.0}, spec);
    CHECK_NEAR(clamped[0], 0.75);  // (0.25*1 + 0.5*1 + 0.25*0)
    spec.edge = EdgeMode::Wrap;
    auto wrapped = smoothValues({1.0, 0.0, 0.0}, spec);
    CHECK_NEAR(wrapped[2], 0.25);  // neighbour wraps to fixture 1
    CHECK_NEAR(wrapped[0], 0.5);

    // Strength blends; radius 0 / strength 0 are identity.
    spec.edge = EdgeMode::Shrink;
    spec.strength = 0.5;
    auto half = smoothValues({0.0, 1.0, 0.0}, spec);
    CHECK_NEAR(half[1], 0.75);
    spec.strength = 1.0;
    spec.radius = 0;
    CHECK(smoothValues({0.2, 0.9}, spec) == std::vector<double>({0.2, 0.9}));
    // Iterations keep flattening a spike.
    spec.radius = 1;
    spec.iterations = 4;
    auto flat = smoothValues({0.0, 1.0, 0.0, 0.0, 0.0}, spec);
    CHECK(flat[1] < 0.35 && flat[1] > flat[4]);
    CHECK(smoothValues({}, spec).empty());
    CHECK(SmoothSpec{}.validate().empty());
    SmoothSpec bad;
    bad.radius = 99;
    bad.strength = 2.0;
    CHECK(bad.validate().size() == 2);

    ValueMap current{{1, {{"dimmer", 0.0}}}, {3, {{"dimmer", 1.0}}},
                     {4, {{"dimmer", 0.0}}}};
    SmoothPlan plan = planSmooth({1, 2, 3, 4}, "dimmer", current,
                                 SmoothSpec{});
    CHECK(plan.missing == std::vector<FixtureId>({2}));
    CHECK(plan.values.size() == 3);
    CHECK_NEAR(plan.values.at(3).at("dimmer"), 0.5);
}

// ============================================================ noise fields
static void testNoise() {
    CHECK(noiseKindFromName("random-walk") == NoiseKind::RandomWalk);
    CHECK(!noiseKindFromName("pink"));
    CHECK(noiseApplyFromName("additive") == NoiseApply::Additive);

    NoiseSpec spec;
    spec.seed = 42;
    spec.offset = 0.5;
    spec.amplitude = 0.4;
    spec.wavelength = 4.0;
    auto field = noiseField(32, spec);
    CHECK(field.size() == 32);
    CHECK(field == noiseField(32, spec));  // deterministic
    NoiseSpec other = spec;
    other.seed = 43;
    CHECK(field != noiseField(32, other));
    for (double v : field) CHECK(v >= 0.1 - 1e-9 && v <= 0.9 + 1e-9);
    // Spatial coherence: neighbours move far less than the band
    // (smoothstep slope <= 1.5/wavelength, band width 0.8, so a
    // step is bounded by 0.3 — independent draws could jump 0.8).
    double maxStep = 0.0;
    for (std::size_t i = 1; i < field.size(); ++i)
        maxStep = std::max(maxStep, std::abs(field[i] - field[i - 1]));
    CHECK(maxStep <= 0.3 + 1e-9);
    // Zero amplitude is a flat field at the offset.
    NoiseSpec flat = spec;
    flat.amplitude = 0.0;
    for (double v : noiseField(5, flat)) CHECK_NEAR(v, 0.5);
    // Octaves stay in band and change the field.
    NoiseSpec oct = spec;
    oct.octaves = 3;
    auto octField = noiseField(32, oct);
    CHECK(octField != field);
    for (double v : octField) CHECK(v >= 0.1 - 1e-9 && v <= 0.9 + 1e-9);
    CHECK(noiseField(0, spec).empty());
    CHECK(NoiseSpec{}.validate().empty());

    NoiseSpec walk;
    walk.kind = NoiseKind::RandomWalk;
    walk.seed = 7;
    walk.offset = 0.5;
    walk.amplitude = 0.3;
    walk.stepLimit = 0.05;
    auto walked = noiseField(64, walk);
    CHECK(walked == noiseField(64, walk));
    CHECK_NEAR(walked[0], 0.5);  // starts at the offset
    for (std::size_t i = 0; i < walked.size(); ++i) {
        CHECK(walked[i] >= 0.2 - 1e-9 && walked[i] <= 0.8 + 1e-9);
        if (i > 0) CHECK(std::abs(walked[i] - walked[i - 1]) <= 0.05 + 1e-9);
    }

    ValueMap current{{1, {{"dimmer", 0.5}}}, {2, {{"dimmer", 0.5}}}};
    NoisePlan absolute = planNoise({1, 2, 3}, "dimmer", spec);
    CHECK(absolute.values.size() == 3 && absolute.missing.empty());
    CHECK_NEAR(absolute.values.at(1).at("dimmer"), field[0]);
    NoisePlan additive =
        planNoise({1, 2, 3}, "dimmer", spec, NoiseApply::Additive, current);
    CHECK(additive.missing == std::vector<FixtureId>({3}));
    CHECK_NEAR(additive.values.at(1).at("dimmer"),
               std::min(1.0, std::max(0.0, 0.5 + (field[0] - 0.5))));
    CHECK(planNoise({1}, "", spec).values.empty());
}

// ======================================================== attribute routing
static void testRouting() {
    ValueMap current{{1, {{"red", 0.2}, {"green", 0.8}}},
                     {2, {{"red", 0.6}, {"green", 0.4}}},
                     {3, {{"green", 0.1}}}};
    RoutePlan copy = planCopyAttribute({1, 2, 3}, current, "red", "blue");
    CHECK(copy.values.size() == 2);
    CHECK(copy.missingSource == std::vector<FixtureId>({3}));
    CHECK_NEAR(copy.values.at(1).at("blue"), 0.2);
    RoutePlan shaped =
        planCopyAttribute({1, 2}, current, "red", "blue", 0.5, 0.1, true);
    CHECK_NEAR(shaped.values.at(1).at("blue"), 0.5 * 0.8 + 0.1);
    CHECK_NEAR(shaped.values.at(2).at("blue"), 0.5 * 0.4 + 0.1);

    // Shifted route: fixture i's red lands on fixture i+1.
    RouteSpec shift;
    shift.source = "red";
    shift.target = "red";
    shift.fixtureShift = 1;
    RoutePlan shifted = planRoute({1, 2, 3}, current, shift);
    CHECK(shifted.outOfRange == std::vector<FixtureId>({3}));
    CHECK(shifted.values.size() == 2);
    CHECK_NEAR(shifted.values.at(2).at("red"), 0.2);
    CHECK_NEAR(shifted.values.at(3).at("red"), 0.6);
    // Wrapped shift closes the ring.
    shift.wrapShift = true;
    RoutePlan wrapped = planRoute({1, 2}, current, shift);
    CHECK(wrapped.outOfRange.empty());
    CHECK_NEAR(wrapped.values.at(1).at("red"), 0.6);
    CHECK_NEAR(wrapped.values.at(2).at("red"), 0.2);
    CHECK(RouteSpec{}.validate().size() == 2);  // empty source/target

    SwapPlan swap = planSwapAttributes({1, 2, 3}, current, "red", "green");
    CHECK(swap.incomplete == std::vector<FixtureId>({3}));
    CHECK_NEAR(swap.values.at(1).at("red"), 0.8);
    CHECK_NEAR(swap.values.at(1).at("green"), 0.2);
    CHECK_NEAR(swap.values.at(2).at("red"), 0.4);
    CHECK(planSwapAttributes({1}, current, "red", "red").values.empty());
    CHECK(planRoute({1}, current, RouteSpec{}).values.empty());
}

// ----------------------------------------------------------------- facade
static void testFacade() {
    Prog18Desk desk;
    deskOf(desk).live.select({1, 2, 3, 4});
    desk.setAttribute("dimmer", 0.5);
    // Give each fixture a distinct dimmer via a value map.
    desk.applyValues({{1, {{"dimmer", 0.40}}}, {2, {{"dimmer", 0.42}}},
                      {3, {{"dimmer", 0.44}}}, {4, {{"dimmer", 0.46}}}});

    // Capabilities: wash on 1-2, spot on 3-4.
    CHECK(desk.capabilities.add(
        makeProfile(1, "Wash", {"dimmer", "red", "green", "blue"})));
    CHECK(desk.capabilities.add(
        makeProfile(2, "Spot", {"dimmer", "pan", "tilt"})));
    CHECK(desk.capabilities.assignRange({1, 2}, 1));
    CHECK(desk.capabilities.assignRange({3, 4}, 2));
    CHECK(desk.selectionCommonAttributes() ==
          std::set<std::string>({"dimmer"}));
    desk.applyValues({{1, {{"pan", 0.5}}}, {3, {{"pan", 0.5}}}});
    CapabilityAudit audit = desk.capabilityAudit();
    CHECK(audit.unsupported.size() == 1);
    CHECK(audit.unsupported[0].fixture == 1);
    // applySupported filters the unsupported key before writing.
    EditReport18 filtered = desk.applySupported(
        {{1, {{"red", 0.9}, {"pan", 0.1}}}, {3, {{"red", 0.9}}}});
    CHECK(filtered.applied == 1);
    CHECK(filtered.skippedOther == 2);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "red"), 0.9);
    CHECK(entryVal(deskOf(desk).live.entries(), 3, "red") < 0.0);

    // Distribution over the selection.
    Histogram h = desk.selectionHistogram("dimmer", 4);
    CHECK(h.count == 4);
    EditReport18 eq = desk.equaliseSelection("dimmer");
    CHECK(eq.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 1.0 / 3.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 4, "dimmer"), 1.0);
    EditReport18 norm = desk.normaliseSelection("dimmer", 0.2, 0.8);
    CHECK(norm.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.2);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 4, "dimmer"), 0.8);
    EditReport18 comp = desk.compressSelection("dimmer", 0.5, 0.0);
    CHECK(comp.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.5);
    CHECK(desk.equaliseSelection("gobo").skippedOther >= 4);

    // Smoothing: spike on fixture 2 evens out; park still wins.
    desk.applyValues({{1, {{"dimmer", 0.0}}}, {2, {{"dimmer", 1.0}}},
                      {3, {{"dimmer", 0.0}}}, {4, {{"dimmer", 0.0}}}});
    SmoothPlan preview = desk.previewSmooth("dimmer");
    CHECK_NEAR(preview.values.at(2).at("dimmer"), 0.5);
    deskOf(desk).park.parkAttribute(2, "dimmer", 1.0);
    EditReport18 smoothed = desk.smoothSelection("dimmer");
    CHECK(smoothed.applied == 3 && smoothed.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 1.0);
    deskOf(desk).park.unparkAttribute(2, "dimmer");

    // Noise: deterministic over the selection, provenance effect.
    desk.noise.seed = 99;
    auto previewField = desk.previewNoise();
    CHECK(previewField.size() == 4);
    EditReport18 noisy = desk.applyNoiseSelection("dimmer");
    CHECK(noisy.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"),
               previewField[0]);
    CHECK(desk.prog17.prog16.prog15.prog14.provenance.sourceOf(
              1, "dimmer") == prog14::ProvenanceSource::Effect);
    EditReport18 additive =
        desk.applyNoiseSelection("dimmer", NoiseApply::Additive);
    CHECK(additive.applied == 4);

    // Routing: copy red -> blue, then swap red/green.
    desk.applyValues({{1, {{"red", 0.25}, {"green", 0.75}}}});
    deskOf(desk).live.select({1});
    EditReport18 routed = desk.copyAttributeSelection("red", "blue");
    CHECK(routed.applied == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "blue"), 0.25);
    CHECK(desk.prog17.prog16.prog15.prog14.provenance.sourceOf(1, "blue") ==
          prog14::ProvenanceSource::Clone);
    EditReport18 swapped = desk.swapSelection("red", "green");
    CHECK(swapped.applied == 2);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "red"), 0.75);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "green"), 0.25);
    desk.route.source = "red";
    desk.route.target = "white";
    CHECK(desk.routeSelection().applied == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "white"), 0.75);
    CHECK(desk.validateAll().empty());
}

// ----------------------------------------------------------- persistence
static void testPersistence() {
    Prog18Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    CHECK(desk.capabilities.add(
        makeProfile(5, "Wash \"A\"", {"dimmer", "red"})));
    CHECK(desk.capabilities.find(5) != nullptr);
    CHECK(desk.capabilities.assignRange({1, 2, 3}, 5));
    CHECK(desk.capabilities.setLocked(5, true));
    desk.smooth.kernel = SmoothKernel::Gaussian;
    desk.smooth.radius = 3;
    desk.smooth.strength = 0.75;
    desk.smooth.iterations = 2;
    desk.smooth.edge = EdgeMode::Wrap;
    desk.noise.kind = NoiseKind::RandomWalk;
    desk.noise.seed = 18446744073709551615ULL;  // max uint64
    desk.noise.offset = 0.4;
    desk.noise.amplitude = 0.25;
    desk.noise.stepLimit = 0.07;
    desk.route.source = "red";
    desk.route.target = "blue";
    desk.route.fixtureShift = -1;
    desk.route.scale = 0.5;
    desk.route.invert = true;
    desk.route.wrapShift = true;

    std::string json = desk.toJson();
    Prog18Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.capabilities.find(5)->name == "Wash \"A\"");
    CHECK(restored.capabilities.find(5)->locked);
    CHECK(restored.capabilities.typeOf(3) == 5);
    CHECK(restored.smooth.kernel == SmoothKernel::Gaussian);
    CHECK(restored.smooth.radius == 3);
    CHECK(restored.smooth.edge == EdgeMode::Wrap);
    CHECK(restored.noise.kind == NoiseKind::RandomWalk);
    CHECK(restored.noise.seed == 18446744073709551615ULL);
    CHECK_NEAR(restored.noise.stepLimit, 0.07);
    CHECK(restored.route.source == "red");
    CHECK(restored.route.fixtureShift == -1);
    CHECK(restored.route.invert && restored.route.wrapShift);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.6);

    // Malformed input mutates nothing, nested document included.
    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":18}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":18,\"prog17\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testCapabilities();
    testDistribution();
    testSmoothing();
    testNoise();
    testRouting();
    testFacade();
    testPersistence();
    std::cout << "prog18: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

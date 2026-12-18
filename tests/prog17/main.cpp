// LUMEN prog17 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp src/prog17/prog17.cpp
//        tests/prog17/main.cpp -o /tmp/prog17_tests && /tmp/prog17_tests
#include "lumen/prog17/prog17.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::prog17;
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
static prog2::ProgrammerDesk& deskOf(Prog17Desk& desk) {
    return desk.prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9
        .prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
static ValueLayer makeLayer(int id, const std::string& name, ValueMap values,
                            BlendMode mode = BlendMode::Normal,
                            double opacity = 1.0) {
    ValueLayer layer;
    layer.id = id;
    layer.name = name;
    layer.values = std::move(values);
    layer.mode = mode;
    layer.opacity = opacity;
    return layer;
}
static XyPad makePad(int id, const std::string& name) {
    XyPad pad;
    pad.id = id;
    pad.name = name;
    pad.attrX = "pan";
    pad.attrY = "tilt";
    return pad;
}

// ----------------------------------------------------- value layer stack
static void testLayers() {
    // Blend math per mode, opacity lerps toward the blend.
    CHECK_NEAR(blendValue(BlendMode::Normal, 0.2, 0.8, 1.0), 0.8);
    CHECK_NEAR(blendValue(BlendMode::Normal, 0.2, 0.8, 0.5), 0.5);
    CHECK_NEAR(blendValue(BlendMode::Add, 0.7, 0.5, 1.0), 1.0);
    CHECK_NEAR(blendValue(BlendMode::Multiply, 0.5, 0.5, 1.0), 0.25);
    CHECK_NEAR(blendValue(BlendMode::Screen, 0.5, 0.5, 1.0), 0.75);
    CHECK_NEAR(blendValue(BlendMode::Max, 0.3, 0.8, 1.0), 0.8);
    CHECK_NEAR(blendValue(BlendMode::Min, 0.3, 0.8, 1.0), 0.3);
    CHECK_NEAR(blendValue(BlendMode::Difference, 0.3, 0.8, 1.0), 0.5);
    CHECK(blendModeFromName("SCREEN") == BlendMode::Screen);
    CHECK(!blendModeFromName("overlay"));

    LayerBook book;
    ValueMap base{{1, {{"dimmer", 0.4}}}, {2, {{"dimmer", 0.4}}}};
    CHECK(book.add(makeLayer(1, "Wash", {{1, {{"dimmer", 0.8}}}})));
    CHECK(book.add(makeLayer(2, "Boost", {{1, {{"dimmer", 0.5}}}},
                             BlendMode::Add, 0.5)));
    CHECK(!book.add(makeLayer(1, "Other", {})));       // id clash
    CHECK(!book.add(makeLayer(3, "wash", {})));        // name clash
    CHECK(!book.add(makeLayer(0, "Zero", {})));        // bad id
    CHECK(!book.add(makeLayer(3, "  ", {})));          // empty name
    ValueMap composite = book.composite(base);
    // Wash replaces 0.4 -> 0.8; Boost adds 0.5 clamped to 1,
    // opacity 0.5 lerps 0.8 -> 0.9. Fixture 2 untouched.
    CHECK_NEAR(composite.at(1).at("dimmer"), 0.9);
    CHECK_NEAR(composite.at(2).at("dimmer"), 0.4);
    ValueMap touched = book.composite(base, true);
    CHECK(touched.size() == 1 && touched.count(1));

    // Order matters: boost under wash is overwritten.
    CHECK(book.moveDown(2));
    CHECK(book.list()[0].id == 2 && book.list()[1].id == 1);
    CHECK_NEAR(book.composite(base).at(1).at("dimmer"), 0.8);
    CHECK(!book.moveDown(2));  // already bottom
    CHECK(book.moveUp(2));
    CHECK(!book.moveUp(2));    // already top
    CHECK(book.moveLayer(1, 0));
    CHECK(book.list()[0].id == 2);
    CHECK(book.moveLayer(0, 1));

    // Mute and solo.
    CHECK(book.setMuted(2, true));
    CHECK(book.contributingCount() == 1);
    CHECK_NEAR(book.composite(base).at(1).at("dimmer"), 0.8);
    CHECK(book.setMuted(2, false));
    CHECK(book.setSolo(2, true));  // only Boost over base 0.4
    CHECK(book.contributingCount() == 1);
    CHECK_NEAR(book.composite(base).at(1).at("dimmer"), 0.65);
    book.clearSolos();
    CHECK(book.contributingCount() == 2);

    // Locked layers refuse edits without force.
    CHECK(book.setLocked(1, true));
    CHECK(!book.setOpacity(1, 0.5));
    CHECK(book.setOpacity(1, 0.5, true));
    CHECK(!book.remove(1));
    CHECK(book.remove(1, true));
    CHECK(book.size() == 1);

    // Duplicate lands above its source, unlocked, not solo.
    CHECK(book.duplicate(2, 5, "Boost copy"));
    CHECK(book.list()[1].id == 5);
    CHECK(book.search("boost").size() == 2);
    CHECK(book.rename(5, "Lift"));
    CHECK(!book.rename(5, "boost"));  // clash
    CHECK(book.nextFreeId() == 1);
    // Sanitising: invalid fixture/attr/non-finite dropped, clamped.
    ValueLayer messy = makeLayer(
        7, "Messy",
        {{0, {{"dimmer", 1.0}}},
         {3, {{"Dimmer", 2.0},
              {"pan", std::numeric_limits<double>::quiet_NaN()}}}});
    CHECK(book.add(messy));
    CHECK(book.find(7)->keyCount() == 1);
    CHECK_NEAR(book.find(7)->values.at(3).at("dimmer"), 1.0);
    CHECK(book.validate().empty());
    // A layer key with no base key blends against 0.
    CHECK_NEAR(book.composite({}, true).at(3).at("dimmer"), 1.0);
}

// --------------------------------------------------------------- XY pads
static void testPads() {
    PadBook book;
    XyPad pad = makePad(1, "Position");
    pad.lowX = 0.25;
    pad.highX = 0.75;
    pad.invertY = true;
    pad.fixtures = {1, 2};
    CHECK(book.add(pad));
    CHECK(!book.add(pad));                       // id clash
    XyPad same = makePad(2, "position");
    CHECK(!book.add(same));                      // name clash
    XyPad broken = makePad(2, "Broken");
    broken.attrY = "pan";
    CHECK(!book.add(broken));                    // axes share attribute
    broken.attrY = "tilt";
    broken.lowX = 0.9;
    broken.highX = 0.1;
    CHECK(!book.add(broken));                    // low above high

    // Centre: x maps into [0.25, 0.75], y inverted.
    ValueMap plan = book.planAt(1, {1, 2, 3});
    CHECK(plan.size() == 2);                     // 3 out of scope
    CHECK_NEAR(plan.at(1).at("pan"), 0.5);
    CHECK_NEAR(plan.at(1).at("tilt"), 0.5);
    CHECK(book.setPosition(1, 1.0, 1.0));
    plan = book.planAt(1, {1});
    CHECK_NEAR(plan.at(1).at("pan"), 0.75);
    CHECK_NEAR(plan.at(1).at("tilt"), 0.0);      // inverted top
    CHECK(book.nudge(1, -2.0, -0.25));           // clamps
    CHECK_NEAR(book.find(1)->x, 0.0);
    CHECK_NEAR(book.find(1)->y, 0.75);
    // Empty fixture list falls back to the pad scope.
    CHECK(book.planAt(1, {}).size() == 2);
    CHECK(book.planAt(99, {1}).empty());

    // Corner looks blend bilinearly; axes win on shared keys.
    CHECK(book.setCorner(1, PadCorner::BottomLeft,
                         {{1, {{"dimmer", 0.0}, {"pan", 0.1}}}}));
    CHECK(book.setCorner(1, PadCorner::BottomRight,
                         {{1, {{"dimmer", 1.0}}}}));
    CHECK(book.setCorner(1, PadCorner::TopLeft,
                         {{1, {{"dimmer", 1.0}}}}));
    CHECK(book.setCorner(1, PadCorner::TopRight,
                         {{1, {{"dimmer", 0.0}}}}));
    CHECK(book.find(1)->hasCorners());
    ValueMap centre = book.cornerBlend(1, 0.5, 0.5);
    CHECK_NEAR(centre.at(1).at("dimmer"), 0.5);
    ValueMap corner = book.cornerBlend(1, 1.0, 0.0);
    CHECK_NEAR(corner.at(1).at("dimmer"), 1.0);
    plan = book.planAt(1, {1}, 0.0, 0.0);
    CHECK_NEAR(plan.at(1).at("dimmer"), 0.0);
    CHECK_NEAR(plan.at(1).at("pan"), 0.25);      // axis, not corner 0.1
    plan = book.planAt(1, {1}, 0.0, 0.0, false); // corners excluded
    CHECK(plan.at(1).count("dimmer") == 0);

    // Locked pads refuse movement without force.
    CHECK(book.setLocked(1, true));
    CHECK(!book.setPosition(1, 0.5, 0.5));
    CHECK(book.setPosition(1, 0.5, 0.5, true));
    CHECK(!book.remove(1));
    CHECK(book.duplicate(1, 2, "Position 2"));
    CHECK(!book.find(2)->locked);
    CHECK(book.search("pan").size() == 2);
    CHECK(padCornerFromName("top-right") == PadCorner::TopRight);
    CHECK(!padCornerFromName("middle"));
    CHECK(book.validate().empty());
}

// --------------------------------------------------------- formula spread
static void testFormulas() {
    FormulaVars vars;
    vars.i = 2;
    vars.n = 5;
    vars.x = 0.5;
    vars.v = 0.25;
    vars.f = 7;
    CHECK_NEAR(evaluateFormula("1+2*3", vars).value, 7.0);
    CHECK_NEAR(evaluateFormula("(1+2)*3", vars).value, 9.0);
    CHECK_NEAR(evaluateFormula("2^3^2", vars).value, 512.0);  // right-assoc
    CHECK_NEAR(evaluateFormula("-x+v", vars).value, -0.25);
    CHECK_NEAR(evaluateFormula("i/(n-1)", vars).value, 0.5);
    CHECK_NEAR(evaluateFormula("f%3", vars).value, 1.0);
    CHECK_NEAR(evaluateFormula("clamp(v*4, 0, 0.8)", vars).value, 0.8);
    CHECK_NEAR(evaluateFormula("max(min(x, 0.4), 0.1)", vars).value, 0.4);
    CHECK_NEAR(evaluateFormula("sin(pi/2)", vars).value, 1.0);
    CHECK_NEAR(evaluateFormula("SIN(PI/2)", vars).value, 1.0);
    CHECK_NEAR(evaluateFormula("sqrt(0.25)+abs(-0.5)", vars).value, 1.0);
    // Errors carry a position and never crash.
    FormulaResult bad = evaluateFormula("1+*2", vars);
    CHECK(!bad.ok && !bad.error.empty());
    CHECK(!evaluateFormula("1/(i-2)", vars).ok);   // division by zero
    CHECK(!evaluateFormula("sqrt(-1)", vars).ok);
    CHECK(!evaluateFormula("nope+1", vars).ok);
    CHECK(!evaluateFormula("sin(1,2)", vars).ok);  // arity
    CHECK(!evaluateFormula("(1+2", vars).ok);
    CHECK(!evaluateFormula("1 2", vars).ok);       // trailing
    CHECK(!evaluateFormula("", vars).ok);
    CHECK(!evaluateFormula(std::string(600, '1'), vars).ok);
    // Parse check tolerates runtime-only failures.
    CHECK(checkFormula("1/(i-2)").ok);
    CHECK(!checkFormula("1+").ok);

    // Plan over an ordered list: x spans 0..1, v from current.
    ValueMap current{{1, {{"dimmer", 0.2}}}, {3, {{"dimmer", 0.6}}}};
    FormulaPlan plan = planFormula("x", {10, 20, 30}, "dimmer");
    CHECK(plan.error.empty() && plan.failed.empty());
    CHECK_NEAR(plan.values.at(10).at("dimmer"), 0.0);
    CHECK_NEAR(plan.values.at(20).at("dimmer"), 0.5);
    CHECK_NEAR(plan.values.at(30).at("dimmer"), 1.0);
    plan = planFormula("v+0.1", {1, 2, 3}, "dimmer", current);
    CHECK_NEAR(plan.values.at(1).at("dimmer"), 0.3);
    CHECK_NEAR(plan.values.at(2).at("dimmer"), 0.1);  // absent v = 0
    CHECK_NEAR(plan.values.at(3).at("dimmer"), 0.7);
    // Runtime failures are per-fixture; results clamp.
    plan = planFormula("1/(i-1)", {1, 2, 3}, "dimmer");
    CHECK(plan.failed == std::vector<FixtureId>{2});
    CHECK_NEAR(plan.values.at(1).at("dimmer"), 0.0);  // -1 clamped
    CHECK_NEAR(plan.values.at(3).at("dimmer"), 1.0);
    plan = planFormula("bogus(", {1}, "dimmer");
    CHECK(!plan.error.empty() && plan.values.empty());
    // Single fixture: x = 0 (no division by n-1).
    plan = planFormula("x", {9}, "dimmer");
    CHECK_NEAR(plan.values.at(9).at("dimmer"), 0.0);

    FormulaBook book;
    CHECK(book.useStarterPresets() == 6);
    CHECK(book.useStarterPresets() == 0);  // clashes without replace
    CHECK(book.find("sine wave") != nullptr);
    CHECK(!book.add("Bad", "1+*"));
    CHECK(book.add("Mine", "x*x", "Dimmer"));
    CHECK(book.find("mine")->attribute == "dimmer");
    CHECK(book.rename("mine", "Squared"));
    CHECK(book.duplicate("squared", "Squared 2"));
    CHECK(book.search("x*x").size() == 2);
    CHECK(book.remove("squared 2"));
    CHECK(book.validate().empty());
}

// ---------------------------------------------------------- focus aiming
static void testFocus() {
    FocusBook book;
    FixturePose pose;
    pose.fixture = 1;
    pose.position = {0.0, 5.0, 0.0};
    pose.panRangeDeg = 360.0;
    pose.tiltRangeDeg = 180.0;
    CHECK(book.setPose(pose));
    CHECK(!book.setPose(pose, false));  // no replace
    FixturePose bad = pose;
    bad.fixture = 2;
    bad.panRangeDeg = 0.0;
    CHECK(!book.setPose(bad));
    bad.panRangeDeg = 360.0;
    bad.tiltAttr = "pan";
    CHECK(!book.setPose(bad));

    CHECK(book.addTarget("Centre", {0.0, 5.0, -10.0}));
    CHECK(book.addTarget("Right", {10.0, 5.0, 0.0}));
    CHECK(book.addTarget("Floor", {0.0, 0.0, -5.0}));
    CHECK(!book.addTarget("centre", {0, 0, 0}));  // name clash

    // Straight ahead (-z), level: home values.
    auto aim = book.aimAt(1, "centre");
    CHECK(aim && aim->inTravel());
    CHECK_NEAR(aim->pan, 0.5);
    CHECK_NEAR(aim->tilt, 0.5);
    CHECK_NEAR(aim->distance, 10.0);
    // +x is +90 degrees of pan: 0.5 + 90/360.
    aim = book.aimAt(1, "Right");
    CHECK_NEAR(aim->panDeg, 90.0);
    CHECK_NEAR(aim->pan, 0.75);
    // Down 5 over 5 ahead: -45 degrees of tilt.
    aim = book.aimAt(1, "Floor");
    CHECK_NEAR(aim->tiltDeg, -45.0);
    CHECK_NEAR(aim->tilt, 0.25);
    // Behind (+z) with a 180-degree pan range is out of travel.
    FixturePose narrow = pose;
    narrow.fixture = 2;
    narrow.panRangeDeg = 180.0;
    CHECK(book.setPose(narrow));
    aim = book.aim(2, {0.0, 5.0, 10.0});
    CHECK(aim && !aim->panInTravel && !aim->inTravel());
    CHECK_NEAR(aim->pan, 1.0);  // clamped to travel end
    // Coincident target: home, flagged.
    aim = book.aim(1, {0.0, 5.0, 0.0});
    CHECK(aim && aim->coincident && !aim->inTravel());
    CHECK_NEAR(aim->pan, 0.5);
    // Home offset shifts the required travel.
    FixturePose offset = pose;
    offset.fixture = 3;
    offset.panHomeDeg = 90.0;  // home already faces +x
    CHECK(book.setPose(offset));
    aim = book.aimAt(3, "Right");
    CHECK_NEAR(aim->panDeg, 0.0);
    CHECK_NEAR(aim->pan, 0.5);

    // Plan: unposed fixtures reported, values keyed by pose attrs.
    FocusBook::AimPlan plan = book.planAimAt({1, 2, 99}, "Right");
    CHECK(plan.values.size() == 2);
    CHECK(plan.unposed == std::vector<FixtureId>{99});
    CHECK_NEAR(plan.values.at(1).at("pan"), 0.75);
    plan = book.planAimAt({1}, "nowhere");
    CHECK(plan.values.empty() && plan.unposed.size() == 1);
    CHECK(!book.aim(99, {0, 0, 0}));
    CHECK(book.renameTarget("Right", "Stage right"));
    CHECK(book.moveTarget("stage right", {5.0, 5.0, 0.0}));
    CHECK_NEAR(book.target("Stage Right")->position.x, 5.0);
    CHECK(book.searchTargets("stage").size() == 1);
    CHECK(book.validate().empty());
}

// ============================================================ falloff
static void testFalloff() {
    CHECK_NEAR(falloffWeight(FalloffProfile::Linear, 0, 4), 1.0);
    CHECK_NEAR(falloffWeight(FalloffProfile::Linear, 2, 4), 0.5);
    CHECK_NEAR(falloffWeight(FalloffProfile::Linear, 4, 4), 0.0);
    CHECK_NEAR(falloffWeight(FalloffProfile::Cosine, 2, 4), 0.5);
    CHECK_NEAR(falloffWeight(FalloffProfile::Cosine, 0, 4), 1.0);
    CHECK_NEAR(falloffWeight(FalloffProfile::Gaussian, 0, 4), 1.0);
    CHECK(falloffWeight(FalloffProfile::Gaussian, 2, 4) <
          falloffWeight(FalloffProfile::Gaussian, 1, 4));
    CHECK_NEAR(falloffWeight(FalloffProfile::InverseSquare, 4, 4), 0.5);
    CHECK_NEAR(falloffWeight(FalloffProfile::Exponential, 0, 4), 1.0);
    // Smooth tails cut beyond 3*radius; radius 0 = centre only.
    CHECK_NEAR(falloffWeight(FalloffProfile::Exponential, 13, 4), 0.0);
    CHECK_NEAR(falloffWeight(FalloffProfile::Linear, 0, 0), 1.0);
    CHECK_NEAR(falloffWeight(FalloffProfile::Linear, 1, 0), 0.0);
    CHECK(falloffProfileFromName("inverse-square") ==
          FalloffProfile::InverseSquare);
    CHECK(!falloffProfileFromName("bell"));

    FalloffSpec spec;
    spec.profile = FalloffProfile::Linear;
    spec.radius = 2.0;
    std::vector<FixtureId> fixtures = {1, 2, 3, 4, 5};
    auto weights = falloffWeights(fixtures, 2, spec);
    CHECK(weights.size() == 3);  // ends at distance 2 weigh 0
    CHECK_NEAR(weights.at(3), 1.0);
    CHECK_NEAR(weights.at(2), 0.5);
    CHECK_NEAR(weights.at(4), 0.5);
    CHECK(falloffWeights(fixtures, 2, spec, true).size() == 5);
    // Centre index clamps; centre-by-id finds its index.
    CHECK(falloffWeights(fixtures, 99, spec).count(5) == 1);
    CHECK_NEAR(falloffWeightsAt(fixtures, 3, spec).at(3), 1.0);
    CHECK(falloffWeightsAt(fixtures, 99, spec).empty());
    // Wrap: distance around the ends.
    spec.wrap = true;
    spec.radius = 3.0;
    weights = falloffWeights(fixtures, 0, spec);
    CHECK_NEAR(weights.at(5), 1.0 - 1.0 / 3.0);  // wraps to distance 1
    spec.wrap = false;
    // Strength scales and clamps at 1.
    spec.radius = 2.0;
    spec.strength = 2.0;
    weights = falloffWeights(fixtures, 2, spec);
    CHECK_NEAR(weights.at(3), 1.0);
    CHECK_NEAR(weights.at(2), 1.0);
    spec.strength = 1.0;

    // Delta and blend plans against current values.
    ValueMap current{{3, {{"dimmer", 0.5}}}};
    ValueMap plan = planFalloffDelta(fixtures, 2, "dimmer", 0.4, spec,
                                     current);
    CHECK_NEAR(plan.at(3).at("dimmer"), 0.9);
    CHECK_NEAR(plan.at(2).at("dimmer"), 0.2);  // created from 0
    plan = planFalloffDelta(fixtures, 2, "dimmer", 0.4, spec, current,
                            false);
    CHECK(plan.size() == 1);  // require existing
    plan = planFalloffBlend(fixtures, 2, "dimmer", 1.0, spec, current);
    CHECK_NEAR(plan.at(3).at("dimmer"), 1.0);
    CHECK_NEAR(plan.at(2).at("dimmer"), 0.5);
    CHECK(planFalloffDelta(fixtures, 2, "", 0.4, spec).empty());
    FalloffSpec invalid;
    invalid.radius = -1.0;
    CHECK(!invalid.validate().empty());
    CHECK(falloffWeights(fixtures, 2, invalid).empty());
}

// ---------------------------------------------------------------- facade
static void testFacade() {
    Prog17Desk desk;
    deskOf(desk).live.select({1, 2, 3});
    desk.setAttribute("dimmer", 0.4);

    // Capture a layer, change the programmer, bake the composite.
    CHECK(desk.captureLayer("Base look"));
    CHECK(!desk.captureLayer("base look"));  // name clash
    desk.setAttribute("dimmer", 0.1);
    ValueMap preview = desk.previewLayers();
    CHECK_NEAR(preview.at(1).at("dimmer"), 0.4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.1);
    deskOf(desk).park.parkAttribute(2, "dimmer", 0.1);
    EditReport17 baked = desk.bakeLayers();
    CHECK(baked.applied == 2 && baked.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.4);
    deskOf(desk).park.unparkAttribute(2, "dimmer");

    // XY pad over the selection.
    CHECK(desk.pads.add(makePad(1, "Position")));
    EditReport17 moved = desk.movePad(1, 1.0, 0.0);
    CHECK(moved.applied == 6);  // pan+tilt x 3 fixtures
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "pan"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "tilt"), 0.0);
    CHECK(desk.movePad(99, 0.5, 0.5).skippedOther == 1);
    desk.pads.setLocked(1, true);
    CHECK(desk.movePad(1, 0.0, 0.0).skippedOther == 1);
    desk.pads.setLocked(1, false);

    // Formula spread over the selection; provenance = effect.
    EditReport17 formula = desk.applyFormulaSelection("x", "dimmer");
    CHECK(formula.applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.5);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 1.0);
    CHECK(desk.prog16.prog15.prog14.provenance.sourceOf(2, "dimmer") ==
          prog14::ProvenanceSource::Effect);
    CHECK(desk.applyFormulaSelection("1+*", "dimmer").skippedOther == 1);
    CHECK(desk.formulas.useStarterPresets() == 6);
    CHECK(desk.applyFormulaPreset("Ramp down", "dimmer").applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK(desk.applyFormulaPreset("nope", "dimmer").skippedOther == 1);
    CHECK(desk.applyFormulaPreset("Ramp up").skippedOther == 1);

    // Focus aiming: pose two of three selected fixtures.
    for (FixtureId fixture : {1, 2}) {
        FixturePose pose;
        pose.fixture = fixture;
        pose.position = {fixture == 1 ? -5.0 : 5.0, 5.0, 0.0};
        pose.panRangeDeg = 360.0;
        pose.tiltRangeDeg = 180.0;
        CHECK(desk.focus.setPose(pose));
    }
    CHECK(desk.focus.addTarget("Singer", {0.0, 5.0, -5.0}));
    FocusBook::AimPlan aimPlan = desk.previewAim("Singer");
    CHECK(aimPlan.results.size() == 2 && aimPlan.unposed.size() == 1);
    EditReport17 aimed = desk.aimSelectionAt("Singer");
    CHECK(aimed.applied == 4 && aimed.skippedOther == 1);
    // Fixture 1 at x=-5 aims right-downstage: pan +45deg -> 0.625.
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "pan"), 0.625);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "pan"), 0.375);
    CHECK(desk.aimSelectionAt("nowhere").skippedOther == 1);

    // Falloff delta around the selection middle (fixture 2).
    deskOf(desk).live.select({1, 2, 3, 4, 5});
    desk.setAttribute("dimmer", 0.5);
    desk.falloff.profile = FalloffProfile::Linear;
    desk.falloff.radius = 2.0;
    auto weights = desk.selectionWeights();
    CHECK(weights.size() == 3);
    CHECK_NEAR(weights.at(3), 1.0);
    EditReport17 feathered = desk.falloffDeltaSelection("dimmer", 0.4);
    CHECK(feathered.applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 0.9);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.7);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.5);
    EditReport17 blended = desk.falloffBlendSelection("dimmer", 0.0, 0);
    CHECK(blended.applied == 2);  // centre 1, neighbour 2 at 0.5
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.35);
    CHECK(desk.validateAll().empty());
}

// ----------------------------------------------------------- persistence
static void testPersistence() {
    Prog17Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    CHECK(desk.captureLayer("Look \"A\"", BlendMode::Screen, 0.75));
    desk.layers.setSolo(1, true);
    XyPad pad = makePad(3, "Position");
    pad.fixtures = {1, 2};
    pad.lowX = 0.1;
    pad.invertY = true;
    pad.x = 0.25;
    pad.y = 0.75;
    CHECK(desk.pads.add(pad));
    CHECK(desk.pads.setCorner(3, PadCorner::TopRight,
                              {{1, {{"dimmer", 1.0}}}}));
    desk.pads.setLocked(3, true);
    CHECK(desk.formulas.add("Wave", "0.5+0.5*sin(2*pi*x)", "dimmer"));
    FixturePose pose;
    pose.fixture = 1;
    pose.position = {-5.0, 6.0, 1.5};
    pose.panHomeDeg = 15.0;
    CHECK(desk.focus.setPose(pose));
    CHECK(desk.focus.addTarget("Singer", {0.0, 1.7, -4.0}));
    desk.falloff.profile = FalloffProfile::Gaussian;
    desk.falloff.radius = 3.5;
    desk.falloff.wrap = true;

    std::string json = desk.toJson();
    Prog17Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.layers.find(1)->name == "Look \"A\"");
    CHECK(restored.layers.find(1)->mode == BlendMode::Screen);
    CHECK(restored.layers.find(1)->solo);
    CHECK_NEAR(restored.layers.find(1)->opacity, 0.75);
    CHECK(restored.pads.find(3)->locked);
    CHECK(restored.pads.find(3)->invertY);
    CHECK_NEAR(restored.pads.find(3)->x, 0.25);
    CHECK(restored.pads.find(3)->hasCorners());
    CHECK(restored.formulas.find("wave") != nullptr);
    CHECK_NEAR(restored.focus.pose(1)->panHomeDeg, 15.0);
    CHECK_NEAR(restored.focus.target("Singer")->position.y, 1.7);
    CHECK(restored.falloff.profile == FalloffProfile::Gaussian);
    CHECK(restored.falloff.wrap);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"),
               0.6);

    // Malformed input mutates nothing, nested document included.
    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":17}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":17,\"prog16\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testLayers();
    testPads();
    testFormulas();
    testFocus();
    testFalloff();
    testFacade();
    testPersistence();
    std::cout << "prog17: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}

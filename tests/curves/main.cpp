// LUMEN curves cue timing/curves depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/curves/*.cpp
//        tests/curves/main.cpp -o /tmp/curves_tests && /tmp/curves_tests
#include "lumen/curves/all.hpp"

#include <chrono>
#include <cmath>
#include <iostream>

using namespace lumen::curves;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static AttrRef dim(int f) { return {f, "Dimmer", AttrClass::Intensity}; }
static AttrRef pan(int f) { return {f, "Pan", AttrClass::Position}; }
static AttrRef tilt(int f) { return {f, "Tilt", AttrClass::Position}; }
static AttrRef red(int f) { return {f, "Red", AttrClass::Color}; }

static void testCurveBasics() {
    CHECK_NEAR(Curve::linear().sample(0.3), 0.3, 1e-12);
    CHECK_NEAR(Curve::linear().sample(-1), 0.0, 1e-12);  // clamped
    CHECK_NEAR(Curve::linear().sample(2), 1.0, 1e-12);
    CHECK_NEAR(Curve::power(2).sample(0.5), 0.25, 1e-12);
    CHECK_NEAR(Curve::power(0.5).sample(0.25), 0.5, 1e-12);
    CHECK_NEAR(Curve::easeIn().sample(0.5), 0.125, 1e-12);
    CHECK_NEAR(Curve::easeOut().sample(0.5), 0.875, 1e-12);
    CHECK_NEAR(Curve::easeInOut().sample(0.5), 0.5, 1e-12);
    CHECK_NEAR(Curve::sineInOut().sample(0.5), 0.5, 1e-12);
    CHECK(Curve::sineInOut().sample(0.25) < 0.25);
    CHECK_NEAR(Curve::exponential(4).sample(0), 0.0, 1e-12);
    CHECK_NEAR(Curve::exponential(4).sample(1), 1.0, 1e-12);
    CHECK(Curve::exponential(4).sample(0.5) < 0.2);       // slow start
    CHECK(Curve::logarithmic(9).sample(0.5) > 0.7);       // fast start
    CHECK(Curve::snapStart().sample(0) == 0.0);
    CHECK(Curve::snapStart().sample(0.001) == 1.0);
    CHECK(Curve::snapEnd().sample(0.999) == 0.0);
    CHECK(Curve::snapEnd().sample(1) == 1.0);
    auto steps = Curve::step(4);
    CHECK_NEAR(steps.sample(0.24), 0.0, 1e-12);
    CHECK_NEAR(steps.sample(0.26), 0.25, 1e-12);
    CHECK_NEAR(steps.sample(0.99), 0.75, 1e-12);
    CHECK_NEAR(steps.sample(1), 1.0, 1e-12);
    // Every builtin: endpoints + monotonic except anticipation/overshoot.
    CurveLibrary lib;
    for (const auto& name : lib.names()) {
        const auto* e = lib.find(name);
        CHECK(e && e->curve.valid());
        CHECK_NEAR(e->curve.sample(0), 0.0, 1e-9);
        CHECK_NEAR(e->curve.sample(1), 1.0, 1e-9);
    }
    CHECK(lib.find("Anticipation")->curve.sample(0.2) < 0.0);   // dips below
    CHECK(lib.find("Overshoot")->curve.sample(0.8) > 1.0);      // passes target
    CHECK_NEAR(lib.find("Overshoot")->curve.sampleClamped(0.8), 1.0, 1e-12);
    CHECK(!lib.find("Anticipation")->curve.isMonotonic());
    CHECK(lib.find("Theatre S")->curve.isMonotonic());
}

static void testCurveAdvanced() {
    // Bezier identity-ish and CSS ease.
    CHECK_NEAR(Curve::bezier(0, 0, 1, 1).sample(0.37), 0.37, 1e-9);
    auto ease = Curve::bezier(0.42, 0, 0.58, 1);
    CHECK_NEAR(ease.sample(0.5), 0.5, 1e-9);
    CHECK(ease.sample(0.25) < 0.25);
    // Points linear / smooth.
    auto pts = Curve::pointsLinear({{0, 0}, {0.5, 0.8}, {1, 1}});
    CHECK_NEAR(pts.sample(0.25), 0.4, 1e-12);
    CHECK_NEAR(pts.sample(0.75), 0.9, 1e-12);
    auto smooth = Curve::pointsSmooth({{0, 0}, {0.5, 0.8}, {1, 1}});
    CHECK_NEAR(smooth.sample(0.5), 0.8, 1e-12);
    CHECK(smooth.isMonotonic());
    CHECK(smooth.sample(0.25) > 0.0 && smooth.sample(0.25) < 0.8);
    // Composition.
    auto rev = Curve::reverse(Curve::easeIn());
    CHECK_NEAR(rev.sample(0.5), Curve::easeOut().sample(0.5), 1e-12);
    auto mir = Curve::mirror(Curve::simple(CurveKind::EaseInQuad));
    CHECK_NEAR(mir.sample(0.5), 0.5, 1e-12);
    CHECK_NEAR(mir.sample(0.25), 0.125, 1e-12);
    auto chained = Curve::chain(Curve::linear(), Curve::linear(), 0.25);
    CHECK_NEAR(chained.sample(0.25), 0.25, 1e-12);
    CHECK_NEAR(chained.sample(0.625), 0.625, 1e-12);
    auto chainedVal = Curve::chain(Curve::linear(), Curve::linear(), 0.5, 0.8);
    CHECK_NEAR(chainedVal.sample(0.5), 0.8, 1e-12);
    CHECK_NEAR(chainedVal.sample(0.25), 0.4, 1e-12);
    auto blended = Curve::blend(Curve::linear(), Curve::power(2), 0.5);
    CHECK_NEAR(blended.sample(0.5), 0.375, 1e-12);
    auto inv = Curve::invert(Curve::linear());
    CHECK_NEAR(inv.sample(0), 1.0, 1e-12);
    CHECK_NEAR(inv.sample(1), 0.0, 1e-12);
    auto hold = Curve::remap(Curve::linear(), 0.4, 0.8);
    CHECK_NEAR(hold.sample(0.2), 0.0, 1e-12);
    CHECK_NEAR(hold.sample(0.6), 0.5, 1e-12);
    CHECK_NEAR(hold.sample(0.9), 1.0, 1e-12);
    // Derivative / inverse.
    CHECK_NEAR(Curve::linear().derivative(0.3), 1.0, 1e-12);
    CHECK_NEAR(Curve::simple(CurveKind::EaseInQuad).derivative(0.5), 1.0, 1e-12);
    CHECK_NEAR(Curve::power(2).inverse(0.25).value_or(-1), 0.5, 1e-9);
    CHECK(!Curve::invert(Curve::linear()).inverse(0.5).has_value());
    CHECK(!Curve::linear().inverse(1.5).has_value());
    // LUT + dimmer apply.
    auto lut = Curve::fromLut(bakeLut(Curve::power(2), 256));
    CHECK_NEAR(lut.sample(0.5), 0.25, 0.01);
    CHECK(applyCurve8(Curve::power(2), 255) == 255);
    CHECK(applyCurve8(Curve::power(2), 0) == 0);
    CHECK(applyCurve8(Curve::linear(), 128) == 128);
    CHECK(applyCurve16(Curve::linear(), 32768) == 32768);
    CHECK(Curve::linear().sampleTable(4).size() == 5);
    CHECK(Curve::linear().sampleTable(0).empty());
    CHECK(!Curve::easeInOut().sparkline(16).empty());
    // Validation.
    std::string why;
    CHECK(!Curve::power(0).valid(&why) && !why.empty());
    CHECK(!Curve::bezier(-0.1, 0, 0.5, 1).valid());
    CHECK(Curve::bezier(0.5, -2, 0.5, 3).valid());  // y overshoot allowed
    CHECK(!Curve::pointsLinear({{0.1, 0}, {1, 1}}).valid());
    CHECK(!Curve::pointsLinear({{0, 0}, {0, 0.5}, {1, 1}}).valid());
    CHECK(!Curve::fromLut({0.5}).valid());
    CHECK(!Curve::chain(Curve::linear(), Curve::linear(), 1.0).valid());
    CHECK(Curve::easeIn() == Curve::easeIn());
    CHECK(Curve::easeIn() != Curve::easeOut());
}

static void testCurveSerializationAndLibrary() {
    std::vector<Curve> cases = {
        Curve::linear(), Curve::power(2.5), Curve::bezier(0.1, -0.2, 0.9, 1.3),
        Curve::pointsSmooth({{0, 0}, {0.3, 0.7}, {1, 1}}),
        Curve::fromLut({0, 0.25, 1}),
        Curve::chain(Curve::easeIn(), Curve::blend(Curve::linear(),
                     Curve::sineInOut(), 0.3), 0.4, 0.6),
        Curve::remap(Curve::reverse(Curve::easeIn()), 0.2, 0.9),
        Curve::step(8), Curve::exponential(-3),
    };
    for (const auto& c : cases) {
        Curve back;
        CHECK(deserializeCurve(serializeCurve(c), back));
        CHECK(back == c);
        CHECK_NEAR(back.sample(0.37), c.sample(0.37), 1e-12);
    }
    Curve junk;
    CHECK(!deserializeCurve("nonsense", junk));
    CHECK(!deserializeCurve("curve1 bogus-kind", junk));
    CHECK(!deserializeCurve("curve1 power param=-1", junk));
    CHECK(!deserializeCurve("curve1 chain split=0.5 a=(linear)", junk));

    CurveLibrary lib;
    CHECK(lib.size() >= 18);
    CHECK(lib.find("Linear") != nullptr);
    CHECK(lib.find("nope") == nullptr);
    CHECK(!lib.search("theatre").empty());
    CHECK(!lib.search("SNAP").empty());
    CHECK(lib.search("zzz-no-match").empty());
    LibraryEntry mine;
    mine.name = "My Curve"; mine.curve = Curve::power(3);
    mine.description = "custom"; mine.tags = {"mine"};
    CHECK(lib.add(mine));
    CHECK(!lib.add(mine) == false);  // overwrite user curve allowed
    LibraryEntry clash = mine; clash.name = "Linear";
    CHECK(!lib.add(clash));          // builtin protected
    CHECK(lib.add(clash, true));     // force overwrites
    CHECK(lib.rename("My Curve", "Renamed"));
    CHECK(!lib.rename("Ease In", "X"));  // builtin rename refused
    CHECK(lib.duplicate("Ease In", "Ease In Copy"));
    CHECK(!lib.remove("Ease In"));       // builtin protected
    CHECK(lib.remove("Ease In Copy"));
    CHECK(!lib.remove("ghost"));
    // Round-trip whole library.
    CurveLibrary back = CurveLibrary::empty();
    CHECK(back.deserialize(lib.serialize()));
    CHECK(back.size() == lib.size());
    CHECK(back.find("Renamed") && back.find("Renamed")->curve == Curve::power(3));
    CHECK(!back.deserialize("garbage"));
    CHECK(!back.deserialize("lumen-curves1\nentry\tbroken\n"));
}

static TimingLayers sampleLayers() {
    TimingLayers layers;
    layers.defaultDelay = 0.0;
    layers.defaultFade = 3.0;
    layers.defaultCurve = Curve::easeInOut();
    TimingSpec pos; pos.fade = 5.0; pos.delay = 0.5;
    layers.byClass[AttrClass::Position] = pos;
    TimingSpec panSpec; panSpec.fade = 6.0;
    layers.byAttribute["Pan"] = panSpec;
    TimingSpec fx; fx.delay = 1.0;
    layers.byFixture[7] = fx;
    CuePart part; part.id = 2; part.name = "Color snap";
    part.timing.fade = 0.0; part.timing.snap = SnapMode::SnapStart;
    layers.parts = {part};
    layers.partOf[red(7)] = 2;
    TimingSpec exact; exact.fade = 9.0;
    layers.byFixtureAttr[pan(7)] = exact;
    return layers;
}

static void testTimingResolution() {
    auto layers = sampleLayers();
    CHECK(layers.valid());
    auto dimT = layers.resolve(dim(1));
    CHECK_NEAR(dimT.fade, 3.0, 1e-12);
    CHECK(dimT.fadeFrom == "default");
    auto tiltT = layers.resolve(tilt(1));
    CHECK_NEAR(tiltT.fade, 5.0, 1e-12);
    CHECK_NEAR(tiltT.delay, 0.5, 1e-12);
    CHECK(tiltT.fadeFrom == "class:Position");
    auto panT = layers.resolve(pan(1));
    CHECK_NEAR(panT.fade, 6.0, 1e-12);              // attribute beats class
    CHECK_NEAR(panT.delay, 0.5, 1e-12);            // delay still from class
    CHECK(panT.fadeFrom == "attribute:Pan");
    auto pan7 = layers.resolve(pan(7));
    CHECK_NEAR(pan7.fade, 9.0, 1e-12);             // fixture-attr strongest
    CHECK_NEAR(pan7.delay, 1.0, 1e-12);            // fixture beats class delay
    CHECK(pan7.delayFrom == "fixture:7");
    auto red7 = layers.resolve(red(7));
    CHECK_NEAR(red7.fade, 0.0, 1e-12);             // part
    CHECK(red7.snap == SnapMode::SnapStart);
    CHECK(red7.fadeFrom.rfind("part:2", 0) == 0);
    auto [dur, who] = layers.durationOver({dim(1), pan(7), red(7)});
    CHECK_NEAR(dur, 10.0, 1e-12);                  // 1 delay + 9 fade
    CHECK(who && *who == pan(7));
    CHECK_NEAR(pan7.scaled(2.0).fade, 4.5, 1e-12);
    CHECK_NEAR(pan7.scaled(0.0).fade, 9.0, 1e-12); // bad rate ignored
    // Validation diagnostics.
    TimingLayers bad;
    bad.defaultFade = -1;
    bad.parts = {{1, "", {}}, {1, "", {}}};
    bad.partOf[dim(1)] = 99;
    auto errs = bad.validate();
    CHECK(errs.size() >= 3);
    // Snap heuristics.
    CHECK(suggestedSnapMode("Gobo1", AttrClass::Beam) == SnapMode::SnapStart);
    CHECK(suggestedSnapMode("ColorWheel", AttrClass::Color) == SnapMode::SnapStart);
    CHECK(suggestedSnapMode("Shutter", AttrClass::Beam) == SnapMode::SnapEnd);
    CHECK(suggestedSnapMode("Pan", AttrClass::Position) == SnapMode::Fade);
    CHECK(suggestedSnapMode("Whatever", AttrClass::Control) == SnapMode::SnapStart);
    // Persistence round-trip.
    TimingLayers back;
    CHECK(back.deserialize(layers.serialize()));
    CHECK_NEAR(back.resolve(pan(7)).fade, 9.0, 1e-12);
    CHECK(back.resolve(red(7)).snap == SnapMode::SnapStart);
    CHECK(back.resolve(pan(1)).curve == Curve::easeInOut());
    CHECK(!back.deserialize("junk"));
}

static void testFan() {
    FanSpec lin; lin.delayFrom = 0; lin.delayTo = 2;
    auto slots = fanTimings(5, lin);
    CHECK(slots.size() == 5);
    CHECK_NEAR(slots[0].delay, 0.0, 1e-12);
    CHECK_NEAR(slots[2].delay, 1.0, 1e-12);
    CHECK_NEAR(slots[4].delay, 2.0, 1e-12);
    CHECK(slots[0].fade == -1.0);  // keep own fade
    FanSpec center; center.mode = FanMode::CenterOut;
    center.delayFrom = 0; center.delayTo = 1;
    auto cs = fanTimings(5, center);
    CHECK_NEAR(cs[2].delay, 0.0, 1e-12);   // center first
    CHECK_NEAR(cs[0].delay, 1.0, 1e-12);
    CHECK_NEAR(cs[4].delay, 1.0, 1e-12);
    FanSpec wings; wings.mode = FanMode::Wings;
    wings.delayFrom = 0; wings.delayTo = 1;
    auto ws = fanTimings(6, wings);
    CHECK_NEAR(ws[0].delay, ws[5].delay, 1e-12);  // mirrored pairs
    CHECK_NEAR(ws[1].delay, ws[4].delay, 1e-12);
    FanSpec blocked = lin; blocked.blockSize = 2;
    auto bs = fanTimings(6, blocked);
    CHECK_NEAR(bs[0].delay, bs[1].delay, 1e-12);
    CHECK(bs[2].delay > bs[1].delay);
    FanSpec grouped = lin; grouped.groupCount = 3;
    auto gs = fanTimings(6, grouped);
    CHECK_NEAR(gs[0].delay, gs[3].delay, 1e-12);  // interleaved waves
    CHECK_NEAR(gs[1].delay, gs[4].delay, 1e-12);
    FanSpec fadeFan = lin; fadeFan.fadeFrom = 1; fadeFan.fadeTo = 3;
    auto fs = fanTimings(3, fadeFan);
    CHECK_NEAR(fs[0].fade, 1.0, 1e-12);
    CHECK_NEAR(fs[2].fade, 3.0, 1e-12);
    CHECK(fanTimings(0, lin).empty());
    CHECK(fanTimings(1, lin)[0].delay == 0.0);
    // applyFan leaves original untouched.
    TimingLayers layers;
    layers.defaultFade = 3;
    std::vector<AttrRef> sel = {dim(1), dim(2), dim(3)};
    auto fanned = applyFan(layers, sel, lin);
    CHECK_NEAR(fanned.resolve(dim(3)).delay, 2.0, 1e-12);
    CHECK_NEAR(layers.resolve(dim(3)).delay, 0.0, 1e-12);
    CHECK(!FanSpec{}.validate().empty() == false);
    FanSpec badFan; badFan.blockSize = 0;
    CHECK(!badFan.validate().empty());
}

static void testTransition() {
    TimingLayers layers;
    layers.defaultFade = 2.0;
    layers.defaultCurve = Curve::linear();
    TimingSpec pos; pos.delay = 1.0; pos.fade = 4.0;
    layers.byClass[AttrClass::Position] = pos;
    std::map<AttrRef, double> from{{dim(1), 0.0}, {pan(1), 0.2}};
    std::map<AttrRef, double> to{{dim(1), 1.0}, {pan(1), 0.8}, {red(1), 0.5}};
    auto tr = CueTransition::build(from, to, layers, 10.0);
    CHECK_NEAR(tr.valueAt(dim(1), 10.0).value_or(-1), 0.0, 1e-12);
    CHECK_NEAR(tr.valueAt(dim(1), 11.0).value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(tr.valueAt(dim(1), 12.0).value_or(-1), 1.0, 1e-12);
    CHECK_NEAR(tr.valueAt(pan(1), 10.5).value_or(-1), 0.2, 1e-12);  // in delay
    CHECK_NEAR(tr.valueAt(pan(1), 13.0).value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(tr.valueAt(red(1), 11.0).value_or(-1), 0.25, 1e-12); // from fallback 0
    CHECK(!tr.valueAt(dim(99), 11.0).has_value());
    CHECK(!tr.allDone(12.0));
    CHECK(tr.allDone(15.0));
    CHECK_NEAR(tr.duration(), 5.0, 1e-12);
    // Interrupt / retarget captures current value.
    const auto& job = tr.jobs().at(dim(1));
    ResolvedTiming quick; quick.fade = 1.0;
    auto re = job.retarget(11.0, 0.0, quick);
    CHECK_NEAR(re.from, 0.5, 1e-12);
    CHECK_NEAR(re.valueAt(11.5), 0.25, 1e-12);
    // Snap modes.
    FadeJob snapJob;
    snapJob.from = 0.1; snapJob.to = 0.9; snapJob.startTime = 0;
    snapJob.timing.fade = 4; snapJob.timing.snap = SnapMode::SnapAt;
    snapJob.timing.snapAt = 0.25;
    CHECK_NEAR(snapJob.valueAt(0.9), 0.1, 1e-12);
    CHECK_NEAR(snapJob.valueAt(1.1), 0.9, 1e-12);
    snapJob.timing.snap = SnapMode::SnapEnd;
    CHECK_NEAR(snapJob.valueAt(3.9), 0.1, 1e-12);
    CHECK_NEAR(snapJob.valueAt(4.0), 0.9, 1e-12);
    snapJob.timing.delay = 2; snapJob.timing.snap = SnapMode::SnapStart;
    CHECK_NEAR(snapJob.valueAt(1.0), 0.1, 1e-12);  // still in delay
    CHECK_NEAR(snapJob.valueAt(2.0), 0.9, 1e-12);
    // Release missing.
    auto rel = CueTransition::build(from, {{dim(1), 1.0}}, layers, 0.0, 0.0, true);
    CHECK(rel.jobs().count(pan(1)) == 1);
    CHECK_NEAR(rel.valueAt(pan(1), 100.0).value_or(-1), 0.0, 1e-12);
}

static void testSplitFade() {
    SplitTiming split;
    split.up.defaultFade = 5.0;    // slow in
    split.down.defaultFade = 1.0;  // fast out
    CHECK_NEAR(split.resolve(dim(1), 0, 1).fade, 5.0, 1e-12);
    CHECK_NEAR(split.resolve(dim(1), 1, 0).fade, 1.0, 1e-12);
    CHECK_NEAR(split.resolve(dim(1), 0.5, 0.5).fade, 5.0, 1e-12);
    split.splitEnabled = false;
    CHECK_NEAR(split.resolve(dim(1), 1, 0).fade, 5.0, 1e-12);
    split.splitEnabled = true;
    std::map<AttrRef, double> from{{dim(1), 1.0}, {dim(2), 0.0}};
    std::map<AttrRef, double> to{{dim(1), 0.0}, {dim(2), 1.0}};
    auto tr = buildSplitTransition(from, to, split, 0.0);
    CHECK_NEAR(tr.valueAt(dim(1), 1.0).value_or(-1), 0.0, 1e-12);  // fast out done
    CHECK(tr.valueAt(dim(2), 1.0).value_or(-1) < 0.3);             // slow in
    CHECK(directionOf(0, 1) == FadeDirection::Up);
    CHECK(directionOf(1, 0) == FadeDirection::Down);
    CHECK(directionOf(0.5, 0.5) == FadeDirection::None);

    // Crossfade analysis: fast out + slow in = dip.
    CrossfadeSpec spec;
    spec.out.fade = 1.0;
    spec.in.fade = 5.0;
    auto a = analyzeCrossfade(spec);
    CHECK(a.hasDip);
    CHECK(a.dipDepth > 0.5);
    CHECK(a.blackGapSec == 0.0);  // dips to 20%, never near black
    CrossfadeSpec gapped = spec; gapped.in.delay = 2.0;
    CHECK(analyzeCrossfade(gapped).blackGapSec > 0.0);
    // Equal linear crossfade: no dip, no bump beyond endpoints... sum = 1.
    CrossfadeSpec equal;
    equal.out.fade = 3.0; equal.in.fade = 3.0;
    auto e = analyzeCrossfade(equal);
    CHECK(!e.hasDip);
    CHECK_NEAR(e.maxSum, 1.0, 0.01);
    CHECK(e.blackGapSec == 0.0);
    // Slow out + fast in = bump/overlap.
    CrossfadeSpec bump;
    bump.out.fade = 5.0; bump.in.fade = 1.0;
    auto b = analyzeCrossfade(bump);
    CHECK(b.hasBump);
    CHECK(b.overlapSec > 0.0);
    // Suggestion fixes the dip spec.
    auto fixed = suggestNoDipSplit(spec);
    CHECK_NEAR(fixed.out.fade, 5.0, 1e-12);
    CHECK(!analyzeCrossfade(fixed).hasDip);
    // Dip to black: black gap includes hold.
    ResolvedTiming out; out.fade = 1.0;
    ResolvedTiming in; in.fade = 1.0;
    auto dip = dipToBlack(out, in, 2.0);
    CHECK_NEAR(dip.inOffset, 3.0, 1e-12);
    auto da = analyzeCrossfade(dip);
    CHECK(da.blackGapSec > 1.9);
    CHECK_NEAR(da.duration, 4.0, 1e-9);
    // Split curve.
    auto sc = splitCurve(Curve::easeIn(), Curve::linear(), 0.5);
    CHECK_NEAR(sc.sample(0.5), 0.5, 1e-12);
    CHECK(sc.sample(0.25) < 0.25);
}

// Cue list: F1 lit cue1 (pan .2), dark cue2, lit cue3 (pan .8);
// F2 lit throughout, pan changes cue2 (never dark);
// F3 dark, lit cue3 pan .5 (marks from blackout);
// F4 lit cue1, dark after, never lit again.
static std::vector<MibCue> mibCues() {
    std::vector<MibCue> cues(3);
    cues[0].number = 1; cues[0].fadeIn = 2;
    cues[0].values = {{dim(1), 1.0}, {pan(1), 0.2}, {dim(2), 1.0}, {pan(2), 0.1},
                      {dim(4), 1.0}, {pan(4), 0.3}};
    cues[1].number = 2; cues[1].fadeIn = 2;
    cues[1].values = {{dim(1), 0.0}, {pan(2), 0.9}, {dim(4), 0.0}};
    cues[2].number = 3; cues[2].fadeIn = 2;
    cues[2].values = {{dim(1), 1.0}, {pan(1), 0.8}, {dim(3), 1.0}, {pan(3), 0.5}};
    return cues;
}
static const MibMove* moveFor(const MibPlan& p, int fixture) {
    for (const auto& m : p.moves) if (m.fixture == fixture) return &m;
    return nullptr;
}

static void testMibPlanner() {
    auto cues = mibCues();
    MibConfig cfg;
    auto plan = MibPlanner::plan(cues, 0, cfg);
    const auto* m1 = moveFor(plan, 1);
    CHECK(m1 && m1->feasible());
    CHECK(m1->targetCueIndex == 2);
    CHECK(m1->markCueIndex == 1);          // late: dark cue right before
    CHECK(m1->attributes.size() == 1);
    CHECK_NEAR(m1->attributes.at(pan(1)).first, 0.2, 1e-12);
    CHECK_NEAR(m1->attributes.at(pan(1)).second, 0.8, 1e-12);
    CHECK(!m1->availableBlackSec.has_value());  // manual GO: unknown window
    const auto* m2 = moveFor(plan, 2);
    CHECK(m2 && m2->block == MibBlockReason::NeverDark);
    const auto* m3 = moveFor(plan, 3);
    CHECK(m3 && m3->feasible());           // dark since before cue 1
    const auto* m4 = moveFor(plan, 4);
    CHECK(m4 && m4->block == MibBlockReason::NoNextAppearance);
    CHECK(plan.feasibleMoves().size() == 2);

    // Early vs late with two dark cues.
    auto cues2 = mibCues();
    cues2.insert(cues2.begin() + 2, cues2[1]);  // extra dark cue
    cues2[2].number = 2.5;
    MibConfig early = cfg; early.mode = MibMode::Early;
    auto earlyPlan = MibPlanner::plan(cues2, 0, early);
    CHECK(moveFor(earlyPlan, 1)->markCueIndex == 1);
    auto latePlan = MibPlanner::plan(cues2, 0, cfg);
    CHECK(moveFor(latePlan, 1)->markCueIndex == 2);

    // Already in place.
    auto cues3 = mibCues();
    cues3[2].values[pan(1)] = 0.2;
    auto p3 = MibPlanner::plan(cues3, 0, cfg);
    CHECK(moveFor(p3, 1)->block == MibBlockReason::AlreadyInPlace);

    // Disabled / excluded / cue opt-out.
    MibConfig off = cfg; off.enabled = false;
    CHECK(moveFor(MibPlanner::plan(cues, 0, off), 1)->block ==
          MibBlockReason::Disabled);
    MibConfig excl = cfg; excl.excludedFixtures = {1};
    CHECK(moveFor(MibPlanner::plan(cues, 0, excl), 1)->block ==
          MibBlockReason::Disabled);
    auto cues4 = mibCues();
    cues4[1].mibEnabled = false;
    CHECK(moveFor(MibPlanner::plan(cues4, 0, cfg), 1)->block ==
          MibBlockReason::Disabled);

    // Follow-timed black window: cue2 follow 1s -> window 1s after fade-out.
    auto cues5 = mibCues();
    cues5[1].followTime = 1.0;
    auto p5 = MibPlanner::plan(cues5, 0, cfg);
    const auto* m5 = moveFor(p5, 1);
    CHECK(m5->availableBlackSec.has_value());
    CHECK_NEAR(*m5->availableBlackSec, 1.0, 1e-12);
    CHECK(m5->feasible() && m5->shortened);       // 0.2 delay + 0.8 fade
    CHECK_NEAR(m5->fade, 0.8, 1e-12);
    MibConfig noShorten = cfg; noShorten.allowShorten = false;
    CHECK(moveFor(MibPlanner::plan(cues5, 0, noShorten), 1)->block ==
          MibBlockReason::NotEnoughBlack);
    cues5[1].followTime = 0.05;                    // barely any black
    CHECK(moveFor(MibPlanner::plan(cues5, 0, cfg), 1)->block ==
          MibBlockReason::NotEnoughBlack);

    // Mark-cue generation for cue index 2.
    auto markValues = MibPlanner::markCueValues(cues, 2, cfg);
    CHECK_NEAR(markValues.at(pan(1)), 0.8, 1e-12);
    CHECK(markValues.count(dim(1)) == 0);          // intensity untouched
    CHECK(MibPlanner::markCueValues(cues, 99, cfg).empty());
    // Tracking state.
    auto state = MibPlanner::stateAt(cues, 1);
    CHECK_NEAR(MibPlanner::intensityOf(state, 2), 1.0, 1e-12);
    CHECK_NEAR(state.at(pan(1)), 0.2, 1e-12);      // tracked through dark cue
    CHECK(MibPlanner::stateAt(cues, -1).empty());
    CHECK(cfg.validate().empty());
    MibConfig badCfg; badCfg.markFade = -1;
    CHECK(!badCfg.validate().empty());
}

static void testMibEngine() {
    auto cues = mibCues();
    MibConfig cfg;  // delay .2 fade 2
    auto plan = MibPlanner::plan(cues, 0, cfg);
    MibEngine engine(cfg);
    CHECK(engine.schedule(*moveFor(plan, 1), 100.0));
    CHECK(!engine.schedule(*moveFor(plan, 2), 100.0));  // blocked move refused
    CHECK(engine.stateOf(1, 100.1) == MibMoveState::Pending);
    CHECK(engine.stateOf(1, 101.0) == MibMoveState::Marking);
    CHECK(engine.isMarking(1, 101.0));
    auto mid = engine.valuesAt(101.2);  // halfway through mark fade
    CHECK_NEAR(mid.at(pan(1)), 0.5, 1e-9);  // ease-in-out midpoint
    CHECK(engine.stateOf(1, 103.0) == MibMoveState::Done);
    CHECK_NEAR(engine.valuesAt(103.0).at(pan(1)), 0.8, 1e-12);  // holds target
    CHECK_NEAR(engine.progressOf(1, 103.0), 1.0, 1e-12);
    engine.release(1);
    CHECK(engine.stateOf(1, 103.0) == MibMoveState::Released);
    CHECK(engine.valuesAt(103.0).empty());

    // Cancel snap-to-target (fixture brought up mid-mark).
    CHECK(engine.schedule(*moveFor(plan, 1), 200.0));
    CHECK(engine.cancel(1, 200.7));
    CHECK(engine.stateOf(1, 200.7) == MibMoveState::Cancelled);
    CHECK_NEAR(engine.valuesAt(200.7).at(pan(1)), 0.8, 1e-12);
    CHECK(!engine.cancel(1, 200.8));       // already cancelled
    CHECK(!engine.cancel(99, 200.8));      // unknown fixture
    // Cancel fade-back to pre-mark values.
    CHECK(engine.schedule(*moveFor(plan, 1), 300.0));
    double atCancel = engine.valuesAt(301.2).at(pan(1));
    CHECK(engine.cancel(1, 301.2, true, 1.0));
    CHECK(engine.stateOf(1, 301.5) == MibMoveState::Marking);  // fading back
    double during = engine.valuesAt(301.7).at(pan(1));
    CHECK(during < atCancel && during > 0.2);
    CHECK_NEAR(engine.valuesAt(302.5).at(pan(1)), 0.2, 1e-9);
    CHECK(engine.stateOf(1, 302.5) == MibMoveState::Cancelled);
}

static void testPerf() {
    using namespace std::chrono;
    auto t0 = steady_clock::now();
    auto curve = Curve::chain(Curve::bezier(0.65, 0, 0.35, 1),
                              Curve::sineInOut(), 0.5);
    double acc = 0;
    for (int i = 0; i < 1000000; ++i) acc += curve.sample((i % 1000) / 1000.0);
    double curveMs = duration<double, std::milli>(steady_clock::now() - t0).count();
    CHECK(acc > 0);
    CHECK(curveMs < 1000.0);

    TimingLayers layers;
    layers.defaultFade = 3.0;
    std::map<AttrRef, double> from, to;
    for (int f = 0; f < 2500; ++f)
        for (auto attr : {dim(f), pan(f), tilt(f), red(f)}) {
            from[attr] = 0.0; to[attr] = 1.0;
        }
    auto tr = CueTransition::build(from, to, layers, 0.0);
    t0 = steady_clock::now();
    auto vals = tr.valuesAt(1.5);
    double frameMs = duration<double, std::milli>(steady_clock::now() - t0).count();
    CHECK(vals.size() == 10000);
    CHECK(frameMs < 1000.0);

    std::vector<MibCue> cues;
    for (int c = 0; c < 500; ++c) {
        MibCue cue;
        cue.number = c + 1;
        for (int f = 0; f < 100; ++f) {
            cue.values[dim(f)] = (c % 2 == 0) ? 1.0 : 0.0;
            cue.values[pan(f)] = (c % 10) / 10.0;
        }
        cues.push_back(cue);
    }
    t0 = steady_clock::now();
    auto plan = MibPlanner::plan(cues, 0, MibConfig{});
    double mibMs = duration<double, std::milli>(steady_clock::now() - t0).count();
    CHECK(plan.moves.size() == 100);
    CHECK(mibMs < 1000.0);
    std::cout << "perf: 1M curve samples " << curveMs << "ms, 10k-attr frame "
              << frameMs << "ms, MIB plan 500x100 " << mibMs << "ms\n";
}

int main() {
    testCurveBasics();
    testCurveAdvanced();
    testCurveSerializationAndLibrary();
    testTimingResolution();
    testFan();
    testTransition();
    testSplitFade();
    testMibPlanner();
    testMibEngine();
    testPerf();
    std::cout << (g_failures ? "FAILED" : "PASSED") << ": " << g_checks
              << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

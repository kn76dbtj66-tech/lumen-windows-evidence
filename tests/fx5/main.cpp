// LUMEN fx5 tests: bitmap depth (text, paint, image ops, clips, conversion)
// and phaser recipes (params, conditions, nesting, conflicts, library,
// cook/evaluate, bake, AI hooks).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx4/fx4.cpp src/fx5/fx5.cpp
//        tests/fx5/main.cpp -o /tmp/fx5_tests && /tmp/fx5_tests
#include "lumen/fx5/fx5.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <set>

#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
static bool g_counting = false;
static long long g_allocs = 0;
void* operator new(std::size_t n) {
    if (g_counting) ++g_allocs;
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    try { return operator new(n); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept {
    return operator new(n, t);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace lumen::fx5;
namespace fx2 = lumen::fx2;
namespace fx3 = lumen::fx3;
namespace fx4 = lumen::fx4;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static RecipeLine5 line(std::string name, LineKind5 kind, int prio = 0) {
    RecipeLine5 l;
    l.name = std::move(name);
    l.kind = kind;
    l.groupName = "All";
    l.priority = prio;
    return l;
}
static CookContext5 ctxAll(int n = 8) {
    CookContext5 ctx;
    std::vector<int> ids;
    for (int i = 1; i <= n; ++i) ids.push_back(i);
    ctx.groups["All"] = ids;
    return ctx;
}
static std::size_t colOf(const CookedRecipe5& c, AttributeId a) {
    for (std::size_t i = 0; i < c.attributes().size(); ++i)
        if (c.attributes()[i] == a) return i;
    return static_cast<std::size_t>(-1);
}

static void testTextAndPaint() {
    CHECK(glyphSupported('A') && glyphSupported('z') && glyphSupported('7'));
    CHECK(!glyphSupported('~'));
    CHECK(textWidth("LUMEN") == 5 * 6 - 1);
    CHECK(textWidth("") == 0);
    Bitmap bmp = textBitmap("HI", {1, 1, 1, 1}, {0, 0, 0, 1});
    CHECK(bmp.width() == 11 && bmp.height() == 7);
    CHECK(analyze(bmp).coverage > 0.1);
    Bitmap big = textBitmap("A", {1, 0, 0, 1}, {}, 3);
    CHECK(big.width() == 15 && big.height() == 21);
    // Unknown glyph falls back to '?' (non-empty).
    CHECK(analyze(textBitmap("~", {1, 1, 1, 1})).coverage > 0);

    Bitmap canvas(20, 20, {0, 0, 0, 1});
    CHECK(drawLine(canvas, 0, 0, 19, 19, {1, 1, 1, 1}) >= 20);
    CHECK(canvas.get(10, 10).r == 1);
    Bitmap rect(20, 20, {0, 0, 0, 1});
    drawRectOutline(rect, 2, 2, 10, 8, {1, 1, 1, 1});
    CHECK(rect.get(2, 2).r == 1 && rect.get(6, 5).r == 0);
    Bitmap ell(21, 21, {0, 0, 0, 1});
    drawEllipse(ell, 10, 10, 8, 5, {1, 1, 1, 1}, true);
    CHECK(ell.get(10, 10).r == 1 && ell.get(10, 0).r == 0);
    Bitmap poly(20, 20, {0, 0, 0, 1});
    const std::vector<std::pair<double, double>> tri{{2, 18}, {10, 2}, {18, 18}};
    CHECK(drawPolygon(poly, tri, {1, 1, 1, 1}) > 40);
    CHECK(poly.get(10, 14).r == 1 && poly.get(1, 1).r == 0);
}

static void testImageOps() {
    Bitmap red = Bitmap::solid(8, 8, {1, 0, 0, 1});
    Bitmap dst = Bitmap::solid(8, 8, {0, 0, 1, 1});
    compositeOver(dst, red, 0, 0, 0.5);
    CHECK_NEAR(dst.get(4, 4).r, 0.5, 1e-9);
    CHECK_NEAR(dst.get(4, 4).b, 0.5, 1e-9);
    compositeOver(dst, red, 100, 100, 1.0); // clipped, no crash

    Bitmap masked = Bitmap::solid(4, 4, {1, 1, 1, 1});
    applyMask(masked, Bitmap::solid(4, 4, {0, 0, 0, 1}));
    CHECK_NEAR(masked.get(0, 0).a, 0.0, 1e-9);
    Bitmap masked2 = Bitmap::solid(4, 4, {1, 1, 1, 1});
    applyMask(masked2, Bitmap::solid(4, 4, {0, 0, 0, 1}), true);
    CHECK_NEAR(masked2.get(0, 0).a, 1.0, 1e-9);

    Bitmap grad = Bitmap::gradient(16, 4, {0, 0, 0, 1}, {1, 1, 1, 1});
    Bitmap crop = cropped(grad, 4, 1, 8, 2);
    CHECK(crop.width() == 8 && crop.height() == 2);
    Bitmap pad = padded(crop, 2, 2, 2, 2, {0, 1, 0, 1});
    CHECK(pad.width() == 12 && pad.get(0, 0).g == 1);
    CHECK(tiled(Bitmap::checker(4, 4, 2, 2, {1, 1, 1, 1}, {0, 0, 0, 1}), 12, 8).width() == 12);

    Bitmap kal = kaleidoscope(Bitmap::gradient(16, 16, {0, 0, 0, 1}, {1, 0, 0, 1}, 0), 4);
    CHECK_NEAR(kal.get(2, 8).r, kal.get(13, 8).r, 1e-9); // mirrored
    Bitmap swirl = swirled(Bitmap::checker(16, 16, 4, 4, {1, 1, 1, 1}, {0, 0, 0, 1}), 90);
    CHECK(swirl.valid());

    Bitmap hue = Bitmap::solid(2, 2, {1, 0, 0, 1});
    hueRotate(hue, 120);
    CHECK(hue.get(0, 0).g > 0.9 && hue.get(0, 0).r < 0.1); // red -> green
    Bitmap col = Bitmap::gradient(16, 2, {0, 0, 0, 1}, {1, 1, 1, 1});
    colorize(col, fx3::Palette::ember());
    CHECK(col.get(15, 0).r > 0.9);

    Bitmap noisy = Bitmap::noise(16, 16, 3);
    Bitmap sharp = sharpened(noisy, 1.0);
    Bitmap edges = edgeDetected(Bitmap::checker(16, 16, 2, 2, {1, 1, 1, 1}, {0, 0, 0, 1}));
    CHECK(analyze(edges).meanLuminance > 0.01);
    CHECK(medianFiltered(noisy).valid());
    Bitmap blur = gaussianBlurred(noisy, 3);
    CHECK(analyze(blur).maxLuminance - analyze(blur).minLuminance <
          analyze(noisy).maxLuminance - analyze(noisy).minLuminance);

    // Quantisation + palette extraction + dithering.
    Bitmap photo = Bitmap::plasma(32, 32, 2.0);
    auto pal = extractPalette(photo, 6);
    CHECK(pal.size() == 6);
    Bitmap q = quantized(photo, 4);
    CHECK(extractPalette(q, 64).size() <= 4);
    Bitmap dith = dithered(Bitmap::gradient(32, 8, {0, 0, 0, 1}, {1, 1, 1, 1}), 0.5,
                           DitherMode::FloydSteinberg);
    const auto dstats = analyze(dith);
    CHECK(dstats.coverage > 0.2 && dstats.coverage < 0.85);
    Bitmap dith2 = dithered(photo, 0.5, DitherMode::OrderedBayer);
    CHECK(extractPalette(dith2, 64).size() <= 2);
    const std::vector<Rgba> rgb{{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    CHECK(extractPalette(ditheredToPalette(photo, rgb), 64).size() <= 3);

    // Analysis.
    Bitmap half(10, 10, {0, 0, 0, 1});
    half.paintRect(0, 0, 5, 10, {1, 1, 1, 1});
    const auto stats = analyze(half);
    CHECK_NEAR(stats.coverage, 0.5, 1e-9);
    CHECK_NEAR(stats.meanLuminance, 0.5, 1e-9);
    CHECK(stats.histogram[0] == 50 && stats.histogram[15] == 50);
    CHECK(!stats.dominant.empty());

    // RLE round-trip + error handling.
    const std::string rle = toRle(half);
    Bitmap back;
    std::string err;
    CHECK(fromRle(rle, back, &err));
    CHECK(back.width() == 10 && back.get(0, 0).r == 1 && back.get(9, 0).r == 0);
    Bitmap untouched = Bitmap::solid(2, 2, {1, 0, 0, 1});
    CHECK(!fromRle("FX5RLE 4 4\nFF0000FF:3\n", untouched, &err));
    CHECK(untouched.width() == 2); // untouched on error
    CHECK(!fromRle("garbage", untouched));

    // Footprint supersampling averages the footprint.
    const Rgba area = sampleArea(half, 0.5, 0.5, 0.25, 0.0, 5, fx3::WrapMode::Clamp);
    CHECK(area.r > 0.2 && area.r < 0.8);
}

static void testClip() {
    BitmapClip clip;
    clip.name = "test";
    clip.addFrame(Bitmap::solid(4, 4, {1, 0, 0, 1}), 1.0);
    clip.addFrame(Bitmap::solid(4, 4, {0, 0, 1, 1}), 3.0);
    CHECK(clip.frameCount() == 2);
    CHECK_NEAR(clip.totalDuration(), 4.0, 1e-9);
    CHECK(clip.pickAtPhase(0.1).index == 0);
    CHECK(clip.pickAtPhase(0.5).index == 1);   // durations weighted
    CHECK(clip.pickAtPhase(1.1).index == 0);   // loops
    clip.loop = LoopMode::Once;
    CHECK(clip.pickAtPhase(1.5).index == -1);
    CHECK(clip.sampleUv(0.5, 0.5, 1.5).a == 0);
    clip.loop = LoopMode::HoldLast;
    CHECK(clip.pickAtPhase(5.0).index == 1);
    clip.loop = LoopMode::PingPong;
    CHECK(clip.pickAtPhase(1.1).index == 1);   // mirrored back
    clip.loop = LoopMode::Loop;
    clip.crossfade = 0.5;
    const FramePick pick = clip.pickAtPhase(0.2); // inside frame0, blending
    CHECK(pick.index == 0 && pick.nextIndex == 1 && pick.blend > 0);
    const Rgba blended = clip.sampleUv(0.5, 0.5, 0.2);
    CHECK(blended.r > 0 && blended.b > 0);
    CHECK(clip.materialize(0.2).width() == 4);
    CHECK(clip.onionSkin(0, 1).valid());
    // Edit ops.
    CHECK(clip.duplicateFrame(0) == 1);
    CHECK(clip.frameCount() == 3);
    CHECK(clip.moveFrame(2, 0));
    CHECK(clip.removeFrame(0));
    clip.retime(2.0);
    CHECK_NEAR(clip.totalDuration(), 4.0, 1e-9); // (1+1) after edits, x2
    clip.trim(0, 1);
    CHECK(clip.frameCount() == 1);
    CHECK(!BitmapClip{}.validate().empty());
    // Sprite strip round-trip.
    BitmapClip stripClip = BitmapClip::chaseBlocks(16, 4, 4, 4, {1, 1, 1, 1}, {0, 0, 0, 1});
    BitmapClip restored;
    CHECK(BitmapClip::fromSpriteStrip(stripClip.spriteStrip(), 16, restored));
    CHECK(restored.frameCount() == 4);
    CHECK(!BitmapClip::fromSpriteStrip(stripClip.spriteStrip(), 7, restored));
    // Generators.
    CHECK(BitmapClip::scrollingText("LUMEN", 48, 9, 24, {1, 1, 1, 1}).frameCount() == 24);
    CHECK(BitmapClip::expandingRings(16, 16, 8, fx3::Palette::ice()).frameCount() == 8);
    CHECK(BitmapClip::gradientSweep(16, 4, 8, fx3::Palette::ember()).frameCount() == 8);
    CHECK(BitmapClip::plasmaPhase(16, 16, 8).frameCount() == 8);
    CHECK(BitmapClip::starfield(24, 12, 8, 40, 5).frameCount() == 8);
    BitmapClip countdown = BitmapClip::countdown(3, 20, 14, {1, 1, 1, 1});
    CHECK(countdown.frameCount() == 4 && countdown.loop == LoopMode::HoldLast);
    // Text round-trip.
    BitmapClip backClip;
    std::string err;
    CHECK(fromText(toText(stripClip), backClip, &err));
    CHECK(backClip.frameCount() == 4 && backClip.width() == 16);
    CHECK(!fromText("nope", backClip));
    CHECK(explain(stripClip).find("4 frame") != std::string::npos);
}

static void testConversion() {
    Bitmap grad = Bitmap::gradient(32, 4, {0, 0, 0, 1}, {1, 1, 1, 1});
    const auto track = bitmapToTrack(grad, ScanPath::Row, Channel::Luminance, 16);
    CHECK(track.size() == 16);
    CHECK(track.front() < 0.1 && track.back() > 0.9);
    const auto rev = bitmapToTrack(grad, ScanPath::ReverseRow, Channel::Luminance, 16);
    CHECK(rev.front() > 0.9);
    fx2::Phaser p = trackToPhaser(track, attr::Dimmer);
    CHECK(p.tracks.size() == 1);
    CHECK(!fx2::hasErrors(fx2::validate(p)));
    fx2::Phaser rgb = bitmapToPhaser(Bitmap::plasma(24, 8, 2.0));
    CHECK(rgb.tracks.size() == 4);
    CHECK(!fx2::hasErrors(fx2::validate(rgb)));
    fx2::Phaser steps = bitmapColumnsToSteps(Bitmap::bars(8, 4, 4, true, fx3::Palette::rainbow()));
    CHECK(steps.steps.size() == 8);
    CHECK(!fx2::hasErrors(fx2::validate(steps)));
    // Phaser thumbnail: dimmer sine varies over phase rows.
    fx4::FormParams fp;
    fp.attributeX = attr::Dimmer;
    fx2::Phaser sine = fx4::instantiateForm(fx4::FormKind::SineWave, fp);
    Bitmap thumb = phaserToBitmap(sine, 8, 16);
    CHECK(thumb.width() == 8 && thumb.height() == 16);
    CHECK(analyze(thumb).maxLuminance > 0.8);
}

static void testRecipeCook() {
    // Mixed recipe: static floor + form chase + bitmap + clip, params.
    Recipe5 r;
    r.name = "Mixed";
    r.params = {{"speed", 1.0, 0.1, 4.0, ""}, {"level", 0.8, 0.0, 1.0, ""}};
    auto floorLine = line("Floor", LineKind5::StaticValues, 0);
    floorLine.values = {{attr::Dimmer, 0.2}};
    r.addLine(floorLine);
    auto chase = line("Chase", LineKind5::Form, 1);
    chase.form = fx4::FormKind::Chase;
    chase.formParams.attributeX = attr::Dimmer;
    chase.formParams.width = 0.25;
    chase.blend = BlendMode::Htp;
    chase.rateVar = "speed";
    r.addLine(chase);
    auto bmp = line("Wash", LineKind5::Bitmap, 2);
    bmp.bitmap.bitmap = Bitmap::gradient(8, 1, {1, 0, 0, 1}, {0, 0, 1, 1});
    bmp.bitmap.coords = fx3::CoordMode::Selection1D;
    bmp.opacityVar = "level";
    r.addLine(bmp);
    auto clipLine = line("Blocks", LineKind5::BitmapClip, 3);
    clipLine.clip = BitmapClip::chaseBlocks(8, 1, 8, 8, {0, 1, 0, 1}, {0, 0, 0, 1});
    clipLine.bitmap.coords = fx3::CoordMode::Selection1D;
    clipLine.blend = BlendMode::Add;
    r.addLine(clipLine);
    CHECK(!fx2::hasErrors(validate(r)));

    CookContext5 ctx = ctxAll(8);
    auto cooked = cook(r, ctx);
    CHECK(cooked.ok);
    CHECK(cooked.cooked.lineCount() == 4);
    CHECK(cooked.cooked.fixtureIds().size() == 8);
    const std::size_t cells = 8 * cooked.cooked.attributes().size();
    std::vector<double> base(cells, 0.0), out(cells, 0.0);
    cooked.cooked.evaluateAtPhase(base, out, 0.0);
    const std::size_t na = cooked.cooked.attributes().size();
    const std::size_t cDim = colOf(cooked.cooked, attr::Dimmer);
    const std::size_t cRed = colOf(cooked.cooked, attr::Red);
    const std::size_t cBlue = colOf(cooked.cooked, attr::Blue);
    CHECK(cDim != static_cast<std::size_t>(-1));
    // Bitmap gradient: fixture 0 reddish, fixture 7 bluish (opacity 0.8).
    CHECK(out[0 * na + cRed] > out[7 * na + cRed]);
    CHECK(out[7 * na + cBlue] > out[0 * na + cBlue]);
    // Dimmer at least the static floor somewhere chase is off.
    double minDim = 1;
    for (int f = 0; f < 8; ++f) minDim = std::min(minDim, out[f * na + cDim]);
    CHECK(minDim >= 0.19);
    // Param override changes the result (level 0 -> no bitmap wash).
    CookContext5 ctx2 = ctx;
    ctx2.paramOverrides["level"] = 0.0;
    ctx2.paramOverrides["bogus"] = 1.0; // warning, not error
    auto cooked2 = cook(r, ctx2);
    CHECK(cooked2.ok);
    std::vector<double> out2(cells, 0.0);
    cooked2.cooked.evaluateAtPhase(base, out2, 0.0);
    CHECK_NEAR(out2[0 * na + cRed], 0.0, 1e-9);
    // Stateful playback with envelope.
    cooked.cooked.activate();
    std::vector<double> out3(cells, 0.0);
    cooked.cooked.evaluate(base, out3, 0.25, 1.0);
    CHECK(cooked.cooked.linePhase(1) > 0.2);
    cooked.cooked.deactivate();
    cooked.cooked.evaluate(base, out3, 0.1, 1.0);
    // Bake + preview.
    BakedCue cue = bakeAtPhase(cooked.cooked, base, 0.25);
    CHECK(cue.values.size() == cells);
    std::vector<fx2::AttrStats> stats;
    CHECK(preview(cooked.cooked, base, 16, stats));
    CHECK(stats.size() == na);
    for (const auto& s : stats) CHECK(s.min <= s.mean && s.mean <= s.max);
    CHECK(bakeFrames(cooked.cooked, base, 4).size() == 4 * cells);
}

static void testConditionsDepsExclude() {
    Recipe5 r;
    r.name = "Cond";
    auto hot = line("Hot", LineKind5::StaticValues, 0);
    hot.values = {{attr::Red, 1.0}};
    hot.condition.kind = ConditionKind::EnergyAbove;
    hot.condition.a = 0.7;
    const int hotId = r.addLine(hot);
    auto follower = line("Follower", LineKind5::StaticValues, 1);
    follower.values = {{attr::Green, 1.0}};
    follower.dependsOn = hotId;
    r.addLine(follower);
    auto exclA = line("ExclA", LineKind5::StaticValues, 2);
    exclA.values = {{attr::Blue, 1.0}};
    exclA.excludeGroup = "colour";
    r.addLine(exclA);
    auto exclB = line("ExclB", LineKind5::StaticValues, 3);
    exclB.values = {{attr::Blue, 0.25}};
    exclB.excludeGroup = "colour";
    r.addLine(exclB);
    auto section = line("ChorusOnly", LineKind5::StaticValues, 4);
    section.values = {{attr::White, 1.0}};
    section.condition.kind = ConditionKind::SectionIs;
    section.condition.section = "chorus";
    r.addLine(section);

    auto cooked = cook(r, ctxAll(4));
    CHECK(cooked.ok);
    const std::size_t na = cooked.cooked.attributes().size();
    std::vector<double> base(4 * na, 0.0), out(4 * na, 0.0);
    EvalContext calm;
    calm.energy = 0.3;
    calm.section = "verse";
    cooked.cooked.evaluateAtPhase(base, out, 0.0, nullptr, calm);
    CHECK_NEAR(out[colOf(cooked.cooked, attr::Red)], 0.0, 1e-9);   // energy gate
    CHECK_NEAR(out[colOf(cooked.cooked, attr::Green)], 0.0, 1e-9); // dependency
    CHECK_NEAR(out[colOf(cooked.cooked, attr::Blue)], 1.0, 1e-9);  // first exclude wins
    CHECK_NEAR(out[colOf(cooked.cooked, attr::White)], 0.0, 1e-9); // section gate
    EvalContext hotCtx;
    hotCtx.energy = 0.9;
    hotCtx.section = "chorus";
    cooked.cooked.evaluateAtPhase(base, out, 0.0, nullptr, hotCtx);
    CHECK_NEAR(out[colOf(cooked.cooked, attr::Red)], 1.0, 1e-9);
    CHECK_NEAR(out[colOf(cooked.cooked, attr::Green)], 1.0, 1e-9);
    CHECK_NEAR(out[colOf(cooked.cooked, attr::White)], 1.0, 1e-9);
    CHECK(cooked.cooked.lineActive(0));

    // Condition units.
    Condition prob;
    prob.kind = ConditionKind::Probability;
    prob.a = 0.5;
    prob.seed = 9;
    int hits = 0;
    for (long long i = 0; i < 200; ++i) {
        EvalContext c;
        c.cycleIndex = i;
        if (conditionPasses(prob, c)) ++hits;
    }
    CHECK(hits > 60 && hits < 140);
    Condition beat;
    beat.kind = ConditionKind::BeatModulo;
    beat.modulo = 4;
    beat.remainder = 2;
    EvalContext c6; c6.cycleIndex = 6;
    EvalContext c7; c7.cycleIndex = 7;
    CHECK(conditionPasses(beat, c6) && !conditionPasses(beat, c7));
    Condition bpm;
    bpm.kind = ConditionKind::BpmBetween;
    bpm.a = 120; bpm.b = 140;
    EvalContext cb; cb.bpm = 128;
    CHECK(conditionPasses(bpm, cb));
    CHECK(explainCondition(bpm).find("bpm") != std::string::npos);
}

static void testNestedAndConflicts() {
    RecipeLibrary lib = RecipeLibrary::factory();
    CHECK(lib.size() >= 6);
    CookContext5 ctx = ctxAll(8);
    ctx.library = &lib;
    const Recipe5* showpiece = lib.recallByName("Aurora Showpiece");
    CHECK(showpiece != nullptr);
    auto cooked = cook(*showpiece, ctx);
    CHECK(cooked.ok);
    CHECK(cooked.cooked.lineCount() == 3); // 2 nested + sparkle
    // Every factory recipe cooks against group All.
    for (const auto& e : lib.all()) {
        auto c = cook(e.recipe, ctx);
        CHECK(c.ok);
        CHECK(c.cooked.valid());
    }
    // Cycle detection.
    RecipeLibrary cyclic;
    Recipe5 a; a.name = "A";
    auto na = line("toB", LineKind5::NestedRecipe);
    na.nestedName = "B";
    a.addLine(na);
    Recipe5 b; b.name = "B";
    auto nb = line("toA", LineKind5::NestedRecipe);
    nb.nestedName = "A";
    b.addLine(nb);
    cyclic.store(a);
    cyclic.store(b);
    CookContext5 cctx = ctxAll(4);
    cctx.library = &cyclic;
    auto cyc = cook(a, cctx);
    CHECK(fx2::hasErrors(cyc.issues));
    cctx.strict = true;
    CHECK(!cook(a, cctx).ok);
    // Unknown nested / group / preset are errors, partial cook survives.
    Recipe5 partial;
    partial.name = "Partial";
    auto good = line("Good", LineKind5::StaticValues);
    good.values = {{attr::Dimmer, 0.5}};
    partial.addLine(good);
    auto bad = line("Bad", LineKind5::PhaserPreset);
    bad.refName = "nope";
    partial.addLine(bad);
    auto pc = cook(partial, ctxAll(4));
    CHECK(pc.ok && pc.cooked.lineCount() == 1);
    CHECK(fx2::hasErrors(pc.issues));

    // Conflicts + coverage.
    Recipe5 clash;
    clash.name = "Clash";
    auto l1 = line("One", LineKind5::StaticValues, 0);
    l1.values = {{attr::Dimmer, 0.5}};
    clash.addLine(l1);
    auto l2 = line("Two", LineKind5::StaticValues, 0);
    l2.values = {{attr::Dimmer, 0.7}};
    clash.addLine(l2);
    auto l3 = line("Gated", LineKind5::StaticValues, 5);
    l3.values = {{attr::Dimmer, 1.0}};
    l3.condition.kind = ConditionKind::SectionIs;
    l3.condition.section = "chorus";
    clash.addLine(l3);
    auto l4 = line("Verse", LineKind5::StaticValues, 5);
    l4.values = {{attr::Dimmer, 0.1}};
    l4.condition.kind = ConditionKind::SectionIs;
    l4.condition.section = "verse";
    clash.addLine(l4);
    const auto conflicts = analyzeConflicts(clash, ctxAll(4));
    CHECK(!conflicts.empty());
    bool samePrio = false, gatedVsVerse = false;
    for (const auto& c : conflicts) {
        if (c.lineA == "One" && c.lineB == "Two") samePrio = c.samePriority;
        if ((c.lineA == "Gated" && c.lineB == "Verse") ||
            (c.lineA == "Verse" && c.lineB == "Gated"))
            gatedVsVerse = true;
    }
    CHECK(samePrio);
    CHECK(!gatedVsVerse); // disjoint sections never conflict
    const Coverage cov = analyzeCoverage(clash, ctxAll(4));
    CHECK(cov.fixtures.size() == 4);
    CHECK(cov.attributes.size() == 1);
    CHECK(cov.linesPerAttribute.at(attr::Dimmer) == 4);
}

static void testLibraryAndSerialization() {
    RecipeLibrary lib = RecipeLibrary::factory();
    CHECK(!lib.search("aurora").empty());
    CHECK(!lib.filter("Wash").empty());
    CHECK(!lib.categories().empty() && !lib.tags().empty());
    CHECK(lib.sorted(LibrarySort::Name).front()->recipe.name <=
          lib.sorted(LibrarySort::Name).back()->recipe.name);
    const int id = lib.all().front().id;
    CHECK(lib.setFavorite(id, true) && lib.setRating(id, 9));
    CHECK(lib.recall(id)->rating == 5); // clamped
    CHECK(lib.recordUse(id));
    const int dup = lib.duplicate(id, "Copy Recipe");
    CHECK(dup > 0 && lib.recallByName("Copy Recipe") != nullptr);
    CHECK(lib.remove(dup));
    CHECK(!fx2::hasErrors(lib.validateAll()));
    // Export/import round-trip (atomic on error).
    RecipeLibrary restored;
    std::string err;
    const int imported = restored.importText(lib.exportText(), &err);
    CHECK(imported == static_cast<int>(lib.size()));
    CHECK(restored.recallByName("Aurora Wash") != nullptr);
    const std::size_t before = restored.size();
    CHECK(restored.importText("FX5LIBRARY 1\nentry 0 0 0\nFX5RECIPE 1\nname X\n", &err) == -1);
    CHECK(restored.size() == before);
    RecipeLibrary merged;
    CHECK(merged.merge(lib) == static_cast<int>(lib.size()));
    CHECK(merged.merge(lib) == 0); // no overwrite

    // Recipe text round-trip with every line kind.
    Recipe5 r;
    r.name = "Round Trip!";
    r.description = "all kinds & symbols";
    r.category = "Test";
    r.tags = {"a b", "c"};
    r.params = {{"speed", 1.5, 0.1, 4.0, "rate param"}};
    auto form = line("Form", LineKind5::Form, 0);
    form.form = fx4::FormKind::Circle;
    form.useMatricks = true;
    form.layout.columns = 4;
    form.matricks.wings = {1, 0, 0};
    form.rateVar = "speed";
    r.addLine(form);
    auto bmp = line("Bmp", LineKind5::Bitmap, 1);
    bmp.bitmap.bitmap = Bitmap::checker(4, 4, 2, 2, {1, 0, 0, 1}, {0, 0, 1, 1});
    bmp.bitmap.hueShiftDeg = 30;
    r.addLine(bmp);
    auto clipLine = line("Clip", LineKind5::BitmapClip, 2);
    clipLine.clip = BitmapClip::chaseBlocks(8, 2, 4, 4, {1, 1, 1, 1}, {0, 0, 0, 1});
    clipLine.clip.crossfade = 0.25;
    clipLine.condition.kind = ConditionKind::Probability;
    clipLine.condition.a = 0.75;
    clipLine.excludeGroup = "grp";
    r.addLine(clipLine);
    auto nested = line("Nested", LineKind5::NestedRecipe, 3);
    nested.nestedName = "Aurora Wash";
    r.addLine(nested);
    Recipe5 back;
    CHECK(fromText(toText(r), back, &err));
    CHECK(back.name == r.name && back.description == r.description);
    CHECK(back.lines.size() == 4);
    CHECK(back.params.size() == 1 && back.params[0].name == "speed");
    CHECK(back.lines[0].useMatricks && back.lines[0].matricks.wings[0] == 1);
    CHECK(back.lines[0].rateVar == "speed");
    CHECK(back.lines[1].bitmap.bitmap.width() == 4);
    CHECK_NEAR(back.lines[1].bitmap.hueShiftDeg, 30.0, 1e-9);
    CHECK(back.lines[2].clip.frameCount() == 4);
    CHECK_NEAR(back.lines[2].clip.crossfade, 0.25, 1e-9);
    CHECK(back.lines[2].condition.kind == ConditionKind::Probability);
    CHECK(back.lines[3].nestedName == "Aurora Wash");
    Recipe5 untouched;
    untouched.name = "Keep";
    CHECK(!fromText("FX5RECIPE 1\nbogus 1\nend\n", untouched, &err));
    CHECK(untouched.name == "Keep");

    // Edit ops, history, diff, variation, batch edits.
    RecipeHistory5 history;
    history.push(r);
    r.lines[0].rate = 2.0;
    CHECK(history.undo(r));
    CHECK_NEAR(r.lines[0].rate, 1.0, 1e-9);
    CHECK(history.redo(r));
    CHECK_NEAR(r.lines[0].rate, 2.0, 1e-9);
    Recipe5 edited = r;
    edited.lines[0].opacity = 0.5;
    edited.removeLine(edited.lines.back().id);
    const RecipeDiff diff = diffRecipes(r, edited);
    CHECK(diff.removedLines.size() == 1);
    CHECK(!diff.changedLines.empty());
    CHECK(diffRecipes(r, r).empty());
    Recipe5 var1 = variation(r, 42, 0.3);
    Recipe5 var2 = variation(r, 42, 0.3);
    CHECK(var1.lines[0].rate == var2.lines[0].rate); // deterministic
    CHECK(var1.name != r.name);
    Recipe5 batch = r;
    CHECK(retargetGroup(batch, "All", "Spots") == 4);
    CHECK(scaleRates(batch, 2.0) == 4);
    CHECK(shiftHues(batch, 90) >= 2);
    std::map<AttributeId, AttributeId> remap{{attr::Pan, attr::Zoom}};
    remapAttributes(batch, remap);
    CHECK(batch.lines[0].formParams.attributeX == attr::Zoom);
    // Validation catches bad bindings / self-nesting.
    Recipe5 invalid;
    invalid.name = "Invalid";
    auto badLine = line("Bad", LineKind5::NestedRecipe);
    badLine.nestedName = "Invalid";
    badLine.rateVar = "missing";
    invalid.addLine(badLine);
    CHECK(fx2::hasErrors(validate(invalid)));
}

static void testAiAndPerf() {
    RecipeLibrary lib = RecipeLibrary::factory();
    AiContext5 slow;
    slow.intent = "slow aurora wash";
    slow.energy = 0.2;
    slow.bpm = 80;
    const auto s1 = suggestRecipe(lib, slow);
    CHECK(s1.recipeName == "Aurora Wash");
    CHECK(s1.confidence > 0.3);
    AiContext5 fast;
    fast.intent = "fast strobe chase drop";
    fast.energy = 0.95;
    fast.bpm = 140;
    CHECK(suggestRecipe(lib, fast).recipeName == "Drop Chase");
    AiContext5 text;
    text.intent = "text announcement";
    text.hasPixelGrid = true;
    CHECK(suggestRecipe(lib, text).recipeName == "Text Announcement");
    CHECK(explain(*lib.recallByName("Aurora Wash")).find("$speed") != std::string::npos);

    // Perf + allocation-free hot path: 1000 fixtures, 4 mixed lines.
    Recipe5 r;
    r.name = "Perf";
    auto form = line("Circle", LineKind5::Form, 0);
    form.form = fx4::FormKind::Circle;
    r.addLine(form);
    auto chase = line("Chase", LineKind5::Form, 1);
    chase.form = fx4::FormKind::Chase;
    chase.formParams.attributeX = attr::Dimmer;
    r.addLine(chase);
    auto bmp = line("Bitmap", LineKind5::Bitmap, 2);
    bmp.bitmap.bitmap = Bitmap::plasma(64, 16, 2.0);
    bmp.bitmap.scrollX = 0.5;
    r.addLine(bmp);
    auto clipLine = line("Clip", LineKind5::BitmapClip, 3);
    clipLine.clip = BitmapClip::gradientSweep(64, 16, 16, fx3::Palette::rainbow());
    clipLine.clip.crossfade = 0.3;
    r.addLine(clipLine);
    CookContext5 ctx;
    std::vector<int> ids;
    for (int i = 1; i <= 1000; ++i) ids.push_back(i);
    ctx.groups["All"] = ids;
    for (int i = 0; i < 1000; ++i) {
        fx3::FixturePoint pt;
        pt.fixtureId = i + 1;
        pt.row = i / 50;
        pt.col = i % 50;
        pt.rows = 20;
        pt.cols = 50;
        pt.x = pt.col;
        pt.y = pt.row;
        ctx.points.push_back(pt);
    }
    auto cooked = cook(r, ctx);
    CHECK(cooked.ok && cooked.cooked.lineCount() == 4);
    const std::size_t cells = 1000 * cooked.cooked.attributes().size();
    std::vector<double> base(cells, 0.0), out(cells, 0.0);
    cooked.cooked.activate();
    EvalContext eval;
    cooked.cooked.evaluate(base, out, 0.016, 1.0, nullptr, eval); // warm
    g_allocs = 0;
    g_counting = true;
    for (int i = 0; i < 20; ++i) {
        cooked.cooked.evaluate(base, out, 0.016, 1.0, nullptr, eval);
        cooked.cooked.evaluateAtPhase(base, out, i / 20.0, nullptr, eval);
    }
    g_counting = false;
    CHECK(g_allocs == 0); // allocation-free hot path
    double bestMs = 1e30, sink = 0;
    for (int batch = 0; batch < 15; ++batch) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) {
            cooked.cooked.evaluate(base, out, 0.016, 1.0, nullptr, eval);
            sink += out[static_cast<std::size_t>(i * 37) % cells];
        }
        const auto t1 = std::chrono::steady_clock::now();
        bestMs = std::min(bestMs,
                          std::chrono::duration<double, std::milli>(t1 - t0).count() / 20);
    }
    std::cout << "fx5 perf: " << bestMs << " ms/frame (1000 fixtures, budget "
              << kPerfBudgetMs1000 << " ms, sink " << sink << ")\n";
    CHECK(bestMs < kPerfBudgetMs1000);
}

int main() {
    testTextAndPaint();
    testImageOps();
    testClip();
    testConversion();
    testRecipeCook();
    testConditionsDepsExclude();
    testNestedAndConflicts();
    testLibraryAndSerialization();
    testAiAndPerf();
    std::cout << "fx5 tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
    return g_failures ? 1 : 0;
}

// LUMEN fx4 tests: forms, MATricks, recipe lines, rate/size masters.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx4/fx4.cpp tests/fx4/main.cpp -o /tmp/fx4_tests && /tmp/fx4_tests
#include "lumen/fx4/fx4.hpp"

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

using namespace lumen::fx4;
namespace fx2 = lumen::fx2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static void testForms() {
    FormParams p; // centre .5,.5 size .3,.3
    // Circle: constant radius, quarter phases at extremes.
    for (int i = 0; i < 16; ++i) {
        const auto [x, y] = sampleForm(FormKind::Circle, p, i / 16.0);
        CHECK_NEAR(std::hypot(x - 0.5, y - 0.5), 0.3, 1e-9);
    }
    CHECK_NEAR(sampleForm(FormKind::Circle, p, 0.25).first, 0.8, 1e-9);
    CHECK_NEAR(sampleForm(FormKind::Circle, p, 1.25).first, 0.8, 1e-9); // wraps
    // Direction reverses traversal.
    FormParams rev = p; rev.direction = -1;
    CHECK_NEAR(sampleForm(FormKind::Circle, rev, 0.25).first, 0.2, 1e-9);
    // Rotation 90deg swaps axes.
    FormParams rot = p; rot.rotationDeg = 90;
    const auto rp = sampleForm(FormKind::LineSweep, rot, 0.25);
    CHECK_NEAR(rp.first, 0.5, 1e-9); CHECK_NEAR(rp.second, 0.8, 1e-9);
    // Figure-eight crosses centre twice per cycle (x=centre at 0, .5).
    CHECK_NEAR(sampleForm(FormKind::FigureEight, p, 0.0).first, 0.5, 1e-9);
    CHECK_NEAR(sampleForm(FormKind::FigureEight, p, 0.5).first, 0.5, 1e-9);
    // Square corners reach extremes; polygon sides respected.
    double maxX = 0;
    for (int i = 0; i < 64; ++i)
        maxX = std::max(maxX, sampleForm(FormKind::Square, p, i / 64.0).first);
    CHECK(maxX > 0.79);
    FormParams pent = p; pent.sides = 5;
    CHECK(sampleForm(FormKind::Polygon, pent, 0.0).second < 0.5); // vertex up
    // Lissajous ratio, spiral radius varies, random walk deterministic.
    FormParams lis = p; lis.ratioY = 2; lis.phaseY = 0;
    CHECK_NEAR(sampleForm(FormKind::Lissajous, lis, 0.25).second, 0.5, 1e-9);
    CHECK(sampleForm(FormKind::RandomWalk, p, 0.3) ==
          sampleForm(FormKind::RandomWalk, p, 0.3));
    // 1D forms.
    FormParams d; d.attributeX = attr::Dimmer; d.width = 0.25;
    CHECK_NEAR(sampleForm1D(FormKind::SineWave, d, 0.5), 1.0, 1e-9);
    CHECK(sampleForm1D(FormKind::StrobePulse, d, 0.1) == 1.0);
    CHECK(sampleForm1D(FormKind::StrobePulse, d, 0.5) == 0.0);
    CHECK(sampleForm1D(FormKind::Chase, d, 0.125) > 0.99);
    CHECK(sampleForm1D(FormKind::Twinkle, d, 0.3) ==
          sampleForm1D(FormKind::Twinkle, d, 0.3));
    // Colour forms.
    const auto rainbow0 = sampleFormColor(FormKind::Rainbow, p, 0.5);
    CHECK_NEAR(rainbow0[0], 1.0, 1e-9);
    FormParams two; two.colorA = {1, 0, 0}; two.colorB = {0, 0, 1};
    CHECK_NEAR(sampleFormColor(FormKind::TwoColor, two, 0.0)[0], 1.0, 1e-9);
    CHECK_NEAR(sampleFormColor(FormKind::TwoColor, two, 0.5)[2], 1.0, 1e-9);
    CHECK(sampleFormColor(FormKind::ColorChase, two, 0.1)[0] == 1.0);
    // Validation.
    FormParams bad = p; bad.direction = 3; bad.points = 2;
    CHECK(fx2::hasErrors(validate(bad, FormKind::Circle)));
    CHECK(!fx2::hasErrors(validate(p, FormKind::Circle)));
    // Instantiate movement -> steps phaser that evaluates inside the form.
    fx2::Phaser ph = instantiateForm(FormKind::Circle, p);
    CHECK(ph.mode == fx2::PhaserMode::Steps && ph.steps.size() == 32);
    CHECK(!fx2::hasErrors(fx2::validate(ph)));
    std::vector<fx2::FixtureCtx> one(1);
    one[0].count = 1;
    ph.distribution.spread = 0;
    std::vector<double> base(2, 0.5), out(2, 0);
    fx2::CompiledPhaser::compile(ph).evaluateBatch(
        one, fx2::SelectionBounds::compute(one), base, out, 0.25);
    CHECK(out[0] > 0.75 && out[0] <= 0.8 + 1e-9); // Pan near right extreme
    // Instantiate 1D + colour -> waveform tracks.
    fx2::Phaser dim = instantiateForm(FormKind::Chase, d);
    CHECK(dim.mode == fx2::PhaserMode::Waveform && dim.tracks.size() == 1);
    fx2::Phaser rb = instantiateForm(FormKind::Rainbow, p);
    CHECK(rb.tracks.size() == 3);
    // Library.
    FormLibrary lib = FormLibrary::factory();
    CHECK(lib.all().size() >= 20);
    CHECK(lib.find("circle") != nullptr);
    CHECK(lib.find("nope") == nullptr);
    CHECK(!lib.search("strobe").empty());
    CHECK(lib.byCategory("Movement").size() >= 10);
    FormKind k;
    CHECK(formFromName("FigureEight", k) && k == FormKind::FigureEight);
    CHECK(!formFromName("bogus", k));
}

static void testCustomForm() {
    CustomForm tri;
    tri.name = "Tri";
    tri.points = {{0.2, 0.2}, {0.8, 0.2}, {0.5, 0.8}};
    CHECK(tri.valid() && tri.length() > 1.5);
    const CustomForm rs = tri.resampled(30);
    CHECK(rs.points.size() == 30);
    // Even spacing: consecutive distances roughly equal.
    double d0 = std::hypot(rs.points[1].first - rs.points[0].first,
                           rs.points[1].second - rs.points[0].second);
    double d1 = std::hypot(rs.points[15].first - rs.points[14].first,
                           rs.points[15].second - rs.points[14].second);
    CHECK_NEAR(d0, d1, 0.02);
    CHECK_NEAR(tri.sample(0.0).first, 0.2, 1e-9);
    CustomForm sq;
    sq.points = {{0.2, 0.2}, {0.8, 0.2}, {0.8, 0.8}, {0.2, 0.8}};
    const CustomForm mid = morphForms(tri, sq, 0.5, 24);
    CHECK(mid.points.size() == 24);
    CHECK(morphForms(tri, sq, 0.0, 24).points[0] == tri.resampled(24).points[0]);
    const CustomForm moved = transformForm(sq, 0, 0.5, 0.5, 0.1, 0, false, false);
    CHECK(moved.points[0].first > sq.points[0].first); // shrunk toward centre + shifted
    const CustomForm mirrored = transformForm(sq, 0, 1, 1, 0, 0, true, false);
    CHECK_NEAR(mirrored.points[0].first, 0.8, 1e-9);
    FormParams p; p.points = 24;
    fx2::Phaser ph = sq.instantiate(p);
    CHECK(ph.steps.size() == 24 && !fx2::hasErrors(fx2::validate(ph)));
}

static void testMatricks() {
    GridLayout row; // 8 in a row
    Matricks m;     // phase X 0->1
    auto as = computeAssignments(8, row, m);
    CHECK_NEAR(as[0].phase, 0.0, 1e-9);
    CHECK_NEAR(as[7].phase, 1.0, 1e-9);
    CHECK_NEAR(as[3].phase, 3.0 / 7.0, 1e-9);
    // Blocks of 2 share phase.
    m.block = {2, 1, 1};
    as = computeAssignments(8, row, m);
    CHECK(as[0].phase == as[1].phase && as[2].phase == as[3].phase);
    CHECK(as[0].phase < as[2].phase);
    CHECK_NEAR(as[6].phase, 1.0, 1e-9);
    // Groups of 2 blocks repeat the pattern.
    m.group = {2, 0, 0};
    as = computeAssignments(8, row, m);
    CHECK_NEAR(as[0].phase, as[4].phase, 1e-9);
    CHECK_NEAR(as[2].phase, 1.0, 1e-9);
    CHECK(as[4].groupId[0] == 1);
    // Wings fold: symmetric phases, centre highest.
    m = Matricks{}; m.wings = {1, 0, 0};
    as = computeAssignments(9, row, m);
    CHECK_NEAR(as[0].phase, as[8].phase, 1e-9);
    CHECK_NEAR(as[4].phase, 1.0, 1e-9);
    CHECK(as[0].wing == -1 && as[8].wing == 1 && as[4].wing == 0);
    // Invert + shift.
    m = Matricks{}; m.invert = {true, false, false};
    as = computeAssignments(4, row, m);
    CHECK_NEAR(as[0].phase, 1.0, 1e-9);
    m = Matricks{}; m.shift = {1, 0, 0};
    as = computeAssignments(4, row, m);
    CHECK_NEAR(as[3].phase, 0.0, 1e-9); // wrapped
    // 2D grid: Y phase, transpose, diagonal combine.
    GridLayout grid; grid.columns = 4; // 4x2
    m = Matricks{}; m.phaseTo = {0, 1, 0};
    as = computeAssignments(8, grid, m);
    CHECK(as[0].phase == 0 && as[4].phase == 1);
    m.phaseTo = {0.5, 0.5, 0};
    as = computeAssignments(8, grid, m);
    CHECK_NEAR(as[7].phase, 1.0, 1e-9); // corner = .5+.5
    m.combine = AxisCombine::Max;
    as = computeAssignments(8, grid, m);
    CHECK_NEAR(as[7].phase, 0.5, 1e-9);
    // Delay window.
    m = Matricks{}; m.delayTo = {2.0, 0, 0};
    as = computeAssignments(5, row, m);
    CHECK_NEAR(as[4].delaySec, 2.0, 1e-9);
    CHECK_NEAR(as[2].delaySec, 1.0, 1e-9);
    // Shuffle: deterministic permutation of phases.
    m = Matricks{}; m.shuffle = true; m.shuffleSeed = 42;
    const auto a1 = computeAssignments(16, row, m);
    const auto a2 = computeAssignments(16, row, m);
    std::set<double> phases;
    bool same = true;
    for (std::size_t i = 0; i < 16; ++i) {
        phases.insert(a1[i].phase);
        same = same && a1[i].phase == a2[i].phase;
    }
    CHECK(same && phases.size() == 16);
    // Interleave stride.
    m = Matricks{}; m.interleave = 3;
    as = computeAssignments(8, row, m);
    CHECK_NEAR(as[1].phase, 3.0 / 7.0, 1e-9);
    // Explicit coords layout.
    GridLayout coords;
    coords.coords = {{0, 0, 0}, {0, 1, 0}, {0, 2, 0}};
    m = Matricks{}; m.phaseTo = {0, 1, 0};
    as = computeAssignments(3, coords, m);
    CHECK_NEAR(as[2].phase, 1.0, 1e-9);
    // phaseOrder + applyToContexts.
    m = Matricks{}; m.invert = {true, false, false};
    const auto order = phaseOrder(std::vector<int>{10, 11, 12}, row, m);
    CHECK(order == std::vector<int>({12, 11, 10}));
    std::vector<fx2::FixtureCtx> ctx(4);
    for (std::size_t i = 0; i < 4; ++i) { ctx[i].index = i; ctx[i].count = 4; }
    const auto dist = applyToContexts(ctx, row, Matricks{});
    CHECK(dist.mode == fx2::DistributionMode::Explicit);
    CHECK_NEAR(ctx[3].explicitPhase, 1.0, 1e-9);
    // Serialization + pool.
    Matricks orig;
    orig.name = "My Wings 2"; orig.block = {2, 1, 1}; orig.wings = {1, 0, 0};
    orig.phaseTo = {0.75, 0.25, 0}; orig.delayTo = {0.5, 0, 0}; orig.shuffle = true;
    Matricks back;
    std::string err;
    CHECK(fromText(toText(orig), back, &err));
    CHECK(back.name == orig.name && back.block == orig.block && back.shuffle);
    CHECK_NEAR(back.phaseTo[0], 0.75, 1e-12);
    CHECK(!fromText("garbage\n", back, &err));
    CHECK(back.name == orig.name); // untouched on error
    MatricksPool pool = MatricksPool::factory();
    CHECK(pool.size() >= 6);
    CHECK(pool.recallByName("wings") != nullptr);
    const int id = pool.store(orig);
    CHECK(pool.recall(id) != nullptr && pool.remove(id));
    CHECK(fx2::hasErrors(validate([] { Matricks b; b.block = {0, 1, 1}; return b; }())));
}

static void testMasters() {
    CHECK_NEAR(faderToMultiplier(0.5, FaderCurve::Linear), 1.0, 1e-12);
    CHECK_NEAR(faderToMultiplier(1.0, FaderCurve::Linear), 2.0, 1e-12);
    CHECK(faderToMultiplier(0.25, FaderCurve::Square) <
          faderToMultiplier(0.25, FaderCurve::Linear));
    for (FaderCurve c : {FaderCurve::Linear, FaderCurve::Square, FaderCurve::Log,
                         FaderCurve::SCurve})
        CHECK_NEAR(multiplierToFader(faderToMultiplier(0.7, c), c), 0.7, 1e-6);

    MasterBank bank;
    const int rate = bank.addRate("Rate 1");
    const int size = bank.addSize("Size 1");
    CHECK_NEAR(bank.effectiveRate(2.0, rate), 2.0, 1e-12);
    bank.setRateFader(rate, 1.0, true);
    CHECK_NEAR(bank.effectiveRate(1.0, rate), 2.0, 1e-12);
    CHECK(bank.halfRate(rate));
    bank.tick(0.016);
    CHECK_NEAR(bank.rate(rate)->value, 1.0, 1e-12); // no smoothing = instant
    CHECK(bank.doubleRate(rate) && bank.doubleRate(rate));
    bank.tick(0.016);
    CHECK_NEAR(bank.rate(rate)->value, 4.0, 1e-12); // clamped at 4
    bank.togglePauseRate(rate);
    CHECK(bank.effectiveRate(1.0, rate) == 0.0);
    bank.togglePauseRate(rate);
    // Smoothing: value approaches target, not instantly.
    bank.rate(rate)->smoothingSec = 0.5;
    bank.setRateTarget(rate, 1.0);
    bank.tick(0.1);
    CHECK(bank.rate(rate)->value > 1.0 && bank.rate(rate)->value < 4.0);
    for (int i = 0; i < 200; ++i) bank.tick(0.1);
    CHECK_NEAR(bank.rate(rate)->value, 1.0, 1e-6);
    // Tap tempo -> BPM link (120 BPM taps, reference 120 -> x1).
    bank.rate(rate)->smoothingSec = 0;
    bank.setRateTarget(rate, 1.0, true);
    for (int i = 0; i <= 4; ++i) bank.tapRate(rate, i * 0.5);
    CHECK_NEAR(bank.rate(rate)->bpm, 120.0, 1.0);
    CHECK_NEAR(bank.effectiveRate(1.0, rate), 1.0, 0.02);
    // Size master + global.
    bank.setSizeTarget(size, 0.5, true);
    bank.globalSize = bank.globalSizeTarget = 0.5;
    CHECK_NEAR(bank.effectiveSize(1.0, size), 0.25, 1e-12);
    bank.togglePauseSize(size);
    CHECK(bank.effectiveSize(1.0, size) == 0.0);
    bank.togglePauseSize(size);
    bank.globalPaused = true;
    CHECK(bank.effectiveRate(1.0, -1) == 0.0);
    bank.globalPaused = false;
    // Snapshot round-trip.
    const MasterSnapshot snap = bank.snapshot();
    bank.resetAll(true);
    CHECK_NEAR(bank.effectiveSize(1.0, size), 1.0, 1e-12);
    bank.applySnapshot(snap, true);
    CHECK_NEAR(bank.size(size)->value, 0.5, 1e-12);
    // Serialization round-trip, untouched on error.
    MasterBank bank2;
    std::string err;
    CHECK(bank2.fromText(bank.toText(), &err));
    CHECK(bank2.rates().size() == 1 && bank2.sizes().size() == 1);
    CHECK_NEAR(bank2.size(bank2.sizes()[0].id)->value, 0.5, 1e-12);
    CHECK(!bank2.fromText("masters\nbogus line\nend\n", &err));
    CHECK(bank2.rates().size() == 1);
    CHECK(!fx2::hasErrors(bank.validate()));
}

static Recipe makeRecipe() {
    Recipe r;
    r.name = "Test Recipe";
    RecipeLine move;
    move.name = "Move";
    move.kind = LineKind::Form;
    move.form = FormKind::Circle;
    move.groupName = "Movers";
    move.useMatricks = true;
    move.matricks.wings = {1, 0, 0};
    r.addLine(move);
    RecipeLine dim;
    dim.name = "Dimmer Chase";
    dim.kind = LineKind::Form;
    dim.form = FormKind::Chase;
    dim.formParams.attributeX = attr::Dimmer;
    dim.fixtureIds = {1, 2, 3, 4};
    dim.priority = 1;
    r.addLine(dim);
    RecipeLine stat;
    stat.name = "Colour Base";
    stat.kind = LineKind::StaticValues;
    stat.values = {{attr::Red, 0.8}, {attr::Blue, 0.2}};
    stat.fixtureIds = {1, 2, 3, 4};
    stat.opacity = 0.5;
    r.addLine(stat);
    return r;
}

static void testRecipes() {
    Recipe r = makeRecipe();
    CHECK(r.lines.size() == 3 && r.lines[0].id != r.lines[1].id);
    CHECK(!fx2::hasErrors(validate(r)));
    const int dup = r.duplicateLine(r.lines[0].id);
    CHECK(dup > 0 && r.lines.size() == 4);
    CHECK(r.removeLine(dup));
    CHECK(r.moveLine(r.lines[2].id, -2) && r.lines[0].name == "Colour Base");
    CHECK(r.moveLine(r.lines[0].id, 2));
    // History.
    RecipeHistory hist;
    hist.push(r);
    r.name = "Changed";
    CHECK(hist.undo(r) && r.name == "Test Recipe");
    CHECK(hist.redo(r) && r.name == "Changed");
    r.name = "Test Recipe";
    // Serialization round-trip.
    Recipe back;
    std::string err;
    CHECK(fromText(toText(r), back, &err));
    CHECK(back.name == r.name && back.lines.size() == 3);
    CHECK(back.lines[0].useMatricks && back.lines[0].matricks.wings[0] == 1);
    CHECK(back.lines[0].groupName == "Movers");
    CHECK(back.lines[2].values.size() == 2);
    CHECK_NEAR(back.lines[2].opacity, 0.5, 1e-12);
    CHECK(!fromText("recipe X\nline bogus\nend\n", back, &err));
    CHECK(back.lines.size() == 3); // untouched

    // Cook + evaluate.
    CookContext ctx;
    ctx.groups["Movers"] = {1, 2, 3, 4};
    CookResult res = cook(r, ctx);
    CHECK(res.ok && res.cooked.lineCount() == 3);
    CHECK(res.cooked.fixtureIds().size() == 4);
    // attrs: Dimmer, Pan, Tilt, Red, Blue
    CHECK(res.cooked.attributes().size() == 5);
    const std::size_t na = res.cooked.attributes().size();
    std::vector<double> base(4 * na, 0.0), out(4 * na, -1);
    res.cooked.evaluateAtPhase(base, out, 0.25);
    auto cell = [&](int fixture, AttributeId a) {
        std::size_t col = 0;
        for (std::size_t i = 0; i < na; ++i)
            if (res.cooked.attributes()[i] == a) col = i;
        return out[static_cast<std::size_t>(fixture) * na + col];
    };
    CHECK_NEAR(cell(0, attr::Red), 0.4, 1e-9);  // static 0.8 at opacity .5 over 0
    CHECK(cell(0, attr::Pan) >= 0.2 && cell(0, attr::Pan) <= 0.8);
    // Wings: fixture 0 and 3 share phase -> same Pan.
    CHECK_NEAR(cell(0, attr::Pan), cell(3, attr::Pan), 1e-9);
    // Deterministic preview.
    std::vector<double> out2(4 * na, -1);
    res.cooked.evaluateAtPhase(base, out2, 0.25);
    CHECK(out == out2);

    // Dangling references: partial cook skips, strict fails.
    Recipe bad = r;
    RecipeLine ghost;
    ghost.name = "Ghost"; ghost.kind = LineKind::PhaserPreset;
    ghost.refName = "No Such Preset"; ghost.fixtureIds = {1};
    bad.addLine(ghost);
    RecipeLine nogroup;
    nogroup.name = "NoGroup"; nogroup.kind = LineKind::Form;
    nogroup.groupName = "Missing";
    bad.addLine(nogroup);
    CookResult partial = cook(bad, ctx);
    CHECK(partial.ok && partial.cooked.lineCount() == 3);
    CHECK(fx2::hasErrors(partial.issues));
    ctx.strict = true;
    CookResult strict = cook(bad, ctx);
    CHECK(!strict.ok && strict.cooked.lineCount() == 0);
    ctx.strict = false;

    // Preset reference via fx2 pool.
    fx2::PresetPool pool = fx2::PresetPool::factory();
    CHECK(pool.size() > 0);
    Recipe pr;
    RecipeLine pl;
    pl.name = "From Preset"; pl.kind = LineKind::PhaserPreset;
    pl.refName = pool.all()[0].name; pl.fixtureIds = {7, 8};
    pr.addLine(pl);
    CookContext pctx; pctx.presets = &pool;
    CookResult pres = cook(pr, pctx);
    CHECK(pres.ok && pres.cooked.lineCount() == 1);
    CHECK(pres.cooked.fixtureIds().size() == 2);

    // Solo suppresses other lines at cook time.
    Recipe solo = makeRecipe();
    solo.lines[1].solo = true;
    CookResult sres = cook(solo, ctx);
    CHECK(sres.cooked.lineCount() == 1);
    CHECK(sres.cooked.attributes().size() == 1); // dimmer only

    // Fade/delay envelope + rate master in stateful evaluate.
    Recipe fr;
    RecipeLine fl;
    fl.name = "Fade"; fl.kind = LineKind::StaticValues;
    fl.values = {{attr::Dimmer, 1.0}};
    fl.fixtureIds = {1};
    fl.delaySec = 0.5; fl.fadeSec = 1.0; fl.fadeOutSec = 0.5;
    fr.addLine(fl);
    CookResult fres = cook(fr, CookContext{});
    CHECK(fres.ok);
    MasterBank bank;
    const int rateId = bank.addRate("R");
    std::vector<double> fb(1, 0.0), fo(1, -1);
    fres.cooked.activate();
    fres.cooked.evaluate(fb, fo, 0.25, 1.0, &bank);
    CHECK_NEAR(fo[0], 0.0, 1e-9);            // still in delay
    fres.cooked.evaluate(fb, fo, 0.75, 1.0, &bank); // elapsed 1.0 -> gain .5
    CHECK_NEAR(fo[0], 0.5, 1e-9);
    fres.cooked.evaluate(fb, fo, 1.0, 1.0, &bank);
    CHECK_NEAR(fo[0], 1.0, 1e-9);
    fres.cooked.deactivate();
    fres.cooked.evaluate(fb, fo, 0.25, 1.0, &bank); // half faded out
    CHECK_NEAR(fo[0], 0.5, 1e-9);
    fres.cooked.evaluate(fb, fo, 0.5, 1.0, &bank);
    CHECK_NEAR(fo[0], 0.0, 1e-9);
    (void)rateId;

    // Size master scales swing around centre.
    Recipe sr;
    RecipeLine sl;
    sl.name = "Sine"; sl.kind = LineKind::Form; sl.form = FormKind::SineWave;
    sl.formParams.attributeX = attr::Dimmer;
    sl.fixtureIds = {1};
    const int sizeId = bank.addSize("S");
    sl.sizeMasterId = sizeId;
    sr.addLine(sl);
    CookResult sres2 = cook(sr, CookContext{});
    std::vector<double> sb(1, 0.0), so(1, -1);
    sres2.cooked.evaluateAtPhase(sb, so, 0.5, &bank);
    CHECK_NEAR(so[0], 1.0, 1e-9); // sine peak, size 1
    bank.setSizeTarget(sizeId, 0.0, true);
    sres2.cooked.evaluateAtPhase(sb, so, 0.5, &bank);
    CHECK_NEAR(so[0], 0.5, 1e-9); // size 0 -> centre
    bank.setSizeTarget(sizeId, 1.0, true);
}

static void testAi() {
    const auto s1 = suggestForm("slow rainbow colour wash", 0.3, 90, 8);
    CHECK(s1.kind == FormKind::Rainbow && s1.confidence > 0);
    const auto s2 = suggestForm("strobe flash party", 0.9, 150, 32);
    CHECK(s2.kind == FormKind::StrobePulse);
    CHECK(s2.matricks.block[0] == 2); // large rig -> blocks
    const auto s3 = suggestForm("gentle movement", 0.2, 80, 4);
    CHECK(s3.kind == FormKind::Circle);
    fx2::TeachLog teach;
    teach.record(true); teach.record(true);
    CHECK(suggestForm("gentle", 0.2, 80, 4, &teach).confidence > s3.confidence);
    CHECK(explain(makeRecipe()).find("Move") != std::string::npos);
    CHECK(explain(Matricks{}).find("MATricks") != std::string::npos);
    // Preview stats.
    CookContext ctx;
    ctx.groups["Movers"] = {1, 2, 3, 4};
    CookResult res = cook(makeRecipe(), ctx);
    const std::size_t cells = res.cooked.fixtureIds().size() *
                              res.cooked.attributes().size();
    std::vector<double> base(cells, 0.0);
    std::vector<fx2::AttrStats> stats;
    std::vector<double> frames(8 * cells);
    CHECK(preview(res.cooked, base, 8, stats, frames));
    CHECK(stats.size() == res.cooked.attributes().size());
    for (const auto& st : stats) { if (!(st.min <= st.mean && st.mean <= st.max)) std::cerr << "stat attr " << st.attribute << " min " << st.min << " mean " << st.mean << " max " << st.max << "\n"; CHECK(st.min <= st.mean && st.mean <= st.max); }
    CHECK(!preview(res.cooked, base, 0, stats));
}

static void testPerf() {
    // 1000 fixtures x 4 attributes x 4 lines.
    Recipe r;
    std::vector<int> all(1000);
    for (int i = 0; i < 1000; ++i) all[i] = i + 1;
    auto addForm = [&](const char* name, FormKind kind, AttributeId ax, int prio) {
        RecipeLine l;
        l.name = name; l.kind = LineKind::Form; l.form = kind;
        l.formParams.attributeX = ax;
        l.fixtureIds = all; l.priority = prio;
        l.useMatricks = true;
        l.layout.columns = 40;
        l.matricks.block = {2, 2, 1};
        l.matricks.phaseTo = {0.6, 0.4, 0};
        r.addLine(l);
    };
    addForm("Move", FormKind::Circle, attr::Pan, 0);       // Pan+Tilt
    addForm("Dimmer", FormKind::Chase, attr::Dimmer, 1);   // Dimmer
    addForm("Zoom", FormKind::SineWave, attr::Zoom, 2);    // Zoom
    RecipeLine stat;
    stat.name = "Base"; stat.kind = LineKind::StaticValues;
    stat.values = {{attr::Dimmer, 0.7}, {attr::Zoom, 0.4}};
    stat.fixtureIds = all; stat.priority = 3; stat.opacity = 0.3;
    r.addLine(stat);
    CookResult res = cook(r, CookContext{});
    CHECK(res.ok && res.cooked.lineCount() == 4);
    CHECK(res.cooked.attributes().size() == 4);
    const std::size_t cells = 1000 * 4;
    std::vector<double> base(cells, 0.5), out(cells, 0.0);
    MasterBank bank;
    bank.addRate("R"); bank.addSize("S");
    res.cooked.activate();
    res.cooked.evaluate(base, out, 1.0, 1.0, &bank); // warm + open envelope
    g_allocs = 0; g_counting = true;
    for (int i = 0; i < 10; ++i) res.cooked.evaluate(base, out, 0.016, 1.0, &bank);
    g_counting = false;
    CHECK(g_allocs == 0); // allocation-free hot path
    double sink = 0;
    double bestMs = 1e30;
    for (int batch = 0; batch < 15; ++batch) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) {
            res.cooked.evaluate(base, out, 0.016, 1.0, &bank);
            sink += out[static_cast<std::size_t>(i * 37) % cells];
        }
        const auto t1 = std::chrono::steady_clock::now();
        bestMs = std::min(bestMs,
                          std::chrono::duration<double, std::milli>(t1 - t0).count() / 20);
    }
    std::cout << "fx4 perf: " << bestMs << " ms/frame (1000 fx x 4 attrs x 4 lines, "
              << "budget " << kPerfBudgetMs1000 << " ms, sink " << sink << ")\n";
    CHECK(bestMs < kPerfBudgetMs1000);
}

int main() {
    testForms();
    testCustomForm();
    testMatricks();
    testMasters();
    testRecipes();
    testAi();
    testPerf();
    std::cout << "fx4 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

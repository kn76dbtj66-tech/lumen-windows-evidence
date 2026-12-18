// Fixture depth-6 tests (lumen::fix6). Standalone build: see README.md.
#include "lumen/fix6/fix6.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::fix6;
namespace fixtures = lumen::fixtures;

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
static bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}
static bool anyContains(const std::vector<std::string>& v, const std::string& sub) {
    for (const auto& s : v)
        if (s.find(sub) != std::string::npos) return true;
    return false;
}

static fixtures::ChannelFunction fn(const std::string& type, int lo, int hi) {
    fixtures::ChannelFunction f;
    f.type = type;
    f.dmxRange = {lo, hi};
    return f;
}
static void add(fixtures::FixtureDefinition& def, fixtures::Mode& mode,
                const std::string& key, const std::string& attr,
                std::vector<fixtures::ChannelFunction> functions,
                std::optional<std::string> pixel = std::nullopt) {
    fixtures::Channel ch;
    ch.key = key;
    ch.attribute = attr;
    ch.functions = std::move(functions);
    ch.pixelKey = pixel;
    def.channels[key] = ch;
    mode.channels.push_back(key);
}

// 4-pixel RGB bar with a global dimmer: 1 + 4*3 = 13 slots.
static fixtures::FixtureDefinition pixelBar() {
    fixtures::FixtureDefinition def;
    def.manufacturer = "Acme";
    def.model = "Pixel Bar 4";
    fixtures::PixelMatrix matrix;
    matrix.pixelCount = {4, 1, 1};
    matrix.pixelKeys = {"1", "2", "3", "4"};
    matrix.pixelGroups = {{"left", {"1", "2"}}, {"right", {"3", "4"}}};
    def.matrix = matrix;
    fixtures::Mode mode;
    mode.name = "13ch";
    add(def, mode, "Dimmer", "Dimmer", {fn("Intensity", 0, 255)});
    const char* colors[3] = {"Red", "Green", "Blue"};
    const char* attrs[3] = {"ColorAdd_R", "ColorAdd_G", "ColorAdd_B"};
    for (int p = 1; p <= 4; ++p)
        for (int c = 0; c < 3; ++c) {
            auto f = fn("ColorIntensity", 0, 255);
            f.color = colors[c];
            add(def, mode, std::string(colors[c]) + " " + std::to_string(p),
                attrs[c], {f}, std::to_string(p));
        }
    def.modes.push_back(mode);
    return def;
}

// Moving spot: Dimmer Shutter Pan PanFine Tilt ColorWheel Gobo Zoom
// Maintenance Weird  (10 slots)
static fixtures::FixtureDefinition spot() {
    fixtures::FixtureDefinition def;
    def.manufacturer = "Acme";
    def.model = "Spot 200";
    fixtures::Mode mode;
    mode.name = "Standard";
    add(def, mode, "Dimmer", "Dimmer", {fn("Intensity", 0, 255)});
    auto closed = fn("ShutterStrobe", 0, 15);
    closed.shutterClosed = true;
    auto open = fn("ShutterStrobe", 16, 31);
    open.shutterOpen = true;
    auto strobe = fn("ShutterStrobe", 32, 255);
    strobe.speedStartHz = 1.0;
    strobe.speedEndHz = 10.0;
    add(def, mode, "Shutter", "Shutter", {closed, open, strobe});
    auto pan = fn("Pan", 0, 255);
    pan.angleStartDeg = -270.0;
    pan.angleEndDeg = 270.0;
    add(def, mode, "Pan", "Pan", {pan});
    add(def, mode, "Pan fine", "Pan", {fn("Pan", 0, 255)});
    def.channels["Pan fine"].fineOf = "Pan";
    def.channels["Pan"].fineChannelAliases = {"Pan fine"};
    def.channels["Pan"].resolutionBits = 16;
    add(def, mode, "Tilt", "Tilt", {fn("Tilt", 0, 255)});
    auto openSlot = fn("WheelSlot", 0, 15);
    openSlot.wheel = "Color";
    openSlot.slotNumber = 1;
    openSlot.comment = "Open";
    auto redSlot = fn("WheelSlot", 16, 31);
    redSlot.wheel = "Color";
    redSlot.slotNumber = 2;
    redSlot.color = "Red";
    add(def, mode, "Color wheel", "ColorWheel", {openSlot, redSlot});
    auto gobo = fn("WheelSlot", 0, 255);
    gobo.wheel = "Gobo";
    add(def, mode, "Gobo", "Gobo", {gobo});
    add(def, mode, "Zoom", "Zoom", {fn("Zoom", 0, 255)});
    auto maint = fn("Maintenance", 100, 149);
    maint.comment = "Reset all";
    add(def, mode, "Maintenance", "Maintenance",
        {fn("NoFunction", 0, 99), maint, fn("NoFunction", 150, 255)});
    add(def, mode, "Weird", "Generic_Weird", {fn("Weird", 0, 255)});
    def.modes.push_back(mode);
    return def;
}

// --------------------------------------------------------------- instances
static void testExpandPixels() {
    auto def = pixelBar();
    auto layout = expandInstances(def, 0);
    CHECK(layout.has_value());
    CHECK(layout->footprint == 13);
    CHECK(layout->pixelCount == 4);
    CHECK(layout->instances.size() == 5);
    CHECK(layout->instances[0].id == "main");
    CHECK(layout->instances[0].hasDimmer);
    CHECK(layout->instances[1].id == "pixel:1");
    CHECK(layout->instances[1].ordinal == 1);
    CHECK(layout->instances[1].x == 0 && layout->instances[1].y == 0);
    CHECK(layout->instances[4].x == 3);
    CHECK(layout->instances[1].firstSlot() == 2);
    CHECK(layout->instances[1].lastSlot() == 4);
    CHECK(layout->instances[4].lastSlot() == 13);
    CHECK(layout->instances[2].hasAttribute("ColorAdd_G"));
    CHECK(!layout->instances[2].hasDimmer);
    CHECK(layout->uniformPixels);
    CHECK(layout->hasGlobalDimmer);
    CHECK(!layout->pixelsHaveDimmer);
    CHECK(layout->needsVirtualDimmer);
    CHECK(layout->instance("pixel:3") != nullptr);
    CHECK(layout->instance("pixel:9") == nullptr);
    CHECK(!layout->summaryLines().empty());
    CHECK(!expandInstances(def, 7).has_value());
    CHECK(std::string(toString(InstanceKind::Pixel)) == "pixel");
}

static void testExpandSpotAndWarnings() {
    auto def = spot();
    auto layout = expandInstances(def, 0);
    CHECK(layout->pixelCount == 0);
    CHECK(layout->instances.size() == 1);
    CHECK(!layout->needsVirtualDimmer);
    const auto& main = layout->instances[0];
    CHECK(main.channels.size() == 10);
    CHECK(main.channels[3].fine);
    CHECK(main.channels[3].coarseSlot == 3); // Pan fine -> Pan slot
    CHECK(main.attributes.size() == 9);      // fine not double-counted

    // Declared pixel with no channels + undeclared pixel + unknown slot.
    auto bar = pixelBar();
    bar.matrix->pixelKeys.push_back("5");
    bar.matrix->pixelCount = {5, 1, 1};
    fixtures::Mode extra;
    extra.name = "Odd";
    extra.channels = {"Dimmer", "Red 1", std::nullopt, "Nope"};
    fixtures::Channel stray;
    stray.key = "Stray";
    stray.attribute = "ColorAdd_R";
    stray.pixelKey = "Z";
    bar.channels["Stray"] = stray;
    extra.channels.push_back("Stray");
    bar.modes.push_back(extra);
    auto odd = expandInstances(bar, 1);
    CHECK(odd->emptySlots == 1);
    CHECK(odd->unknownSlots == 1);
    CHECK(odd->pixelCount == 6); // 1..5 declared + Z
    CHECK(anyContains(odd->warnings, "no channels"));
    CHECK(anyContains(odd->warnings, "not declared"));
    CHECK(anyContains(odd->warnings, "undefined channel"));
    CHECK(!odd->uniformPixels);
    const auto* z = odd->instance("pixel:Z");
    CHECK(z && z->x == -1);
}

static void testAddressing() {
    auto layout = expandInstances(pixelBar(), 0);
    auto ok = addressInstances(*layout, 100, 2);
    CHECK(ok.valid && ok.fits);
    CHECK(ok.endAddress == 112);
    CHECK(ok.instances[0].address == 100 && ok.instances[0].universe == 2);
    CHECK(ok.instances[4].address == 110 && ok.instances[4].endAddress == 112);
    CHECK(!ok.instances[4].crossesUniverse);

    auto over = addressInstances(*layout, 505, 1);
    CHECK(over.valid && !over.fits);
    CHECK(over.endAddress == 517); // unwrapped, never silently wrapped
    CHECK(over.overflowSlots == 5);
    CHECK(over.instances[4].crossesUniverse);
    CHECK(!over.instances[0].crossesUniverse);
    CHECK(anyContains(over.warnings, "overflows"));

    auto bad = addressInstances(*layout, 0);
    CHECK(!bad.valid && !bad.fits);
    CHECK(!addressInstances(*layout, 513).valid);
    CHECK(!addressInstances(*layout, 1, 0).valid);
    CHECK(!addressInstances(*layout, 1, 1, 0).valid);
    auto exact = addressInstances(*layout, 500); // 500..512 exactly
    CHECK(exact.fits && exact.overflowSlots == 0);
}

static void testSelection() {
    auto def = pixelBar();
    auto layout = expandInstances(def, 0);
    auto sel = parseInstanceSelection(*layout, "1-3,5");
    CHECK(!sel.ok); // only 4 pixels: whole selection fails, no partial
    CHECK(sel.instanceIds.empty());
    sel = parseInstanceSelection(*layout, "1-3");
    CHECK(sel.ok && sel.instanceIds.size() == 3);
    CHECK(sel.instanceIds[0] == "pixel:1");
    sel = parseInstanceSelection(*layout, "3-1,2,main"); // reversed + dupe
    CHECK(sel.ok && sel.instanceIds.size() == 4);
    CHECK(sel.instanceIds[0] == "main"); // layout order
    sel = parseInstanceSelection(*layout, "odd");
    CHECK(sel.ok && sel.instanceIds.size() == 2);
    CHECK(sel.instanceIds[1] == "pixel:3");
    sel = parseInstanceSelection(*layout, "EVEN");
    CHECK(sel.ok && sel.instanceIds.size() == 2);
    sel = parseInstanceSelection(*layout, "all");
    CHECK(sel.ok && sel.instanceIds.size() == 5);
    sel = parseInstanceSelection(*layout, "pixels");
    CHECK(sel.ok && sel.instanceIds.size() == 4);
    CHECK(!parseInstanceSelection(*layout, "").ok);
    CHECK(!parseInstanceSelection(*layout, "1,,2").ok);
    CHECK(!parseInstanceSelection(*layout, "banana").ok);
    CHECK(!parseInstanceSelection(*layout, "0").ok);

    auto left = pixelGroupInstances(def, *layout, "left");
    CHECK(left && left->size() == 2 && (*left)[1] == "pixel:2");
    CHECK(!pixelGroupInstances(def, *layout, "middle").has_value());
    CHECK(!pixelGroupInstances(spot(), *expandInstances(spot(), 0), "left")
               .has_value());
}

static void testMatrixOrder() {
    auto row = matrixOrder({3, 2, 1}, MatrixOrder::RowMajor);
    CHECK(row.size() == 6);
    CHECK(row[0] == (std::array<int, 3>{0, 0, 0}));
    CHECK(row[3] == (std::array<int, 3>{0, 1, 0}));
    auto serp = matrixOrder({3, 2, 1}, MatrixOrder::SerpentineRows);
    CHECK(serp[3] == (std::array<int, 3>{2, 1, 0}));
    CHECK(serp[5] == (std::array<int, 3>{0, 1, 0}));
    auto col = matrixOrder({3, 2, 1}, MatrixOrder::ColumnMajor);
    CHECK(col[1] == (std::array<int, 3>{0, 1, 0}));
    CHECK(col[2] == (std::array<int, 3>{1, 0, 0}));
    auto serpCol = matrixOrder({2, 3, 1}, MatrixOrder::SerpentineColumns);
    CHECK(serpCol[3] == (std::array<int, 3>{1, 2, 0}));
    auto rev = matrixOrder({2, 1, 1}, MatrixOrder::ReverseRowMajor);
    CHECK(rev[0] == (std::array<int, 3>{1, 0, 0}));
    CHECK(matrixOrder({0, 0, 0}, MatrixOrder::RowMajor).empty());
    CHECK(matrixOrder({4, 0, 0}, MatrixOrder::RowMajor).size() == 4);
    CHECK(matrixOrder({2, 2, 2}, MatrixOrder::RowMajor).size() == 8);
    CHECK(std::string(toString(MatrixOrder::SerpentineRows)) == "serpentine-rows");
}

// -------------------------------------------------------------------- fade
static void testClassify() {
    auto def = spot();
    CHECK(classifyFade(def.channels["Dimmer"]) == FadeBehavior::Continuous);
    CHECK(classifyFade(def.channels["Pan fine"]) == FadeBehavior::Continuous);
    CHECK(classifyFade(def.channels["Shutter"]) == FadeBehavior::Stepped);
    CHECK(classifyFade(def.channels["Color wheel"]) == FadeBehavior::Snap);
    CHECK(classifyFade(def.channels["Gobo"]) == FadeBehavior::Snap);
    CHECK(classifyFade(def.channels["Maintenance"]) == FadeBehavior::NeverFade);
    CHECK(classifyFade(def.channels["Weird"]) == FadeBehavior::Snap);
    fixtures::Channel constant;
    constant.attribute = "Dimmer";
    constant.constant = true;
    CHECK(classifyFade(constant) == FadeBehavior::NeverFade);
    auto advice = fadeAdvice(def, 0);
    CHECK(advice.size() == 10);
    CHECK(advice[0].slot == 1 && !advice[0].reason.empty());
    CHECK(fadeAdvice(def, 9).empty());
    CHECK(std::string(toString(FadeBehavior::NeverFade)) == "never-fade");
}

static void testEasing() {
    CHECK(near(easingValue(Easing::Linear, 0.25), 0.25));
    CHECK(near(easingValue(Easing::EaseIn, 0.5), 0.25));
    CHECK(near(easingValue(Easing::EaseOut, 0.5), 0.75));
    CHECK(near(easingValue(Easing::EaseInOut, 0.5), 0.5));
    CHECK(near(easingValue(Easing::SCurve, 0.0), 0.0));
    CHECK(near(easingValue(Easing::SCurve, 1.0), 1.0));
    CHECK(near(easingValue(Easing::Linear, -1.0), 0.0)); // clamped
    CHECK(near(easingValue(Easing::Linear, 2.0), 1.0));
    CHECK(interpolateValue(0, 255, 0.5, Easing::Linear) == 128);
    CHECK(interpolateValue(255, 0, 0.0, Easing::Linear) == 255);
    CHECK(interpolateValue(-10, 999, 1.0, Easing::Linear) == 255);
    CHECK(std::string(toString(Easing::SCurve)) == "s-curve");
    CHECK(std::string(toString(SnapTiming::AtMiddle)) == "at-middle");
}

static void testPlanFade() {
    auto def = spot();
    // slots: Dimmer Shutter Pan PanFine Tilt ColorWheel Gobo Zoom Maint Weird
    std::vector<int> from = {0, 20, 0, 0, 128, 0, 0, 0, 0, 0};
    std::vector<int> to = {255, 20, 255, 255, 128, 24, 100, 200, 120, 50};
    FadeOptions opt;
    opt.durationMs = 1000;
    opt.fps = 10;
    auto plan = planFade(def, 0, from, to, opt);
    CHECK(plan.has_value());
    CHECK(plan->frames.size() == 11);
    CHECK(plan->frames.front().t == 0.0 && plan->frames.back().t == 1.0);
    CHECK(plan->frames.front().values[0] == 0);
    CHECK(plan->frames.back().values[0] == 255);
    CHECK(plan->frames[5].values[0] == 128); // linear midpoint
    // 16-bit pan: midpoint of 0..65535 is 32768 -> coarse 128, fine 0.
    CHECK(plan->frames[5].values[2] == 128);
    CHECK(plan->frames[5].values[3] == 0);
    CHECK(plan->frames.back().values[2] == 255);
    CHECK(plan->frames.back().values[3] == 255);
    // Snap at middle: colour wheel holds, then jumps.
    CHECK(plan->frames[4].values[5] == 0);
    CHECK(plan->frames[5].values[5] == 24);
    // Never-fade maintenance held, reported.
    CHECK(plan->frames.back().values[8] == 0);
    CHECK(contains(plan->heldSlots, 9));
    CHECK(anyContains(plan->warnings, "never-fade"));
    CHECK(plan->maxStepPerFrame >= 100); // the gobo snap
    CHECK(!plan->summaryLines().empty());

    // Snap timing variants.
    opt.snapTiming = SnapTiming::AtStart;
    auto atStart = planFade(def, 0, from, to, opt);
    CHECK(atStart->frames[0].values[5] == 24);
    opt.snapTiming = SnapTiming::AtEnd;
    auto atEnd = planFade(def, 0, from, to, opt);
    CHECK(atEnd->frames[9].values[5] == 0);
    CHECK(atEnd->frames[10].values[5] == 24);
    opt.snapTiming = SnapTiming::AtMiddle;

    // Dip to black: dimmer zero at midpoint, endpoints untouched.
    opt.dipToBlack = true;
    auto dip = planFade(def, 0, from, to, opt);
    CHECK(dip->frames[5].values[0] == 0);
    CHECK(dip->frames.front().values[0] == 0);
    CHECK(dip->frames.back().values[0] == 255);
    opt.dipToBlack = false;

    // Zero duration: single target frame, maintenance still held.
    opt.durationMs = 0;
    auto instant = planFade(def, 0, from, to, opt);
    CHECK(instant->frames.size() == 1);
    CHECK(instant->frames[0].values[0] == 255);
    CHECK(instant->frames[0].values[8] == 0);
    opt.durationMs = 1000;

    // Invalid inputs.
    CHECK(!planFade(def, 9, from, to, opt).has_value());
    CHECK(!planFade(def, 0, {1, 2}, to, opt).has_value());
    opt.fps = 0;
    CHECK(!planFade(def, 0, from, to, opt).has_value());
    opt.fps = 121;
    CHECK(!planFade(def, 0, from, to, opt).has_value());
    opt.fps = 25;
    opt.durationMs = -5;
    CHECK(!planFade(def, 0, from, to, opt).has_value());
}

static void testFadeHazardsAndStepped() {
    auto def = spot();
    // Shutter open (20) -> closed (8): stepped centres, no strobe entered.
    std::vector<int> from = {255, 20, 128, 0, 128, 0, 0, 0, 0, 0};
    std::vector<int> to = {255, 8, 128, 0, 128, 0, 0, 0, 0, 0};
    FadeOptions opt;
    opt.durationMs = 1000;
    opt.fps = 10;
    auto plan = planFade(def, 0, from, to, opt);
    CHECK(plan->hazardousSlots.empty());
    CHECK(plan->frames.front().values[1] == 20); // exact endpoints
    CHECK(plan->frames.back().values[1] == 8);
    for (std::size_t f = 1; f + 1 < plan->frames.size(); ++f) {
        const int v = plan->frames[f].values[1];
        CHECK(v == 7 || v == 23); // centres of closed/open ranges
    }
    // Closed (8) -> strobe band is an endpoint choice: not hazardous.
    to[1] = 200;
    from[1] = 8;
    plan = planFade(def, 0, from, to, opt);
    CHECK(plan->hazardousSlots.empty());
    // A continuous channel sweeping through a maintenance range: build one.
    fixtures::FixtureDefinition odd;
    odd.manufacturer = "Acme";
    odd.model = "Odd";
    fixtures::Mode mode;
    mode.name = "M";
    add(odd, mode, "Zoom", "Zoom",
        {fn("Zoom", 0, 99), fn("Maintenance", 100, 149), fn("Zoom", 150, 255)});
    odd.modes.push_back(mode);
    auto hazard = planFade(odd, 0, {0}, {255}, opt);
    CHECK(contains(hazard->hazardousSlots, 1));
    CHECK(anyContains(hazard->warnings, "maintenance/strobe"));
}

// ------------------------------------------------------------ output state
static void testOutputSpot() {
    auto def = spot();
    // Dimmer Shutter Pan PanFine Tilt ColorWheel Gobo Zoom Maint Weird
    auto lit = evaluateOutput(def, 0, {255, 20, 128, 0, 128, 0, 0, 0, 0, 0});
    CHECK(lit.has_value());
    CHECK(lit->emitting == Emitting::Yes);
    CHECK(lit->relativeBrightness && near(*lit->relativeBrightness, 1.0));
    CHECK(lit->blockers.empty());
    CHECK(lit->panPercent && near(*lit->panPercent, 50.0, 0.1));
    CHECK(lit->panDegrees && near(*lit->panDegrees, 0.0, 3.0));
    CHECK(!lit->tiltDegrees.has_value()); // undeclared: percent only
    CHECK(!lit->summaryLines().empty());

    auto dark = evaluateOutput(def, 0, {0, 20, 128, 0, 128, 0, 0, 0, 0, 0});
    CHECK(dark->emitting == Emitting::No);
    CHECK(contains(dark->blockers, std::string("dimmer-zero")));
    CHECK(dark->relativeBrightness && near(*dark->relativeBrightness, 0.0));

    auto closed = evaluateOutput(def, 0, {255, 8, 128, 0, 128, 0, 0, 0, 0, 0});
    CHECK(closed->emitting == Emitting::No);
    CHECK(contains(closed->blockers, std::string("shutter-closed")));

    auto half = evaluateOutput(def, 0, {128, 20, 0, 0, 0, 0, 0, 0, 0, 0});
    CHECK(half->relativeBrightness && near(*half->relativeBrightness, 128.0 / 255));

    // Colour wheel on red: emitting, brightness honestly unknown.
    auto wheel = evaluateOutput(def, 0, {255, 20, 128, 0, 128, 24, 0, 0, 0, 0});
    CHECK(wheel->emitting == Emitting::Yes);
    CHECK(!wheel->relativeBrightness.has_value());
    CHECK(contains(wheel->unknownFactors, std::string("color-wheel-transmission")));
    CHECK(near(wheel->knownFactorProduct, 1.0));

    // Strobe with declared speeds: Hz interpolated, duty unknown.
    auto strobe = evaluateOutput(def, 0, {255, 255, 128, 0, 128, 0, 0, 0, 0, 0});
    CHECK(strobe->strobing);
    CHECK(strobe->strobeHz && near(*strobe->strobeHz, 10.0));
    CHECK(!strobe->relativeBrightness.has_value());

    // Maintenance outranks everything.
    auto maint = evaluateOutput(def, 0, {255, 20, 128, 0, 128, 0, 0, 0, 120, 0});
    CHECK(maint->maintenanceActive);
    CHECK(maint->emitting == Emitting::No);
    CHECK(!maint->blockers.empty() && maint->blockers[0] == "maintenance-active");
    CHECK(anyContains(maint->warnings, "Reset all"));

    CHECK(!evaluateOutput(def, 9, {}).has_value());
    CHECK(!evaluateOutput(def, 0, {1, 2}).has_value());
    CHECK(std::string(toString(Emitting::Unknown)) == "unknown");

    auto delta = compareOutput(*lit, *dark);
    CHECK(delta.becameDark && !delta.becameLit);
    CHECK(delta.brightnessDelta && near(*delta.brightnessDelta, -1.0));
    CHECK(contains(delta.newBlockers, std::string("dimmer-zero")));
    auto back = compareOutput(*dark, *lit);
    CHECK(back.becameLit);
    CHECK(contains(back.clearedBlockers, std::string("dimmer-zero")));
}

static void testOutputPixelsAndCmy() {
    auto bar = pixelBar();
    std::vector<int> values(13, 0);
    values[0] = 255;          // global dimmer
    values[1] = 255;          // pixel 1 red
    auto lit = evaluateOutput(bar, 0, values);
    CHECK(lit->emitting == Emitting::Yes);
    CHECK(lit->colorRgb && (*lit->colorRgb)[0] == 255);
    CHECK(lit->relativeBrightness && near(*lit->relativeBrightness, 1.0));

    values[1] = 0; // all colour black despite dimmer up
    auto black = evaluateOutput(bar, 0, values);
    CHECK(black->emitting == Emitting::No);
    CHECK(contains(black->blockers, std::string("color-black")));

    values[0] = 0; // both blockers reported
    values[1] = 0;
    auto both = evaluateOutput(bar, 0, values);
    CHECK(both->blockers.size() == 2);

    // CMY subtractive black.
    fixtures::FixtureDefinition cmy;
    cmy.manufacturer = "Acme";
    cmy.model = "CMY";
    fixtures::Mode mode;
    mode.name = "M";
    add(cmy, mode, "Dimmer", "Dimmer", {fn("Intensity", 0, 255)});
    add(cmy, mode, "Cyan", "ColorSub_C", {fn("Cyan", 0, 255)});
    add(cmy, mode, "Magenta", "ColorSub_M", {fn("Magenta", 0, 255)});
    add(cmy, mode, "Yellow", "ColorSub_Y", {fn("Yellow", 0, 255)});
    cmy.modes.push_back(mode);
    auto sub = evaluateOutput(cmy, 0, {255, 255, 255, 255});
    CHECK(sub->emitting == Emitting::No);
    CHECK(contains(sub->blockers, std::string("subtractive-black")));
    auto subOpen = evaluateOutput(cmy, 0, {255, 0, 0, 0});
    CHECK(subOpen->emitting == Emitting::Yes);
    CHECK(!subOpen->relativeBrightness.has_value()); // transmission unknown
}

int main() {
    testExpandPixels();
    testExpandSpotAndWarnings();
    testAddressing();
    testSelection();
    testMatrixOrder();
    testClassify();
    testEasing();
    testPlanFade();
    testFadeHazardsAndStepped();
    testOutputSpot();
    testOutputPixelsAndCmy();
    std::printf("fix6: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}

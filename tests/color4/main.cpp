// LUMEN color4 tests: alpha/CSS, picker, library, rig, scope.
// Self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/color/*.cpp src/color2/*.cpp
//        src/color3/*.cpp src/color4/*.cpp tests/color4/main.cpp -o /tmp/color4_tests
#include "lumen/color4/all.hpp"

#include "lumen/color/temperature.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::color;
namespace c4 = lumen::color4;
using namespace lumen::color4;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

// ---------------------------------------------------------------- alpha
static void testAlpha() {
    const Rgba red{1, 0, 0, 0.5};
    CHECK_NEAR(flattenOver(red, Srgb{0, 0, 1}).r, 0.5, 1e-9);
    CHECK_NEAR(flattenOver(red, Srgb{0, 0, 1}).b, 0.5, 1e-9);
    CHECK(flattenOver(Rgba{1, 0, 0, 1}, Srgb{0, 0, 1}) == Srgb({1, 0, 0}));
    CHECK(flattenOver(Rgba{1, 0, 0, 0}, Srgb{0, 0, 1}) == Srgb({0, 0, 1}));
    // Checkerboard parity flips the background.
    CHECK(!(flattenOnChecker(red, 0, 0) == flattenOnChecker(red, 1, 0)));
    CHECK(flattenOnChecker(red, 0, 0) == flattenOnChecker(red, 2, 0));
    CHECK_NEAR(contrastOver(Rgba{0, 0, 0, 1}, {1, 1, 1}), 21.0, 0.1);
    CHECK_NEAR(contrastOver(Rgba{0, 0, 0, 0}, {1, 1, 1}), 1.0, 1e-9);
    // Premultiply round trip + transparent.
    const Rgba c{0.2, 0.4, 0.6, 0.25};
    const Rgba rt = unpremultiply(premultiply(c));
    CHECK_NEAR(rt.r, c.r, 1e-9); CHECK_NEAR(rt.a, c.a, 1e-9);
    CHECK(unpremultiply({0, 0, 0, 0}).isTransparent());
    // Hex forms.
    CHECK(Rgba::fromHex("#f00")->r == 1.0);
    CHECK_NEAR(Rgba::fromHex("#f008")->a, 0x88 / 255.0, 1e-9);
    CHECK(Rgba::fromHex("#FF000080")->toHex(true) == "#FF000080");
    CHECK(!Rgba::fromHex("#gg0000").has_value());
    CHECK(!Rgba::fromHex("#12345").has_value());
    CHECK(!Rgba::fromHex("red").has_value());
    CHECK(Rgba({2, -1, 0.5, 2}).clamped() == Rgba({1, 0, 0.5, 1}));
    CHECK(!Rgba({std::numeric_limits<double>::quiet_NaN(), 0, 0, 1}).isFinite());
    CHECK(withAlpha(c, 0.5).a == 0.5);
    CHECK_NEAR(scaleAlpha(c, 2).a, 0.5, 1e-9);

    // Porter-Duff identities.
    const Rgba s{1, 0, 0, 0.6}, d{0, 0, 1, 0.4};
    CHECK(composite(s, d, CompositeOp::Clear).isTransparent());
    CHECK_NEAR(composite(s, d, CompositeOp::Source).a, 0.6, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::Destination).a, 0.4, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::SourceOver).a, 0.6 + 0.4 * 0.4, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::SourceIn).a, 0.6 * 0.4, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::DestinationIn).a, 0.4 * 0.6, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::Xor).a, 0.6 * 0.6 + 0.4 * 0.4, 1e-9);
    CHECK(composite(Rgba{1, 0, 0, 1}, d, CompositeOp::SourceOver).rgb() == Srgb({1, 0, 0}));
    CHECK_NEAR(composite(s, d, CompositeOp::Plus).a, 1.0, 1e-9); // 0.6+0.4
    // Source-atop keeps destination alpha.
    CHECK_NEAR(composite(s, d, CompositeOp::SourceAtop).a, 0.4, 1e-9);
    CHECK_NEAR(composite(s, d, CompositeOp::DestinationAtop).a, 0.6, 1e-9);
    for (int i = 0; i <= static_cast<int>(CompositeOp::Plus); ++i) {
        const auto op = static_cast<CompositeOp>(i);
        CHECK(compositeOpFromName(compositeOpName(op)) == op);
        const Rgba o = composite(s, d, op);
        CHECK(o.isFinite() && o.a >= 0 && o.a <= 1);
    }
    CHECK(!compositeOpFromName("bogus").has_value());
    // Linear compositing differs from encoded for mid alphas, agrees opaque.
    CHECK(!(compositeLinear(s, d, CompositeOp::SourceOver) ==
            composite(s, d, CompositeOp::SourceOver)));
    CHECK_NEAR(compositeLinear(Rgba{1, 0, 0, 1}, d, CompositeOp::SourceOver).r, 1.0, 1e-9);
    // Stack: opaque top wins; empty stack transparent.
    CHECK(compositeStack({}).isTransparent());
    CHECK(compositeStack({{0, 0, 1, 1}, {1, 0, 0, 1}}).rgb() == Srgb({1, 0, 0}));
    CHECK_NEAR(compositeStack({{0, 0, 0, 0.5}, {1, 1, 1, 0.5}}).r, 2.0 / 3.0, 1e-9);

    // Blend modes.
    const Rgba white{1, 1, 1, 1}, black{0, 0, 0, 1}, grey{0.5, 0.5, 0.5, 1};
    CHECK(blendRgba(white, grey, BlendMode4::Multiply).rgb() == grey.rgb());
    CHECK(blendRgba(black, grey, BlendMode4::Screen).rgb() == grey.rgb());
    CHECK(blendRgba(grey, grey, BlendMode4::Difference).rgb() == black.rgb());
    CHECK(blendRgba(white, black, BlendMode4::Darken).rgb() == black.rgb());
    CHECK(blendRgba(white, black, BlendMode4::Lighten).rgb() == white.rgb());
    CHECK_NEAR(blendRgba(grey, grey, BlendMode4::HardLight).r, 0.5, 1e-9);
    CHECK_NEAR(blendRgba(grey, grey, BlendMode4::SoftLight).r, 0.5, 0.01);
    CHECK_NEAR(blendRgba(white, grey, BlendMode4::ColorDodge).r, 1.0, 1e-9);
    CHECK_NEAR(blendRgba(black, grey, BlendMode4::ColorBurn).r, 0.0, 1e-9);
    // Luminosity blend takes top's lightness, bottom's hue family.
    const Rgba lum = blendRgba(Rgba{0.8, 0.8, 0.8, 1}, Rgba{1, 0, 0, 1}, BlendMode4::Luminosity);
    CHECK(lum.r > lum.g && lum.r > 0.9);
    const Rgba col = blendRgba(Rgba{0, 0, 1, 1}, grey, BlendMode4::Color);
    CHECK(col.b > col.r);
    // Transparent top = bottom unchanged for every mode.
    for (int i = 0; i <= static_cast<int>(BlendMode4::Luminosity); ++i) {
        const auto m = static_cast<BlendMode4>(i);
        CHECK(blendMode4FromName(blendMode4Name(m)) == m);
        const Rgba o = blendRgba(Rgba{1, 0, 0, 0}, grey, m);
        CHECK_NEAR(o.r, 0.5, 1e-9);
        CHECK(blendRgba(Rgba{1, 0, 0, 0.5}, grey, m).isFinite());
    }
    // Premultiplied interpolation: transparent red -> opaque blue.
    const Rgba mid = interpolateRgba({1, 0, 0, 0}, {0, 0, 1, 1}, 0.5);
    CHECK_NEAR(mid.a, 0.5, 1e-9);
    CHECK(mid.b > 0.99 && mid.r < 0.01);
    const auto grad = gradientRgba({{0, 0, 0, 1}, {1, 1, 1, 1}}, 5);
    CHECK(grad.size() == 5);
    CHECK_NEAR(grad[2].r, 0.5, 1e-9);
    CHECK(gradientRgba({}, 5).empty());
    CHECK(gradientRgba({{1, 0, 0, 1}}, 5).size() == 1);
}

static void testCss() {
    auto near = [](std::optional<Rgba> c, double r, double g, double b, double a = 1) {
        return c && std::abs(c->r - r) < 0.02 && std::abs(c->g - g) < 0.02 &&
               std::abs(c->b - b) < 0.02 && std::abs(c->a - a) < 0.02;
    };
    CHECK(near(parseCssColor("red"), 1, 0, 0));
    CHECK(near(parseCssColor("RebeccaPurple"), 102 / 255.0, 51 / 255.0, 153 / 255.0));
    CHECK(near(parseCssColor("transparent"), 0, 0, 0, 0));
    CHECK(near(parseCssColor("#0f0"), 0, 1, 0));
    CHECK(near(parseCssColor("rgb(255, 0, 0)"), 1, 0, 0));
    CHECK(near(parseCssColor("rgb(255 0 0 / 50%)"), 1, 0, 0, 0.5));
    CHECK(near(parseCssColor("rgba(100% 0% 0% / 0.25)"), 1, 0, 0, 0.25));
    CHECK(near(parseCssColor("hsl(120 100% 50%)"), 0, 1, 0));
    CHECK(near(parseCssColor("hsl(0.5turn 100% 50%)"), 0, 1, 1));
    CHECK(near(parseCssColor("hsl(200grad, 100%, 50%)"), 0, 1, 1));
    CHECK(near(parseCssColor("hwb(240 0% 0%)"), 0, 0, 1));
    CHECK(near(parseCssColor("lab(100% 0 0)"), 1, 1, 1));
    CHECK(near(parseCssColor("lab(0% 0 0)"), 0, 0, 0));
    CHECK(near(parseCssColor("lch(100% 0 0)"), 1, 1, 1));
    CHECK(near(parseCssColor("oklab(100% 0 0)"), 1, 1, 1));
    CHECK(near(parseCssColor("oklch(0% 0 0)"), 0, 0, 0));
    CHECK(near(parseCssColor("color(srgb 1 0 0)"), 1, 0, 0));
    CHECK(near(parseCssColor("color(srgb-linear 1 0 0)"), 1, 0, 0));
    CHECK(near(parseCssColor("color(display-p3 1 1 1)"), 1, 1, 1));
    CHECK(near(parseCssColor("color(rec2020 1 1 1 / 0.5)"), 1, 1, 1, 0.5));
    CHECK(near(parseCssColor("rgb(none none none)"), 0, 0, 0));
    // Out-of-range clamps rather than failing.
    CHECK(near(parseCssColor("rgb(300 -10 0)"), 1, 0, 0));
    // Malformed input is rejected.
    for (const char* bad : {"", "bogus", "rgb(1,2)", "rgb(a b c)", "hsl()",
                            "color(bogus 1 0 0)", "#12345", "rgb(255 0 0"})
        CHECK(!parseCssColor(bad).has_value());
    CHECK(isNamedCssColor("teal"));
    CHECK(!isNamedCssColor("notacolor"));
    CHECK(namedCssColors().size() > 40);
    // Format -> parse round trips in every syntax.
    const Rgba orig{0.25, 0.5, 0.75, 0.6};
    for (CssFormat f : {CssFormat::Hex, CssFormat::HexAlpha, CssFormat::Rgb, CssFormat::Hsl,
                        CssFormat::Hwb, CssFormat::Lab, CssFormat::Lch, CssFormat::OkLab,
                        CssFormat::OkLch}) {
        const std::string text = formatCssColor(orig, f, 3);
        const auto back = parseCssColor(text);
        CHECK(back.has_value());
        if (back) {
            CHECK_NEAR(back->r, orig.r, 0.02);
            CHECK_NEAR(back->g, orig.g, 0.02);
            CHECK_NEAR(back->b, orig.b, 0.02);
            if (f != CssFormat::Hex) CHECK_NEAR(back->a, orig.a, 0.02);
        }
        CHECK(std::string(cssFormatName(f)).size() > 0);
    }
    CHECK(formatCssColor({1, 0, 0, 1}, CssFormat::Hex) == "#FF0000");
    CHECK(formatCssColor({1, 0, 0, 1}, CssFormat::Rgb).find('/') == std::string::npos);
}

// ---------------------------------------------------------------- picker
static void testPicker() {
    // Wheel round trips.
    for (double h : {0.0, 60.0, 137.0, 270.0, 359.0}) {
        const Hsv hsv{h, 0.7, 0.9};
        const Hsv back = hsvFromWheelPoint(wheelPointFromHsv(hsv), hsv.v);
        CHECK_NEAR(hueDistanceDeg(back.hDeg, h), 0, 0.01);
        CHECK_NEAR(back.s, 0.7, 1e-9);
    }
    CHECK_NEAR(hsvFromWheelPoint({2, 0}, 1).s, 1.0, 1e-9); // clamped to rim
    CHECK_NEAR(wheelHueDeg({0, 1}), 90, 1e-9);
    CHECK(inWheel({0.5, 0}));
    CHECK(!inWheel({1.1, 0}));
    CHECK(!inWheel({0.2, 0}, 0.5)); // ring inner hole
    CHECK(inWheel({0.8, 0}, 0.5));
    const Hsl hsl = hslFromWheelPoint(wheelPointFromHsl({240, 0.5, 0.4}), 0.4);
    CHECK_NEAR(hsl.hDeg, 240, 0.01);
    // SV square.
    const Hsv sv = hsvFromSvSquare({0.25, 0.75}, 120);
    CHECK_NEAR(sv.s, 0.25, 1e-9); CHECK_NEAR(sv.v, 0.25, 1e-9);
    CHECK(svSquarePoint(sv).x == 0.25 && svSquarePoint(sv).y == 0.75);
    CHECK_NEAR(slSquarePoint(hslFromSlSquare({0.3, 0.2}, 10)).y, 0.2, 1e-9);
    // Handles.
    CHECK(nearestHandle({{0, 0}, {1, 1}}, {0.9, 0.9}, 0.5) == std::optional<std::size_t>(1));
    CHECK(!nearestHandle({{0, 0}}, {5, 5}, 0.5).has_value());
    CHECK_NEAR(pointDistance({0, 0}, {3, 4}), 5, 1e-9);

    // xy diagram mapping round trip + y flip.
    const Xy d65 = whiteXy(WhitePoint::D65);
    const Xy back = diagramPointToXy(xyToDiagramPoint(d65));
    CHECK_NEAR(back.x, d65.x, 1e-9); CHECK_NEAR(back.y, d65.y, 1e-9);
    CHECK(xyToDiagramPoint({0.4, 0.9}).y < xyToDiagramPoint({0.4, 0.1}).y);
    // Spectral locus.
    CHECK(isInsideSpectralLocus(d65));
    CHECK(isInsideSpectralLocus({0.3, 0.3}));
    CHECK(!isInsideSpectralLocus({0.05, 0.95}));
    CHECK(!isInsideSpectralLocus({0.9, 0.05}));
    const Xy clamped = clampToSpectralLocus({0.9, 0.05});
    CHECK(clamped.x < 0.9);
    CHECK(clampToSpectralLocus(d65) == d65);
    CHECK(spectralLocusPolygon(81).size() >= 70);
    // Planckian curve: warm end redder than cool end.
    const auto curve = planckianCurvePoints(1800, 10000, 25);
    CHECK(curve.size() == 25);
    CHECK(curve.front().x > curve.back().x);
    // Gamut triangles.
    CHECK(gamutTrianglePoints(srgbSpace()).size() == 3);
    CHECK(xyInGamutTriangle(d65, srgbSpace()));
    CHECK(!xyInGamutTriangle({0.7, 0.25}, srgbSpace())); // beyond sRGB red
    CHECK(gamutTrianglePoints(EmitterSet::rgbw()).size() == 4);

    // Kelvin+Duv inverse round-trips through cctDuvFromXy.
    for (double k : {2700.0, 3200.0, 4000.0, 5600.0, 6500.0}) {
        for (double duv : {-0.01, 0.0, 0.008}) {
            const auto cd = cctDuvFromXy(kelvinDuvToXy(k, duv));
            CHECK_NEAR(cd.kelvin, k, k * 0.03);
            CHECK_NEAR(cd.duv, duv, 0.0025);
        }
    }
    CHECK(kelvinDuvToXy(3200, 0.01).y > kelvinDuvToXy(3200, -0.01).y); // + = greenish
    const Srgb warm = kelvinDuvToSrgb(2700, 0);
    CHECK(warm.r > warm.b);
    // Sliders.
    for (KelvinScale sc : {KelvinScale::Mired, KelvinScale::Logarithmic, KelvinScale::Linear}) {
        CHECK_NEAR(kelvinFromSlider(0, 1800, 10000, sc), 1800, 1);
        CHECK_NEAR(kelvinFromSlider(1, 1800, 10000, sc), 10000, 1);
        CHECK_NEAR(kelvinToSlider(kelvinFromSlider(0.37, 1800, 10000, sc), 1800, 10000, sc),
                   0.37, 1e-6);
        CHECK(kelvinFromSlider(0.25, 1800, 10000, sc) < kelvinFromSlider(0.75, 1800, 10000, sc));
    }
    CHECK_NEAR(duvFromSlider(0.5), 0, 1e-12);
    CHECK_NEAR(duvToSlider(duvFromSlider(0.8)), 0.8, 1e-9);
    CHECK(standardKelvins().size() >= 10);
    CHECK(snapKelvin(3250) == std::optional<double>(3200));
    CHECK(!snapKelvin(4600, 50).has_value());

    // LCh slice.
    CHECK(lchSliceMaxChroma(50, 0) > 10);
    const Lch in{55, 30, 200};
    const Lch rt = lchFromSlicePoint(slicePointFromLch(in), 55);
    CHECK_NEAR(rt.c, 30, 1.5);
    CHECK_NEAR(hueDistanceDeg(rt.hDeg, 200), 0, 0.5);
    const Lch clampedLch = clampLchToSrgbGamut({50, 300, 0});
    CHECK(clampedLch.c < 300 && clampedLch.c > 0);
    CHECK(xyzToLinearRgb(labToXyz(lchToLab(clampedLch))).inGamut(0.02));

    // Snapping.
    const std::vector<SnapTarget> targets{{"Red", {1, 0, 0}}, {"Blue", {0, 0, 1}}};
    const SnapResult snap = snapColor({0.98, 0.02, 0.02}, targets, 5);
    CHECK(snap.snapped && snap.target.name == "Red");
    CHECK(!snapColor({0, 1, 0}, targets, 2).snapped);
    CHECK(!snapColor({1, 0, 0}, {}, 5).snapped);
    CHECK_NEAR(snapHueDeg(93, 30, 4), 90, 1e-9);
    CHECK_NEAR(snapHueDeg(100, 30, 4), 100, 1e-9);
    CHECK_NEAR(snapHueDeg(358, 30, 4), 0, 1e-9);

    // Nudging wraps hue, clamps the rest, fine = tenth.
    CHECK_NEAR(nudgeHsv({358, 0.5, 0.5}, NudgeField::Hue, +1).hDeg, 3, 1e-9);
    CHECK_NEAR(nudgeHsv({0, 0.99, 0.5}, NudgeField::Saturation, +1).s, 1, 1e-9);
    CHECK_NEAR(nudgeHsv({0, 0.5, 0.5}, NudgeField::Hue, +1, true).hDeg, 0.5, 1e-9);
    CHECK_NEAR(nudgeLch({50, 20, 10}, NudgeField::Chroma, -1).c, 18, 1e-9);
    CHECK(nudgeKelvinDuv({3200, 0}, NudgeField::Kelvin, +1).kelvin > 3200);
    CHECK(nudgeKelvinDuv({3200, 0}, NudgeField::Kelvin, -1).kelvin < 3200);
    CHECK_NEAR(nudgeKelvinDuv({3200, 0}, NudgeField::Duv, +1).duv, 0.001, 1e-12);
}

// ---------------------------------------------------------------- library
static void testLibrary() {
    SwatchLibrary lib;
    CHECK(lib.empty());
    Swatch a; a.name = "Warm"; a.folder = "Looks"; a.color = {1, 0.6, 0.2};
    a.tags = {"warm", "wash"};
    const auto idA = lib.add(a);
    CHECK(idA != 0);
    CHECK(lib.add(a) == 0); // duplicate name+folder
    Swatch sameNameOtherFolder = a; sameNameOtherFolder.folder = "Other";
    CHECK(lib.add(sameNameOtherFolder) != 0);
    Swatch bad; bad.name = "  ";
    CHECK(lib.add(bad) == 0);
    Swatch badK; badK.name = "X"; badK.kelvin = 500;
    CHECK(lib.add(badK) == 0);
    CHECK(!validateSwatch(a).empty() == false);
    Swatch dupTag = a; dupTag.tags = {"x", "X"};
    CHECK(!validateSwatch(dupTag).empty());

    CHECK(lib.rename(idA, "Warm Wash"));
    CHECK(!lib.rename(idA, ""));
    CHECK(lib.findByName("warm wash", "looks").has_value());
    CHECK(lib.setFavorite(idA, true));
    CHECK(lib.addTag(idA, "hero"));
    CHECK(!lib.addTag(idA, "HERO"));
    CHECK(lib.removeTag(idA, "hero"));
    CHECK(!lib.removeTag(idA, "hero"));
    CHECK(lib.recordUse(idA) && lib.get(idA)->useCount == 1);
    CHECK(!lib.recordUse(99999));
    const auto copyId = lib.duplicate(idA);
    CHECK(copyId != 0 && lib.get(copyId)->name == "Warm Wash copy");
    const auto copy2 = lib.duplicate(idA);
    CHECK(lib.get(copy2)->name == "Warm Wash copy 2");

    // Search / filter / folders / tags.
    CHECK(lib.search("warm").size() >= 3);
    CHECK(lib.search("nonexistent-xyz").empty());
    CHECK(lib.search("").size() == lib.size());
    CHECK(lib.filter("Looks").size() >= 3);
    CHECK(lib.filter("", "wash").size() >= 3);
    CHECK(lib.filter("", "", true).size() == 3); // original + 2 copies
    CHECK(lib.folders().size() == 2);
    CHECK(lib.tags().size() == 2);
    const auto st = lib.stats();
    CHECK(st.count == lib.size() && st.favorites == 3 && st.totalUses == 1);
    CHECK(st.meanLightness > 0);
    double de = -1;
    CHECK(lib.nearest({1, 0.6, 0.2}, &de).has_value() && de < 0.01);
    CHECK(!SwatchLibrary().nearest({1, 0, 0}).has_value());

    // Sorting.
    SwatchLibrary srt;
    for (auto [name, c] : std::vector<std::pair<const char*, Srgb>>{
             {"Blue", {0, 0, 1}}, {"Red", {1, 0, 0}}, {"White", {1, 1, 1}}, {"Green", {0, 1, 0}}}) {
        Swatch s; s.name = name; s.color = c; srt.add(s);
    }
    const auto byName = SwatchLibrary::sorted(srt.all(), SwatchSort::Name);
    CHECK(byName.front().name == "Blue" && byName.back().name == "White");
    const auto byHue = SwatchLibrary::sorted(srt.all(), SwatchSort::Hue);
    CHECK(byHue.front().name == "Red");
    CHECK(byHue.back().name == "White"); // grey last
    const auto byLight = SwatchLibrary::sorted(srt.all(), SwatchSort::Lightness);
    CHECK(byLight.front().name == "White");

    // Undo/redo.
    SwatchLibrary u;
    Swatch s1; s1.name = "One"; s1.color = {1, 0, 0};
    const auto u1 = u.add(s1);
    Swatch s2; s2.name = "Two"; s2.color = {0, 1, 0};
    u.add(s2);
    CHECK(u.size() == 2 && u.canUndo());
    CHECK(u.undo() && u.size() == 1);
    CHECK(u.redo() && u.size() == 2);
    CHECK(u.remove(u1) && u.size() == 1);
    CHECK(u.undo() && u.size() == 2);
    CHECK(!SwatchLibrary().undo());

    // Dedupe keeps favourite.
    SwatchLibrary dd;
    Swatch d1; d1.name = "A"; d1.color = {1, 0, 0};
    Swatch d2; d2.name = "B"; d2.color = {0.999, 0.001, 0}; d2.favorite = true;
    Swatch d3; d3.name = "C"; d3.color = {0, 0, 1};
    dd.add(d1); dd.add(d2); dd.add(d3);
    CHECK(dd.dedupe(2.0) == 1);
    CHECK(dd.size() == 2 && dd.findByName("B").has_value());

    // Merge policies.
    SwatchLibrary m1, m2;
    Swatch ms; ms.name = "Shared"; ms.color = {1, 0, 0}; m1.add(ms);
    Swatch ms2; ms2.name = "Shared"; ms2.color = {0, 0, 1}; m2.add(ms2);
    Swatch ms3; ms3.name = "Extra"; ms3.color = {0, 1, 0}; m2.add(ms3);
    CHECK(m1.merge(m2, MergePolicy::SkipExisting) == 1);
    CHECK(m1.findByName("Shared")->color.r == 1.0);
    CHECK(m1.merge(m2, MergePolicy::RenameIncoming) == 2);
    CHECK(m1.findByName("Shared 2").has_value());
    SwatchLibrary m3; m3.add(ms);
    CHECK(m3.merge(m2, MergePolicy::ReplaceExisting) == 2);
    CHECK(m3.findByName("Shared")->color.b == 1.0);

    // Serialize round trip incl. escapes.
    SwatchLibrary ser;
    Swatch tricky; tricky.name = "Tab\tName, Jr."; tricky.folder = "Fold\\er";
    tricky.note = "line1\nline2"; tricky.color = {0.1, 0.2, 0.3};
    tricky.tags = {"a,b", "c"}; tricky.favorite = true; tricky.useCount = 7;
    ser.add(tricky);
    Swatch white; white.name = "3200K"; white.kelvin = 3200; white.color = kelvinToSrgb(3200);
    ser.add(white);
    SwatchLibrary back;
    std::vector<std::string> errors;
    CHECK(back.parse(ser.serialize(), &errors));
    CHECK(back.size() == 2);
    const auto t = back.findByName("Tab\tName, Jr.", "Fold\\er");
    CHECK(t.has_value());
    if (t) {
        CHECK(t->note == "line1\nline2");
        CHECK(t->tags.size() == 2 && t->tags[0] == "a,b");
        CHECK(t->favorite && t->useCount == 7);
        CHECK_NEAR(t->color.g, 0.2, 1e-6);
    }
    CHECK(back.findByName("3200K")->kelvin == 3200);
    // Bad input rejected, contents preserved.
    CHECK(!back.parse("nonsense", &errors) && !errors.empty());
    CHECK(back.size() == 2);
    CHECK(!back.parse("LUMEN-SWATCHES 1\nonly\tthree\tfields\n", &errors));
    // Exports.
    CHECK(ser.exportCssVariables().find("--swatch-") != std::string::npos);
    CHECK(ser.exportCssVariables().find("#1A334D") != std::string::npos ||
          ser.exportCssVariables().find('#') != std::string::npos);
    CHECK(ser.exportCsv().find("name,folder,hex") == 0);
    // Starter set.
    const SwatchLibrary starter = starterSwatchLibrary();
    CHECK(starter.size() >= 10);
    CHECK(starter.stats().kelvinWhites == 5);
    CHECK(starter.filter("Whites").size() == 5);
}

// ---------------------------------------------------------------- rig
static std::vector<RigFixture> lineRig(int n) {
    std::vector<RigFixture> rig;
    for (int i = 0; i < n; ++i) {
        RigFixture f;
        f.id = "F" + std::to_string(i + 1);
        f.x = static_cast<double>(i) - (n - 1) / 2.0;
        f.z = i % 2 ? 2.0 : -2.0;
        f.role = i % 2 ? "back" : "front";
        rig.push_back(f);
    }
    return rig;
}
static void testRig() {
    const auto rig = lineRig(9);
    RigAssignOptions opts;
    opts.palette = {{1, 0, 0}, {0, 0, 1}};
    const auto grad = assignRigColors(rig, opts); // LinearX default
    CHECK(grad.size() == 9);
    CHECK(grad.front().color.r > grad.front().color.b);
    CHECK(grad.back().color.b > grad.back().color.r);
    CHECK_NEAR(grad.front().t01, 0, 1e-9);
    CHECK_NEAR(grad.back().t01, 1, 1e-9);
    // Mirror: symmetric colours.
    opts.pattern = SpatialPattern::MirrorX;
    const auto mir = assignRigColors(rig, opts);
    CHECK(deltaE2000Srgb(mir.front().color, mir.back().color) < 0.01);
    CHECK_NEAR(mir[4].t01, 0, 1e-9); // centre
    // Radial / angular / alternating / checker / solid all produce output.
    for (SpatialPattern p : {SpatialPattern::Radial, SpatialPattern::Angular,
                             SpatialPattern::Alternating, SpatialPattern::CheckerXZ,
                             SpatialPattern::Solid, SpatialPattern::LinearAngle,
                             SpatialPattern::LinearZ}) {
        opts.pattern = p;
        const auto a = assignRigColors(rig, opts);
        CHECK(a.size() == 9);
        for (const auto& x : a) CHECK(x.color.r >= 0 && x.color.r <= 1);
        CHECK(std::string(spatialPatternName(p)).size() > 0);
    }
    opts.pattern = SpatialPattern::Solid;
    const auto solid = assignRigColors(rig, opts);
    CHECK(deltaE2000Srgb(solid[0].color, solid[8].color) < 0.01);
    // Phase + reverse + jitter determinism.
    opts.pattern = SpatialPattern::LinearX;
    opts.jitterHueDeg = 10; opts.seed = 42;
    const auto j1 = assignRigColors(rig, opts);
    const auto j2 = assignRigColors(rig, opts);
    CHECK(j1[3].color == j2[3].color);
    opts.seed = 43;
    CHECK(!(assignRigColors(rig, opts)[3].color == j1[3].color));
    opts.jitterHueDeg = 0; opts.reverse = true;
    CHECK(assignRigColors(rig, opts).front().color.b > 0.5);
    CHECK(assignRigColors({}, opts).empty());
    RigAssignOptions emptyPal; // empty palette -> white
    CHECK(assignRigColors(rig, emptyPal)[0].color == Srgb({1, 1, 1}));
    // maxIntensity caps assignment intensity.
    auto capped = rig; capped[0].maxIntensity = 0.5;
    CHECK_NEAR(assignRigColors(capped, emptyPal)[0].intensity, 0.5, 1e-9);

    // Role / zone assignment.
    const auto byRole = assignByRole(rig, {{"front", {1, 0.6, 0.2}}}, {0, 0, 1});
    CHECK(byRole[0].color.r == 1.0);      // front
    CHECK(byRole[1].color.b == 1.0);      // back -> fallback
    const auto zones = assignTwoZone(rig, 0.0, {1, 0, 0}, {0, 0, 1});
    CHECK(zones[0].color.r == 1.0 && zones[1].color.b == 1.0);

    // Uniformity.
    CHECK_NEAR(rigUniformity({{1, 0, 0}, {1, 0, 0}}).score, 1.0, 1e-9);
    CHECK(rigUniformity({{1, 0, 0}, {0, 0, 1}}).score < 0.3);
    CHECK(rigUniformity({}).score == 1.0);

    // Cross-fixture matching: identical fixtures reach a modest colour.
    const std::vector<FixtureMatchInput> same = {
        {"A", EmitterSet::rgbw()}, {"B", EmitterSet::rgbw()}};
    const auto m1 = matchColorAcrossRig(same, {0.8, 0.4, 0.2}, 0.8, 2.0);
    CHECK(m1.fixtures.size() == 2);
    CHECK(m1.withinTolerance);
    CHECK(m1.maxDeltaE <= 2.0);
    CHECK(m1.fixtures[0].drives.size() == 4);
    CHECK(m1.totalPowerWatts >= 0);
    // Mixed fixture types: saturated colour must desaturate or report honestly.
    const std::vector<FixtureMatchInput> mixed = {
        {"RGB", EmitterSet::rgb()}, {"RGBAWC", EmitterSet::rgbwac(4000)}};
    const auto m2 = matchColorAcrossRig(mixed, {0.2, 0.9, 0.9}, 1.0, 2.0);
    CHECK(m2.fixtures.size() == 2);
    CHECK(m2.uniformityScore > 0.5);
    CHECK(!m2.note.empty());
    if (m2.withinTolerance) CHECK(m2.maxDeltaE <= 2.0);
    // White matching lands near requested CCT on every fixture.
    const auto mw = matchWhiteAcrossRig(mixed, 3200, 0, 0.8, 3.0);
    CHECK(mw.fixtures.size() == 2);
    for (const auto& f : mw.fixtures) {
        const auto cd = cctDuvFromXyz(f.achieved);
        CHECK_NEAR(cd.kelvin, 3200, 500);
    }
    // Degenerate inputs.
    CHECK(matchColorAcrossRig({}, {1, 0, 0}).fixtures.empty());
    CHECK(!matchColorAcrossRig({{"X", EmitterSet{}}}, {1, 0, 0}).note.empty());
    // Equal-Y trim.
    const auto scales = equalizeIntensityScales({{0.5, 0.5, 0.5}, {1, 1, 1}, {0, 0, 0}});
    CHECK_NEAR(scales[0], 1.0, 1e-9);
    CHECK_NEAR(scales[1], 0.5, 1e-9);
    CHECK_NEAR(scales[2], 1.0, 1e-9);
    CHECK(equalizeIntensityScales({}).empty());
}

// ---------------------------------------------------------------- scope
static void testScope() {
    const PixelImage red = solidImage(8, 8, {1, 0, 0});
    CHECK(red.valid());
    CHECK(!PixelImage().valid());
    CHECK(red.at(-5, 99) == Srgb({1, 0, 0})); // clamped
    const PixelImage grad = gradientImage(11, 2, {0, 0, 0}, {1, 1, 1});
    CHECK_NEAR(grad.at(0, 0).r, 0, 1e-9);
    CHECK_NEAR(grad.at(10, 0).r, 1, 1e-9);
    CHECK_NEAR(grad.at(5, 0).r, 0.5, 1e-9);

    const auto histR = channelHistogram(red, ScopeChannel::Red, 16);
    CHECK(histR.size() == 16);
    CHECK_NEAR(histR.back(), 1.0, 1e-9);
    double sum = 0;
    for (double v : channelHistogram(grad, ScopeChannel::Luminance, 32)) sum += v;
    CHECK_NEAR(sum, 1.0, 1e-9);
    const RgbParade parade = rgbParade(red, 16);
    CHECK_NEAR(parade.g.front(), 1.0, 1e-9);
    const auto wave = waveformColumns(grad);
    CHECK(wave.size() == 11);
    CHECK(wave.front().meanLum < wave.back().meanLum);
    CHECK(waveformColumns(PixelImage()).empty());

    // Vectorscope: grey sits at centre, red is off-centre.
    const auto greyPts = vectorscopePoints(solidImage(4, 4, {0.5, 0.5, 0.5}));
    CHECK(!greyPts.empty());
    CHECK_NEAR(greyPts[0].cb, 0, 0.01);
    CHECK_NEAR(greyPts[0].cr, 0, 0.01);
    const auto redPts = vectorscopePoints(red);
    CHECK(std::hypot(redPts[0].cb, redPts[0].cr) > 0.2);
    CHECK(vectorscopePoints(solidImage(100, 100, {1, 1, 1}), 50).size() <= 50);
    const auto density = vectorscopeDensity(red, 32);
    CHECK(density.size() == 32u * 32u);
    double peak = 0;
    for (double v : density) peak = std::max(peak, v);
    CHECK_NEAR(peak, 1.0, 1e-9);

    // Skin-tone heuristic: a skin-ish colour beats saturated blue.
    CHECK(skinToneLineDistance({0.85, 0.62, 0.48}) < skinToneLineDistance({0, 0, 1}));
    CHECK(isSkinLike({0.85, 0.62, 0.48}));
    CHECK(!isSkinLike({0, 0, 1}));
    CHECK(!isSkinLike({0.5, 0.5, 0.5})); // no chroma

    // False colour bands are distinct and ordered dark->bright-ish.
    CHECK(!(falseColor(0.0) == falseColor(0.5)));
    CHECK(falseColor(1.0) == Srgb({1, 1, 1}));
    CHECK(falseColorImage(red).pixels[0] == falseColor(relativeLuminance({1, 0, 0})));
    // Zebra only on bright stripes.
    const auto zebra = zebraMask(solidImage(16, 16, {1, 1, 1}), 0.95, 8);
    std::size_t on = 0;
    for (bool b : zebra) on += b ? 1 : 0;
    CHECK(on > 0 && on < zebra.size());
    for (bool b : zebraMask(solidImage(8, 8, {0, 0, 0}))) CHECK(!b);

    // Stats.
    const auto stWhite = analyzeImageColor(solidImage(4, 4, {1, 1, 1}));
    CHECK_NEAR(stWhite.meanLuminance, 1.0, 1e-9);
    CHECK_NEAR(stWhite.whiteClipFraction, 1.0, 1e-9);
    CHECK_NEAR(stWhite.colorfulness, 0.0, 1e-9);
    const auto stGrad = analyzeImageColor(grad);
    CHECK(stGrad.p05Luminance < stGrad.p95Luminance);
    CHECK_NEAR(stGrad.average.r, 0.5, 0.01);
    CHECK(analyzeImageColor(solidImage(8, 8, {1, 0, 0})).colorfulness >
          analyzeImageColor(solidImage(8, 8, {0.5, 0.5, 0.5})).colorfulness);
    CHECK(analyzeImageColor(PixelImage()).meanLuminance == 0);

    // HDR alarms.
    CHECK_NEAR(hdrOutOfGamutFraction({{0.5, 0.5, 0.5}, {2, 0, 0}, {0, -0.1, 0}}),
               2.0 / 3.0, 1e-9);
    CHECK_NEAR(hdrAboveFraction({{1, 1, 1}, {0.1, 0.1, 0.1}}, 0.5), 0.5, 1e-9);
    CHECK(hdrOutOfGamutFraction({}) == 0);

    // Quantise / dither.
    CHECK(quantizeColor({0.5, 0.5, 0.5}, 1).r == 1.0 || quantizeColor({0.5, 0.5, 0.5}, 1).r == 0.0);
    CHECK_NEAR(quantizeColor({0.5, 0.25, 0.75}, 8).r, 128 / 255.0, 1e-9);
    const PixelImage mid = solidImage(16, 16, {0.5, 0.5, 0.5});
    const PixelImage dith = ditherOrdered(mid, 1);
    std::set<double> vals;
    double mean = 0;
    for (const Srgb& c : dith.pixels) { vals.insert(c.r); mean += c.r; }
    CHECK(vals.size() == 2); // both levels used
    CHECK_NEAR(mean / dith.pixels.size(), 0.5, 0.06);
    const PixelImage fs = ditherFloydSteinberg(mid, 1);
    double fsMean = 0;
    for (const Srgb& c : fs.pixels) { CHECK(c.r == 0.0 || c.r == 1.0); fsMean += c.r; }
    CHECK_NEAR(fsMean / fs.pixels.size(), 0.5, 0.06);
    // Palette dither only emits palette colours.
    const std::vector<Srgb> pal{{1, 0, 0}, {0, 0, 1}};
    const PixelImage pd = ditherToPalette(solidImage(8, 8, {0.6, 0.1, 0.4}), pal);
    for (const Srgb& c : pd.pixels) CHECK(c == pal[0] || c == pal[1]);
    CHECK(ditherToPalette(mid, {}).pixels == mid.pixels);
    double pde = -1;
    CHECK(nearestPaletteIndex({0.9, 0.1, 0.1}, pal, &pde) == 0 && pde > 0);
    CHECK(quantizeImage(mid, 4).valid());
}

int main() {
    testAlpha();
    testCss();
    testPicker();
    testLibrary();
    testRig();
    testScope();
    std::cout << "color4: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

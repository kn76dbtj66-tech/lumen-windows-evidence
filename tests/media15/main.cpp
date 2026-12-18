// LUMEN media15 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media15/*.cpp tests/media15/main.cpp -o /tmp/media15_tests
#include "lumen/media15/media15.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

using namespace lumen::media15;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static std::uint32_t lcg(std::uint32_t& s) { s = s * 1664525u + 1013904223u; return s; }
static double meanR(const Frame& f) {
    double s = 0;
    for (auto p : f.pixels()) s += p.r;
    return f.pixelCount() ? s / double(f.pixelCount()) : 0;
}

// ---------------------------------------------------------------- geometry
static void testGeometry() {
    std::vector<Vec2> square{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    CHECK_NEAR(polygonSignedArea(square), 100, 1e-9);
    std::vector<Vec2> rev = square;
    std::reverse(rev.begin(), rev.end());
    CHECK_NEAR(polygonSignedArea(rev), -100, 1e-9);
    CHECK_NEAR(polygonArea(rev), 100, 1e-9);
    CHECK_NEAR(polygonPerimeter(square), 40, 1e-9);
    auto cen = polygonCentroid(square);
    CHECK(cen && std::abs(cen->x - 5) < 1e-9 && std::abs(cen->y - 5) < 1e-9);
    CHECK(!polygonCentroid({{0, 0}, {1, 1}}));
    CHECK(polygonIsConvex(square));
    std::vector<Vec2> arrow{{0, 0}, {10, 0}, {10, 10}, {5, 4}, {0, 10}};
    CHECK(!polygonIsConvex(arrow));
    CHECK(pointInPolygon({5, 5}, square));
    CHECK(pointInPolygon({0, 5}, square));       // boundary counts
    CHECK(!pointInPolygon({-1, 5}, square));
    CHECK(polygonWindingNumber({5, 5}, square) == 1);
    CHECK(polygonWindingNumber({5, 5}, rev) == -1);
    CHECK(polygonWindingNumber({50, 5}, square) == 0);
    CHECK_NEAR(pointSegmentDistance({5, 3}, {0, 0}, {10, 0}), 3, 1e-9);
    CHECK_NEAR(pointSegmentDistance({-4, 3}, {0, 0}, {10, 0}), 5, 1e-9);
    auto hit = segmentIntersection({0, 0}, {10, 10}, {0, 10}, {10, 0});
    CHECK(hit && std::abs(hit->x - 5) < 1e-9 && std::abs(hit->y - 5) < 1e-9);
    CHECK(!segmentIntersection({0, 0}, {10, 0}, {0, 1}, {10, 1}));  // parallel
    CHECK(!segmentIntersection({0, 0}, {1, 1}, {5, 0}, {5, 10}));   // disjoint

    // Closest pair vs brute force on random points.
    std::uint32_t seed = 7;
    std::vector<Vec2> pts;
    for (int i = 0; i < 200; ++i)
        pts.push_back({(lcg(seed) >> 8) % 1000 / 10.0,
                       (lcg(seed) >> 8) % 1000 / 10.0});
    auto cp = closestPair(pts);
    double brute = 1e18;
    for (std::size_t i = 0; i < pts.size(); ++i)
        for (std::size_t j = i + 1; j < pts.size(); ++j)
            brute = std::min(brute, pts[i].distanceTo(pts[j]));
    CHECK(cp && std::abs(cp->distance - brute) < 1e-9);
    CHECK(!closestPair({{1, 2}}));
    auto dup = closestPair({{1, 1}, {5, 5}, {1, 1}});
    CHECK(dup && dup->distance == 0);

    // Minimum enclosing circle: right triangle -> hypotenuse diameter.
    auto mec = minimumEnclosingCircle({{0, 0}, {6, 0}, {0, 8}});
    CHECK(mec.valid);
    CHECK_NEAR(mec.radius, 5, 1e-9);
    CHECK_NEAR(mec.center.x, 3, 1e-9);
    CHECK_NEAR(mec.center.y, 4, 1e-9);
    auto mec2 = minimumEnclosingCircle(pts);
    for (auto p : pts) CHECK(p.distanceTo(mec2.center) <= mec2.radius + 1e-6);
    CHECK(!minimumEnclosingCircle({}).valid);
    auto mec1 = minimumEnclosingCircle({{3, 4}});
    CHECK(mec1.valid && mec1.radius == 0);

    // Convex layers partition the set.
    auto layers = convexLayers(pts);
    std::set<std::size_t> seen;
    for (auto& layer : layers)
        for (auto i : layer) CHECK(seen.insert(i).second);
    CHECK(seen.size() == pts.size());
    CHECK(layers.size() >= 2);
    auto knn = kNearestNeighbours({{0, 0}, {3, 0}, {1, 0}, {2, 0}}, 0, 2);
    CHECK(knn.size() == 2 && knn[0] == 2 && knn[1] == 3);
    CHECK(kNearestNeighbours(pts, 9999, 3).empty());

    // Ear clipping: concave arrow, area preserved, n-2 triangles.
    auto tris = triangulatePolygon(arrow);
    CHECK(tris.size() == arrow.size() - 2);
    double triArea = 0;
    for (auto t : tris)
        triArea += polygonArea({arrow[t.a], arrow[t.b], arrow[t.c]});
    CHECK_NEAR(triArea, polygonArea(arrow), 1e-6);
    CHECK(triangulatePolygon(rev).size() == 2);
    CHECK(triangulatePolygon({{0, 0}, {1, 1}, {2, 2}}).empty());  // degenerate

    // Delaunay: empty-circle property + hull coverage on random points.
    auto del = delaunay(pts);
    CHECK(!del.empty());
    for (auto& t : del)
        for (auto p : pts)
            CHECK(p.distanceTo(t.circumcenter) >= t.circumradius - 1e-6);
    // Square + centre: 4 triangles.
    auto delSq = delaunay({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}});
    CHECK(delSq.size() == 4);
    CHECK(delaunay({{0, 0}, {1, 1}}).empty());
    CHECK(delaunay({{0, 0}, {1, 1}, {2, 2}, {3, 3}}).empty());  // collinear
    auto cc = circumcircle({0, 0}, {6, 0}, {0, 8});
    CHECK(cc && std::abs(cc->radius - 5) < 1e-9);
    CHECK(!circumcircle({0, 0}, {1, 1}, {2, 2}));

    // Voronoi: areas tile the bounds, each site inside its own cell.
    std::vector<Vec2> sites;
    for (int i = 0; i < 12; ++i)
        sites.push_back({10.0 + (lcg(seed) >> 8) % 80,
                         10.0 + (lcg(seed) >> 8) % 80});
    auto cells = voronoiCells(sites, {0, 0, 100, 100});
    CHECK(cells.size() == sites.size());
    double areaSum = 0;
    for (auto& c : cells) {
        areaSum += c.area;
        CHECK(pointInPolygon(sites[c.site], c.polygon));
    }
    CHECK_NEAR(areaSum, 10000, 1e-4);
    auto cellsDup = voronoiCells({{10, 10}, {10, 10}, {50, 50}}, {0, 0, 100, 100});
    CHECK(cellsDup[1].polygon.empty());
    CHECK_NEAR(cellsDup[0].area + cellsDup[2].area, 10000, 1e-4);
    CHECK(voronoiCells(sites, {0, 0, 0, 0}).empty());

    Frame vor = renderVoronoi(64, 48, sites);
    CHECK(vor.valid() && vor.width() == 64);
    Frame delImg = renderDelaunay(64, 48, sites);
    CHECK(delImg.valid());
    CHECK(!renderVoronoi(0, 10, sites).valid());
}

// ---------------------------------------------------------------- raster
static void testRaster() {
    CHECK(fillRuleFromString("even-odd") == FillRule::EvenOdd);
    CHECK(lineCapFromString("square") == LineCap::Square);
    CHECK(lineJoinFromString("miter") == LineJoin::Miter);
    CHECK(!fillRuleFromString("winding"));
    CHECK(toString(GradientKind::Conic) == "conic");

    // Bezier endpoints / midpoint / tangent.
    Vec2 p0{0, 0}, p1{0, 10}, p2{10, 10}, p3{10, 0};
    CHECK(cubicBezierPoint(p0, p1, p2, p3, 0) == p0);
    CHECK(cubicBezierPoint(p0, p1, p2, p3, 1) == p3);
    auto mid = cubicBezierPoint(p0, p1, p2, p3, 0.5);
    CHECK_NEAR(mid.x, 5, 1e-9);
    CHECK_NEAR(mid.y, 7.5, 1e-9);
    auto flat = flattenCubic(p0, p1, p2, p3, 0.1);
    CHECK(flat.size() > 4 && flat.front() == p0 && flat.back() == p3);
    auto flatQ = flattenQuadratic({0, 0}, {5, 10}, {10, 0}, 0.1);
    CHECK(flatQ.size() > 2 && flatQ.back() == Vec2({10, 0}));
    auto arc = flattenArc({50, 50}, 20, 20, 0, 90, 0.25);
    CHECK(arc.size() > 4);
    CHECK_NEAR(arc.front().x, 70, 1e-9);
    CHECK_NEAR(arc.back().y, 70, 1e-9);
    CHECK_NEAR(polylineLength({{0, 0}, {3, 0}, {3, 4}}), 7, 1e-9);
    CHECK_NEAR(polylineLength({{0, 0}, {3, 0}, {3, 4}}, true), 12, 1e-9);
    auto at = pointAtArcLength({{0, 0}, {10, 0}, {10, 10}}, 15);
    CHECK(at && std::abs(at->x - 10) < 1e-9 && std::abs(at->y - 5) < 1e-9);
    auto wrapped = pointAtArcLength({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, 45, true);
    CHECK(wrapped && std::abs(wrapped->x - 5) < 1e-9 &&
          std::abs(wrapped->y - 0) < 1e-9);

    // Stroke: horizontal line covers its row, AA fringe lighter.
    Frame f(40, 20, {0, 0, 0, 255});
    StrokeStyle st;
    st.width = 3;
    st.color = {255, 255, 255, 255};
    std::size_t touched = strokePolyline(f, {{5, 10}, {35, 10}}, false, st);
    CHECK(touched > 60);
    CHECK(f.at(20, 10)->r == 255);
    CHECK(f.at(20, 0)->r == 0);
    // Butt cap stops at the endpoint; round cap extends past it.
    Frame fb(40, 20, {0, 0, 0, 255}), fr(40, 20, {0, 0, 0, 255});
    StrokeStyle butt = st; butt.cap = LineCap::Butt; butt.width = 6;
    StrokeStyle round = st; round.cap = LineCap::Round; round.width = 6;
    strokePolyline(fb, {{10, 10}, {30, 10}}, false, butt);
    strokePolyline(fr, {{10, 10}, {30, 10}}, false, round);
    CHECK(fb.at(8, 10)->r == 0);
    CHECK(fr.at(8, 10)->r > 0);
    // Dash: gaps are untouched.
    Frame fd(60, 10, {0, 0, 0, 255});
    StrokeStyle dash = st; dash.width = 2; dash.dash = {6, 6};
    strokePolyline(fd, {{2, 5}, {58, 5}}, false, dash);
    CHECK(fd.at(4, 5)->r > 200);
    CHECK(fd.at(11, 5)->r == 0);
    CHECK(fd.at(16, 5)->r > 200);
    // Invalid input leaves frame untouched.
    Frame fi(10, 10, {9, 9, 9, 255});
    CHECK(strokePolyline(fi, {{1, 1}}, false, st) == 0);
    CHECK(fi.at(5, 5)->r == 9);
    StrokeStyle bad; bad.width = -1;
    CHECK(!bad.validate().empty());

    // Fill rules: 5-point star centre is wound twice.
    std::vector<Vec2> star;
    for (int i = 0; i < 5; ++i) {
        double a = -90 + i * 144;  // pentagram order
        double rad = a * 3.14159265358979 / 180;
        star.push_back({30 + 25 * std::cos(rad), 30 + 25 * std::sin(rad)});
    }
    Frame fEven(60, 60, {0, 0, 0, 255}), fNon(60, 60, {0, 0, 0, 255});
    fillPolygon(fEven, star, {255, 255, 255, 255}, FillRule::EvenOdd);
    fillPolygon(fNon, star, {255, 255, 255, 255}, FillRule::NonZero);
    CHECK(fEven.at(30, 30)->r == 0);    // hole under even-odd
    CHECK(fNon.at(30, 30)->r == 255);   // filled under nonzero
    // Square fill area approx.
    Frame fsq(40, 40, {0, 0, 0, 255});
    fillPolygon(fsq, {{10, 10}, {30, 10}, {30, 30}, {10, 30}},
                {255, 255, 255, 255});
    CHECK_NEAR(meanR(fsq), 255.0 * 400 / 1600, 4);

    // Gradients.
    Gradient lin;
    lin.kind = GradientKind::Linear;
    lin.from = {0, 0}; lin.to = {100, 0};
    lin.stops = {{0, {0, 0, 0, 255}}, {1, {255, 255, 255, 255}}};
    CHECK(lin.sample({0, 50}).r == 0);
    CHECK(lin.sample({100, 50}).r == 255);
    CHECK(std::abs(int(lin.sample({50, 50}).r) - 128) <= 1);
    CHECK(lin.validate().empty());
    Gradient rad;
    rad.kind = GradientKind::Radial;
    rad.center = {50, 50}; rad.radius = 50;
    rad.stops = {{0, {255, 0, 0, 255}}, {1, {0, 0, 255, 255}}};
    CHECK(rad.sample({50, 50}).r == 255);
    CHECK(rad.sample({100, 50}).b == 255);
    Gradient conic;
    conic.kind = GradientKind::Conic;
    conic.center = {0, 0};
    conic.stops = {{0, {0, 0, 0, 255}}, {1, {255, 255, 255, 255}}};
    CHECK(conic.sample({10, 0}).r == 0);
    CHECK(std::abs(int(conic.sample({-10, 0}).r) - 128) <= 2);
    Gradient empty;
    CHECK(empty.sample({0, 0}) == Pixel({255, 0, 255, 255}));
    Frame fg(20, 20, {0, 0, 0, 255});
    CHECK(fillGradient(fg, lin) == 400);
    Frame fpg(40, 40, {0, 0, 0, 255});
    CHECK(fillPolygonGradient(fpg, {{5, 5}, {35, 5}, {35, 35}, {5, 35}},
                              rad) > 0);

    Frame fe(40, 40, {0, 0, 0, 255});
    fillEllipse(fe, {20, 20}, 10, 10, {255, 255, 255, 255});
    CHECK(fe.at(20, 20)->r == 255);
    CHECK(fe.at(2, 2)->r == 0);
    CHECK_NEAR(meanR(fe), 255 * 3.14159 * 100 / 1600, 6);
    Frame fring(40, 40, {0, 0, 0, 255});
    fillRing(fring, {20, 20}, 15, 10, {255, 255, 255, 255});
    CHECK(fring.at(20, 20)->r == 0);
    CHECK(fring.at(32, 20)->r == 255);
    CHECK(fillRing(fring, {20, 20}, 5, 10, {255, 255, 255, 255}) == 0);
}

// ---------------------------------------------------------------- deconvolution
static void testDeconvolution() {
    CHECK(psfKindFromString("airy") == PsfKind::Airy);
    CHECK(!psfKindFromString("box"));
    CHECK(convEdgeFromString("mirror") == ConvEdge::Mirror);
    CHECK(deconvMethodFromString("wiener") == DeconvMethod::Wiener);
    for (auto kind : {PsfKind::Gaussian, PsfKind::Disk, PsfKind::Motion,
                      PsfKind::Airy, PsfKind::Ring}) {
        Kernel k = makePsf(kind, 15, 3.0, 30);
        CHECK(k.valid() && k.w == 15);
        CHECK_NEAR(k.sum(), 1.0, 1e-9);
    }
    Kernel even = makePsf(PsfKind::Gaussian, 10, 1.5);
    CHECK(even.w == 11);  // forced odd
    Kernel g = makePsf(PsfKind::Gaussian, 9, 1.5);
    CHECK(g.at(4, 4) > g.at(5, 4) && g.at(5, 4) > g.at(8, 4));
    Kernel motion = makePsf(PsfKind::Motion, 15, 9, 0);
    CHECK(motion.at(10, 7) > motion.at(7, 10));  // horizontal streak
    Kernel motionV = makePsf(PsfKind::Motion, 15, 9, 90);
    CHECK(motionV.at(7, 10) > motionV.at(10, 7));
    Kernel airy = makePsf(PsfKind::Airy, 21, 4);
    CHECK(airy.at(10, 10) > airy.at(14, 10));  // centre > first zero
    CHECK(suggestedPsfSize(PsfKind::Gaussian, 2) == 13);
    CHECK_NEAR(g.flipped().sum(), 1.0, 1e-9);

    // Convolution: identity kernel, blur preserves mean, edge modes.
    Frame img(32, 32);
    std::uint32_t seed = 3;
    for (auto& p : img.pixels())
        p = {std::uint8_t(lcg(seed) >> 24), std::uint8_t(lcg(seed) >> 24),
             std::uint8_t(lcg(seed) >> 24), 200};
    Kernel ident{1, 1, {1.0}};
    Frame same = convolve(img, ident);
    CHECK(same.pixels() == img.pixels());
    Frame blurred = gaussianBlur(img, 1.5);
    CHECK_NEAR(meanR(blurred), meanR(img), 2.0);
    CHECK(blurred.at(0, 0)->a == 200);  // alpha untouched
    CHECK(!convolve(Frame{}, ident).valid());
    Frame flat(16, 16, {100, 100, 100, 255});
    CHECK(meanR(convolve(flat, g, ConvEdge::Zero)) < 100);   // dark border
    CHECK_NEAR(meanR(convolve(flat, g, ConvEdge::Wrap)), 100, 0.6);

    // Richardson-Lucy recovers sharpness of a blurred step + dots.
    Frame sharp(64, 64, {20, 20, 20, 255});
    for (int y = 16; y < 48; ++y)
        for (int x = 32; x < 64; ++x) sharp.set(x, y, {230, 230, 230, 255});
    Kernel psf = makePsf(PsfKind::Gaussian, 9, 1.6);
    Frame blur = convolve(sharp, psf, ConvEdge::Mirror);
    Frame rl = richardsonLucy(blur, psf, 30);
    CHECK(rl.valid());
    auto err = [](const Frame& a, const Frame& b) {
        double s = 0;
        for (std::size_t i = 0; i < a.pixelCount(); ++i)
            s += std::abs(int(a.pixels()[i].r) - b.pixels()[i].r);
        return s / double(a.pixelCount());
    };
    CHECK(err(rl, sharp) < err(blur, sharp) * 0.85);
    CHECK(blurMetric(rl) > blurMetric(blur));
    CHECK(!richardsonLucy(blur, Kernel{3, 3, std::vector<double>(9, 0)}).valid());

    // Periodic sinusoid: no border/wrap discontinuity, so both
    // deconvolvers can be judged on recovery alone. (On the block
    // above, Wiener's circular wrap ringing dominates — documented.)
    Frame sine(64, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            auto v = std::uint8_t(128 + 80 * std::sin(2 * 3.14159265358979 * x / 16));
            sine.set(x, y, {v, v, v, 255});
        }
    Frame sineBlur = convolve(sine, psf, ConvEdge::Wrap);
    Frame wi = wienerDeconvolve(sineBlur, psf, 0.01);
    CHECK(wi.valid());
    CHECK(err(wi, sine) < err(sineBlur, sine) * 0.4);
    // Over-regularization under-sharpens: worse recovery than tuned nsr.
    Frame wiReg = wienerDeconvolve(sineBlur, psf, 0.2);
    CHECK(err(wiReg, sine) > err(wi, sine));
    // Identity PSF through the FFT path is (near-)exact.
    Frame wiIdent = wienerDeconvolve(sine, Kernel{1, 1, {1.0}}, 1e-6);
    CHECK(err(wiIdent, sine) < 0.6);
    Frame rlSine = richardsonLucy(sineBlur, psf, 10);
    CHECK(err(rlSine, sine) < err(sineBlur, sine) * 0.6);

    // Blur estimation from a synthetic erf step, sigma = 2.
    std::vector<double> profile;
    for (int x = 0; x < 41; ++x)
        profile.push_back(20 + 200 * 0.5 *
                          (1 + std::erf((x - 20) / (2.0 * std::sqrt(2.0)))));
    auto sigma = estimateSigmaFromEdgeProfile(profile);
    CHECK(sigma && std::abs(*sigma - 2.0) < 0.25);
    CHECK(!estimateSigmaFromEdgeProfile(std::vector<double>(20, 100)));
    auto frameSigma = estimateFrameBlurSigma(blur);
    CHECK(frameSigma && *frameSigma > 0.8 && *frameSigma < 3.2);
    CHECK(!estimateFrameBlurSigma(flat));
    CHECK(blurMetric(sharp) > blurMetric(blur));
    CHECK(blurMetric(flat) == 0);

    DeconvPlan plan = suggestDeconvPlan(1920, 1080, 2.0);
    CHECK(plan.method == DeconvMethod::RichardsonLucy);
    CHECK(plan.psfSize == suggestedPsfSize(PsfKind::Gaussian, 2.0));
    CHECK(plan.megaOps > 0);
    DeconvPlan noisy = suggestDeconvPlan(640, 480, 0, true);
    CHECK(noisy.method == DeconvMethod::Wiener);
    CHECK(!noisy.warnings.empty());
    auto parsed = parseDeconvPlan(serializeDeconvPlan(plan));
    CHECK(parsed && parsed->method == plan.method &&
          parsed->psfSize == plan.psfSize &&
          std::abs(parsed->psfParam - plan.psfParam) < 1e-5);
    CHECK(!parseDeconvPlan("nonsense"));
}

// ---------------------------------------------------------------- keying
static void testKeying() {
    CHECK(keyModeFromString("difference") == KeyMode::Difference);
    CHECK(spillModeFromString("channel-clamp") == SpillMode::ChannelClamp);
    CHECK(!keyModeFromString("alpha"));
    KeySettings bad;
    bad.inner = 0.5; bad.outer = 0.2;
    CHECK(!bad.validate().empty());
    CHECK(bad.clamped().outer > bad.clamped().inner);

    // Green screen with a red subject block.
    Frame scene(64, 48, {10, 200, 30, 255});
    for (int y = 14; y < 34; ++y)
        for (int x = 22; x < 42; ++x) scene.set(x, y, {200, 40, 40, 255});
    auto screen = estimateScreenColor(scene);
    CHECK(screen && screen->g > 150 && screen->r < 60);
    CHECK(!estimateScreenColor(Frame{}));

    KeySettings ks;
    ks.keyColor = *screen;
    ks.inner = 0.08; ks.outer = 0.35;
    CHECK(keyDistance(*screen, ks) < 0.01);
    CHECK(keyDistance({200, 40, 40, 255}, ks) > 0.35);
    auto alpha = keyAlpha(scene, ks);
    CHECK(alpha.size() == scene.pixelCount());
    CHECK(alpha[0] < 0.05);                              // screen keyed out
    CHECK(alpha[24 * 64 + 32] > 0.95);                   // subject kept
    KeyStats stats = analyzeKey(alpha);
    CHECK_NEAR(stats.coverage, 400.0 / (64 * 48), 0.02);
    CHECK(stats.keyedFraction > 0.8);

    Frame keyed = applyKey(scene, ks);
    CHECK(keyed.at(0, 0)->a < 13);
    CHECK(keyed.at(32, 24)->a > 242);
    // Composite over blue: screen becomes blue, subject stays red.
    Frame bg(64, 48, {0, 0, 255, 255});
    Frame comp = compositeOver(keyed, bg);
    CHECK(comp.at(0, 0)->b > 240 && comp.at(0, 0)->g < 40);
    CHECK(comp.at(32, 24)->r > 180);
    CHECK(!compositeOver(keyed, Frame(10, 10)).valid());

    // Spill: green fringe pixel gets its green clamped.
    Frame fringe(4, 4, {80, 190, 70, 255});
    Frame despilled = suppressSpill(fringe, {10, 200, 30, 255},
                                    SpillMode::ChannelClamp, 1.0);
    CHECK(despilled.at(0, 0)->g <= 80);
    Frame noSpill = suppressSpill(fringe, {10, 200, 30, 255}, SpillMode::None);
    CHECK(noSpill.at(0, 0)->g == 190);
    Frame avg = suppressSpill(fringe, {10, 200, 30, 255}, SpillMode::Average, 1.0);
    CHECK(avg.at(0, 0)->g <= 75);

    // Luma key: keep bright, key dark (key colour black).
    Frame grad(32, 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 32; ++x) {
            auto v = std::uint8_t(x * 255 / 31);
            grad.set(x, y, {v, v, v, 255});
        }
    KeySettings luma;
    luma.mode = KeyMode::Luma;
    luma.keyColor = {0, 0, 0, 255};
    luma.inner = 0.1; luma.outer = 0.5;
    auto lumaAlpha = keyAlpha(grad, luma);
    CHECK(lumaAlpha[0] < 0.05);
    CHECK(lumaAlpha[31] > 0.95);
    CHECK(lumaAlpha[16] > lumaAlpha[8]);  // monotonic ramp

    // Difference key with clean plate.
    Frame plate(64, 48, {10, 200, 30, 255});
    KeySettings diff;
    diff.mode = KeyMode::Difference;
    diff.inner = 0.02; diff.outer = 0.2;
    auto diffAlpha = keyAlpha(scene, diff, &plate);
    CHECK(diffAlpha[0] < 0.05);
    CHECK(diffAlpha[24 * 64 + 32] > 0.95);
    // Without plate it degrades to chroma against keyColor (green default).
    auto diffNoPlate = keyAlpha(scene, diff, nullptr);
    CHECK(diffNoPlate[24 * 64 + 32] > 0.5);

    // Alpha refinement: choke shrinks, spread grows, feather softens,
    // gamma reshapes.
    std::vector<double> block(20 * 20, 0);
    for (int y = 5; y < 15; ++y)
        for (int x = 5; x < 15; ++x) block[y * 20 + x] = 1;
    auto choked = refineAlpha(block, 20, 20, 2, 0, 1);
    CHECK(choked[5 * 20 + 5] == 0);
    CHECK(choked[10 * 20 + 10] == 1);
    auto spread = refineAlpha(block, 20, 20, -2, 0, 1);
    CHECK(spread[3 * 20 + 3] == 1);
    auto feathered = refineAlpha(block, 20, 20, 0, 2, 1);
    CHECK(feathered[5 * 20 + 10] > 0.05 && feathered[5 * 20 + 10] < 0.95);
    auto gammaUp = refineAlpha(std::vector<double>(4, 0.25), 2, 2, 0, 0, 2);
    CHECK_NEAR(gammaUp[0], 0.0625, 1e-9);
    CHECK(refineAlpha(block, 3, 3, 0, 0, 1).empty());

    // Garbage matte keeps only the polygon interior.
    std::vector<double> ones(20 * 20, 1);
    auto gm = applyGarbageMatte(ones, 20, 20,
                                {{5, 5}, {15, 5}, {15, 15}, {5, 15}});
    CHECK(gm[10 * 20 + 10] == 1);
    CHECK(gm[0] == 0);
    auto gmSoft = applyGarbageMatte(ones, 20, 20,
                                    {{5, 5}, {15, 5}, {15, 15}, {5, 15}}, 2);
    CHECK(gmSoft[5 * 20 + 10] > 0.05 && gmSoft[5 * 20 + 10] < 0.95);

    // Invert keeps the screen instead.
    KeySettings inv = ks;
    inv.invert = true;
    auto invAlpha = keyAlpha(scene, inv);
    CHECK(invAlpha[0] > 0.95);
    CHECK(invAlpha[24 * 64 + 32] < 0.05);

    KeyPlan plan = suggestKeyPlan(scene);
    CHECK(plan.estimatedScreen.g > 150);
    CHECK(plan.screenUniformity > 0.8);
    CHECK_NEAR(plan.predicted.coverage, 400.0 / (64 * 48), 0.03);
    auto parsed = parseKeyPlan(serializeKeyPlan(plan));
    CHECK(parsed && parsed->settings.mode == plan.settings.mode &&
          std::abs(parsed->settings.inner - plan.settings.inner) < 1e-5 &&
          parsed->estimatedScreen == plan.estimatedScreen);
    CHECK(!parseKeyPlan("media15-key mode=bogus spill=none"));
    CHECK(!parseKeyPlan("hello"));
}

int main() {
    testGeometry();
    testRaster();
    testDeconvolution();
    testKeying();
    std::cout << "media15: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

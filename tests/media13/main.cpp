// LUMEN media13 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media13/*.cpp tests/media13/main.cpp -o /tmp/media13_tests
#include "lumen/media13/media13.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>

using namespace lumen::media13;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Frame gray(int w, int h, int v) {
    return Frame(w, h, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
}
static std::uint32_t lcg(std::uint32_t& s) { s = s * 1664525u + 1013904223u; return s; }
static int whiteCount(const Frame& f) {
    int n = 0;
    for (auto p : f.pixels()) n += p.r > 127;
    return n;
}

// ---------------------------------------------------------------- edges
static void testEdges() {
    CHECK(gradientOperatorFromString("scharr") == GradientOperator::Scharr);
    CHECK(!gradientOperatorFromString("canny"));
    CHECK(toString(GradientOperator::Roberts) == "roberts");

    // Ramp: gx equals the slope for normalised operators.
    Frame ramp(64, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) {
            auto v = std::uint8_t(x * 4);
            ramp.set(x, y, {v, v, v, 255});
        }
    for (auto op : {GradientOperator::Sobel, GradientOperator::Scharr,
                    GradientOperator::Prewitt}) {
        auto g = computeGradient(ramp, op);
        CHECK(g.valid());
        CHECK_NEAR(g.gx[16 * 64 + 32], 4.0, 0.01);
        CHECK_NEAR(g.gy[16 * 64 + 32], 0.0, 0.01);
        CHECK_NEAR(g.orientationDeg[16 * 64 + 32], 0.0, 0.01);
    }
    auto gr = computeGradient(ramp, GradientOperator::Roberts);
    CHECK_NEAR(gr.gx[16 * 64 + 32], 4.0, 0.01);
    CHECK(!computeGradient(Frame{}).valid());
    CHECK(magnitudeToFrame(computeGradient(ramp)).valid());
    CHECK(orientationToFrame(computeGradient(ramp)).valid());

    // Vertical step: magnitude peaks at the boundary, orientation ~0.
    Frame step = gray(64, 64, 0);
    step.fillRect({32, 0, 32, 64}, {255, 255, 255, 255});
    auto gs = computeGradient(step, GradientOperator::Sobel, 1.0);
    CHECK(gs.magnitudeAt(32, 32) > 60);
    CHECK(gs.magnitudeAt(8, 32) < 1);
    CHECK_NEAR(gs.orientationDeg[32 * 64 + 32], 0.0, 2.0);
    CHECK(gs.edgeDensity(10) > 0.01 && gs.edgeDensity(10) < 0.2);
    CHECK(gs.magnitudePercentile(0.5) < gs.magnitudePercentile(0.99));

    // Canny on a rectangle: thin closed border, empty interior/exterior.
    Frame rect = gray(96, 96, 0);
    rect.fillRect({24, 24, 48, 48}, {255, 255, 255, 255});
    Frame edges = canny(rect, 10, 30, 1.0);
    CHECK(edges.valid());
    int edgePx = whiteCount(edges);
    CHECK(edgePx > 150 && edgePx < 320); // perimeter 192, thinned
    CHECK(edges.at(48, 48)->r == 0);
    CHECK(edges.at(4, 4)->r == 0);
    bool nearTop = false;
    for (int y = 21; y <= 27; ++y) nearTop |= edges.at(48, y)->r > 127;
    CHECK(nearTop);
    CHECK(!canny(Frame{}, 1, 2).valid());

    // Hysteresis: weak chain connected to strong survives, isolated dies.
    std::vector<double> mag(20 * 20, 0);
    mag[10 * 20 + 2] = 100;                       // strong seed
    for (int x = 3; x < 15; ++x) mag[10 * 20 + x] = 20; // weak chain
    mag[2 * 20 + 18] = 20;                       // isolated weak
    Frame hyst = hysteresisThreshold(mag, 20, 20, 10, 50);
    CHECK(hyst.at(14, 10)->r == 255);
    CHECK(hyst.at(18, 2)->r == 0);
    CHECK(!hysteresisThreshold(mag, 20, 21, 10, 50).valid());

    // Second derivatives: impulse + zero crossings around a disc.
    Frame impulse = gray(32, 32, 0);
    impulse.set(16, 16, {255, 255, 255, 255});
    auto lap = laplacianResponse(impulse);
    CHECK(lap[16 * 32 + 16] < -900);
    CHECK(lap[16 * 32 + 17] > 200);
    Frame disc = gray(96, 96, 0);
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x)
            if (std::hypot(x - 48, y - 48) <= 30)
                disc.set(x, y, {255, 255, 255, 255});
    for (auto resp : {logResponse(disc, 1.4), dogResponse(disc, 1.0, 1.6)}) {
        Frame zc = zeroCrossings(resp, 96, 96, 1.0);
        int n = whiteCount(zc);
        CHECK(n > 100 && n < 400);
        bool allNearRim = true;
        for (int y = 0; y < 96; ++y)
            for (int x = 0; x < 96; ++x)
                if (zc.at(x, y)->r > 127 &&
                    std::abs(std::hypot(x - 48, y - 48) - 30) > 4)
                    allNearRim = false;
        CHECK(allNearRim);
    }

    // Contours: two rectangles, largest first.
    Frame two = gray(120, 80, 0);
    two.fillRect({10, 10, 40, 30}, {255, 255, 255, 255});
    two.fillRect({70, 20, 20, 20}, {255, 255, 255, 255});
    auto contours = traceContours(two);
    CHECK(contours.size() == 2);
    CHECK_NEAR(contours[0].area, 39.0 * 29.0, 1.0);
    CHECK_NEAR(contours[0].centroid.x, 29.5, 0.6);
    CHECK_NEAR(contours[0].centroid.y, 24.5, 0.6);
    CHECK(contours[0].bbox.w == 40 && contours[0].bbox.h == 30);
    auto approx = approximatePolygon(contours[0].points, 2.0, true);
    CHECK(approx.size() == 4);
    CHECK_NEAR(std::abs(polygonArea(approx)), 39.0 * 29.0, 2.0);
    // Square circularity ~ pi/4; disc contour is rounder.
    CHECK_NEAR(contours[1].circularity, 3.14159 / 4, 0.03);
    auto discContours = traceContours(disc);
    CHECK(discContours.size() == 1);
    CHECK(discContours[0].circularity > 0.85);
    CHECK(approximatePolygon(discContours[0].points, 1.5, true).size() >= 8);
    CHECK(traceContours(gray(16, 16, 0)).empty());

    // Hull / min-area rect / Hu.
    std::vector<PointD> pts = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}, {3, 7}};
    auto hull = convexHull(pts);
    CHECK(hull.size() == 4);
    CHECK_NEAR(std::abs(polygonArea(hull)), 100.0, 0.01);
    double ang = 30 * 3.14159265 / 180;
    std::vector<PointD> rot;
    for (auto [lx, ly] : std::vector<std::pair<double, double>>{
             {-20, -5}, {20, -5}, {20, 5}, {-20, 5}, {0, 0}})
        rot.push_back({50 + lx * std::cos(ang) - ly * std::sin(ang),
                       50 + lx * std::sin(ang) + ly * std::cos(ang)});
    auto rr = minAreaRect(rot);
    CHECK_NEAR(rr.area(), 400.0, 2.0);
    CHECK_NEAR(std::abs(rr.angleDeg), 30.0, 1.0);
    CHECK(rr.corners().size() == 4);
    Frame sq1 = gray(80, 80, 0);
    sq1.fillRect({10, 10, 20, 20}, {255, 255, 255, 255});
    Frame sq2 = gray(80, 80, 0);
    sq2.fillRect({40, 30, 40, 40}, {255, 255, 255, 255}); // scaled + moved
    Frame bar = gray(80, 80, 0);
    bar.fillRect({10, 35, 60, 8}, {255, 255, 255, 255});
    auto hu1 = huMoments(sq1), hu2 = huMoments(sq2), huBar = huMoments(bar);
    CHECK(hu1.valid && hu1.area == 400);
    CHECK(huDistance(hu1, hu2) < 0.2);
    CHECK(huDistance(hu1, huBar) > huDistance(hu1, hu2) + 0.3);
    CHECK(!huMoments(gray(8, 8, 0)).valid);

    // Hough: diagonal + horizontal lines.
    Frame lines = gray(96, 96, 0);
    for (int i = 8; i < 88; ++i) lines.set(i, i, {255, 255, 255, 255});
    lines.fillRect({8, 20, 80, 1}, {255, 255, 255, 255});
    auto found = houghLines(lines, 40, 8);
    CHECK(found.size() >= 2);
    bool hasDiag = false, hasHoriz = false;
    for (auto& l : found) {
        if (std::abs(l.thetaDeg - 135) <= 2 && std::abs(l.rho) <= 2) hasDiag = true;
        if (std::abs(l.thetaDeg - 90) <= 2 && std::abs(l.rho - 20) <= 2) hasHoriz = true;
    }
    CHECK(hasDiag);
    CHECK(hasHoriz);
    auto segments = lineSegments(lines, found, 30, 4);
    CHECK(!segments.empty());
    CHECK(segments[0].length > 60);
    CHECK(drawSegments(lines, segments).valid());
    CHECK(drawContours(two, contours).checksum() != two.checksum());
    CHECK(houghLines(gray(16, 16, 0), 10).empty());

    auto plan = suggestEdgePlan(rect);
    CHECK(plan.suggestedHigh > plan.suggestedLow);
    CHECK(plan.suggestedLow > 0);
    CHECK(plan.confidence01 > 0 && plan.confidence01 <= 1);
    auto parsed = EdgePlan::parse(plan.serialize());
    CHECK(parsed.has_value());
    CHECK_NEAR(parsed->suggestedHigh, plan.suggestedHigh, 1e-3);
    CHECK(!EdgePlan::parse("junk"));
}

// ------------------------------------------------------------- superpixel
static void testSuperpixel() {
    Frame bimodal = gray(64, 64, 40);
    bimodal.fillRect({32, 0, 32, 64}, {200, 200, 200, 255});
    int t = otsuThreshold(bimodal);
    CHECK(t >= 40 && t < 200);
    CHECK(whiteCount(thresholdFrame(bimodal, t)) == 32 * 64);
    CHECK(whiteCount(thresholdFrame(bimodal, t, true)) == 32 * 64);

    Frame tri = gray(90, 40, 30);
    tri.fillRect({30, 0, 30, 40}, {120, 120, 120, 255});
    tri.fillRect({60, 0, 30, 40}, {220, 220, 220, 255});
    auto multi = otsuMultiThreshold(tri, 3);
    CHECK(multi.size() == 2);
    CHECK(multi[0] >= 30 && multi[0] < 120);
    CHECK(multi[1] >= 120 && multi[1] < 220);
    CHECK(otsuMultiThreshold(tri, 2).size() == 1);
    CHECK(otsuMultiThreshold(tri, 5).empty());
    Frame quant = quantizeByThresholds(tri, multi);
    std::set<int> levels;
    for (auto p : quant.pixels()) levels.insert(p.r);
    CHECK(levels.size() == 3);

    // Adaptive threshold under an illumination ramp with dark marks.
    Frame rampBg(128, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 128; ++x) {
            auto v = std::uint8_t(90 + x); // 90..217
            rampBg.set(x, y, {v, v, v, 255});
        }
    rampBg.fillRect({16, 28, 8, 8}, {30, 30, 30, 255});
    rampBg.fillRect({104, 28, 8, 8}, {120, 120, 120, 255});
    for (auto method : {AdaptiveMethod::Mean, AdaptiveMethod::Gaussian}) {
        Frame mask = adaptiveThreshold(rampBg, 12, 10, method);
        CHECK(mask.at(20, 32)->r == 0);   // dark mark found on the left
        CHECK(mask.at(108, 32)->r == 0);  // ...and on the bright right
        CHECK(whiteCount(mask) > 128 * 64 * 0.85);
    }
    CHECK(adaptiveMethodFromString("gaussian") == AdaptiveMethod::Gaussian);
    CHECK(!adaptiveMethodFromString("median"));

    // SLIC on a red/blue split.
    Frame split(96, 64, {220, 40, 40, 255});
    split.fillRect({48, 0, 48, 64}, {40, 40, 220, 255});
    SuperpixelOptions opt{24, 10, 10, true};
    CHECK(SuperpixelOptions::parse(opt.serialize()) == opt);
    auto labels = slicSuperpixels(split, opt);
    CHECK(labels.valid());
    CHECK(labels.count >= 12 && labels.count <= 40);
    auto areas = labels.areas();
    CHECK(std::accumulate(areas.begin(), areas.end(), 0) == 96 * 64);
    Frame mean = renderMeanColor(split, labels);
    CHECK(mean.at(6, 32)->r > 180 && mean.at(6, 32)->b < 90);
    CHECK(mean.at(90, 32)->b > 180 && mean.at(90, 32)->r < 90);
    CHECK(renderBoundaries(split, labels).valid());
    CHECK(renderLabels(labels).valid());
    auto stats = regionStats(split, labels);
    CHECK(int(stats.size()) == labels.count);
    int areaSum = 0;
    for (auto& s : stats) areaSum += s.area;
    CHECK(areaSum == 96 * 64);
    auto adjacency = regionAdjacency(split, labels);
    CHECK(!adjacency.empty());
    CHECK(std::is_sorted(adjacency.begin(), adjacency.end(),
                         [](const RegionEdge& a, const RegionEdge& b) {
                             return a.colorDistance < b.colorDistance;
                         }));
    // Merging: identical-colour regions collapse to the two halves at 0,
    // everything merges under a huge threshold.
    CHECK(mergeRegions(split, labels, 0).count == 2);
    CHECK(mergeRegions(split, labels, 1000).count == 1);
    CHECK(!slicSuperpixels(Frame{}).valid());

    // Connectivity enforcement on a hand-made split label.
    LabelMap hand;
    hand.width = 10; hand.height = 10; hand.count = 2;
    hand.labels.assign(100, 1);
    hand.labels[0] = 0;
    hand.labels[99] = 0; // same label, disconnected speck
    auto fixed = enforceLabelConnectivity(hand, 1);
    CHECK(fixed.count == 3);
    auto absorbed = enforceLabelConnectivity(hand, 5);
    CHECK(absorbed.count == 1);

    // Flood fill.
    Frame blob = gray(64, 64, 200);
    blob.fillRect({20, 20, 24, 24}, {50, 50, 50, 255});
    Frame mask = floodFillMask(blob, 32, 32, 10);
    CHECK(whiteCount(mask) == 24 * 24);
    CHECK(whiteCount(floodFillMask(blob, 2, 2, 10)) == 64 * 64 - 24 * 24);
    CHECK(!floodFillMask(blob, -1, 0).valid());
    Frame replaced = floodFillReplace(blob, 32, 32, {255, 0, 0, 255}, 10);
    CHECK(replaced.at(32, 32)->r == 255 && replaced.at(2, 2)->r == 200);

    // Mask scoring with known overlap.
    Frame pred = gray(10, 10, 0);
    pred.fillRect({0, 0, 5, 10}, {255, 255, 255, 255});
    Frame truth = gray(10, 10, 0);
    truth.fillRect({3, 0, 5, 10}, {255, 255, 255, 255});
    auto score = scoreMask(pred, truth);
    CHECK(score.valid);
    CHECK(score.truePos == 20 && score.falsePos == 30 && score.falseNeg == 30);
    CHECK_NEAR(score.iou, 20.0 / 80.0, 1e-9);
    CHECK_NEAR(score.dice, 40.0 / 100.0, 1e-9);
    CHECK(!scoreMask(pred, gray(8, 8, 0)).valid);

    auto plan = suggestSuperpixelPlan(split, 256);
    CHECK(plan.suggestedCount >= 12);
    CHECK(plan.meanRegionAreaPx > 0);
    CHECK(SuperpixelPlan::parse(plan.serialize()).has_value());
    CHECK(!SuperpixelPlan::parse("nope"));
}

// ------------------------------------------------------------ compression
static void testCompression() {
    Bytes uniform(256);
    std::iota(uniform.begin(), uniform.end(), 0);
    CHECK_NEAR(entropyBitsPerSymbol(uniform), 8.0, 1e-9);
    CHECK(entropyBitsPerSymbol(Bytes(100, 7)) == 0);
    CHECK(entropyBitsPerSymbol({}) == 0);
    CHECK(entropyCodedBytes(uniform) == 256);

    // PackBits round-trips: runs, literals, random-ish, empty.
    std::uint32_t seed = 42;
    Bytes noisy(5000);
    for (auto& b : noisy) b = std::uint8_t(lcg(seed) >> 24);
    Bytes runs;
    for (int i = 0; i < 50; ++i) runs.insert(runs.end(), 37, std::uint8_t(i));
    for (auto& data : {noisy, runs, uniform, Bytes{}, Bytes{1}, Bytes(300, 9)}) {
        auto decoded = packBitsDecode(packBitsEncode(data));
        CHECK(decoded.has_value() && *decoded == data);
    }
    CHECK(packBitsEncode(runs).size() < runs.size() / 4);
    CHECK(!packBitsDecode(Bytes{200}));          // repeat with no byte
    CHECK(!packBitsDecode(Bytes{10, 1, 2}));     // truncated literals
    CHECK(packBitsDecode(Bytes{128, 0, 65}) == Bytes{65}); // no-op header

    Bytes deltaData = noisy;
    CHECK(deltaDecode(deltaEncode(deltaData, 3), 3) == deltaData);
    CHECK(deltaDecode(deltaEncode(deltaData), 1) == deltaData);

    // Huffman on skewed data.
    Bytes skewed;
    for (int i = 0; i < 1000; ++i) skewed.push_back('a');
    for (int i = 0; i < 300; ++i) skewed.push_back('b');
    for (int i = 0; i < 50; ++i) skewed.push_back('c');
    for (int i = 0; i < 10; ++i) skewed.push_back('d');
    auto code = buildHuffman(skewed);
    CHECK(code.valid() && code.symbolsUsed == 4);
    CHECK(code.lengths['a'] == 1);
    CHECK_NEAR(code.kraftSum(), 1.0, 1e-12);
    auto stream = huffmanEncode(skewed, code);
    CHECK(stream.bytes.size() < skewed.size() / 3);
    auto decoded = huffmanDecode(stream, code, skewed.size());
    CHECK(decoded.has_value() && *decoded == skewed);
    auto code2 = huffmanLengthsFromString(huffmanLengthsToString(code));
    CHECK(code2.has_value() && *code2 == code);
    CHECK(!huffmanLengthsFromString("300:2"));
    CHECK(!huffmanLengthsFromString("1:1,2:1,3:1")); // over-subscribed
    BitStream truncated{Bytes{0xff}, 8};
    CHECK(!huffmanDecode(truncated, code, 100000));
    // Single symbol + empty.
    auto single = buildHuffman(Bytes(50, 7));
    CHECK(single.lengths[7] == 1);
    auto singleStream = huffmanEncode(Bytes(50, 7), single);
    CHECK(huffmanDecode(singleStream, single, 50) == Bytes(50, 7));
    CHECK(!buildHuffman({}).valid());
    // Length limit under Fibonacci frequencies (deep natural tree).
    Bytes fib;
    int f1 = 1, f2 = 1;
    for (int s = 0; s < 14; ++s) {
        fib.insert(fib.end(), f1, std::uint8_t(s));
        int next = f1 + f2; f1 = f2; f2 = next;
    }
    auto limited = buildHuffman(fib, 6);
    CHECK(limited.maxLength <= 6);
    CHECK_NEAR(limited.kraftSum(), 1.0, 1e-12);
    auto fibStream = huffmanEncode(fib, limited);
    CHECK(huffmanDecode(fibStream, limited, fib.size()) == fib);

    // Predictive filters.
    CHECK(paethPredictor(10, 20, 5) == 20);
    CHECK(paethPredictor(100, 50, 60) == 100);
    Frame gradient(64, 48);
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x)
            gradient.set(x, y, {std::uint8_t(x * 3), std::uint8_t(y * 4),
                                std::uint8_t((x + y) * 2), 255});
    for (int fi = 0; fi < 5; ++fi) {
        auto img = filterImage(gradient, fi, 3);
        CHECK(img.valid());
        auto back = unfilterImage(img);
        CHECK(back.has_value() && back->checksum() == gradient.checksum());
    }
    auto autoImg = filterImage(gradient, -1, 3);
    CHECK(autoImg.entropy() < entropyBitsPerSymbol(frameRgbBytes(gradient)) - 1);
    CHECK(unfilterImage(autoImg)->checksum() == gradient.checksum());
    Frame grayFrameImg = gray(32, 32, 0);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            auto v = std::uint8_t((x * 5 + y * 3) % 256);
            grayFrameImg.set(x, y, {v, v, v, 255});
        }
    auto mono = filterImage(grayFrameImg, -1, 1);
    CHECK(unfilterImage(mono)->checksum() == grayFrameImg.checksum());
    CHECK(rowFilterFromString("paeth") == RowFilter::Paeth);
    CHECK(!unfilterImage(FilteredImage{}));

    // LZ77.
    Bytes text;
    const char* phrase = "lumen photon beam prism ";
    for (int i = 0; i < 200; ++i)
        text.insert(text.end(), phrase, phrase + 24);
    auto tokens = lzCompress(text);
    CHECK(lzDecompress(tokens) == text);
    auto packed = lzTokensToBytes(tokens);
    CHECK(packed.size() < text.size() / 4);
    auto unpacked = lzTokensFromBytes(packed);
    CHECK(unpacked.has_value() && *unpacked == tokens);
    CHECK(lzDecompress(noisy.size() ? lzCompress(noisy) : tokens) == noisy);
    CHECK(!lzDecompress({LzToken{true, 0, 5, 10}})); // offset before start
    CHECK(!lzTokensFromBytes(Bytes{9, 1}));
    CHECK(!lzTokensFromBytes(Bytes{1, 5}));
    CHECK(lzCompress({}).empty());

    auto plan = suggestCompressionPlan(gradient);
    CHECK(plan.rawBytes == 64u * 48u * 3u);
    CHECK(plan.suggested != CompressionMethod::Raw);
    CHECK(plan.ratio01 < 0.6);
    CHECK(plan.filteredEntropyBits < plan.entropyBits);
    auto parsed = CompressionPlan::parse(plan.serialize());
    CHECK(parsed.has_value() && parsed->suggested == plan.suggested);
    CHECK(compressionMethodFromString("lz77") == CompressionMethod::Lz77);
    CHECK(!CompressionPlan::parse("junk"));
}

// ---------------------------------------------------------------- markers
static void testMarkers() {
    for (int id : {0, 1, 7, 42, 127, 200, 255})
        CHECK(markerCodewordValid(markerCodeword(id)));
    // Flipping any single payload bit breaks corners or CRC.
    int invalidCount = 0;
    for (int bit = 0; bit < 16; ++bit)
        if (!markerCodewordValid(std::uint16_t(markerCodeword(42) ^ (1u << bit))))
            invalidCount++;
    CHECK(invalidCount == 16);
    CHECK(markerDistance(42, 42) == 0);
    CHECK(markerDictionaryMinDistance() >= 2);
    auto selected = selectMarkerIds(5, 8);
    CHECK(selected.size() == 8);
    for (std::size_t i = 0; i < selected.size(); ++i)
        for (std::size_t j = i + 1; j < selected.size(); ++j)
            CHECK(markerDistance(selected[i], selected[j]) >= 5);

    // Axis-aligned detection at several ids / sizes.
    for (int id : {0, 3, 42, 137, 255}) {
        Frame marker = renderMarker(id, 14, 2);
        auto detections = detectMarkers(marker);
        CHECK(detections.size() == 1);
        if (detections.size() == 1) {
            CHECK(detections[0].id == id);
            CHECK(detections[0].errorBits == 0);
            CHECK_NEAR(detections[0].sizePx, 6 * 14, 3);
            CHECK_NEAR(detections[0].rotationDeg, 0, 2);
        }
    }
    // Rotated marker: orientation recovered.
    Frame rotated = renderMarker(99, 14, 2).rotated90(true);
    auto rotDet = detectMarkers(rotated);
    CHECK(rotDet.size() == 1 && rotDet[0].id == 99);
    if (rotDet.size() == 1) CHECK_NEAR(std::abs(rotDet[0].rotationDeg), 90, 3);
    // Two markers on one canvas.
    Frame canvas = gray(320, 200, 255);
    canvas.blit(renderMarker(10, 12, 1), {10, 20, 96, 96});
    canvas.blit(renderMarker(77, 12, 1), {200, 60, 96, 96});
    auto two = detectMarkers(canvas);
    CHECK(two.size() == 2);
    if (two.size() == 2) CHECK(two[0].id == 10 && two[1].id == 77);
    CHECK(drawDetections(canvas, two).valid());
    // Blank / noise frames detect nothing.
    CHECK(detectMarkers(gray(128, 128, 255)).empty());
    CHECK(detectMarkers(Frame{}).empty());
    MarkerOptions mopt{-1, 200, 2};
    CHECK(MarkerOptions::parse(mopt.serialize()) == mopt);

    // Homography: solve, apply, inverse, serialize.
    std::array<PointD, 4> src = {PointD{0, 0}, PointD{1, 0}, PointD{1, 1},
                                 PointD{0, 1}};
    std::array<PointD, 4> dst = {PointD{30, 20}, PointD{210, 45},
                                 PointD{190, 180}, PointD{45, 165}};
    auto h = solveHomography(src, dst);
    CHECK(h.has_value());
    for (int i = 0; i < 4; ++i) {
        PointD p = h->apply(src[i]);
        CHECK_NEAR(p.x, dst[i].x, 1e-6);
        CHECK_NEAR(p.y, dst[i].y, 1e-6);
    }
    auto inv = h->inverse();
    CHECK(inv.has_value());
    PointD round = inv->apply(h->apply({0.3, 0.7}));
    CHECK_NEAR(round.x, 0.3, 1e-9);
    CHECK_NEAR(round.y, 0.7, 1e-9);
    auto hParsed = Homography::parse(h->serialize());
    CHECK(hParsed.has_value());
    CHECK_NEAR(hParsed->apply({0.5, 0.5}).x, h->apply({0.5, 0.5}).x, 1e-4);
    std::array<PointD, 4> degenerate = {PointD{0, 0}, PointD{1, 0},
                                        PointD{2, 0}, PointD{3, 0}};
    CHECK(!solveHomography(src, degenerate));

    // Perspective-rendered marker is detected with the right id/corners.
    Frame warped = renderMarkerPerspective(123, 320, 240, dst);
    CHECK(warped.valid());
    auto warpDet = detectMarkers(warped);
    CHECK(warpDet.size() == 1);
    if (warpDet.size() == 1) {
        CHECK(warpDet[0].id == 123);
        CHECK(warpDet[0].errorBits <= 1);
        for (int i = 0; i < 4; ++i) {
            CHECK_NEAR(warpDet[0].corners[i].x, dst[i].x, 4);
            CHECK_NEAR(warpDet[0].corners[i].y, dst[i].y, 4);
        }
        CHECK(warpDet[0].confidence01 > 0.7);
    }
    // Warp identity keeps the frame.
    Frame small = renderMarker(5, 8, 1);
    Frame identity = warpPerspective(small, Homography{}, small.width(),
                                     small.height());
    CHECK(identity.checksum() == small.checksum());

    // Checkerboard corners.
    Frame board = renderCheckerboard(9, 6, 24);
    CHECK(board.width() == 216 && board.height() == 144);
    CHECK(checkerCornerScore(board, 24, 24, 8) > 0.9);
    CHECK(checkerCornerScore(board, 12, 12, 8) < 0.2);
    auto corners = detectCheckerCorners(board, 9, 6, 24);
    CHECK(corners.size() == 8u * 5u);
    if (corners.size() == 40) {
        CHECK_NEAR(corners[0].x, 24, 2);
        CHECK_NEAR(corners[0].y, 24, 2);
        CHECK_NEAR(corners[7].x, 192, 2);
        CHECK_NEAR(corners[39].x, 192, 2);
        CHECK_NEAR(corners[39].y, 120, 2);
    }
    // Dot grid.
    Frame dots = renderDotGrid(6, 4, 32);
    auto foundDots = detectDotGrid(dots);
    CHECK(foundDots.size() == 24);
    if (foundDots.size() == 24) {
        CHECK_NEAR(foundDots[0].x, 15.5, 1.5);
        CHECK_NEAR(foundDots[0].y, 15.5, 1.5);
        CHECK_NEAR(foundDots[23].x, 5.5 * 32 - 0.5, 1.5);
        CHECK_NEAR(foundDots[23].y, 3.5 * 32 - 0.5, 1.5);
    }
    CHECK(detectDotGrid(gray(64, 64, 255)).empty());

    auto plan = suggestCalibrationPlan(gray(640, 480, 255), 8);
    CHECK(plan.suggestedIds.size() == 8);
    CHECK(plan.suggestedMarkerCellPx >= 6);
    CHECK(plan.checkerCols == 9 && plan.checkerRows == 6);
    CHECK(plan.coverage01 > 0 && plan.coverage01 <= 1);
    auto parsed = CalibrationPlan::parse(plan.serialize());
    CHECK(parsed.has_value() && parsed->suggestedIds == plan.suggestedIds);
    CHECK(!CalibrationPlan::parse("junk"));
}

int main() {
    testEdges();
    testSuperpixel();
    testCompression();
    testMarkers();
    std::cout << "media13: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}

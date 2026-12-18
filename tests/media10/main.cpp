// LUMEN media10 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/ledvideo/*.cpp
//        src/media10/*.cpp tests/media10/main.cpp -o /tmp/media10_tests
#include "lumen/media10/media10.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace lumen::media10;
using lumen::ledvideo::Frame;
using lumen::ledvideo::Pixel;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Frame grayFrame(int w, int h, int v) {
    return Frame(w, h, {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
}
// Deterministic pseudo-random-ish textured frame (LCG).
static Frame textured(int w, int h, std::uint32_t seed) {
    Frame f(w, h);
    std::uint32_t s = seed;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            s = s * 1664525u + 1013904223u;
            auto v = std::uint8_t((s >> 24) & 0xff);
            f.set(x, y, {v, v, v, 255});
        }
    return f;
}

static void testFrequency() {
    CHECK(isPowerOfTwo(1) && isPowerOfTwo(1024) && !isPowerOfTwo(0) && !isPowerOfTwo(6));
    // Pure sine at bin 4 of 64: dominant bin + roundtrip.
    std::vector<Complex> sig(64);
    for (int i = 0; i < 64; ++i)
        sig[i] = {std::sin(2 * std::numbers::pi * 4 * i / 64.0), 0};
    auto spec = fft(sig);
    CHECK(spec.has_value());
    auto mags = magnitudes(*spec);
    auto dom = dominantBin(mags);
    CHECK(dom.has_value() && (*dom == 4 || *dom == 60));
    CHECK_NEAR(mags[4], 32.0, 1e-6); // amplitude 1 sine -> N/2
    auto back = fft(*spec, true);
    CHECK(back.has_value());
    for (int i = 0; i < 64; ++i) CHECK_NEAR((*back)[i].re, sig[i].re, 1e-9);
    CHECK(!fft(std::vector<Complex>(48)).has_value());
    CHECK(!fft(std::vector<Complex>{{std::nan(""), 0}}).has_value());
    // DFT agrees with FFT and works for non-power-of-two.
    auto slow = dft(sig);
    CHECK(slow.has_value());
    CHECK_NEAR((*slow)[4].magnitude(), mags[4], 1e-6);
    auto odd = dft(std::vector<Complex>{{1,0},{0,0},{0,0},{0,0},{0,0}});
    CHECK(odd.has_value() && odd->size() == 5);
    CHECK_NEAR((*odd)[3].magnitude(), 1.0, 1e-9); // impulse -> flat
    CHECK(!dft({}).has_value());
    // Descriptors: centroid near the tone, rolloff above it, flatness low.
    double centroid = spectralCentroidHz(mags, 6400); // bin = 100 Hz
    CHECK(centroid > 300 && centroid < 500);
    CHECK(spectralRolloffHz(mags, 6400, 0.85) >= 400);
    CHECK(spectralFlatness(mags) < 0.1);
    std::vector<double> flat(64, 1.0);
    CHECK_NEAR(spectralFlatness(flat), 1.0, 1e-9);
    CHECK(spectralCentroidHz({}, 48000) == 0);
    CHECK(spectralCentroidHz(mags, 0) == 0);
    CHECK(!dominantBin({5.0}, true).has_value());
    CHECK(dominantBin({5.0, 1.0}, false).value() == 0);
    // Windows.
    auto hann = windowCoefficients(WindowKind::Hann, 65);
    CHECK(hann.size() == 65);
    CHECK_NEAR(hann.front(), 0.0, 1e-12);
    CHECK_NEAR(hann[32], 1.0, 1e-9);
    CHECK_NEAR(windowCoherentGain(WindowKind::Hann), 0.5, 0.01);
    CHECK_NEAR(windowCoherentGain(WindowKind::Rectangular), 1.0, 1e-12);
    auto windowed = applyWindow({1, 1, 1, 1, 1}, WindowKind::Bartlett);
    CHECK_NEAR(windowed[0], 0.0, 1e-12);
    CHECK_NEAR(windowed[2], 1.0, 1e-12);

    // 2D: roundtrip, low-pass blurs checkerboard, high-pass kills DC.
    Frame checker(32, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            auto v = std::uint8_t(((x + y) % 2) ? 255 : 0);
            checker.set(x, y, {v, v, v, 255});
        }
    auto spec2 = fft2Frame(checker);
    CHECK(spec2.valid());
    Frame rt = spectrumToFrame(spec2);
    CHECK(rt.valid() && rt.at(0, 0)->r == 0 && rt.at(1, 0)->r == 255);
    CHECK(!fft2Frame(grayFrame(30, 32, 10)).valid());
    Frame low = renderFrequencyFilter(checker, FilterMode::LowPass, 0.1);
    CHECK(low.valid());
    CHECK(std::abs(int(low.at(0, 0)->r) - 128) < 20); // ~mean grey
    Frame high = renderFrequencyFilter(grayFrame(32, 32, 200), FilterMode::HighPass, 0.1);
    CHECK(high.valid() && high.at(16, 16)->r < 5);    // flat -> black
    Frame band = renderFrequencyFilter(checker, FilterMode::BandPass, 0.5, 1.0);
    CHECK(band.valid());
    CHECK(highFrequencyEnergyRatio(spec2, 0.25) > 0.9);
    CHECK(highFrequencyEnergyRatio(fft2Frame(grayFrame(32, 32, 90)), 0.25) == 0);
    auto profile = radialPowerProfile(spec2, 8);
    CHECK(profile.size() == 8 && profile.back() > profile[1]);
    CHECK(radialPowerProfile({}, 8).empty());

    // DCT: constant block -> only DC; roundtrip; quantization planning.
    Block8 block{};
    block.fill(128.0);
    auto coeffs = dct8x8(block);
    CHECK_NEAR(coeffs[0], 1024.0, 1e-6); // 0.25 * 0.5 * 64 * 128
    for (int i = 1; i < 64; ++i) CHECK_NEAR(coeffs[i], 0.0, 1e-6);
    Block8 ramp{};
    for (int i = 0; i < 64; ++i) ramp[i] = i * 3.0;
    auto rampBack = idct8x8(dct8x8(ramp));
    for (int i = 0; i < 64; ++i) CHECK_NEAR(rampBack[i], ramp[i], 1e-6);
    auto table50 = quantizationTable(50);
    CHECK(table50[0] == 16);
    CHECK(quantizationTable(100)[0] == 1);
    CHECK(quantizationTable(1)[0] > table50[0]);
    CHECK(nonZeroCoefficients(coeffs, 90) == 1);
    CHECK(nonZeroCoefficients(dct8x8(ramp), 10) <= nonZeroCoefficients(dct8x8(ramp), 95));
    auto dq = dequantizeBlock(quantizeBlock(coeffs, 50), 50);
    CHECK_NEAR(dq[0], 1024.0, 16.0);

    // Haar: roundtrip, threshold denoises a step+noise signal.
    std::vector<double> step(64, 0.0);
    for (int i = 32; i < 64; ++i) step[i] = 10.0;
    auto haar = haarDecompose(step);
    CHECK(haar.has_value() && haar->valid());
    auto rec = haarReconstruct(*haar);
    CHECK(rec.has_value());
    for (int i = 0; i < 64; ++i) CHECK_NEAR((*rec)[i], step[i], 1e-9);
    CHECK(!haarDecompose(std::vector<double>(48)).has_value());
    auto partial = haarDecompose(step, 2);
    CHECK(partial.has_value() && partial->approx.size() == 16);
    std::vector<double> noisy = step;
    for (int i = 0; i < 64; ++i) noisy[i] += (i % 2 ? 0.4 : -0.4);
    auto denoised = haarReconstruct(haarThreshold(*haarDecompose(noisy), 1.0));
    CHECK(denoised.has_value());
    double errNoisy = 0, errClean = 0;
    for (int i = 0; i < 64; ++i) {
        errNoisy += std::abs(noisy[i] - step[i]);
        errClean += std::abs((*denoised)[i] - step[i]);
    }
    CHECK(errClean < errNoisy);
}

static void testSynthesis() {
    // Determinism + range.
    CHECK(hashUnit(7, 3, -2) == hashUnit(7, 3, -2));
    CHECK(hashUnit(7, 3, -2) != hashUnit(8, 3, -2));
    for (int i = 0; i < 50; ++i) {
        double v = valueNoise(42, i * 0.37, i * 0.11);
        CHECK(v >= 0 && v <= 1);
        double g = gradientNoise(42, i * 0.37, i * 0.11);
        CHECK(g >= -1.5 && g <= 1.5);
    }
    CHECK(valueNoise(1, std::nan(""), 0) == 0);
    // Tileable value noise repeats exactly at the period.
    CHECK_NEAR(valueNoise(9, 1.25, 2.5, 4), valueNoise(9, 5.25, 6.5, 4), 1e-12);
    CHECK_NEAR(gradientNoise(9, 0.3, 1.7, 4), gradientNoise(9, 4.3, 5.7, 4), 1e-12);
    auto w1 = worleyNoise(3, 1.2, 0.7, 4);
    auto w2 = worleyNoise(3, 5.2, 4.7, 4);
    CHECK_NEAR(w1.f1, w2.f1, 1e-9);
    CHECK(w1.f2 >= w1.f1 && w1.edge >= 0);
    // fBm ranges per kind + determinism.
    for (auto kind : {NoiseKind::Value, NoiseKind::Ridged, NoiseKind::Cellular}) {
        double v = fbm(5, 1.3, 2.9, 5, 2.0, 0.5, kind);
        CHECK(v >= 0 && v <= 1.05);
        CHECK(v == fbm(5, 1.3, 2.9, 5, 2.0, 0.5, kind));
    }
    double warped = domainWarpedFbm(5, 1.0, 1.0, 1.5, 4);
    CHECK(warped >= 0 && warped <= 1);
    CHECK(marblePattern(1, 0.5, 0.5) >= 0 && marblePattern(1, 0.5, 0.5) <= 1);
    CHECK(woodPattern(1, 0.5, 0.5) >= 0 && woodPattern(1, 0.5, 0.5) <= 1);
    double pl = plasmaPattern(1, 2, 0.5);
    CHECK(pl >= 0 && pl <= 1);
    // Palettes.
    auto ember = builtinPalette("ember");
    CHECK(samplePalette(ember, 0) == ember.front().color);
    CHECK(samplePalette(ember, 1) == ember.back().color);
    CHECK(samplePalette(ember, -5) == ember.front().color);
    CHECK(samplePalette({}, 0.5).a == 0);
    CHECK(builtinPaletteNames().size() == 4);
    // Rendering: deterministic, seed-sensitive, tileable seam small.
    NoiseRenderParams p;
    p.seed = 11; p.scale = 4; p.octaves = 4; p.palette = builtinPalette("ice");
    Frame a = renderNoise(64, 64, p);
    Frame b = renderNoise(64, 64, p);
    CHECK(a.valid() && a.checksum() == b.checksum());
    p.seed = 12;
    CHECK(renderNoise(64, 64, p).checksum() != a.checksum());
    p.seed = 11; p.tileable = true;
    Frame tile = renderNoise(64, 64, p);
    double seamT = tileSeamError(tile);
    p.tileable = false;
    double seamN = tileSeamError(renderNoise(64, 64, p));
    CHECK(seamT >= 0 && seamT < seamN);
    CHECK(tileSeamError(Frame()) == -1);
    CHECK(!renderNoise(0, 64, p).valid());
    p.scale = 0;
    CHECK(!renderNoise(64, 64, p).valid());
    Frame marble = renderPattern(48, 32, PatternKind::Marble, 2, 1.0, ember);
    CHECK(marble.valid() && marble.width() == 48);
    CHECK(renderPattern(32, 32, PatternKind::Wood).valid());
    CHECK(renderPattern(32, 32, PatternKind::Plasma).valid());
    CHECK(!renderPattern(32, 32, PatternKind::Plasma, 1, 0).valid());
    // Serialization roundtrip.
    NoiseRenderParams q;
    q.seed = 99; q.scale = 6; q.octaves = 5; q.kind = NoiseKind::Ridged;
    q.tileable = true; q.warpStrength = 0.75;
    std::string palName;
    auto parsed = parseNoiseParams(serializeNoiseParams(q, "ember"), &palName);
    CHECK(parsed.has_value());
    CHECK(parsed->seed == 99 && parsed->octaves == 5 && parsed->tileable);
    CHECK(parsed->kind == NoiseKind::Ridged);
    CHECK_NEAR(parsed->warpStrength, 0.75, 1e-9);
    CHECK(palName == "ember");
    CHECK(!parseNoiseParams("hello").has_value());
    CHECK(!parseNoiseParams("noise1 scale=4").has_value()); // missing seed
}

static void testHdr() {
    Frame mid = grayFrame(16, 16, 128);
    FloatFrame ff = frameToFloat(mid);
    CHECK(ff.valid());
    CHECK_NEAR(ff.at(0, 0)->r, 0.2158, 0.01); // sRGB 128 -> linear
    FloatFrame ev1 = frameToFloat(mid, 1.0);
    CHECK_NEAR(ev1.at(0, 0)->r, ff.at(0, 0)->r * 2, 1e-6);
    CHECK(!frameToFloat(Frame()).valid());
    CHECK(!ff.at(-1, 0).has_value());
    // Tone curves: monotonic, bounded, ACES(0)=0.
    for (auto op : {ToneMap::Reinhard, ToneMap::Aces, ToneMap::Filmic}) {
        CHECK(toneMapValue(op, 0) == 0);
        CHECK(toneMapValue(op, 0.18) > 0 && toneMapValue(op, 0.18) < 1);
        CHECK(toneMapValue(op, 10) > toneMapValue(op, 1));
        CHECK(toneMapValue(op, 1000) <= 1.0);
    }
    CHECK(toneMapValue(ToneMap::None, 2.5) == 2.5);
    Frame shown = floatToFrame(ff, 0, ToneMap::None, 0); // linear, no gamma
    CHECK(shown.valid() && shown.at(0, 0)->r > 40 && shown.at(0, 0)->r < 70);
    CHECK(!floatToFrame(FloatFrame()).valid());
    // RGBE roundtrip within quantization error, incl. HDR values.
    for (FloatPixel px : {FloatPixel{0.5f, 0.25f, 0.125f},
                          FloatPixel{12.0f, 3.0f, 0.01f},
                          FloatPixel{0, 0, 0}}) {
        FloatPixel back = decodeRgbe(encodeRgbe(px));
        CHECK_NEAR(back.r, px.r, std::max(0.01, px.r * 0.02));
        CHECK_NEAR(back.g, px.g, std::max(0.01, px.g * 0.02));
    }
    auto bytes = encodeRgbeFrame(ff);
    CHECK(bytes.size() == 16u * 16 * 4);
    auto decoded = decodeRgbeFrame(bytes, 16, 16);
    CHECK(decoded.has_value() && decoded->valid());
    CHECK_NEAR(decoded->at(0, 0)->r, ff.at(0, 0)->r, 0.01);
    CHECK(!decodeRgbeFrame(bytes, 8, 16).has_value());
    // Bracket merge recovers radiance: scene 0.18 grey shot at -2/0/+2 EV.
    auto shot = [](double radiance, double ev) {
        double lin = std::clamp(radiance * std::pow(2.0, ev), 0.0, 1.0);
        double srgb = lin <= 0.0031308 ? lin * 12.92
                                       : 1.055 * std::pow(lin, 1 / 2.4) - 0.055;
        return grayFrame(8, 8, int(std::lround(srgb * 255)));
    };
    FloatFrame merged = mergeBrackets({shot(0.18, -2), shot(0.18, 0), shot(0.18, 2)},
                                      {-2, 0, 2});
    CHECK(merged.valid());
    CHECK_NEAR(merged.at(0, 0)->r, 0.18, 0.03);
    // Bright radiance only the -2 EV shot captures unclipped.
    FloatFrame mergedHi = mergeBrackets({shot(2.0, -2), shot(2.0, 0), shot(2.0, 2)},
                                        {-2, 0, 2});
    CHECK(mergedHi.at(0, 0)->r > 1.2);
    CHECK(!mergeBrackets({shot(0.18, 0)}, {-2, 0}).valid());
    CHECK(!mergeBrackets({}, {}).valid());
    // EV histogram + stats + bracket suggestion.
    auto hist = evHistogram(ff, 32);
    std::uint64_t total = 0;
    for (auto c : hist) total += c;
    CHECK(total == 256);
    CHECK(evHistogram(FloatFrame()).empty());
    auto stats = exposureStats(ff);
    CHECK(stats.valid);
    CHECK_NEAR(stats.medianLuma, 0.2158, 0.01);
    CHECK(stats.clippedFraction == 0 && stats.crushedFraction == 0);
    CHECK(std::abs(stats.suggestedEv) < 0.5);
    auto darkStats = exposureStats(frameToFloat(grayFrame(8, 8, 16)));
    CHECK(darkStats.suggestedEv > 1.0); // suggest opening up
    auto clipStats = exposureStats(frameToFloat(grayFrame(8, 8, 255)));
    CHECK(clipStats.clippedFraction == 1.0);
    CHECK(!exposureStats(FloatFrame()).valid);
    // Wide-range scene -> more shots than flat scene.
    FloatFrame wide; wide.w = 64; wide.h = 1; wide.pixels.resize(64);
    for (int i = 0; i < 64; ++i) {
        float v = float(std::pow(2.0, -8.0 + i * 0.25));
        wide.pixels[i] = {v, v, v};
    }
    auto evsWide = suggestBracketEvs(wide, 0, 7);
    auto evsFlat = suggestBracketEvs(ff, 0, 7);
    CHECK(evsWide.size() > evsFlat.size());
    CHECK(evsFlat.size() == 1 && evsFlat[0] == 0);
    CHECK(suggestBracketEvs(FloatFrame()).empty());
    // Overlays.
    Frame fc = renderFalseColor(grayFrame(8, 8, 255));
    CHECK(fc.at(0, 0)->r > 200 && fc.at(0, 0)->g < 80); // red = clipped
    Frame fcDark = renderFalseColor(grayFrame(8, 8, 0));
    CHECK(fcDark.at(0, 0)->b > 150);                    // purple = crushed
    CHECK(!renderFalseColor(Frame()).valid());
    Frame zebra = renderZebra(grayFrame(32, 32, 255), 0.95, 8, 0);
    bool sawMagenta = false;
    for (const auto& p : zebra.pixels())
        if (p.r == 255 && p.g == 0 && p.b == 200) sawMagenta = true;
    CHECK(sawMagenta);
    Frame zebraNone = renderZebra(grayFrame(32, 32, 100), 0.95);
    CHECK(zebraNone.at(0, 0)->r == 100);
    CHECK_NEAR(overThresholdFraction(grayFrame(8, 8, 255)), 1.0, 1e-12);
    CHECK(overThresholdFraction(grayFrame(8, 8, 0)) == 0);
    Frame edge(32, 32, {0, 0, 0, 255});
    edge.fillRect({16, 0, 16, 32}, {255, 255, 255, 255});
    Frame peak = renderFocusPeaking(edge, 0.25);
    CHECK(peak.at(16, 16)->r == 255 && peak.at(16, 16)->g == 0);
    CHECK(peak.at(2, 16)->r == peak.at(2, 16)->g); // desaturated elsewhere
    CHECK(!renderFocusPeaking(Frame()).valid());
}

static void testStitching() {
    // Phase correlation recovers a circular shift.
    Frame base = textured(64, 64, 12345);
    Frame shifted(64, 64);
    const int dx = 5, dy = -3;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            int sx = ((x - dx) % 64 + 64) % 64;
            int sy = ((y - dy) % 64 + 64) % 64;
            shifted.set(x, y, *base.at(sx, sy));
        }
    auto est = phaseCorrelationShift(base, shifted);
    CHECK(est.valid);
    CHECK(est.dx == dx && est.dy == dy);
    CHECK(est.response > 0.5);
    auto self = phaseCorrelationShift(base, base);
    CHECK(self.valid && self.dx == 0 && self.dy == 0 && self.response > 0.9);
    CHECK(!phaseCorrelationShift(base, grayFrame(32, 32, 1)).valid);
    CHECK(!phaseCorrelationShift(grayFrame(48, 64, 1), grayFrame(48, 64, 1)).valid);
    // NCC + template matching.
    CHECK_NEAR(normalizedCrossCorrelation(base, base), 1.0, 1e-9);
    Frame inverted = base;
    for (auto& p : inverted.pixels()) { p.r = 255 - p.r; p.g = p.r; p.b = p.r; }
    CHECK(normalizedCrossCorrelation(base, inverted) < -0.99);
    CHECK(normalizedCrossCorrelation(base, grayFrame(64, 64, 7)) == -2);
    Frame scene = grayFrame(64, 48, 30);
    Frame patch = textured(12, 10, 777);
    scene.blit(patch, {20, 15, 12, 10});
    auto match = templateMatch(scene, patch);
    CHECK(match.valid && match.x == 20 && match.y == 15);
    CHECK(match.score > 0.99);
    CHECK(!templateMatch(scene, grayFrame(100, 10, 1)).valid);
    CHECK(!templateMatch(scene, grayFrame(8, 8, 90)).valid); // flat template
    // Overlap / gain / ghost.
    auto ov = overlapRect(64, 64, 64, 64, 10, -5);
    CHECK(ov.x == 10 && ov.y == 0 && ov.w == 54 && ov.h == 59);
    CHECK(overlapRect(64, 64, 64, 64, 100, 0).w == 0);
    Frame dim = grayFrame(32, 32, 100);
    Frame bright = grayFrame(32, 32, 200);
    auto gain = suggestOverlapGain(bright, dim, 0, 0);
    CHECK(gain.has_value());
    CHECK_NEAR(*gain, 2.0, 0.01);
    CHECK(!suggestOverlapGain(dim, bright, 100, 0).has_value());
    CHECK_NEAR(ghostScore(dim, dim, 0, 0), 0.0, 1e-12);
    CHECK(ghostScore(dim, bright, 0, 0) > 0.3);
    CHECK(ghostScore(dim, bright, 100, 0) == -1);
    // Feather blend: pure a on the left, pure b on the right.
    Frame red(32, 16, {255, 0, 0, 255}), blue(32, 16, {0, 0, 255, 255});
    Frame feather = featherBlend(red, blue, 16, 8);
    CHECK(feather.at(0, 8)->r == 255 && feather.at(0, 8)->b == 0);
    CHECK(feather.at(31, 8)->b == 255 && feather.at(31, 8)->r == 0);
    CHECK(feather.at(16, 8)->r > 80 && feather.at(16, 8)->b > 80);
    CHECK(!featherBlend(red, grayFrame(8, 8, 1), 4, 4).valid());
    // Pyramids + multi-band blend with a hard mask stays clean.
    Frame down = pyramidDown(textured(64, 64, 5));
    CHECK(down.valid() && down.width() == 32 && down.height() == 32);
    CHECK(!pyramidDown(grayFrame(1, 1, 1)).valid());
    Frame up = pyramidUp(down, 64, 64);
    CHECK(up.valid() && up.width() == 64);
    Frame mask(64, 64, {0, 0, 0, 255});
    mask.fillRect({0, 0, 32, 64}, {255, 255, 255, 255});
    Frame mb = multiBandBlend(grayFrame(64, 64, 220), grayFrame(64, 64, 40), mask, 4);
    CHECK(mb.valid());
    CHECK(mb.at(4, 32)->r > 200);
    CHECK(mb.at(60, 32)->r < 60);
    Frame mbAll = multiBandBlend(textured(64, 64, 9), grayFrame(64, 64, 40),
                                 grayFrame(64, 64, 255), 4);
    CHECK(mbAll.valid());
    double err = 0;
    Frame srcA = textured(64, 64, 9);
    for (std::size_t i = 0; i < srcA.pixelCount(); ++i)
        err += std::abs(int(mbAll.pixels()[i].r) - srcA.pixels()[i].r);
    CHECK(err / double(srcA.pixelCount()) < 3.0); // mask=all-a reconstructs a
    CHECK(!multiBandBlend(red, blue, grayFrame(8, 8, 1)).valid());
    // Minimum-cost seam routes through the identical column band.
    Frame sa = grayFrame(32, 32, 200), sb = grayFrame(32, 32, 20);
    sa.fillRect({14, 0, 4, 32}, {100, 100, 100, 255});
    sb.fillRect({14, 0, 4, 32}, {100, 100, 100, 255});
    auto seam = findVerticalSeam(sa, sb, 4, 28);
    CHECK(seam.valid && seam.xPerRow.size() == 32);
    for (int x : seam.xPerRow) CHECK(x >= 14 && x <= 17);
    CHECK_NEAR(seam.totalCost, 0.0, 1e-9);
    Frame seamBlend = blendAlongSeam(sa, sb, seam, 4);
    CHECK(seamBlend.valid());
    CHECK(seamBlend.at(0, 16)->r == 200);
    CHECK(seamBlend.at(31, 16)->r == 20);
    CHECK(!findVerticalSeam(sa, grayFrame(8, 8, 1), 0, 4).valid);
    // Panorama plan + render.
    auto plan = planPanorama({{64, 48}, {64, 48}, {64, 48}},
                             {{0, 0}, {48, 4}, {96, -2}});
    CHECK(plan.valid);
    CHECK(plan.canvasW == 160 && plan.canvasH == 54);
    CHECK(plan.offsets[0].first == 0 && plan.offsets[0].second == 2);
    CHECK(plan.coverage > 0.8 && plan.coverage <= 1.0);
    CHECK(!planPanorama({}, {}).valid);
    CHECK(!planPanorama({{64, 48}}, {{0, 0}, {1, 1}}).valid);
    Frame pano = renderPanorama({grayFrame(64, 48, 80), grayFrame(64, 48, 160),
                                 grayFrame(64, 48, 240)}, plan);
    CHECK(pano.valid() && pano.width() == 160 && pano.height() == 54);
    CHECK(pano.at(4, 26)->r == 80);
    CHECK(pano.at(156, 26)->r == 240);
    int mid = pano.at(56, 26)->r; // overlap of frame 0 and 1 blends
    CHECK(mid > 80 && mid < 160);
    CHECK(!renderPanorama({}, plan).valid());
}

int main() {
    testFrequency();
    testSynthesis();
    testHdr();
    testStitching();
    std::cout << "media10: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

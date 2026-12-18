// LUMEN color4 — scopes & image colour analysis. See scope.hpp.
#include "lumen/color4/scope.hpp"

#include "lumen/color3/appearance.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace lumen::color4 {
namespace {
using color::clamp01;
using color::clampd;
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double channelValue(const Srgb& c, ScopeChannel ch) {
    const Srgb k = c.clamped();
    switch (ch) {
        case ScopeChannel::Red: return k.r;
        case ScopeChannel::Green: return k.g;
        case ScopeChannel::Blue: return k.b;
        case ScopeChannel::Luminance: return color::relativeLuminance(k);
        case ScopeChannel::Saturation: return color::srgbToHsv(k).s;
    }
    return 0;
}
int levelsForBits(int bits) {
    bits = static_cast<int>(clampd(bits, 1, 16));
    return (1 << bits) - 1;
}
double quantize01(double v, int levels) {
    return std::round(clamp01(sane(v)) * levels) / levels;
}
} // namespace

Srgb PixelImage::at(int x, int y) const {
    if (!valid()) return {0, 0, 0};
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    return pixels[static_cast<std::size_t>(y) * width + x];
}
PixelImage solidImage(int width, int height, const Srgb& color) {
    PixelImage img;
    if (width <= 0 || height <= 0) return img;
    img.width = width; img.height = height;
    img.pixels.assign(static_cast<std::size_t>(width) * height, color.clamped());
    return img;
}
PixelImage gradientImage(int width, int height, const Srgb& from, const Srgb& to,
                         bool horizontal) {
    PixelImage img;
    if (width <= 0 || height <= 0) return img;
    img.width = width; img.height = height;
    img.pixels.resize(static_cast<std::size_t>(width) * height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const double t = horizontal
                ? (width > 1 ? static_cast<double>(x) / (width - 1) : 0.0)
                : (height > 1 ? static_cast<double>(y) / (height - 1) : 0.0);
            const Srgb a = from.clamped(), b = to.clamped();
            img.pixels[static_cast<std::size_t>(y) * width + x] =
                {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
        }
    return img;
}

std::vector<double> channelHistogram(const PixelImage& img, ScopeChannel ch, std::size_t bins) {
    bins = std::clamp<std::size_t>(bins, 2, 1024);
    std::vector<double> out(bins, 0.0);
    if (!img.valid()) return out;
    for (const Srgb& c : img.pixels) {
        const double v = channelValue(c, ch);
        std::size_t idx = static_cast<std::size_t>(v * static_cast<double>(bins));
        if (idx >= bins) idx = bins - 1;
        out[idx] += 1.0;
    }
    const double n = static_cast<double>(img.pixels.size());
    for (double& v : out) v /= n;
    return out;
}
RgbParade rgbParade(const PixelImage& img, std::size_t bins) {
    return {channelHistogram(img, ScopeChannel::Red, bins),
            channelHistogram(img, ScopeChannel::Green, bins),
            channelHistogram(img, ScopeChannel::Blue, bins)};
}
std::vector<WaveformColumn> waveformColumns(const PixelImage& img) {
    std::vector<WaveformColumn> out;
    if (!img.valid()) return out;
    out.assign(static_cast<std::size_t>(img.width), {});
    for (int x = 0; x < img.width; ++x) {
        double mn = 1e100, mx = -1e100, sum = 0;
        for (int y = 0; y < img.height; ++y) {
            const double l = color::relativeLuminance(img.at(x, y).clamped());
            mn = std::min(mn, l); mx = std::max(mx, l); sum += l;
        }
        out[static_cast<std::size_t>(x)] = {mn, mx, sum / img.height};
    }
    return out;
}
std::vector<ScopePoint> vectorscopePoints(const PixelImage& img, std::size_t maxPoints) {
    std::vector<ScopePoint> out;
    if (!img.valid() || maxPoints == 0) return out;
    const std::size_t stride = std::max<std::size_t>(1, img.pixels.size() / maxPoints);
    for (std::size_t i = 0; i < img.pixels.size() && out.size() < maxPoints; i += stride) {
        const color3::YCbCr ycc = color3::srgbToYCbCr(img.pixels[i].clamped());
        out.push_back({ycc.cb, ycc.cr});
    }
    return out;
}
std::vector<double> vectorscopeDensity(const PixelImage& img, std::size_t grid) {
    grid = std::clamp<std::size_t>(grid, 4, 512);
    std::vector<double> out(grid * grid, 0.0);
    if (!img.valid()) return out;
    for (const Srgb& c : img.pixels) {
        const color3::YCbCr ycc = color3::srgbToYCbCr(c.clamped());
        const double gx = clamp01(ycc.cb + 0.5), gy = clamp01(ycc.cr + 0.5);
        std::size_t ix = static_cast<std::size_t>(gx * grid);
        std::size_t iy = static_cast<std::size_t>(gy * grid);
        if (ix >= grid) ix = grid - 1;
        if (iy >= grid) iy = grid - 1;
        out[iy * grid + ix] += 1.0;
    }
    const double peak = *std::max_element(out.begin(), out.end());
    if (peak > 0) for (double& v : out) v /= peak;
    return out;
}
double skinToneLineDistance(const Srgb& c) {
    const color3::YCbCr ycc = color3::srgbToYCbCr(c.clamped());
    // Skin hues cluster along a line through the origin at roughly
    // Cr = -1.6 * Cb in BT.709 Cb/Cr (heuristic, preview only).
    const double dx = 1.0, dy = -1.6;
    const double len = std::hypot(dx, dy);
    return std::abs(ycc.cb * dy - ycc.cr * dx) / len;
}
bool isSkinLike(const Srgb& c, double maxDistance) {
    const Srgb k = c.clamped();
    const color3::YCbCr ycc = color3::srgbToYCbCr(k);
    const double chroma = std::hypot(ycc.cb, ycc.cr);
    return chroma > 0.02 && ycc.cr > 0 && skinToneLineDistance(k) <= std::abs(sane(maxDistance, 0.03));
}

Srgb falseColor(double luminance01) {
    const double l = clamp01(sane(luminance01));
    // Original band palette, dark -> bright.
    struct Band { double hi; Srgb c; };
    static const Band bands[] = {
        {0.02, {0.02, 0.02, 0.02}}, {0.10, {0.15, 0.1, 0.7}},  {0.25, {0.1, 0.5, 0.9}},
        {0.40, {0.1, 0.75, 0.35}},  {0.55, {0.55, 0.85, 0.3}}, {0.70, {0.95, 0.6, 0.75}},
        {0.85, {0.98, 0.85, 0.15}}, {0.97, {0.95, 0.2, 0.1}},  {1.01, {1, 1, 1}},
    };
    for (const Band& b : bands) if (l < b.hi) return b.c;
    return {1, 1, 1};
}
PixelImage falseColorImage(const PixelImage& img) {
    PixelImage out = img;
    if (!img.valid()) return out;
    for (Srgb& c : out.pixels) c = falseColor(color::relativeLuminance(c.clamped()));
    return out;
}
std::vector<bool> zebraMask(const PixelImage& img, double threshold, int stripePeriod) {
    std::vector<bool> out;
    if (!img.valid()) return out;
    stripePeriod = std::max(2, stripePeriod);
    out.resize(img.pixels.size());
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * img.width + x;
            out[i] = color::relativeLuminance(img.pixels[i].clamped()) >= sane(threshold, 0.95) &&
                     ((x + y) % stripePeriod) < stripePeriod / 2;
        }
    return out;
}

ImageColorStats analyzeImageColor(const PixelImage& img) {
    ImageColorStats st;
    if (!img.valid()) return st;
    std::vector<double> lums;
    lums.reserve(img.pixels.size());
    double satSum = 0, rgSum = 0, ybSum = 0, rgSq = 0, ybSq = 0;
    double rSum = 0, gSum = 0, bSum = 0;
    std::size_t black = 0, white = 0, chanClip = 0, skin = 0;
    for (const Srgb& cIn : img.pixels) {
        const Srgb c = cIn.clamped();
        const double l = color::relativeLuminance(c);
        lums.push_back(l);
        satSum += color::srgbToHsv(c).s;
        const double rg = c.r - c.g, yb = 0.5 * (c.r + c.g) - c.b;
        rgSum += rg; ybSum += yb; rgSq += rg * rg; ybSq += yb * yb;
        rSum += c.r; gSum += c.g; bSum += c.b;
        if (l <= 0.001) ++black;
        if (l >= 0.999) ++white;
        if (c.r <= 0.001 || c.r >= 0.999 || c.g <= 0.001 || c.g >= 0.999 ||
            c.b <= 0.001 || c.b >= 0.999) ++chanClip;
        if (isSkinLike(c)) ++skin;
    }
    const double n = static_cast<double>(img.pixels.size());
    std::vector<double> sorted = lums;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&](double p) {
        const std::size_t idx = static_cast<std::size_t>(clamp01(p) * (sorted.size() - 1));
        return sorted[idx];
    };
    double lumSum = 0;
    for (double l : lums) lumSum += l;
    st.meanLuminance = lumSum / n;
    st.minLuminance = sorted.front();
    st.maxLuminance = sorted.back();
    st.p05Luminance = pct(0.05);
    st.p95Luminance = pct(0.95);
    st.meanSaturation = satSum / n;
    const double rgMean = rgSum / n, ybMean = ybSum / n;
    const double rgVar = std::max(0.0, rgSq / n - rgMean * rgMean);
    const double ybVar = std::max(0.0, ybSq / n - ybMean * ybMean);
    st.colorfulness = std::sqrt(rgVar + ybVar) +
                      0.3 * std::sqrt(rgMean * rgMean + ybMean * ybMean);
    st.blackClipFraction = black / n;
    st.whiteClipFraction = white / n;
    st.channelClipFraction = chanClip / n;
    st.skinLikeFraction = skin / n;
    st.average = {rSum / n, gSum / n, bSum / n};
    return st;
}
double hdrOutOfGamutFraction(const std::vector<LinearRgb>& pixels, double eps) {
    if (pixels.empty()) return 0.0;
    std::size_t out = 0;
    for (const LinearRgb& p : pixels)
        if (!p.isFinite() || p.minChannel() < -std::abs(eps) || p.maxChannel() > 1.0 + std::abs(eps))
            ++out;
    return static_cast<double>(out) / static_cast<double>(pixels.size());
}
double hdrAboveFraction(const std::vector<LinearRgb>& pixels, double luminanceThreshold) {
    if (pixels.empty()) return 0.0;
    std::size_t above = 0;
    for (const LinearRgb& p : pixels) {
        const double y = 0.2126 * sane(p.r) + 0.7152 * sane(p.g) + 0.0722 * sane(p.b);
        if (y > sane(luminanceThreshold)) ++above;
    }
    return static_cast<double>(above) / static_cast<double>(pixels.size());
}

Srgb quantizeColor(const Srgb& c, int bitsPerChannel) {
    const int levels = levelsForBits(bitsPerChannel);
    const Srgb k = c.clamped();
    return {quantize01(k.r, levels), quantize01(k.g, levels), quantize01(k.b, levels)};
}
PixelImage quantizeImage(const PixelImage& img, int bitsPerChannel) {
    PixelImage out = img;
    if (!img.valid()) return out;
    for (Srgb& c : out.pixels) c = quantizeColor(c, bitsPerChannel);
    return out;
}
PixelImage ditherOrdered(const PixelImage& img, int bitsPerChannel) {
    PixelImage out = img;
    if (!img.valid()) return out;
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const int levels = levelsForBits(bitsPerChannel);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * img.width + x;
            const double offset = (bayer[y % 4][x % 4] / 16.0 - 0.5) / levels;
            const Srgb c = img.pixels[i].clamped();
            out.pixels[i] = {quantize01(c.r + offset, levels),
                             quantize01(c.g + offset, levels),
                             quantize01(c.b + offset, levels)};
        }
    return out;
}
namespace {
PixelImage floydSteinberg(const PixelImage& img,
                          const std::function<Srgb(const Srgb&)>& quantizer) {
    PixelImage work = img;
    PixelImage out = img;
    if (!img.valid()) return out;
    for (Srgb& c : work.pixels) c = c.clamped();
    auto addErr = [&](int x, int y, double er, double eg, double eb, double w) {
        if (x < 0 || x >= img.width || y < 0 || y >= img.height) return;
        Srgb& c = work.pixels[static_cast<std::size_t>(y) * img.width + x];
        c = {c.r + er * w, c.g + eg * w, c.b + eb * w};
    };
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * img.width + x;
            const Srgb old = work.pixels[i].clamped();
            const Srgb q = quantizer(old);
            out.pixels[i] = q;
            const double er = old.r - q.r, eg = old.g - q.g, eb = old.b - q.b;
            addErr(x + 1, y, er, eg, eb, 7.0 / 16);
            addErr(x - 1, y + 1, er, eg, eb, 3.0 / 16);
            addErr(x, y + 1, er, eg, eb, 5.0 / 16);
            addErr(x + 1, y + 1, er, eg, eb, 1.0 / 16);
        }
    return out;
}
} // namespace
PixelImage ditherFloydSteinberg(const PixelImage& img, int bitsPerChannel) {
    return floydSteinberg(img, [&](const Srgb& c) { return quantizeColor(c, bitsPerChannel); });
}
std::size_t nearestPaletteIndex(const Srgb& c, const std::vector<Srgb>& palette,
                                double* deltaEOut) {
    std::size_t best = 0;
    double bestD = 1e100;
    for (std::size_t i = 0; i < palette.size(); ++i) {
        const double d = color::deltaE2000Srgb(c.clamped(), palette[i].clamped());
        if (d < bestD) { bestD = d; best = i; }
    }
    if (deltaEOut) *deltaEOut = palette.empty() ? 0.0 : bestD;
    return best;
}
PixelImage ditherToPalette(const PixelImage& img, const std::vector<Srgb>& palette) {
    if (palette.empty() || !img.valid()) return img;
    return floydSteinberg(img, [&](const Srgb& c) {
        return palette[nearestPaletteIndex(c, palette)].clamped();
    });
}

} // namespace lumen::color4

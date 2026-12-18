#pragma once
// LUMEN color4 — colour scopes & image colour analysis for LED-wall /
// camera feeds: histograms, RGB parade, waveform, vectorscope, false
// colour, zebra/gamut alarms, clipping & colourfulness stats, bit-depth
// quantisation and dithering. Pure analysis of supplied pixels; demo only.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace lumen::color4 {

using color::LinearRgb;
using color::Srgb;

struct PixelImage {
    int width = 0, height = 0;
    std::vector<Srgb> pixels; // row-major, size == width*height when valid
    [[nodiscard]] bool valid() const {
        return width > 0 && height > 0 &&
               pixels.size() == static_cast<std::size_t>(width) * height;
    }
    [[nodiscard]] Srgb at(int x, int y) const; // clamped coords; black if invalid
};
PixelImage solidImage(int width, int height, const Srgb& color);
PixelImage gradientImage(int width, int height, const Srgb& from, const Srgb& to,
                         bool horizontal = true);

enum class ScopeChannel { Red, Green, Blue, Luminance, Saturation };
// Normalised histogram (sums to 1; empty image -> zeros). bins clamped 2..1024.
std::vector<double> channelHistogram(const PixelImage& img, ScopeChannel ch,
                                     std::size_t bins = 256);
struct RgbParade { std::vector<double> r, g, b; }; // each normalised
RgbParade rgbParade(const PixelImage& img, std::size_t bins = 256);

struct WaveformColumn { double minLum = 0, maxLum = 0, meanLum = 0; };
std::vector<WaveformColumn> waveformColumns(const PixelImage& img); // per x

struct ScopePoint { double cb = 0, cr = 0; }; // centred chroma, ~[-0.5,0.5]
// Vectorscope points (BT.709 Cb/Cr), stride-sampled to at most maxPoints.
std::vector<ScopePoint> vectorscopePoints(const PixelImage& img,
                                          std::size_t maxPoints = 4096);
// Density grid over cb,cr in [-0.5,0.5]^2, row-major [cr][cb], normalised
// so the densest cell is 1.
std::vector<double> vectorscopeDensity(const PixelImage& img, std::size_t grid = 64);
// Distance from the vectorscope skin-tone line (approx. constant-hue line
// through Cb/Cr space); small = skin-like hue. Heuristic preview aid.
double skinToneLineDistance(const Srgb& c);
bool isSkinLike(const Srgb& c, double maxDistance = 0.03);

// False-colour exposure map: luminance bands -> distinct preview colours
// (original band palette; black/blue/green/pink/yellow/red/white style).
Srgb falseColor(double luminance01);
PixelImage falseColorImage(const PixelImage& img);
// Zebra: true where luminance >= threshold and the diagonal stripe is on.
std::vector<bool> zebraMask(const PixelImage& img, double threshold = 0.95,
                            int stripePeriod = 8);

struct ImageColorStats {
    double meanLuminance = 0, minLuminance = 0, maxLuminance = 0;
    double p05Luminance = 0, p95Luminance = 0;      // percentiles
    double meanSaturation = 0;                       // HSV S mean
    double colorfulness = 0;                         // Hasler-Suesstrunk metric
    double blackClipFraction = 0, whiteClipFraction = 0, channelClipFraction = 0;
    double skinLikeFraction = 0;
    Srgb average{0, 0, 0};
};
ImageColorStats analyzeImageColor(const PixelImage& img);
// Fraction of HDR linear pixels outside [0,1] on any channel (gamut alarm),
// and fraction above a luminance threshold (highlight alarm).
double hdrOutOfGamutFraction(const std::vector<LinearRgb>& pixels, double eps = 0.0);
double hdrAboveFraction(const std::vector<LinearRgb>& pixels, double luminanceThreshold);

// ------------------------------------------------- quantise & dither
// Round to bitsPerChannel (1..16) levels per channel, gamma-encoded domain.
Srgb quantizeColor(const Srgb& c, int bitsPerChannel);
PixelImage quantizeImage(const PixelImage& img, int bitsPerChannel);
// Ordered Bayer 4x4 dithering down to bitsPerChannel.
PixelImage ditherOrdered(const PixelImage& img, int bitsPerChannel);
// Floyd-Steinberg error diffusion down to bitsPerChannel, or onto a palette
// (nearest by CIEDE2000; empty palette -> copy of input).
PixelImage ditherFloydSteinberg(const PixelImage& img, int bitsPerChannel);
PixelImage ditherToPalette(const PixelImage& img, const std::vector<Srgb>& palette);
std::size_t nearestPaletteIndex(const Srgb& c, const std::vector<Srgb>& palette,
                                double* deltaEOut = nullptr);

} // namespace lumen::color4

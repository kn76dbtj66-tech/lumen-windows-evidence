#pragma once
// LUMEN media10 — HDR / exposure depth: float frames, RGBE packing,
// exposure-bracket merging, EV histograms and statistics with a
// suggest-only exposure correction, tone-mapping operators, and
// monitoring overlays (false colour, zebra, focus peaking) rendered
// into virtual frames. No camera, display or output device is driven;
// suggestions are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace lumen::media10 {

struct FloatPixel { float r = 0, g = 0, b = 0; };
struct FloatFrame {
    int w = 0, h = 0;
    std::vector<FloatPixel> pixels;
    bool valid() const {
        return w > 0 && h > 0 && pixels.size() == std::size_t(w) * std::size_t(h);
    }
    std::optional<FloatPixel> at(int x, int y) const;
    bool set(int x, int y, FloatPixel p);
};
double floatLuminance(FloatPixel p); // Rec.709 linear

// 8-bit sRGB-ish frame -> linear float, scaled by 2^exposureEv.
FloatFrame frameToFloat(const ledvideo::Frame& frame, double exposureEv = 0.0);

enum class ToneMap { None, Reinhard, Aces, Filmic };
// Float -> 8-bit: apply 2^exposureEv, tone map (None = hard clamp),
// then gamma encode (gamma<=0 disables). Invalid in -> invalid out.
ledvideo::Frame floatToFrame(const FloatFrame& frame, double exposureEv = 0.0,
                             ToneMap toneMap = ToneMap::Aces, double gamma = 2.2);
// Single-channel tone curves on linear values (exposed for testing/QC).
double toneMapValue(ToneMap op, double x);

// ---- RGBE (Radiance-style shared exponent) -------------------------------------
std::array<std::uint8_t, 4> encodeRgbe(FloatPixel p);
FloatPixel decodeRgbe(const std::array<std::uint8_t, 4>& rgbe);
std::vector<std::uint8_t> encodeRgbeFrame(const FloatFrame& frame);
std::optional<FloatFrame> decodeRgbeFrame(const std::vector<std::uint8_t>& bytes,
                                          int w, int h);

// ---- bracket merge / exposure analysis -------------------------------------------
// Weighted (hat-function) merge of same-size brackets taken at the given
// EV offsets into relative scene radiance. Mismatched/empty -> invalid.
FloatFrame mergeBrackets(const std::vector<ledvideo::Frame>& brackets,
                         const std::vector<double>& exposureEvs);
// Luminance histogram in EV space (log2 luma), bins over [minEv, maxEv];
// out-of-range pixels clamp into the edge bins.
std::vector<std::uint64_t> evHistogram(const FloatFrame& frame, int bins = 32,
                                       double minEv = -10.0, double maxEv = 4.0);
struct ExposureStats {
    double meanLuma = 0, medianLuma = 0, p95Luma = 0;
    double clippedFraction = 0;  // luma >= 0.99 (in display-referred terms)
    double crushedFraction = 0;  // luma <= 0.01
    double suggestedEv = 0;      // suggest-only correction toward target median
    bool valid = false;
};
ExposureStats exposureStats(const FloatFrame& frame, double targetMedian = 0.18);
// Suggest-only bracket plan: EVs centred on `baseEv` covering the scene
// dynamic range (p1..p99 EV spread), step 2 EV, at most `maxShots`.
std::vector<double> suggestBracketEvs(const FloatFrame& scene, double baseEv = 0.0,
                                      int maxShots = 5);

// ---- monitoring overlays (virtual renders) ---------------------------------------
enum class FalseColorScale { Ire }; // broadcast-style zones
// Map luma to false-colour zones: crushed=purple, shadow=blue,
// mid=green/grey, skin-ish=yellow, near-clip=orange, clipped=red.
ledvideo::Frame renderFalseColor(const ledvideo::Frame& frame);
// Diagonal zebra stripes over pixels with luma >= threshold (0..1);
// stripePhase animates the pattern. Base image dimmed under stripes.
ledvideo::Frame renderZebra(const ledvideo::Frame& frame, double threshold = 0.95,
                            int stripePeriodPx = 8, int stripePhase = 0);
// Focus peaking: Sobel edge magnitude >= threshold painted in `color`
// over a desaturated copy of the frame.
ledvideo::Frame renderFocusPeaking(const ledvideo::Frame& frame, double threshold = 0.25,
                                   ledvideo::Pixel color = {255, 0, 64, 255});
// Fraction of pixels at/above the zebra threshold (exposure QC number).
double overThresholdFraction(const ledvideo::Frame& frame, double threshold = 0.95);

} // namespace lumen::media10

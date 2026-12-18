#pragma once
// LUMEN media11 — enhancement depth: global histogram equalization,
// CLAHE (contrast-limited adaptive histogram equalization), histogram
// matching, Reinhard-style colour transfer, suggest-only white-balance
// gains (gray-world / white-patch), guided filtering + detail boost,
// Perona-Malik anisotropic diffusion and non-local-means smoothing.
// Pure math on caller-supplied virtual frames: no camera, display,
// projector, LED, DMX or network output; white-balance / enhancement
// suggestions are values for the operator, never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <optional>
#include <string>

namespace lumen::media11 {

struct ChannelStats {
    std::array<double, 3> mean{0, 0, 0};    // 0..255, R,G,B
    std::array<double, 3> stddev{0, 0, 0};
    std::array<int, 3> minV{0, 0, 0}, maxV{0, 0, 0};
    double meanLuma = 0, stddevLuma = 0;    // 0..255
    double clippedFraction = 0;             // any channel >= 254
    double crushedFraction = 0;             // all channels <= 1
    bool valid = false;
};
ChannelStats channelStats(const ledvideo::Frame& f);

// Luma CDF equalization, colour preserved by scaling RGB by Y'/Y.
// strength01 blends identity..full equalization. Flat/invalid handling:
// flat frame is returned (near-)unchanged; invalid -> invalid.
ledvideo::Frame equalizeHistogram(const ledvideo::Frame& f, double strength01 = 1.0);
// CLAHE: per-tile clipped luma histograms, bilinearly interpolated
// mappings (no tile seams). tiles clamped 1..16 and to frame size,
// clipLimit >= 1 (multiple of the mean bin count; huge = plain AHE).
ledvideo::Frame clahe(const ledvideo::Frame& f, int tilesX = 8, int tilesY = 8,
                      double clipLimit = 2.0, double strength01 = 1.0);
// Per-channel histogram matching of `source` onto `reference`'s CDFs.
ledvideo::Frame matchHistogram(const ledvideo::Frame& source,
                               const ledvideo::Frame& reference,
                               double strength01 = 1.0);
// Mean/stddev colour transfer (Reinhard idea, in RGB): each channel is
// re-centred/rescaled to the reference statistics; scale clamped 0.25..4
// so a near-flat source cannot explode.
ledvideo::Frame transferColor(const ledvideo::Frame& source,
                              const ledvideo::Frame& reference,
                              double strength01 = 1.0);

// ---- suggest-only white balance ----------------------------------------------
struct WhiteBalance {
    double rGain = 1, gGain = 1, bGain = 1; // multiply channels by these
    double confidence01 = 0;
    bool valid = false;
    bool operator==(const WhiteBalance&) const = default;
    std::string serialize() const;
    static std::optional<WhiteBalance> parse(const std::string& text);
};
// Gray-world: gains making channel means equal (green anchored at 1 when
// possible). Confidence drops when the frame is near-monochrome/flat.
WhiteBalance suggestGrayWorld(const ledvideo::Frame& f);
// White-patch: gains from the brightest `percentile01` pixels' mean colour.
WhiteBalance suggestWhitePatch(const ledvideo::Frame& f, double percentile01 = 0.01);
// Apply gains (explicit operator action), blended by strength01.
ledvideo::Frame applyWhiteBalance(const ledvideo::Frame& f, const WhiteBalance& wb,
                                  double strength01 = 1.0);

// ---- edge-preserving smoothing / detail ----------------------------------------
// Guided filter: `input` filtered under luma guidance of `guide`
// (same size; guide==input is the self-guided smoothing case).
// radius >= 1 px, epsilon in (0..1 luma)^2 units. O(n) box filters.
ledvideo::Frame guidedFilter(const ledvideo::Frame& input,
                             const ledvideo::Frame& guide,
                             int radius = 4, double epsilon = 0.01);
// Detail boost: f + amount * (f - guided(f)); amount clamped 0..4.
// Halo-suppressed alternative to unsharp masking.
ledvideo::Frame guidedDetailEnhance(const ledvideo::Frame& f, double amount = 0.8,
                                    int radius = 4, double epsilon = 0.01);
// Perona-Malik anisotropic diffusion: edges above kappa (0..255 luma
// gradient) are preserved, flat areas smooth. lambda clamped 0..0.25
// (stability), iterations clamped 0..200.
ledvideo::Frame anisotropicDiffusion(const ledvideo::Frame& f, int iterations = 10,
                                     double kappa = 30.0, double lambda = 0.15);
// Non-local means: patch-similarity weighted average. searchRadius and
// patchRadius in px (clamped 1..4 / 0..3), h = filtering strength in
// luma levels (larger = stronger smoothing).
ledvideo::Frame nonLocalMeans(const ledvideo::Frame& f, int searchRadius = 2,
                              int patchRadius = 1, double h = 12.0);

// ---- suggest-only enhancement plan ----------------------------------------------
struct EnhancementPlan {
    bool equalizeSuggested = false;
    double equalizeStrength01 = 0;
    bool claheSuggested = false;
    double whiteBalanceStrength01 = 0; // 0 = cast looks intentional/small
    double denoiseStrength01 = 0;      // 0..1, from flat-area noise proxy
    double confidence01 = 0;
    std::string reason; // human-readable, includes measured values
    bool operator==(const EnhancementPlan&) const = default;
    std::string serialize() const;
    static std::optional<EnhancementPlan> parse(const std::string& text);
};
// Measure f and propose settings. Never applies anything.
EnhancementPlan suggestEnhancement(const ledvideo::Frame& f);

} // namespace lumen::media11

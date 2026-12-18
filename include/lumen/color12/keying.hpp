#pragma once
// LUMEN color12 — chroma keying: matte extraction from a key colour,
// spill suppression, key-colour estimation from backdrop samples,
// separability-checked threshold recommendation, matte feathering and
// frame statistics. For virtual-studio / LED-wall composite previews.
// Alpha compositing primitives live in color4; this layer decides the
// matte. Virtual pixels only; no camera or physical output.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace lumen::color12 {

using color::LinearRgb;
using color::Srgb;

struct KeySettings {
    Srgb key{0.05, 0.75, 0.10};   // backdrop colour (gamma-encoded)
    double innerThreshold = 0.08; // chroma distance: fully keyed below
    double outerThreshold = 0.35; // fully opaque above
    double spillStrength = 0.85;  // 0..1 despill amount
};
// Weighted chroma distance between a pixel and the key, in linear light
// with luminance removed (so a shaded backdrop still keys): 0 = same
// chroma, ~1 = opposite chroma.
double keyChromaDistance(const Srgb& pixel, const Srgb& key);
// Matte alpha: 0 on the backdrop, 1 on foreground, smoothstep between
// the thresholds. Degenerate thresholds (outer <= inner) act as a step.
double matteAlpha(const Srgb& pixel, const KeySettings& settings);
// Remove key-colour spill: pull the key's dominant channel down toward
// the stronger of the other two, scaled by strength and by how strongly
// the key colour dominates its own mix. Non-dominant keys are untouched.
Srgb despill(const Srgb& pixel, const Srgb& key, double strength = 0.85);
// Despill then alpha-blend the foreground pixel over a background.
Srgb compositeOver(const Srgb& foreground, const Srgb& background,
                   const KeySettings& settings);

struct KeyEstimate {
    Srgb key{};                 // per-channel median of the samples
    double meanDeltaE = 0;      // sample spread around the median
    double maxDeltaE = 0;
    double coverage = 0;        // fraction within deltaE 6 of the median
    bool valid = false;         // false for an empty sample set
};
KeyEstimate estimateKeyColor(const std::vector<Srgb>& backdropSamples);

struct KeyRecommendation {
    KeySettings settings{};
    bool separable = false; // foreground stays clear of the outer edge
    double foregroundMinDistance = 0;
    double backdropMaxDistance = 0;
};
// Pick thresholds from measured backdrop/foreground chroma distances:
// inner just past the backdrop spread, outer halfway to the nearest
// foreground colour. separable=false when the sets overlap (wardrobe
// contains the key colour) — the honest failure, not a silent bad key.
KeyRecommendation recommendKeySettings(
    const std::vector<Srgb>& backdropSamples,
    const std::vector<Srgb>& foregroundSamples, double spillStrength = 0.85);

// Matte for a whole frame (row-major, width*height pixels; empty on a
// size mismatch), optionally feathered by a box blur of the given radius.
std::vector<double> matteForFrame(const std::vector<Srgb>& frame, int width,
                                  int height, const KeySettings& settings,
                                  int featherRadius = 0);
struct MatteStats {
    double meanAlpha = 0;
    double keyedFraction = 0;  // alpha < 0.05
    double opaqueFraction = 0; // alpha > 0.95
    double partialFraction = 0;
};
MatteStats matteStats(const std::vector<double>& matte);

std::string explainKeying(const KeyRecommendation& recommendation);

} // namespace lumen::color12

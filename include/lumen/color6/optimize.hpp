#pragma once
// LUMEN color6 — constrained palette optimisation: deterministic seeded
// simulated annealing in OKLCh that maximises pairwise distinguishability
// (normal + colour-vision-deficiency simulated) subject to contrast,
// lightness/chroma bounds, hue-sector and locked-colour constraints.
// Includes score breakdown + explain/suggest records for the AI hooks
// (read/suggest/preview/explain; applying stays a validated intent).
#include "lumen/color/color.hpp"
#include "lumen/color2/palette_gen.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color6 {

using color::Srgb;
using color2::CvdType;

struct PaletteConstraints {
    std::size_t count = 6;
    std::vector<Srgb> locked;          // kept verbatim, count towards total
    std::optional<Srgb> background;    // contrast reference if set
    double minContrast = 1.0;          // WCAG ratio vs background
    double minLightness = 0.25;        // OKLCh L bounds for free colours
    double maxLightness = 0.90;
    double minChroma = 0.02;           // OKLCh C bounds
    double maxChroma = 0.25;
    double hueCenterDeg = -1;          // <0 = whole wheel allowed
    double hueSpanDeg = 360;           // allowed sector width around centre
    double cvdWeight = 1.0;            // weight of CVD distinguishability
    bool checkAllCvd = true;           // protan/deutan/tritan (not achroma)
    std::uint64_t seed = 42;
    int iterations = 20000;            // annealing steps (bounded, fast)
};

struct PaletteScore {
    double total = 0;             // objective actually optimised (higher=better)
    double minPairwiseDeltaE = 0; // CIEDE2000, normal vision
    double meanPairwiseDeltaE = 0;
    double minCvdDeltaE = 0;      // worst pair over checked CVD types
    double minContrast = 21;      // vs background (21 if none set)
    bool constraintsSatisfied = false;
    std::vector<std::string> violations;
};
PaletteScore scorePalette(const std::vector<Srgb>& colors,
                          const PaletteConstraints& c);

struct OptimizeResult {
    std::vector<Srgb> colors;
    PaletteScore score;
    PaletteScore initialScore;
    int iterationsRun = 0;
    bool improved = false;
};
// Deterministic for a given seed/constraints. Locked colours are returned
// first, verbatim. Never returns fewer than the locked colours.
OptimizeResult optimizePalette(const PaletteConstraints& c,
                               const std::vector<Srgb>& startFrom = {});

// ------------------------------------------------------------ AI hooks
struct PaletteSuggestion6 {
    std::vector<Srgb> colors;
    double confidence = 0; // 0..1, from score margin + constraint status
    std::string rationale;
    PaletteScore score;
};
// Suggest-only: does not mutate anything; caller previews then applies as
// an undoable intent. Confidence is a heuristic, documented as such.
PaletteSuggestion6 suggestPalette(const PaletteConstraints& c,
                                 const std::vector<Srgb>& current = {});
std::string explainPaletteScore(const PaletteScore& s,
                                const PaletteConstraints& c);
// Human-readable constraint problems (empty = constraints are coherent).
std::vector<std::string> validateConstraints(const PaletteConstraints& c);

} // namespace lumen::color6

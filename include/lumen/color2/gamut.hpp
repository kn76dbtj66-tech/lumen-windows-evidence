#pragma once
// LUMEN color2 — gamut geometry + gamut mapping (depth layer over lumen::color).
// Convex chromaticity polygons for arbitrary emitter sets (RGBAWC…), polygon
// intersection/coverage, six mapping strategies, rendering intents, boundary
// slices and batch statistics. Demo mode only: virtual drives, no output.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace lumen::color2 {

using color::EmitterSet;
using color::LinearRgb;
using color::RgbSpace;
using color::Srgb;
using color::Xy;
using color::Xyz;

// ---------------------------------------------------------- polygon geometry
// Convex polygon in CIE xy, vertices counter-clockwise (as built here).
struct GamutPolygon {
    std::vector<Xy> vertices;
    [[nodiscard]] bool valid() const { return vertices.size() >= 3; }
    [[nodiscard]] double area() const;                 // xy area, >= 0
    [[nodiscard]] Xy centroid() const;                 // vertex average
    [[nodiscard]] bool contains(Xy p, double eps = 1e-9) const;
    [[nodiscard]] Xy closestPoint(Xy p) const;         // p itself when inside
    [[nodiscard]] double distanceOutside(Xy p) const;  // 0 when inside
};

// Andrew monotone-chain convex hull; collinear interior points dropped.
// Fewer than 3 distinct points -> polygon with <3 vertices (invalid()).
GamutPolygon convexHullXy(std::vector<Xy> points);
GamutPolygon gamutPolygonForSpace(const RgbSpace& space);
// Hull of every emitter chromaticity (white/amber/cyan included: interior
// emitters simply do not extend the hull).
GamutPolygon gamutPolygonForEmitters(const EmitterSet& set);

// Sutherland-Hodgman intersection of two convex polygons.
GamutPolygon polygonIntersection(const GamutPolygon& a, const GamutPolygon& b);
double polygonIntersectionArea(const GamutPolygon& a, const GamutPolygon& b);
// Fraction of `reference` covered by `candidate` (0..1). 0 if reference empty.
double gamutCoverage(const GamutPolygon& reference, const GamutPolygon& candidate);
// Intersection-over-union of two gamuts (0..1).
double gamutOverlapJaccard(const GamutPolygon& a, const GamutPolygon& b);

// ---------------------------------------------------------- mapping
enum class MapStrategy {
    Clip,           // per-channel clamp (fast, hue/lightness shift)
    ChromaCompress, // pull xy toward white at constant Y, then scale Y if needed
    HuePreserve,    // reduce CIE LCh chroma at constant L,h (binary search)
    SoftKnee,       // perceptual: smooth chroma roll-off above `knee` of boundary
    LuminanceScale, // keep chromaticity, scale XYZ down (desaturates via clip
                    // fallback only when a channel is negative)
    MinDeltaE,      // grid search over chroma/lightness minimizing CIEDE2000
};
const char* mapStrategyName(MapStrategy s);

struct MapOptions {
    MapStrategy strategy = MapStrategy::HuePreserve;
    double knee = 0.8;                    // SoftKnee: fraction of boundary chroma
    Xy white{0.3127, 0.3290};             // compression anchor (D65 default)
};

struct MapResult {
    Xyz xyz{};                            // mapped color
    LinearRgb linear{};                   // mapped color in destination space
    bool wasOutOfGamut = false;
    double chromaScale = 1.0;             // mapped/orig CIE chroma (1 = untouched)
    double deltaE = 0.0;                  // CIEDE2000 original vs mapped
};

bool xyzInSpaceGamut(const Xyz& xyz, const RgbSpace& space, double eps = 1e-9);
// Non-finite input maps to black with wasOutOfGamut=true. In-gamut input is
// returned unchanged except SoftKnee, which also rolls off in-gamut colors
// above the knee (that is the point of a perceptual intent).
MapResult mapXyzToSpace(const Xyz& xyz, const RgbSpace& space,
                        const MapOptions& opts = {});
Srgb mapXyzToSrgb(const Xyz& xyz, const MapOptions& opts = {});
// Convert between RGB working spaces through XYZ, gamut-mapping into `to`.
LinearRgb convertSpace(const LinearRgb& from, const RgbSpace& fromSpace,
                       const RgbSpace& toSpace, const MapOptions& opts = {},
                       MapResult* report = nullptr);

// CIE LCh chroma boundary of a space at lightness L (0..100) and hue.
// 0 when L is outside [0,100] or no chroma fits.
double maxChromaAt(double lightness, double hueDeg, const RgbSpace& space);
// (hueDeg, maxChroma) samples around the hue circle at fixed lightness.
std::vector<std::pair<double, double>> gamutBoundarySlice(
    double lightness, const RgbSpace& space, std::size_t steps = 36);

struct BatchMapStats {
    std::size_t total = 0, outOfGamut = 0;
    double meanDeltaE = 0, maxDeltaE = 0, meanChromaScale = 1.0;
};
std::vector<MapResult> mapBatch(const std::vector<Xyz>& colors,
                                const RgbSpace& space,
                                const MapOptions& opts = {},
                                BatchMapStats* stats = nullptr);

// ---------------------------------------------------------- rendering intents
enum class RenderingIntent { Perceptual, RelativeColorimetric,
                             Saturation, AbsoluteColorimetric };
const char* renderingIntentName(RenderingIntent i);
// Relative/Perceptual/Saturation Bradford-adapt source white to the
// destination white first; Absolute does not adapt.
MapResult mapWithIntent(const Xyz& xyz, Xy sourceWhite, const RgbSpace& dest,
                        RenderingIntent intent);

// ---------------------------------------------------------- emitter mapping
struct EmitterMapResult {
    std::vector<double> drives;   // 0..maxDrive per emitter (virtual)
    Xyz achieved{};
    Xyz mappedTarget{};           // target after chromaticity compression
    bool wasOutOfGamut = false;   // chromaticity outside emitter hull, or
                                  // brighter than the fixture can reach
    bool rescaled = false;        // luminance had to come down
    double chromaScale = 1.0;     // xy distance-to-white scale applied
    double deltaE = 0.0;          // CIEDE2000 original target vs achieved
};
// Compress chromaticity toward `opts.white` until inside the emitter hull,
// then solve the mix. Black / non-finite targets yield zero drives.
EmitterMapResult mapXyzToEmitters(const EmitterSet& set, const Xyz& target,
                                  const MapOptions& opts = {});

} // namespace lumen::color2

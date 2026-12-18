#pragma once
// LUMEN media12 — mathematical morphology depth: structuring elements,
// grayscale erosion/dilation/opening/closing/gradient/top-hat/black-hat,
// morphological reconstruction, h-minima/h-maxima suppression, exact
// Euclidean distance transform, Zhang-Suen skeletonisation, connected
// components with shape statistics and marker watershed on luma.
// Pure math on caller-supplied virtual frames: no camera, display,
// projector, LED, DMX or network output.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media12 {

enum class ElementShape { Rect, Cross, Disk, Diamond, Horizontal, Vertical };
std::string toString(ElementShape s);
std::optional<ElementShape> elementShapeFromString(const std::string& s);

struct StructuringElement {
    ElementShape shape = ElementShape::Disk;
    int radius = 1; // clamped 0..32; 0 = identity element
    bool operator==(const StructuringElement&) const = default;
    // Offsets (dx,dy), always containing (0,0), sorted by (dy,dx).
    std::vector<std::pair<int, int>> offsets() const;
    std::string serialize() const;
    static std::optional<StructuringElement> parse(const std::string& text);
};

// Per-channel (RGB) grayscale morphology; alpha copied from the source.
// Border handling: out-of-frame neighbours are ignored (no dark frame
// artefact). Invalid frame -> invalid frame.
ledvideo::Frame erode(const ledvideo::Frame& f, const StructuringElement& se);
ledvideo::Frame dilate(const ledvideo::Frame& f, const StructuringElement& se);
ledvideo::Frame opening(const ledvideo::Frame& f, const StructuringElement& se);
ledvideo::Frame closing(const ledvideo::Frame& f, const StructuringElement& se);
// dilate - erode (morphological edge strength), per channel.
ledvideo::Frame morphGradient(const ledvideo::Frame& f, const StructuringElement& se);
// f - opening(f): bright detail smaller than the element.
ledvideo::Frame topHat(const ledvideo::Frame& f, const StructuringElement& se);
// closing(f) - f: dark detail smaller than the element.
ledvideo::Frame blackHat(const ledvideo::Frame& f, const StructuringElement& se);
// opening then closing (salt-and-pepper style cleanup, shape preserving).
ledvideo::Frame openClose(const ledvideo::Frame& f, const StructuringElement& se);

// ---- reconstruction / extrema suppression (grayscale luma output) -------------
// Reconstruction by dilation: geodesic dilation of `seed` constrained by
// `mask` (seed clipped to mask first). By erosion is the dual.
// Same size required, else invalid. Output is grayscale (r=g=b=luma).
ledvideo::Frame reconstructByDilation(const ledvideo::Frame& seed,
                                      const ledvideo::Frame& mask);
ledvideo::Frame reconstructByErosion(const ledvideo::Frame& seed,
                                     const ledvideo::Frame& mask);
// Suppress maxima/minima whose height/depth is <= h (0..255 luma levels).
ledvideo::Frame hMaximaSuppressed(const ledvideo::Frame& f, double h);
ledvideo::Frame hMinimaSuppressed(const ledvideo::Frame& f, double h);
// Regional maxima mask (white = plateau not connected to anything higher),
// after h-suppression when h > 0.
ledvideo::Frame regionalMaxima(const ledvideo::Frame& f, double h = 0);

// ---- distance transform / skeleton -------------------------------------------
struct DistanceMap {
    int width = 0, height = 0;
    std::vector<double> dist; // px to nearest background pixel; 0 on background
    bool valid() const {
        return width > 0 && height > 0 &&
               dist.size() == std::size_t(width) * std::size_t(height);
    }
    double at(int x, int y) const; // -1 outside
    double maxDistance() const;
};
// Exact Euclidean distance transform of the foreground (luma > threshold).
// All-background -> all zeros; all-foreground -> distance to frame border+1.
DistanceMap distanceTransform(const ledvideo::Frame& f, int threshold = 127);
// Grayscale rendering of a distance map (scaled so maxDistance -> 255).
ledvideo::Frame distanceToFrame(const DistanceMap& d);
// Zhang-Suen thinning of foreground (luma > threshold) to a 1px skeleton.
// Output white-on-black grayscale, same size.
ledvideo::Frame skeletonize(const ledvideo::Frame& f, int threshold = 127);

// ---- connected components ------------------------------------------------------
struct Component {
    int label = 0;               // 1-based, raster order of first pixel
    int area = 0;                // px
    ledvideo::RectI bbox{};
    double centroidX = 0, centroidY = 0;
    int perimeter = 0;           // 4-connected boundary edges
    double circularity = 0;      // 4*pi*area/perimeter^2, 0..1
    double meanLuma = 0;         // 0..255
    bool touchesBorder = false;
    bool operator==(const Component&) const = default;
};
// 4- or 8-connected foreground components (luma > threshold), sorted by
// descending area. `minArea` drops specks.
std::vector<Component> connectedComponents(const ledvideo::Frame& f,
                                           int threshold = 127,
                                           bool eightConnected = true,
                                           int minArea = 1);
// Colour-labelled rendering (deterministic palette, black background).
ledvideo::Frame labelComponents(const ledvideo::Frame& f, int threshold = 127,
                                bool eightConnected = true, int minArea = 1);

// ---- watershed -----------------------------------------------------------------
// Marker watershed on luma (priority flood from markers, lowest luma
// first): markers are grayscale labels (0 = unmarked, >0 = basin id).
// Returns label ids per pixel (same size); empty on mismatch/invalid or
// when there is no marker. Ridges fall on bright divides.
std::vector<int> watershed(const ledvideo::Frame& f,
                           const std::vector<int>& markers);

} // namespace lumen::media12

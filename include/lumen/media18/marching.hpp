#pragma once
// LUMEN media18 — marching-squares iso-contours on virtual scalar
// fields: linear-interpolated edge crossings, asymptotic-decider saddle
// disambiguation, segment chaining into open/closed polylines with
// length + signed area, analytic mock fields (circle SDF, metaballs)
// and an overlay renderer. Pure math: no capture, display, projector,
// LED or DMX output; plans are suggest-only.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media18 {

inline constexpr bool kMarchingMockOnly = true;
std::string marchingMockDisclaimer();

struct ScalarField {
    int width = 0, height = 0;
    std::vector<double> values;  // row-major, size width*height
    [[nodiscard]] bool valid() const {
        return width > 0 && height > 0 &&
               values.size() == std::size_t(width) * std::size_t(height);
    }
    [[nodiscard]] double at(int x, int y) const;
    bool set(int x, int y, double v);
    [[nodiscard]] double minValue() const;
    [[nodiscard]] double maxValue() const;
    [[nodiscard]] double meanValue() const;
    // Value at a quantile in [0,1] of the sorted samples.
    [[nodiscard]] std::optional<double> quantile(double q) const;
    // Bilinear sample at fractional pixel coordinates (clamped).
    [[nodiscard]] double sample(double x, double y) const;
};
// Mock analytic fields (deterministic, in-memory only).
ScalarField circleSdfField(int w, int h, double cx, double cy, double radius);
ScalarField metaballField(int w, int h,
                          const std::vector<std::pair<double, double>>& centres,
                          double radius);
ScalarField lumaField(const ledvideo::Frame& frame);
ScalarField gaussianField(int w, int h, double cx, double cy, double sigma);

struct IsoSegment {
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    [[nodiscard]] double length() const;
};
// All iso segments; crossings are exact for linear fields. Invalid
// field or non-finite iso -> empty.
std::vector<IsoSegment> marchingSquares(const ScalarField& field, double iso);
double totalSegmentLength(const std::vector<IsoSegment>& segments);

struct IsoPolyline {
    std::vector<std::pair<double, double>> points;
    bool closed = false;
    [[nodiscard]] double length() const;      // includes closing edge
    [[nodiscard]] double signedArea() const;  // shoelace; 0 if open/<3 pts
    [[nodiscard]] std::pair<double, double> centroid() const;
};
// Chain segments by matching endpoints within eps into polylines,
// longest first. Closed loops do not repeat the first point.
std::vector<IsoPolyline> chainSegments(const std::vector<IsoSegment>& segments,
                                       double eps = 1e-6);

struct ContourStats {
    std::size_t segmentCount = 0, polylineCount = 0, closedCount = 0;
    double totalLength = 0, largestArea = 0, longestPolyline = 0;
    bool valid = false;
};
ContourStats contourStats(const ScalarField& field, double iso);

// Virtual overlay: field as grayscale with iso segments drawn in colour.
ledvideo::Frame renderIsoOverlay(const ScalarField& field, double iso,
                                 ledvideo::Pixel colour = {34, 211, 238, 255});

struct IsoPlan {
    double suggestedIso = 0;
    std::size_t expectedSegments = 0;
    bool suggestOnly = true, valid = false;
    std::string note;
};
// Suggest-only iso choice at a field quantile (default median-ish 0.5),
// with the measured segment count at that level. Never auto-applied.
IsoPlan suggestIsoPlan(const ScalarField& field, double quantile = 0.5);

}  // namespace lumen::media18

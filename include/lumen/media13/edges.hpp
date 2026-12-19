#pragma once
// LUMEN media13 — edge & shape depth: gradient operators (Sobel / Scharr /
// Prewitt / Roberts) with Gaussian pre-blur, Canny pipeline (non-maximum
// suppression + double-threshold hysteresis), Laplacian / LoG / DoG
// zero-crossings, Moore-boundary contour tracing, Douglas-Peucker polygon
// approximation, convex hull, minimum-area rotated rectangle, Hu moments,
// Hough line transform with segment extraction, overlays and a
// suggest-only edge plan. Pure math on caller-supplied virtual frames:
// no camera, capture, display, projector, LED, DMX or network output.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media13 {

struct PointD {
    double x = 0, y = 0;
    bool operator==(const PointD&) const = default;
};

// ---- gradients ---------------------------------------------------------------
enum class GradientOperator { Sobel, Scharr, Prewitt, Roberts };
std::string toString(GradientOperator op);
std::optional<GradientOperator> gradientOperatorFromString(const std::string& s);

struct GradientField {
    int width = 0, height = 0;
    std::vector<double> gx, gy;          // luma levels per px (signed)
    std::vector<double> magnitude;       // hypot(gx, gy)
    std::vector<double> orientationDeg;  // gradient direction, -180..180
    bool valid() const {
        std::size_t n = std::size_t(width) * std::size_t(height);
        return width > 0 && height > 0 && gx.size() == n && gy.size() == n &&
               magnitude.size() == n && orientationDeg.size() == n;
    }
    double magnitudeAt(int x, int y) const; // 0 outside
    double maxMagnitude() const;
    // Fraction of pixels with magnitude >= threshold (0..1).
    double edgeDensity(double threshold) const;
    // Magnitude percentile over all pixels, p in 0..1 (nearest-rank).
    double magnitudePercentile(double p) const;
};
// Separable Gaussian pre-blur when blurSigma > 0 (clamped 0..4).
GradientField computeGradient(const ledvideo::Frame& f,
                              GradientOperator op = GradientOperator::Sobel,
                              double blurSigma = 0);
// Grayscale magnitude (auto-scaled to the field maximum when maxMag <= 0).
ledvideo::Frame magnitudeToFrame(const GradientField& g, double maxMag = 0);
// False-colour orientation (hue = direction, value = magnitude).
ledvideo::Frame orientationToFrame(const GradientField& g);

// ---- Canny ---------------------------------------------------------------------
// Direction-quantised non-maximum suppression; returns thinned magnitudes
// (same size as the field, empty when invalid).
std::vector<double> nonMaximumSuppression(const GradientField& g);
// Double-threshold hysteresis on a magnitude map: strong pixels
// (>= high) seed, weak pixels (>= low) survive only when 8-connected to a
// strong pixel through weak pixels. Binary white-on-black frame.
ledvideo::Frame hysteresisThreshold(const std::vector<double>& mag, int width,
                                    int height, double low, double high);
// Full Canny: blur -> gradient -> NMS -> hysteresis. Thresholds are in
// gradient-magnitude units (normalised operators: a unit ramp gives
// magnitude 1, an unblurred step edge of height h peaks near h/2).
// Invalid frame -> invalid frame.
ledvideo::Frame canny(const ledvideo::Frame& f, double low, double high,
                      double blurSigma = 1.0,
                      GradientOperator op = GradientOperator::Sobel);

// ---- second derivatives ----------------------------------------------------------
// Signed response maps (row-major, width*height; empty when invalid).
std::vector<double> laplacianResponse(const ledvideo::Frame& f);
std::vector<double> logResponse(const ledvideo::Frame& f, double sigma = 1.4);
std::vector<double> dogResponse(const ledvideo::Frame& f, double sigma1 = 1.0,
                                double sigma2 = 1.6);
// Zero-crossing pixels of a response map whose local slope (max |diff| to a
// 4-neighbour across the crossing) reaches minSlope. Binary frame.
ledvideo::Frame zeroCrossings(const std::vector<double>& resp, int width,
                              int height, double minSlope = 1.0);

// ---- contours & polygons -----------------------------------------------------------
struct Contour {
    std::vector<PointD> points; // ordered boundary pixel centres
    bool closed = true;
    double area = 0;            // |shoelace| of the boundary polygon, px^2
    double perimeter = 0;       // chain length (diagonals count sqrt(2))
    PointD centroid{};
    ledvideo::RectI bbox{};
    double circularity = 0;     // 4*pi*area/perimeter^2, 0..1
    bool operator==(const Contour&) const = default;
};
// Moore-boundary tracing of every foreground component (luma > threshold),
// largest area first. Components below minPoints boundary points are dropped.
std::vector<Contour> traceContours(const ledvideo::Frame& f, int threshold = 127,
                                   int minPoints = 4);

double polygonArea(const std::vector<PointD>& pts);      // signed shoelace
double polygonPerimeter(const std::vector<PointD>& pts, bool closed = true);
PointD polygonCentroid(const std::vector<PointD>& pts);  // area centroid
// Douglas-Peucker simplification; epsilon in px. Closed polygons keep their
// shape (split at the point farthest from the first vertex).
std::vector<PointD> approximatePolygon(const std::vector<PointD>& pts,
                                       double epsilon, bool closed = true);
// Andrew monotone-chain convex hull, counter-clockwise in math orientation
// (screen-clockwise), no repeated closing point.
std::vector<PointD> convexHull(std::vector<PointD> pts);

struct RotatedRect {
    PointD center{};
    double width = 0, height = 0; // width = long side, along angleDeg
    double angleDeg = 0;          // -90..90
    double area() const { return width * height; }
    std::array<PointD, 4> corners() const;
    bool operator==(const RotatedRect&) const = default;
};
// Minimum-area enclosing rectangle (rotating calipers over the hull).
// Empty input -> zero rect.
RotatedRect minAreaRect(const std::vector<PointD>& pts);

// Hu invariant moments of the foreground mask (luma > threshold).
struct HuMoments {
    std::array<double, 7> hu{};    // raw invariants
    std::array<double, 7> logHu{}; // -sign(hu)*log10(|hu|), 0 when hu == 0
    double area = 0;               // foreground px
    PointD centroid{};
    bool valid = false;
};
HuMoments huMoments(const ledvideo::Frame& f, int threshold = 127);
// L1 distance between log-Hu vectors (shape dissimilarity; 0 = identical).
double huDistance(const HuMoments& a, const HuMoments& b);

// ---- Hough lines ---------------------------------------------------------------------
struct HoughLine {
    double rho = 0;       // signed distance from origin, px
    double thetaDeg = 0;  // normal angle, 0..180
    int votes = 0;
    bool operator==(const HoughLine&) const = default;
};
// Standard (rho, theta) accumulator over edge pixels (luma > threshold)
// with peak non-maximum suppression, strongest first.
std::vector<HoughLine> houghLines(const ledvideo::Frame& edges, int voteThreshold,
                                  int maxLines = 16, double thetaStepDeg = 1.0);
struct LineSegment {
    PointD a{}, b{};
    double length = 0;
    double angleDeg = 0; // direction of a->b, -180..180
    int support = 0;     // edge pixels on the segment
    bool operator==(const LineSegment&) const = default;
};
// Project edge pixels onto each Hough line and split into runs
// (gap <= maxGap), keeping runs at least minLength long.
std::vector<LineSegment> lineSegments(const ledvideo::Frame& edges,
                                      const std::vector<HoughLine>& lines,
                                      double minLength = 20, double maxGap = 4,
                                      double maxDistance = 1.5);

// ---- overlays ---------------------------------------------------------------------------
ledvideo::Frame drawContours(const ledvideo::Frame& base,
                             const std::vector<Contour>& contours,
                             ledvideo::Pixel color = {34, 211, 238, 255},
                             bool drawPoints = false);
ledvideo::Frame drawSegments(const ledvideo::Frame& base,
                             const std::vector<LineSegment>& segments,
                             ledvideo::Pixel color = {99, 102, 241, 255});

// ---- suggest-only plan ---------------------------------------------------------------------
struct EdgePlan {
    double suggestedLow = 0, suggestedHigh = 0; // Canny thresholds
    double suggestedSigma = 1.0;
    double edgeDensity01 = 0;  // at the suggested low threshold
    double noiseSigma = 0;     // robust gradient-noise estimate (MAD)
    double confidence01 = 0;
    std::string reason;
    bool operator==(const EdgePlan&) const = default;
    std::string serialize() const;
    static std::optional<EdgePlan> parse(const std::string& text);
};
// Percentile-based threshold proposal from the magnitude distribution.
// Never applies anything.
EdgePlan suggestEdgePlan(const ledvideo::Frame& f);

} // namespace lumen::media13

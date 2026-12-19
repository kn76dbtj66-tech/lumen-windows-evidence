#pragma once
// LUMEN media13 — segmentation depth: Otsu (single + multi-level via DP),
// integral-image adaptive thresholding, SLIC superpixels in CIELAB+xy with
// connectivity enforcement, region statistics / adjacency graph, greedy
// region merging, tolerance flood fill, mask scoring and a suggest-only
// superpixel plan. Pure math on caller-supplied virtual frames: no camera,
// capture, display, projector, LED, DMX or network output.
#include "lumen/ledvideo/frame.hpp"
#include "lumen/media13/edges.hpp" // PointD
#include <optional>
#include <string>
#include <vector>

namespace lumen::media13 {

// ---- thresholding ------------------------------------------------------------------
// Otsu threshold on luma (0..255). Uniform frame -> its own luma level.
int otsuThreshold(const ledvideo::Frame& f);
// Multi-level Otsu: `classes` in 2..4, returns classes-1 ascending
// thresholds maximising between-class variance (exact DP over the
// histogram). Invalid frame / classes -> empty.
std::vector<int> otsuMultiThreshold(const ledvideo::Frame& f, int classes);
// Binary white-on-black; invert flips the comparison.
ledvideo::Frame thresholdFrame(const ledvideo::Frame& f, int threshold,
                               bool invert = false);

enum class AdaptiveMethod { Mean, Gaussian };
std::string toString(AdaptiveMethod m);
std::optional<AdaptiveMethod> adaptiveMethodFromString(const std::string& s);
// Local threshold: white where luma > localMean(radius) - offset.
// Mean uses an integral image; Gaussian a separable blur (sigma = radius/2).
ledvideo::Frame adaptiveThreshold(const ledvideo::Frame& f, int radius = 8,
                                  double offset = 5,
                                  AdaptiveMethod method = AdaptiveMethod::Mean);
// Class map from ascending thresholds: label = number of thresholds the
// pixel's luma exceeds (0..thresholds.size()), rendered as gray steps.
ledvideo::Frame quantizeByThresholds(const ledvideo::Frame& f,
                                     const std::vector<int>& thresholds);

// ---- label maps ----------------------------------------------------------------------
struct LabelMap {
    int width = 0, height = 0;
    std::vector<int> labels; // 0..count-1
    int count = 0;
    bool valid() const {
        return width > 0 && height > 0 && count >= 0 &&
               labels.size() == std::size_t(width) * std::size_t(height);
    }
    int at(int x, int y) const; // -1 outside
    std::vector<int> areas() const; // per-label pixel counts
};

struct SuperpixelOptions {
    int count = 100;          // target superpixels, clamped 1..width*height
    double compactness = 10;  // spatial weight m, clamped 0.1..100
    int iterations = 10;      // clamped 1..50
    bool enforceConnectivity = true;
    bool operator==(const SuperpixelOptions&) const = default;
    std::string serialize() const;
    static std::optional<SuperpixelOptions> parse(const std::string& text);
};
// SLIC: k-means in (L,a,b,x,y) with 2S x 2S search windows, seeds on a
// regular grid perturbed to the lowest local gradient. Deterministic.
LabelMap slicSuperpixels(const ledvideo::Frame& f,
                         const SuperpixelOptions& opt = {});
// Split every label into its 4-connected components and relabel 0..n-1;
// components smaller than minArea are absorbed by their largest neighbour.
LabelMap enforceLabelConnectivity(const LabelMap& in, int minArea = 1);

// ---- regions ---------------------------------------------------------------------------
struct RegionStats {
    int label = 0;
    int area = 0;
    double meanR = 0, meanG = 0, meanB = 0; // 0..255
    double meanLuma = 0;
    PointD centroid{};
    ledvideo::RectI bbox{};
    int perimeter = 0; // boundary edges against other labels / frame edge
    bool touchesBorder = false;
    bool operator==(const RegionStats&) const = default;
};
std::vector<RegionStats> regionStats(const ledvideo::Frame& f,
                                     const LabelMap& labels);

struct RegionEdge {
    int a = 0, b = 0;            // a < b
    int borderLength = 0;        // shared boundary edges
    double colorDistance = 0;    // Euclidean mean-RGB distance, 0..441
    bool operator==(const RegionEdge&) const = default;
};
// Region adjacency graph, sorted by ascending colour distance.
std::vector<RegionEdge> regionAdjacency(const ledvideo::Frame& f,
                                        const LabelMap& labels);
// Greedy agglomerative merging: repeatedly union the closest adjacent pair
// while its (recomputed) mean-colour distance stays <= maxColorDistance.
LabelMap mergeRegions(const ledvideo::Frame& f, const LabelMap& labels,
                      double maxColorDistance);

ledvideo::Frame renderMeanColor(const ledvideo::Frame& f, const LabelMap& labels);
ledvideo::Frame renderBoundaries(const ledvideo::Frame& base,
                                 const LabelMap& labels,
                                 ledvideo::Pixel color = {34, 211, 238, 255});
// Deterministic false-colour label rendering (black only when invalid).
ledvideo::Frame renderLabels(const LabelMap& labels);

// ---- flood fill & mask scoring ------------------------------------------------------------
enum class Connectivity { Four, Eight };
// Mask of pixels reachable from the seed whose colour distance to the
// *seed* colour stays within tolerance (0..441). White-on-black.
ledvideo::Frame floodFillMask(const ledvideo::Frame& f, int seedX, int seedY,
                              double tolerance = 32,
                              Connectivity conn = Connectivity::Four);
// Same region, recoloured in a copy of the frame.
ledvideo::Frame floodFillReplace(const ledvideo::Frame& f, int seedX, int seedY,
                                 ledvideo::Pixel color, double tolerance = 32,
                                 Connectivity conn = Connectivity::Four);

struct MaskScore {
    double iou = 0, dice = 0, precision = 0, recall = 0; // 0..1
    long long truePos = 0, falsePos = 0, falseNeg = 0, trueNeg = 0;
    bool valid = false;
    bool operator==(const MaskScore&) const = default;
};
// Foreground = luma > 127 in both frames; same size required.
MaskScore scoreMask(const ledvideo::Frame& predicted,
                    const ledvideo::Frame& truth);

// ---- suggest-only plan -----------------------------------------------------------------------
struct SuperpixelPlan {
    int suggestedCount = 0;
    double suggestedCompactness = 10;
    double meanRegionAreaPx = 0;
    double colorVariance = 0; // mean within-region variance at the suggestion
    double confidence01 = 0;
    std::string reason;
    bool operator==(const SuperpixelPlan&) const = default;
    std::string serialize() const;
    static std::optional<SuperpixelPlan> parse(const std::string& text);
};
// Propose a count from a target region size and frame detail (gradient
// energy). Never applies anything.
SuperpixelPlan suggestSuperpixelPlan(const ledvideo::Frame& f,
                                     double targetRegionPx = 256);

} // namespace lumen::media13

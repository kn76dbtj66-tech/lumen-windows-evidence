#pragma once
// LUMEN media10 — stitching / alignment depth: phase-correlation shift
// estimation, normalized-cross-correlation template matching, overlap
// exposure-gain suggestion, feather + multi-band (Laplacian pyramid)
// seam blending, minimum-cost seam search, ghost scoring and panorama
// canvas planning. Alignment/exposure results are suggest-only values
// for the operator; no camera/PTZ/display/projector is driven and no
// transform is auto-applied to a show.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <utility>
#include <vector>

namespace lumen::media10 {

struct ShiftEstimate {
    int dx = 0, dy = 0;     // b(x,y) ~= a(x-dx, y-dy)
    double response = 0;    // peak strength 0..1 (confidence proxy)
    bool valid = false;
};
// Phase correlation. Frames must share power-of-two dimensions.
// Identical frames -> (0,0) with response ~1.
ShiftEstimate phaseCorrelationShift(const ledvideo::Frame& a, const ledvideo::Frame& b);

struct TemplateMatch {
    int x = 0, y = 0;       // top-left of best match in the frame
    double score = -1;      // NCC -1..1
    bool valid = false;
};
// Brute-force NCC template search over luma. Template must fit inside.
TemplateMatch templateMatch(const ledvideo::Frame& frame, const ledvideo::Frame& templ);
// NCC of two same-size frames (or -2 when undefined: size mismatch / flat).
double normalizedCrossCorrelation(const ledvideo::Frame& a, const ledvideo::Frame& b);

// Overlap rectangle of b (placed at shift dx,dy relative to a) in a's
// coordinates; empty rect (w or h <= 0) when there is no overlap.
ledvideo::RectI overlapRect(int aw, int ah, int bw, int bh, int dx, int dy);
// Suggest-only multiplicative gain aligning b's overlap luma to a's
// (median ratio, clamped 0.25..4). nullopt without usable overlap.
std::optional<double> suggestOverlapGain(const ledvideo::Frame& a,
                                         const ledvideo::Frame& b, int dx, int dy);
// Mean absolute luma difference in the overlap, 0..1: high values flag
// ghosting / moving subjects across the seam. -1 without overlap.
double ghostScore(const ledvideo::Frame& a, const ledvideo::Frame& b, int dx, int dy);

// ---- seam blending (same-size frames) --------------------------------------------
// Linear feather across a vertical seam at seamX over featherWidth px.
ledvideo::Frame featherBlend(const ledvideo::Frame& a, const ledvideo::Frame& b,
                             int seamX, int featherWidth);
// Multi-band blend with a grayscale mask (white = take a, black = take b)
// via Laplacian pyramids; levels clamped to what the size supports.
ledvideo::Frame multiBandBlend(const ledvideo::Frame& a, const ledvideo::Frame& b,
                               const ledvideo::Frame& mask, int levels = 4);
// Gaussian pyramid level (half size, 5-tap kernel); invalid if too small.
ledvideo::Frame pyramidDown(const ledvideo::Frame& frame);
ledvideo::Frame pyramidUp(const ledvideo::Frame& frame, int w, int h);

// ---- minimum-cost seam -------------------------------------------------------------
struct SeamPath {
    std::vector<int> xPerRow; // seam column for each row
    double totalCost = 0;
    bool valid = false;
};
// Dynamic-programming vertical seam minimizing |a-b| luma difference
// inside the column range [x0, x1] (clamped). Suggest-only path.
SeamPath findVerticalSeam(const ledvideo::Frame& a, const ledvideo::Frame& b,
                          int x0, int x1);
// Blend along a seam path with a small feather around it.
ledvideo::Frame blendAlongSeam(const ledvideo::Frame& a, const ledvideo::Frame& b,
                               const SeamPath& seam, int featherWidth = 4);

// ---- panorama planning --------------------------------------------------------------
struct PanoramaPlan {
    int canvasW = 0, canvasH = 0;
    std::vector<std::pair<int,int>> offsets; // per input frame, canvas coords
    double coverage = 0;  // covered fraction of the canvas (approx, rect union)
    bool valid = false;
};
// sizes[i] placed at shifts[i] relative to frame 0. Suggest-only layout.
PanoramaPlan planPanorama(const std::vector<std::pair<int,int>>& sizes,
                          const std::vector<std::pair<int,int>>& shifts);
// Render the planned panorama with feathered overlaps (later frames
// blend over earlier ones by distance-to-edge weight). Virtual only.
ledvideo::Frame renderPanorama(const std::vector<ledvideo::Frame>& frames,
                               const PanoramaPlan& plan);

} // namespace lumen::media10

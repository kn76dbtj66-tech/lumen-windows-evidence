#pragma once
// LUMEN media11 — dense optical-flow depth: Horn-Schunck global flow,
// Lucas-Kanade local flow with per-pixel confidence, block-matching
// flow, backward warping by a flow field, divergence/curl maps,
// forward-backward consistency, dominant (camera) motion estimation and
// compensation, motion masks and colour-wheel / arrow overlays.
// Flow convention: field(x,y) = (u,v) means the scene point at (x,y) in
// `prev` moved to (x+u, y+v) in `cur`. Analysis of caller-supplied
// virtual frames only: no camera/PTZ is driven, no tracking output is
// sent anywhere, motion compensation is a value, never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <utility>
#include <vector>

namespace lumen::media11 {

struct FlowField {
    int w = 0, h = 0;
    std::vector<float> u, v; // px/frame, row-major
    bool valid() const {
        return w > 0 && h > 0 && u.size() == std::size_t(w) * std::size_t(h) &&
               v.size() == u.size();
    }
    std::pair<double, double> at(int x, int y) const; // (0,0) outside
    double magnitudeAt(int x, int y) const;
};
FlowField makeFlow(int w, int h); // zero field; invalid if w/h <= 0

// Horn-Schunck: globally smooth flow minimizing brightness-constancy +
// alpha^2 * smoothness. iterations clamped 1..2000, alpha > 0 (larger =
// smoother). Same-size frames required, else invalid field.
FlowField hornSchunckFlow(const ledvideo::Frame& prev, const ledvideo::Frame& cur,
                          int iterations = 100, double alpha = 1.0);

struct LucasKanadeResult {
    FlowField flow;
    std::vector<float> confidence; // 0..1, from structure-tensor eigenvalues
    bool valid() const { return flow.valid() && confidence.size() == flow.u.size(); }
};
// Dense Lucas-Kanade over a (2*radius+1)^2 window per pixel; aperture /
// flat areas get ~0 flow and ~0 confidence instead of garbage.
LucasKanadeResult lucasKanadeFlow(const ledvideo::Frame& prev,
                                  const ledvideo::Frame& cur, int radius = 2);
// Block matching: each blockSize x blockSize block of `prev` is matched
// in `cur` within +-searchRadius px (SAD on luma); the winning integer
// displacement fills the block. Robust for larger motions.
FlowField blockMatchingFlow(const ledvideo::Frame& prev, const ledvideo::Frame& cur,
                            int blockSize = 8, int searchRadius = 8);

// Backward warp: out(x,y) = f(x - scale*u, y - scale*v), bilinear.
// With scale=1 and flow prev->cur this predicts `cur` from `prev`;
// scale=0.5 gives the midpoint frame. Exposed areas sample clamped
// edges. Size mismatch -> invalid frame.
ledvideo::Frame warpByFlow(const ledvideo::Frame& f, const FlowField& flow,
                           double scale = 1.0);
// Mean absolute luma error of warpByFlow(prev, flow) vs cur, 0..255;
// -1 on mismatch. The standard flow quality number.
double flowWarpError(const ledvideo::Frame& prev, const ledvideo::Frame& cur,
                     const FlowField& flow);

// ---- field analysis ---------------------------------------------------------------
struct FlowStats {
    double meanU = 0, meanV = 0;
    double meanMagnitude = 0, maxMagnitude = 0;
    double meanDivergence = 0; // >0 expanding (zoom-in / approaching)
    double meanCurl = 0;       // rotation, sign = direction
    double movingFraction = 0; // magnitude > 0.5 px
    bool valid = false;
};
FlowStats flowStats(const FlowField& flow);
std::vector<float> divergenceMap(const FlowField& flow); // empty if invalid
std::vector<float> curlMap(const FlowField& flow);
// Median flow = dominant/global (camera) motion estimate.
std::pair<double, double> dominantMotion(const FlowField& flow);
// Field with the dominant motion subtracted (residual/object motion).
FlowField compensateGlobalMotion(const FlowField& flow);
// Non-zero where magnitude >= thresholdPx.
std::vector<std::uint8_t> motionMask(const FlowField& flow, double thresholdPx = 1.0);
// Forward-backward consistency: mean |fwd + bwd(x+fwd)| in px over the
// field (-1 on mismatch); mask marks pixels with error <= maxErrorPx.
double forwardBackwardError(const FlowField& fwd, const FlowField& bwd);
std::vector<std::uint8_t> consistencyMask(const FlowField& fwd, const FlowField& bwd,
                                          double maxErrorPx = 1.0);

// ---- operator overlays (virtual renders) -------------------------------------------
// Standard colour wheel: hue = direction, saturation/value = magnitude
// (normalized by maxMagnitude; <=0 = field maximum). Still = white-ish
// grey at zero magnitude is avoided: zero renders black.
ledvideo::Frame renderFlow(const FlowField& flow, double maxMagnitude = 0.0);
// Arrows on a dimmed copy of `base`, one per stepPx grid cell, length
// proportional to magnitude (clamped to the cell).
ledvideo::Frame renderFlowArrows(const ledvideo::Frame& base, const FlowField& flow,
                                 int stepPx = 8,
                                 ledvideo::Pixel color = {34, 211, 238, 255});

} // namespace lumen::media11

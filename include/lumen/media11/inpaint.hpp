#pragma once
// LUMEN media11 — inpainting / seamless-clone depth: hole masks,
// diffusion (Laplace) inpainting with push-pull initialization,
// fast-marching (Telea-style layer-by-layer) inpainting, Poisson
// seamless cloning with normal/mixed gradients, hot/dead defect-pixel
// detection + repair, and a boundary-continuity quality score.
// Caller-supplied virtual frames only; repaired frames are values for
// the operator — nothing is captured, displayed or output.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <vector>

namespace lumen::media11 {

struct HoleMask {
    int w = 0, h = 0;
    std::vector<std::uint8_t> v; // non-zero = hole (to be filled)
    bool valid() const {
        return w > 0 && h > 0 && v.size() == std::size_t(w) * std::size_t(h);
    }
    bool at(int x, int y) const; // false outside / invalid
    std::size_t count() const;
    double coverage01() const; // 0 when invalid
};
HoleMask makeHoleMask(int w, int h, bool filled = false);
HoleMask holeMaskFromRect(int w, int h, ledvideo::RectI rect); // clipped
// Grow the hole by `iterations` px (4-connected dilation).
HoleMask dilateHoleMask(const HoleMask& m, int iterations = 1);

// Diffusion inpainting: hole pixels solve Laplace's equation (harmonic
// fill) by Gauss-Seidel relaxation from a push-pull (pyramid)
// initialization, so few iterations already look smooth. Known pixels
// are returned bit-identical. Empty mask -> copy; full mask or size
// mismatch -> invalid frame. iterations clamped 0..10000.
ledvideo::Frame inpaintDiffusion(const ledvideo::Frame& f, const HoleMask& mask,
                                 int iterations = 200);
// Fast-marching inpainting (Telea-style): pixels are filled in order of
// distance from the hole boundary, each as a distance/gradient-weighted
// average of already-known neighbours within `radius` px. Preserves
// isophote direction better than plain diffusion on structured holes.
ledvideo::Frame inpaintFastMarching(const ledvideo::Frame& f, const HoleMask& mask,
                                    int radius = 3);

// ---- Poisson seamless cloning ---------------------------------------------------
enum class GradientMode { Normal, Mixed };
// Paste `src` into `dst` at (offsetX, offsetY) over the src-sized
// `mask` region, solving the Poisson equation so src gradients are
// kept but boundary values match dst (no visible seam / colour step).
// Mixed takes, per edge, the stronger of src/dst gradients (keeps dst
// texture showing through). Region clipped to dst; empty overlap or
// invalid input -> copy of dst (invalid dst -> invalid).
ledvideo::Frame poissonBlend(const ledvideo::Frame& src, const ledvideo::Frame& dst,
                             const HoleMask& mask, int offsetX, int offsetY,
                             GradientMode mode = GradientMode::Normal,
                             int iterations = 400);

// ---- defect pixels ---------------------------------------------------------------
struct DefectPoint {
    int x = 0, y = 0;
    bool hot = true; // true: brighter than neighbours; false: dead/dark
    double deviation = 0; // |luma - neighbour median|, 0..255
    bool operator==(const DefectPoint&) const = default;
};
// Pixels whose luma deviates from the median of their 8 neighbours by
// more than `threshold` levels while the neighbourhood itself is
// locally consistent (so real edges/texture are not flagged).
std::vector<DefectPoint> detectDefectPixels(const ledvideo::Frame& f,
                                            double threshold = 40.0);
// Replace defect pixels by the median colour of their neighbours.
ledvideo::Frame repairDefects(const ledvideo::Frame& f,
                              const std::vector<DefectPoint>& defects);
// detect + repair in one call; optionally reports how many were fixed.
ledvideo::Frame autoRepairDefects(const ledvideo::Frame& f, double threshold = 40.0,
                                  std::size_t* repairedCount = nullptr);

// Mean absolute luma step across the hole boundary (inside pixel vs
// outside neighbour), 0..255: lower = more seamless fill. -1 when the
// mask has no boundary or sizes mismatch.
double boundaryContinuity(const ledvideo::Frame& f, const HoleMask& mask);

} // namespace lumen::media11

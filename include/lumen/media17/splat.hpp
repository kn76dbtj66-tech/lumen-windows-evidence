#pragma once
// LUMEN media17 — 2D Gaussian splatting on virtual frames: anisotropic
// splats (position / scale / rotation / colour / opacity) rendered
// back-to-front with 3-sigma bounding boxes and tile binning, a
// residual-driven fit that adapts splats to a target frame (Gauss-Newton
// colour updates, residual-centroid moves, error-driven splitting), pruning and
// text serialisation. CPU mock renderer only: no GPU, display,
// projector, LED or DMX output. Plans are suggest-only.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media17 {

struct Splat2D {
    double x = 0, y = 0;          // centre, px
    double scaleX = 4, scaleY = 4;  // sigma along local axes, px (>0)
    double rotationDeg = 0;
    double r = 1, g = 1, b = 1;   // colour 0..1
    double opacity = 0.9;         // 0..1
    bool operator==(const Splat2D&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] double area() const;  // pi * sx * sy (1-sigma ellipse)
    // Squared Mahalanobis distance of a point (0 at centre, 9 at 3 sigma).
    [[nodiscard]] double mahalanobis2(double px, double py) const;
    // Gaussian weight * opacity at a point, 0 beyond 3 sigma.
    [[nodiscard]] double weightAt(double px, double py) const;
    // Axis-aligned bounding box of the 3-sigma ellipse, clipped to w x h.
    [[nodiscard]] ledvideo::RectI bounds(int w, int h) const;
};

struct SplatScene {
    int width = 0, height = 0;
    std::vector<Splat2D> splats;  // back-to-front painter order
    ledvideo::Pixel background{0, 0, 0, 255};
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double meanOpacity() const;
    [[nodiscard]] double totalArea() const;
    // Estimated storage: 9 doubles per splat as float32 in a file.
    [[nodiscard]] std::size_t estimatedBytes() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<SplatScene> parse(const std::string& text);
};

// Alpha-over compositing in painter order. Invalid scene -> invalid frame.
ledvideo::Frame renderSplats(const SplatScene& scene);

struct TileBinning {
    int tileSize = 16;
    int tilesX = 0, tilesY = 0;
    std::vector<int> splatsPerTile;
    int maxPerTile = 0;
    std::size_t totalTouches = 0;  // sum over splats of tiles overlapped
    bool valid = false;
    [[nodiscard]] double meanPerTile() const;
};
// Which tiles each splat's 3-sigma box touches — the render-cost model a
// tiled rasteriser would pay. Mock accounting only.
TileBinning binSplats(const SplatScene& scene, int tileSize = 16);

struct SplatFitOptions {
    int splatCount = 256;
    int iterations = 24;     // EM refinement rounds after splitting
    bool splitByError = true;
    bool operator==(const SplatFitOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct SplatFitResult {
    SplatScene scene;
    double initialMse = 0;   // grid-initialised scene, before refinement
    double finalMse = 0;     // after EM + splitting (0..1 per channel)
    double finalPsnrDb = 0;  // capped at 99 for an exact fit
    int splitsPerformed = 0;
    bool ok = false;
    std::vector<std::string> issues;
};
// Fit splats to a frame: coarse grid seed, split the worst-fitting splat
// until the budget is met, then refine colour/position against the
// rendered residual, keeping the best scene seen.
// Deterministic; finalMse is measured by actually rendering the scene.
SplatFitResult fitSplats(const ledvideo::Frame& target,
                         const SplatFitOptions& o = {});

// Drop splats below an opacity floor or above an area ceiling.
SplatScene pruneSplats(const SplatScene& scene, double minOpacity,
                       double maxAreaPx = 1e18);
// Mean squared error between a frame and a rendered scene (-1 invalid).
double splatSceneMse(const ledvideo::Frame& target, const SplatScene& scene);

// ---- suggest-only plan ---------------------------------------------------------
struct SplatPlan {
    int splatCount = 256;
    int iterations = 24;
    double detailScore = 0;  // gradient energy of the analysed frame
    std::size_t estimatedBytes = 0;
    std::string rationale;
    bool operator==(const SplatPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<SplatPlan> parse(const std::string& text);
};
// More splats for detailed frames, scaled by pixel count.
SplatPlan suggestSplatPlan(const ledvideo::Frame& frame);

}  // namespace lumen::media17

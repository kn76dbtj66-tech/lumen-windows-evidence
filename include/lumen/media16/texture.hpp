#pragma once
// LUMEN media16 — exemplar-based texture synthesis: image quilting with
// minimum-cost seam cuts, PatchMatch-style nearest-neighbour fields,
// texture statistics (autocorrelation / periodicity / tileability) and
// seamless-tile repair. Virtual frames only: no file I/O, decoder,
// encoder, display/projector/LED/DMX/network output. Plans are
// suggest-only and never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media16 {

// ---- minimum-cost seam (dynamic programming) ----------------------------------
// Cost surface is row-major w*h. A vertical seam picks one column per row,
// moving at most one column per step; returns the column per row and the
// total cost. Empty path if the surface is malformed.
struct SeamPath {
    std::vector<int> positions;  // per row (vertical) / per column (horizontal)
    double totalCost = 0;
    bool valid = false;
};
SeamPath findVerticalSeam(const std::vector<double>& cost, int w, int h);
SeamPath findHorizontalSeam(const std::vector<double>& cost, int w, int h);

// ---- image quilting -------------------------------------------------------------
struct QuiltOptions {
    int tileSize = 32;    // block copied from the sample, px
    int overlap = 8;      // overlap band the seam is cut through, px
    std::uint32_t seed = 1;
    int candidates = 24;  // random candidate blocks scored per placement
    bool operator==(const QuiltOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Grow a larger texture from a small sample. Deterministic for a given
// seed. Invalid sample/options -> invalid frame.
ledvideo::Frame synthesizeQuilt(const ledvideo::Frame& sample, int outW,
                                int outH, const QuiltOptions& o = {});
// Mean squared error of the overlap band between two blocks placed side by
// side (exposed for diagnostics/tests). -1 on malformed input.
double quiltOverlapError(const ledvideo::Frame& sample, int ax, int ay,
                         int bx, int by, int tileSize, int overlap);

// ---- PatchMatch nearest-neighbour field -----------------------------------------
struct Nnf {
    int srcW = 0, srcH = 0, dstW = 0, dstH = 0, patchRadius = 2;
    std::vector<int> sourceIndex;    // per dst pixel: packed src y*srcW+x
    std::vector<double> distance;    // per dst pixel: patch SSD (per pixel)
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double meanDistance() const;
    [[nodiscard]] double medianDistance() const;
};
// Approximate nearest patch in `source` for every pixel of `target`
// (propagation + random search, deterministic for a given seed).
Nnf computePatchMatch(const ledvideo::Frame& source,
                      const ledvideo::Frame& target, int patchRadius = 2,
                      int iterations = 4, std::uint32_t seed = 1);
// Vote-average reconstruction of the target from source patches.
ledvideo::Frame reconstructFromNnf(const ledvideo::Frame& source,
                                   const Nnf& nnf);
// Exact brute-force NNF for small frames (ground truth / verification).
Nnf computePatchMatchExact(const ledvideo::Frame& source,
                           const ledvideo::Frame& target, int patchRadius = 2);

// ---- texture statistics -----------------------------------------------------------
struct TextureStats {
    double meanLuminance = 0, stdLuminance = 0, entropyBits = 0;
    int periodX = 0, periodY = 0;       // 0 = no clear period found
    double periodStrengthX = 0, periodStrengthY = 0;  // autocorr at period
    double tileability = 0;             // 0..1, 1 = perfectly tileable
    bool valid = false;
};
TextureStats analyzeTexture(const ledvideo::Frame& f);
// Normalized luminance autocorrelation for lags 0..maxLag (index = lag).
std::vector<double> autocorrelationX(const ledvideo::Frame& f, int maxLag);
std::vector<double> autocorrelationY(const ledvideo::Frame& f, int maxLag);
// Edge-mismatch score: compares left/right and top/bottom borders.
double tileabilityScore(const ledvideo::Frame& f);
// Cross-fade opposite edges so the frame tiles seamlessly. blendWidth is
// clamped to half the smaller dimension.
ledvideo::Frame makeTileable(const ledvideo::Frame& f, int blendWidth = 16);
// Render a 2x2 tiling preview into a virtual frame (diagnostic only).
ledvideo::Frame tilePreview2x2(const ledvideo::Frame& f);

// Suggest-only plan.
struct TexturePlan {
    int tileSize = 32, overlap = 8, outW = 512, outH = 512;
    bool makeTileableFirst = false;
    double sampleTileability = 0;
    std::string rationale;
    bool operator==(const TexturePlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<TexturePlan> parse(const std::string& text);
};
TexturePlan suggestTexturePlan(const ledvideo::Frame& sample, int outW,
                               int outH);

}  // namespace lumen::media16

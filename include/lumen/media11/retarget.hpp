#pragma once
// LUMEN media11 — content-aware retargeting depth (seam carving):
// gradient/saliency energy maps with protected regions, dynamic-
// programming minimum-energy vertical/horizontal seams, seam removal
// and insertion, iterative content-aware resize to a target size,
// energy/seam overlays for the operator and a suggest-only resize plan
// with an estimated distortion figure. Virtual frames only; nothing is
// resized on a live output and plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <vector>

namespace lumen::media11 {

struct EnergyMap {
    int w = 0, h = 0;
    std::vector<double> e; // row-major, >= 0
    bool valid() const {
        return w > 0 && h > 0 && e.size() == std::size_t(w) * std::size_t(h);
    }
    double at(int x, int y) const; // 0 outside / invalid
    double mean() const;
    double max() const;
};

struct EnergyWeights {
    double gradient = 1.0;   // luma gradient magnitude
    double saturation = 0.5; // colourful pixels are more salient
    double centerBias = 0.25;// mild preference to keep the centre
    double protectBoost = 1000.0; // added where protectMask is set
};
// Energy of a frame. protectMask (optional, w*h, non-zero = protected)
// makes seams avoid those pixels unless no alternative exists.
EnergyMap energyMap(const ledvideo::Frame& f, const EnergyWeights& weights = {},
                    const std::vector<std::uint8_t>& protectMask = {});
// w*h mask with `rect` (clipped) set to 255.
std::vector<std::uint8_t> protectRectMask(int w, int h, ledvideo::RectI rect);

struct CarveSeam {
    std::vector<int> pos; // vertical: x per row; horizontal: y per column
    bool vertical = true;
    double cost = 0;      // total energy along the seam
    bool valid = false;
};
// Minimum-energy seam by DP. Vertical seam has h entries in [0,w),
// consecutive entries differ by at most 1. Invalid energy -> invalid.
CarveSeam findCarveSeam(const EnergyMap& energy, bool vertical = true);
// Remove a seam: result is 1 px narrower (vertical) / shorter.
// Invalid seam or 1-px dimension -> invalid frame.
ledvideo::Frame removeSeam(const ledvideo::Frame& f, const CarveSeam& seam);
// Insert a seam: each seam pixel is duplicated as the average with its
// neighbour, result 1 px wider/taller.
ledvideo::Frame insertSeam(const ledvideo::Frame& f, const CarveSeam& seam);
// Remove/insert the same column/row index in a protect mask alongside a
// frame so protection tracks the carving. Returns resized mask (empty on
// mismatch).
std::vector<std::uint8_t> carveMask(const std::vector<std::uint8_t>& mask,
                                    int w, int h, const CarveSeam& seam,
                                    bool insert);

// Iterative content-aware resize: repeatedly carves the current
// minimum seam (recomputing energy each step), interleaving width and
// height steps proportionally. Target clamped to >=1 and <= 4x the
// source per axis; shrinking below 1 px is refused (invalid frame).
// A protectMask, if given, is carved along with the frame.
ledvideo::Frame contentAwareResize(const ledvideo::Frame& f, int targetW, int targetH,
                                   const EnergyWeights& weights = {},
                                   const std::vector<std::uint8_t>& protectMask = {});

// ---- operator overlays (virtual renders) ---------------------------------------
// Energy as a heat image (black -> indigo -> cyan -> white), normalized
// by the map maximum (protected pixels saturate).
ledvideo::Frame renderEnergyMap(const EnergyMap& energy);
// Seam painted over a dimmed copy of the frame.
ledvideo::Frame renderSeamOverlay(const ledvideo::Frame& f, const CarveSeam& seam,
                                  ledvideo::Pixel color = {255, 64, 64, 255});

// ---- suggest-only plan ------------------------------------------------------------
struct RetargetPlan {
    int removeVertical = 0, removeHorizontal = 0;
    int insertVertical = 0, insertHorizontal = 0;
    double estimatedDistortion01 = 0; // mean seam energy / mean energy, capped
    bool feasible = false;            // target within 1..4x and >= 1 px
    std::string reason;
    bool operator==(const RetargetPlan&) const = default;
};
// Estimate what contentAwareResize would do (simulates the carving on
// energy only for shrinking; insertion distortion is estimated from the
// first seam). Never applies anything.
RetargetPlan planRetarget(const ledvideo::Frame& f, int targetW, int targetH,
                          const EnergyWeights& weights = {});

} // namespace lumen::media11

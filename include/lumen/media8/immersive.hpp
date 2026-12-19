#pragma once
// LUMEN media8 — immersive depth: equirectangular 360 sampling and
// perspective viewport rendering, cubemap face extraction, fisheye <->
// equirect conversion, stereo packing/unpacking (side-by-side, top-bottom,
// red/cyan anaglyph, single eye), convergence shifting, depth-map stereo
// synthesis, global disparity estimation and suggest-only layout choice.
// Virtual frames only: no headset, display, projector or network output.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media8 {

enum class StereoLayout { SideBySide, TopBottom, Anaglyph, LeftOnly, RightOnly };
std::string toString(StereoLayout m);
std::optional<StereoLayout> stereoLayoutFromString(const std::string& s);
enum class CubeFace { Front, Back, Left, Right, Top, Bottom };
std::string toString(CubeFace f);

// ---- equirectangular 360 -----------------------------------------------------
// yawDeg 0 = centre, + = right, wraps at +-180. pitchDeg +90 = zenith.
ledvideo::Pixel equirectSample(const ledvideo::Frame& equirect, double yawDeg,
                               double pitchDeg);
struct Viewport {
    double yawDeg = 0, pitchDeg = 0, fovDeg = 90;  // horizontal fov
    [[nodiscard]] std::vector<std::string> validate() const;
    bool operator==(const Viewport&) const = default;
};
// Perspective viewport (outW x outH, clamped 1..4096) from an equirect frame.
ledvideo::Frame renderViewport(const ledvideo::Frame& equirect, int outW,
                               int outH, const Viewport& vp);
// 90-degree face of a cubemap (size x size) from an equirect frame.
ledvideo::Frame cubemapFace(const ledvideo::Frame& equirect, CubeFace face,
                            int size);
// Full cubemap strip: 6 faces side by side in enum order (6*size x size).
ledvideo::Frame cubemapStrip(const ledvideo::Frame& equirect, int size);

// ---- fisheye -------------------------------------------------------------------
// Circular fisheye (fovDeg across the inscribed circle, centre = forward)
// to equirect; and back. Out-of-fov directions are black.
ledvideo::Frame fisheyeToEquirect(const ledvideo::Frame& fisheye, int outW,
                                  int outH, double fovDeg = 180.0);
ledvideo::Frame equirectToFisheye(const ledvideo::Frame& equirect, int size,
                                  double fovDeg = 180.0);

// ---- stereo ---------------------------------------------------------------------
// Pack a same-size pair. SideBySide -> 2w x h, TopBottom -> w x 2h,
// Anaglyph/LeftOnly/RightOnly -> w x h. Empty on mismatch.
ledvideo::Frame packStereo(const ledvideo::Frame& left,
                           const ledvideo::Frame& right, StereoLayout layout);
// Inverse of packStereo (anaglyph/single-eye cannot be inverted: empty pair).
std::pair<ledvideo::Frame, ledvideo::Frame> unpackStereo(
    const ledvideo::Frame& packed, StereoLayout layout);
// Convergence: left shifts +shiftPx/2, right -shiftPx/2 (bilinear).
std::pair<ledvideo::Frame, ledvideo::Frame> shiftStereo(
    const ledvideo::Frame& left, const ledvideo::Frame& right, double shiftPx);
// Synthesize a pair from colour + grayscale depth (bright = near):
// disparity = (depth01 - 0.5) * maxDisparityPx, sampled in opposite senses.
std::pair<ledvideo::Frame, ledvideo::Frame> depthToStereo(
    const ledvideo::Frame& color, const ledvideo::Frame& depth,
    double maxDisparityPx);
// Best integer horizontal shift of right vs left by SAD over luma,
// searching +-maxShiftPx. Positive = right content sits right of left.
struct DisparityEstimate {
    int shiftPx = 0;
    double sadPerPixel = 0;
    double confidence01 = 0;
};
DisparityEstimate estimateDisparity(const ledvideo::Frame& left,
                                    const ledvideo::Frame& right,
                                    int maxShiftPx = 16);
// Suggest-only layout for a target raster (never applied automatically).
struct StereoSuggestion {
    StereoLayout layout = StereoLayout::SideBySide;
    double confidence01 = 0;
    std::string reason;
};
StereoSuggestion suggestStereoLayout(int eyeW, int eyeH, int targetW,
                                     int targetH, bool anaglyphGlasses);

} // namespace lumen::media8
